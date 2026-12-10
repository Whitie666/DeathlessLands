#include "VFX/DLWeaponTrail.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "TimerManager.h"

UDLWeaponTrailComponent::UDLWeaponTrailComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;   // after the swing pose of this frame is final
	SetIsReplicatedByDefault(false);   // purely cosmetic, every machine runs its own
}

void UDLWeaponTrailComponent::PlaySwing(AActor* Owner, USkeletalMeshComponent* Body, UStaticMeshComponent* Main, UStaticMeshComponent* Off,
	bool bMainMelee, bool bOffMelee, float Duration, float DelayOverride, float WindowOverride)
{
	const UDLWeaponTrailSettings* S = UDLWeaponTrailSettings::Get();
	if (!S->bEnabled || !Owner || !Body || Owner->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	UWorld* World = Owner->GetWorld();
	if (!World)
	{
		return;
	}
	// Far away heroes: nothing to see.
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager && FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), Owner->GetActorLocation()) > FMath::Square(S->MaxDistanceCm))
		{
			return;
		}
	}
	UDLWeaponTrailComponent* Comp = Owner->FindComponentByClass<UDLWeaponTrailComponent>();
	if (!Comp)
	{
		Comp = NewObject<UDLWeaponTrailComponent>(Owner, TEXT("DLWeaponTrail"));
		Comp->RegisterComponent();
	}
	const float Delay = DelayOverride >= 0.f ? DelayOverride : FMath::Max(0.f, Duration * S->StartFrac);
	const float Window = WindowOverride >= 0.f ? WindowOverride
		: FMath::Clamp(Duration * FMath::Max(0.05f, S->EndFrac - S->StartFrac), S->MinWindow, S->MaxWindow);
	Comp->SwingDuration = Duration > 0.f ? Duration : Window / FMath::Max(0.05f, S->EndFrac - S->StartFrac);
	if (bMainMelee) { Comp->Schedule(0, Body, Main, TEXT("hand_r"), Delay, Window); }
	if (bOffMelee) { Comp->Schedule(1, Body, Off, TEXT("hand_l"), Delay, Window); }
}

void UDLWeaponTrailComponent::Schedule(int32 HandIndex, USkeletalMeshComponent* Body, UStaticMeshComponent* Weapon, const FName HandBone, float Delay, float Window)
{
	if (!Weapon || !GetWorld())
	{
		return;
	}
	FTimerManager& TM = GetWorld()->GetTimerManager();
	FHand& H = Hands[HandIndex];
	TM.ClearTimer(H.StartTimer);
	TM.ClearTimer(H.StopTimer);
	const TWeakObjectPtr<USkeletalMeshComponent> WeakBody(Body);
	const TWeakObjectPtr<UStaticMeshComponent> WeakWeapon(Weapon);
	if (Delay <= KINDA_SMALL_NUMBER)
	{
		Start(HandIndex, WeakBody, WeakWeapon, HandBone, Window);
		return;
	}
	TM.SetTimer(H.StartTimer, FTimerDelegate::CreateUObject(this, &UDLWeaponTrailComponent::Start, HandIndex, WeakBody, WeakWeapon, HandBone, Window), Delay, false);
}

bool UDLWeaponTrailComponent::FindBlade(USkeletalMeshComponent* Body, UStaticMeshComponent* Weapon, FName HandBone, FVector& OutHilt, FVector& OutTip)
{
	const UStaticMesh* MeshAsset = Weapon ? Weapon->GetStaticMesh() : nullptr;
	if (!Body || !MeshAsset || !Weapon->IsVisible())
	{
		return false;
	}
	// The blade: the mesh's longest bounding-box axis; the end farther from the hand is the tip.
	const FBox Local = MeshAsset->GetBoundingBox();
	const FVector Ext = Local.GetExtent();
	const int32 Axis = (Ext.X >= Ext.Y && Ext.X >= Ext.Z) ? 0 : (Ext.Y >= Ext.Z ? 1 : 2);
	FVector AxisVec = FVector::ZeroVector;
	AxisVec[Axis] = Ext[Axis];
	const FTransform& WT = Weapon->GetComponentTransform();
	const FVector A = WT.TransformPosition(Local.GetCenter() - AxisVec);
	const FVector B = WT.TransformPosition(Local.GetCenter() + AxisVec);
	const FVector Hand = Body->DoesSocketExist(HandBone) ? Body->GetSocketLocation(HandBone) : Weapon->GetComponentLocation();
	const bool bBIsTip = FVector::DistSquared(B, Hand) >= FVector::DistSquared(A, Hand);
	OutTip = bBIsTip ? B : A;
	OutHilt = bBIsTip ? A : B;
	return FVector::Dist(OutTip, OutHilt) >= 5.f;
}

void UDLWeaponTrailComponent::Start(int32 HandIndex, TWeakObjectPtr<USkeletalMeshComponent> BodyPtr, TWeakObjectPtr<UStaticMeshComponent> WeaponPtr, FName HandBone, float Window)
{
	UStaticMeshComponent* Weapon = WeaponPtr.Get();
	FVector Hilt, Tip;
	if (!GetWorld() || !FindBlade(BodyPtr.Get(), Weapon, HandBone, Hilt, Tip))
	{
		return;
	}
	if (UDLWeaponTrailSettings::Get()->Mode == FName(TEXT("Niagara")))
	{
		StartNiagara(HandIndex, Weapon, Hilt, Tip, Window);
	}
	else
	{
		StartMesh(HandIndex, Weapon, Hilt, Tip, Window);
	}
	GetWorld()->GetTimerManager().SetTimer(Hands[HandIndex].StopTimer,
		FTimerDelegate::CreateUObject(this, &UDLWeaponTrailComponent::Stop, HandIndex), FMath::Max(0.05f, Window), false);
}

// ------------------------------------------------------------------------------------------------ mesh mode (melee_vfx2)

void UDLWeaponTrailComponent::StartMesh(int32 HandIndex, UStaticMeshComponent* Weapon, const FVector& Hilt, const FVector& Tip, float Window)
{
	const UDLWeaponTrailSettings* S = UDLWeaponTrailSettings::Get();
	FHand& H = Hands[HandIndex];
	UProceduralMeshComponent* Ribbon = H.Ribbon.Get();
	if (!Ribbon)
	{
		Ribbon = NewObject<UProceduralMeshComponent>(GetOwner(), HandIndex == 0 ? TEXT("DLWeaponTrailRibbon_R") : TEXT("DLWeaponTrailRibbon_L"));
		Ribbon->SetUsingAbsoluteLocation(true);   // vertices are in world space
		Ribbon->SetUsingAbsoluteRotation(true);
		Ribbon->SetUsingAbsoluteScale(true);
		Ribbon->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Ribbon->SetCastShadow(false);
		Ribbon->bUseAsyncCooking = true;
		Ribbon->RegisterComponent();
		Ribbon->SetWorldTransform(FTransform::Identity);
		H.Ribbon = Ribbon;
	}
	UMaterialInterface* Mat = S->TrailMaterial.IsNull() ? nullptr : S->TrailMaterial.LoadSynchronous();
	if (Mat && Ribbon->GetMaterial(0) != Mat)
	{
		Ribbon->SetMaterial(0, Mat);
	}
	if (!Mat)
	{
		return;   // no material yet (VFX kit build not run): draw nothing rather than a grey sheet
	}

	// Blade points in the weapon's own space, so every frame follows the weapon wherever the animation takes it.
	const FTransform& WT = Weapon->GetComponentTransform();
	const FVector Inner = FMath::Lerp(Hilt, Tip, FMath::Clamp(S->InnerFrac, 0.f, 0.9f));
	H.Weapon = Weapon;
	H.LocalInner = WT.InverseTransformPosition(Inner);
	H.LocalTip = WT.InverseTransformPosition(Tip);
	H.Life = FMath::Clamp(S->TrailLife * SwingDuration / FMath::Max(0.05f, S->ReferenceSwingSec), S->MinTrailLife, S->TrailLife);
	H.Points.Reset();
	H.bEmitting = true;
	Ribbon->SetVisibility(true);
	AddPoint(H, Inner, Tip, GetWorld()->GetTimeSeconds());
	SetComponentTickEnabled(true);
}

void UDLWeaponTrailComponent::AddPoint(FHand& H, const FVector& Inner, const FVector& Tip, float Now)
{
	const UDLWeaponTrailSettings* S = UDLWeaponTrailSettings::Get();
	const int32 N = H.Points.Num();
	if (N > 0)
	{
		const FPoint& P2 = H.Points[N - 1];
		const float Dist = FVector::Dist(P2.Tip, Tip);
		if (Dist < 0.5f)
		{
			return;   // blade did not move: no zero-width slivers
		}
		const int32 Extra = FMath::Clamp(FMath::CeilToInt(Dist / FMath::Max(2.f, S->SubdivideCm)) - 1, 0, 6);
		if (Extra > 0)
		{
			// Catmull-Rom through the previous point, the last point, the new point and an extrapolated next point,
			// so a fast swing draws a round arc instead of straight chords.
			const FPoint P1 = N > 1 ? H.Points[N - 2] : P2;
			const FVector NextTip = Tip + (Tip - P2.Tip);
			const FVector NextInner = Inner + (Inner - P2.Inner);
			auto CR = [](const FVector& A, const FVector& B, const FVector& C, const FVector& D, float T)
			{
				const float T2 = T * T, T3 = T2 * T;
				return 0.5f * ((2.f * B) + (-A + C) * T + (2.f * A - 5.f * B + 4.f * C - D) * T2 + (-A + 3.f * B - 3.f * C + D) * T3);
			};
			for (int32 K = 1; K <= Extra; ++K)
			{
				const float T = float(K) / float(Extra + 1);
				FPoint Mid;
				Mid.Tip = CR(P1.Tip, P2.Tip, Tip, NextTip, T);
				Mid.Inner = CR(P1.Inner, P2.Inner, Inner, NextInner, T);
				Mid.Time = FMath::Lerp(P2.Time, Now, T);
				H.Points.Add(Mid);
			}
		}
	}
	FPoint P;
	P.Inner = Inner;
	P.Tip = Tip;
	P.Time = Now;
	H.Points.Add(P);
	const int32 Max = FMath::Max(4, S->MaxPoints);
	if (H.Points.Num() > Max)
	{
		H.Points.RemoveAt(0, H.Points.Num() - Max, EAllowShrinking::No);
	}
}

void UDLWeaponTrailComponent::RebuildRibbon(FHand& H, float Now)
{
	UProceduralMeshComponent* Ribbon = H.Ribbon.Get();
	if (!Ribbon)
	{
		H.Points.Reset();
		return;
	}
	// Drop points that have faded out.
	int32 FirstAlive = 0;
	while (FirstAlive < H.Points.Num() && Now - H.Points[FirstAlive].Time > H.Life)
	{
		++FirstAlive;
	}
	if (FirstAlive > 0)
	{
		H.Points.RemoveAt(0, FirstAlive, EAllowShrinking::No);
	}
	if (H.Points.Num() < 2)
	{
		Ribbon->ClearMeshSection(0);
		return;
	}

	const UDLWeaponTrailSettings* S = UDLWeaponTrailSettings::Get();
	const float LineFrac = FMath::Clamp(S->BrightLineFrac, 0.1f, 0.99f);
	const int32 N = H.Points.Num();
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	Verts.Reserve(N * 3);
	UV0.Reserve(N * 3);
	Colors.Reserve(N * 3);
	Tris.Reserve((N - 1) * 12);
	for (int32 I = 0; I < N; ++I)
	{
		const FPoint& P = H.Points[I];
		const float Age = FMath::Clamp((Now - P.Time) / FMath::Max(0.01f, H.Life), 0.f, 1.f);
		const float Fade = FMath::Pow(1.f - Age, 1.5f);
		FLinearColor C = S->TrailColor;
		// rows: inner edge (clear), bright line near the tip, tip edge (soft)
		Verts.Add(P.Inner);
		Verts.Add(FMath::Lerp(P.Inner, P.Tip, LineFrac));
		Verts.Add(P.Tip);
		UV0.Add(FVector2D(Age, 0.f));
		UV0.Add(FVector2D(Age, LineFrac));
		UV0.Add(FVector2D(Age, 1.f));
		C.A = 0.f;                         Colors.Add(C);
		C.A = Fade;                        Colors.Add(C);
		C.A = Fade * S->TipEdgeAlpha;      Colors.Add(C);
	}
	for (int32 I = 0; I + 1 < N; ++I)
	{
		for (int32 R = 0; R < 2; ++R)
		{
			const int32 A = I * 3 + R, B = (I + 1) * 3 + R, C = I * 3 + R + 1, D = (I + 1) * 3 + R + 1;
			Tris.Append({ A, B, C, C, B, D });
		}
	}
	Ribbon->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UV0, Colors, Tangents, false);
}

void UDLWeaponTrailComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	bool bAnyActive = false;
	for (FHand& H : Hands)
	{
		if (H.bEmitting)
		{
			UStaticMeshComponent* Weapon = H.Weapon.Get();
			if (Weapon && Weapon->IsVisible())
			{
				const FTransform& WT = Weapon->GetComponentTransform();
				AddPoint(H, WT.TransformPosition(H.LocalInner), WT.TransformPosition(H.LocalTip), Now);
			}
			else
			{
				H.bEmitting = false;
			}
		}
		if (H.bEmitting || H.Points.Num() > 0)
		{
			RebuildRibbon(H, Now);
		}
		bAnyActive |= H.bEmitting || H.Points.Num() > 0;
	}
	if (!bAnyActive)
	{
		SetComponentTickEnabled(false);
	}
}

// ------------------------------------------------------------------------------------------------ Niagara mode (melee_vfx)

void UDLWeaponTrailComponent::StartNiagara(int32 HandIndex, UStaticMeshComponent* Weapon, const FVector& Hilt, const FVector& Tip, float Window)
{
	const UDLWeaponTrailSettings* S = UDLWeaponTrailSettings::Get();
	const float Len = FVector::Dist(Tip, Hilt);
	const FVector Dir = (Tip - Hilt) / Len;

	const TSoftObjectPtr<UNiagaraSystem>* Soft = &S->MediumTrail;
	float Width = S->MediumWidthCm;
	if (Len <= S->SmallMaxBladeCm) { Soft = &S->SmallTrail; Width = S->SmallWidthCm; }
	else if (Len >= S->LargeMinBladeCm) { Soft = &S->LargeTrail; Width = S->LargeWidthCm; }
	UNiagaraSystem* System = Soft->IsNull() ? nullptr : Soft->LoadSynchronous();
	if (!System && !S->FallbackTrail.IsNull())
	{
		System = S->FallbackTrail.LoadSynchronous();
		Width = S->FallbackWidthCm;
	}
	if (!System)
	{
		return;
	}
	Width = FMath::Max(1.f, Width);
	const float Along = Width <= Len ? FMath::Clamp(Len * S->CenterFrac, Width * 0.5f, Len - Width * 0.5f) : Len - Width * 0.5f;
	const FVector Center = Hilt + Dir * Along;
	FQuat WorldQuat = FRotationMatrix::MakeFromZ(Dir).ToQuat();
	if (!FMath::IsNearlyZero(S->RollDeg))
	{
		WorldQuat = FQuat(Dir, FMath::DegreesToRadians(S->RollDeg)) * WorldQuat;
	}

	FHand& H = Hands[HandIndex];
	UNiagaraComponent* FX = H.FX.Get();
	if (!FX)
	{
		FX = NewObject<UNiagaraComponent>(GetOwner(), HandIndex == 0 ? TEXT("DLWeaponTrailFX_R") : TEXT("DLWeaponTrailFX_L"));
		FX->SetAutoActivate(false);
		FX->SetAutoDestroy(false);
		FX->SetUsingAbsoluteScale(true);   // the weapon mesh is scaled unevenly; the ribbon must not be
		FX->SetupAttachment(Weapon);
		FX->RegisterComponent();
		H.FX = FX;
	}
	if (FX->GetAttachParent() != Weapon)
	{
		FX->AttachToComponent(Weapon, FAttachmentTransformRules::KeepWorldTransform);
	}
	if (H.System.Get() != System)
	{
		FX->SetAsset(System);
		H.System = System;
	}
	const FTransform& WT = Weapon->GetComponentTransform();
	FX->SetRelativeLocation(WT.InverseTransformPosition(Center));
	FX->SetRelativeRotation(WT.GetRotation().Inverse() * WorldQuat);
	FX->SetWorldScale3D(FVector::OneVector);
	FX->Activate(true);
}

void UDLWeaponTrailComponent::Stop(int32 HandIndex)
{
	FHand& H = Hands[HandIndex];
	H.bEmitting = false;   // mesh mode: the ribbon fades out point by point
	if (UNiagaraComponent* FX = H.FX.Get())
	{
		FX->Deactivate();   // Niagara mode: stop spawning; the ribbon already drawn fades by its particles' lifetime
	}
}

void UDLWeaponTrailComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		for (FHand& H : Hands)
		{
			World->GetTimerManager().ClearTimer(H.StartTimer);
			World->GetTimerManager().ClearTimer(H.StopTimer);
			if (UNiagaraComponent* FX = H.FX.Get())
			{
				FX->DeactivateImmediate();
			}
			if (UProceduralMeshComponent* Ribbon = H.Ribbon.Get())
			{
				Ribbon->ClearAllMeshSections();
			}
			H.Points.Reset();
			H.bEmitting = false;
		}
	}
	Super::EndPlay(EndPlayReason);
}
