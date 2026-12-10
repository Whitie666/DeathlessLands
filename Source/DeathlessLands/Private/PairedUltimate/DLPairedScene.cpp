#include "PairedUltimate/DLPairedScene.h"
#include "PairedUltimate/DLPairedSettings.h"
#include "PairedUltimate/DLPairedLibrary.h"
#include "PairedUltimate/DLPairedBodyInterface.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"

ADLPairedScene::ADLPairedScene()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	bAlwaysRelevant = false;
	SetReplicatingMovement(false);
	SetNetUpdateFrequency(10.f); // 5.8: setter; older: NetUpdateFrequency = 10.f
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ADLPairedScene::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLPairedScene, Spec);
}

void ADLPairedScene::InitScene(const FDLPairedSceneSpec& InSpec)
{
	Spec = InSpec;
	SetActorLocation(Spec.OriginLocation);
	SetNetCullDistanceSquared(FMath::Square(UDLPairedSettings::Get()->NetCullDistanceCm)); // 5.5+ setter; older: NetCullDistanceSquared = ...
}

float ADLPairedScene::GetElapsed() const
{
	const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	const float Now = GS ? GS->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	return FMath::Max(0.f, Now - Spec.StartServerTime);
}

void ADLPairedScene::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority()) { Present(); }
	// Clients: OnRep_Spec arrives with the initial bunch (before or right after BeginPlay).
	else if (Spec.Lead && Spec.Follow) { Present(); }
}

void ADLPairedScene::OnRep_Spec()
{
	if (!bPresented) { Present(); }
	if (Spec.bAborted && !bRestored) { Restore(true); }
}

bool ADLPairedScene::IsLocallyControlled(const APawn* P) const { return P && P->IsLocallyControlled(); }

void ADLPairedScene::Present()
{
	if (bPresented || !Spec.Lead || !Spec.Follow) { return; }
	const FDLPairedSceneRow* Layout = UDLPairedLibrary::FindScene(Spec.SceneRow);
	if (!Layout) { return; }
	bPresented = true;

	// Spectator preference (local, cosmetic): same slots, softer montages.
	const FDLPairedSceneRow* PlayRow = Layout;
	const bool bInvolved = IsLocallyControlled(Spec.Lead) || IsLocallyControlled(Spec.Follow);
	if (!bInvolved && GetNetMode() != NM_DedicatedServer)
	{
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (const UDLPairedUltimateComponent* Mine = UDLPairedUltimateComponent::FindFor(PC))
			{
				const EDLPairedSpectatorMode Mode = Mine->GetSpectatorMode();
				const bool bSoften = Mode == EDLPairedSpectatorMode::Minimal || (Mode == EDLPairedSpectatorMode::SweetOnly && Layout->TouchLevel == EDLTouchLevel::Flirty);
				if (bSoften) { if (const FDLPairedSceneRow* Soft = UDLPairedLibrary::FindScene(Spec.SweetFallbackRow)) { PlayRow = Soft; } }
			}
		}
	}

	Duration = Layout->DurationSec;
	ImpactTime = Layout->ImpactTimeSec;
	BlendOut = Layout->BlendOutSec;
	const float StartAt = GetElapsed();

	LeadState.Pawn = Spec.Lead;   LeadState.bLead = true;
	FollowState.Pawn = Spec.Follow; FollowState.bLead = false;
	SetupHero(LeadState, *PlayRow, *Layout, StartAt);
	SetupHero(FollowState, *PlayRow, *Layout, StartAt);

	// Camera only for the two players, and only if they want it.
	for (APawn* P : { Spec.Lead.Get(), Spec.Follow.Get() })
	{
		if (!IsLocallyControlled(P)) { continue; }
		APlayerController* PC = Cast<APlayerController>(P->GetController());
		const UDLPairedUltimateComponent* Mine = UDLPairedUltimateComponent::FindFor(P);
		if (PC && (!Mine || Mine->GetCameraMode() == EDLPairedCameraMode::Cinematic))
		{
			if (const FDLPairedCameraShotRow* Row = UDLPairedLibrary::FindCameraShot(Layout->CameraShot)) { Shot = *Row; }
			StartCamera(PC);
		}
	}

	SetActorTickEnabled(true);
	OnScenePresented(Spec.Lead, Spec.Follow, Spec.SceneRow, bInvolved);
}

void ADLPairedScene::SetupHero(FActorState& H, const FDLPairedSceneRow& PlayRow, const FDLPairedSceneRow& LayoutRow, float StartAt)
{
	APawn* P = H.Pawn.Get();
	if (!P) { return; }
	const FTransform Origin = Spec.GetOrigin();
	H.From = P->GetActorTransform();
	H.To = H.bLead ? Origin : UDLPairedLibrary::FollowTransform(LayoutRow, Origin);
	H.To.SetLocation(FVector(H.To.GetLocation().X, H.To.GetLocation().Y, H.From.GetLocation().Z)); // keep own capsule height

	APawn* Partner = H.bLead ? Spec.Follow.Get() : Spec.Lead.Get();
	if (ACharacter* C = Cast<ACharacter>(P))
	{
		// Movement off on every machine (server + owner + proxies) so nobody fights the slot.
		C->GetCharacterMovement()->StopMovementImmediately();
		C->GetCharacterMovement()->DisableMovement();
		C->GetCapsuleComponent()->IgnoreActorWhenMoving(Partner, true);
		C->MoveIgnoreActorAdd(Partner);
		if (APlayerController* PC = Cast<APlayerController>(C->GetController()); PC && PC->IsLocalController()) { PC->SetIgnoreMoveInput(true); }

		const FDLPairedBodyInfo Body = UDLPairedLibrary::GetBodyInfo(P);
		if (UAnimMontage* M = UDLPairedLibrary::LoadMontage(PlayRow, H.bLead, Body.Frame))
		{
			H.Montage = M;
			if (UAnimInstance* Anim = C->GetMesh() ? C->GetMesh()->GetAnimInstance() : nullptr)
			{
				Anim->Montage_Play(M, 1.f, EMontagePlayReturnType::MontageLength, FMath::Min(StartAt, M->GetPlayLength() - 0.05f), true);
			}
		}
	}
	if (P->GetClass()->ImplementsInterface(UDLPairedBody::StaticClass()))
	{
		IDLPairedBody::Execute_SetPairedWeaponsHidden(P, true);
		IDLPairedBody::Execute_SetPairedPartner(P, Partner, H.bLead);
		IDLPairedBody::Execute_SetPairedExpression(P, TEXT("Smile"), 1.f);
	}
}

void ADLPairedScene::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// After Restore the heroes walk free again: stop snapping them to their slots (the actor lives on for the blend out).
	if (bRestored) { UpdateCamera(DeltaSeconds); return; }
	const float T = GetElapsed();
	const float Align = FMath::Max(0.01f, UDLPairedSettings::Get()->AlignSec);
	const float A = FMath::Clamp(T / Align, 0.f, 1.f);
	const float Ease = FMath::InterpEaseInOut(0.f, 1.f, A, 2.f);
	for (FActorState* H : { &LeadState, &FollowState })
	{
		APawn* P = H->Pawn.Get();
		if (!P) { continue; }
		if (A < 1.f || !P->GetActorLocation().Equals(H->To.GetLocation(), 0.5f))
		{
			const FVector L = FMath::Lerp(H->From.GetLocation(), H->To.GetLocation(), Ease);
			const FQuat R = FQuat::Slerp(H->From.GetRotation(), H->To.GetRotation(), Ease);
			P->SetActorLocationAndRotation(L, R, false, nullptr, ETeleportType::TeleportPhysics);
			if (AController* C = P->GetController(); C && P->IsLocallyControlled()) { C->SetControlRotation(R.Rotator()); }
		}
	}
	// Server watchdog: a hero vanished (disconnect, streaming) -> abort.
	if (HasAuthority() && (!LeadState.Pawn.IsValid() || !FollowState.Pawn.IsValid()) && !Spec.bAborted) { FinishScene(true); }
	UpdateCamera(DeltaSeconds);
	// Clients start the blend out on their own clock at Duration, so the camera blend has time before the actor dies
	// (server destroys it BlendOut + 0.2 s after its own end). Aborts arrive earlier via OnRep_Spec.
	if (!HasAuthority() && T >= Duration && !bRestored) { Restore(false); }
}

void ADLPairedScene::FinishScene(bool bAborted)
{
	if (!HasAuthority()) { return; }
	Spec.bAborted = bAborted;
	ForceNetUpdate();
	Restore(bAborted);
	SetLifeSpan(FMath::Max(0.2f, BlendOut + 0.2f)); // clients restore on OnRep (abort) or EndPlay (normal)
}

void ADLPairedScene::Restore(bool bAborted)
{
	if (bRestored) { return; }
	bRestored = true;
	RestoreHero(LeadState);
	RestoreHero(FollowState);
	StopCamera();
	OnSceneEnded(bAborted);
}

void ADLPairedScene::RestoreHero(FActorState& H)
{
	APawn* P = H.Pawn.Get();
	if (!P) { return; }
	APawn* Partner = H.bLead ? FollowState.Pawn.Get() : LeadState.Pawn.Get();
	if (ACharacter* C = Cast<ACharacter>(P))
	{
		if (UAnimInstance* Anim = C->GetMesh() ? C->GetMesh()->GetAnimInstance() : nullptr)
		{
			if (H.Montage.IsValid() && Anim->Montage_IsPlaying(H.Montage.Get())) { Anim->Montage_Stop(BlendOut, H.Montage.Get()); }
		}
		C->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		if (Partner) { C->GetCapsuleComponent()->IgnoreActorWhenMoving(Partner, false); C->MoveIgnoreActorRemove(Partner); }
		if (APlayerController* PC = Cast<APlayerController>(C->GetController()); PC && PC->IsLocalController()) { PC->SetIgnoreMoveInput(false); }
	}
	if (P->GetClass()->ImplementsInterface(UDLPairedBody::StaticClass()))
	{
		IDLPairedBody::Execute_SetPairedWeaponsHidden(P, false);
		IDLPairedBody::Execute_SetPairedPartner(P, nullptr, H.bLead);
		IDLPairedBody::Execute_SetPairedExpression(P, TEXT("Smile"), 0.f);
	}
}

void ADLPairedScene::EndPlay(const EEndPlayReason::Type Reason)
{
	if (!bRestored) { Restore(Spec.bAborted); }
	if (CinematicCamera) { CinematicCamera->Destroy(); CinematicCamera = nullptr; }
	Super::EndPlay(Reason);
}

// ============================================================================ camera (local only)
void ADLPairedScene::StartCamera(APlayerController* PC)
{
	if (!PC || CinematicCamera) { return; }
	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;
	CinematicCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), PC->PlayerCameraManager->GetCameraLocation(), PC->PlayerCameraManager->GetCameraRotation(), P);
	if (!CinematicCamera) { return; }
	CinematicCamera->SetReplicates(false);
	CinematicCamera->GetCameraComponent()->SetFieldOfView(Shot.FOV);
	CinematicCamera->GetCameraComponent()->bConstrainAspectRatio = false;
	CameraPC = PC;
	CameraYaw = Spec.OriginYaw + Shot.StartYawDeg;
	ArmLength = Shot.ArmLengthCm;
	UpdateCamera(0.f);
	PC->SetViewTargetWithBlend(CinematicCamera, Shot.BlendInSec, VTBlend_Cubic);
}

void ADLPairedScene::UpdateCamera(float DeltaSeconds)
{
	if (!CinematicCamera || !LeadState.Pawn.IsValid() || !FollowState.Pawn.IsValid()) { return; }
	const float T = GetElapsed();
	CameraYaw += Shot.OrbitDegPerSec * DeltaSeconds;
	// Pull back for the burst so the explosion reads, ease in over 0.4 s before impact.
	const float BurstAlpha = FMath::Clamp((T - (ImpactTime - 0.4f)) / 0.4f, 0.f, 1.f);
	const float WantArm = FMath::Lerp(Shot.ArmLengthCm, Shot.BurstArmLengthCm, FMath::InterpEaseOut(0.f, 1.f, BurstAlpha, 2.f));
	ArmLength = FMath::FInterpTo(ArmLength, WantArm, DeltaSeconds, 6.f);

	const FVector Focus = (LeadState.Pawn->GetActorLocation() + FollowState.Pawn->GetActorLocation()) * 0.5f
		+ FVector(0, 0, Shot.FocusHeightCm - 90.f); // capsule centre is ~90 cm above the feet
	const FRotator Rot(Shot.PitchDeg, CameraYaw + 180.f, 0.f);
	FVector Want = Focus - Rot.Vector() * ArmLength;

	// Camera collision: probe from the focus, pull in like a spring arm.
	FCollisionQueryParams Q(SCENE_QUERY_STAT(DLPairedCam), false);
	Q.AddIgnoredActor(LeadState.Pawn.Get());
	Q.AddIgnoredActor(FollowState.Pawn.Get());
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, Focus, Want, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(12.f), Q))
	{
		Want = Hit.Location;
	}
	CinematicCamera->SetActorLocationAndRotation(Want, (Focus - Want).Rotation());
}

void ADLPairedScene::StopCamera()
{
	APlayerController* PC = CameraPC.Get();
	if (PC && PC->GetPawn()) { PC->SetViewTargetWithBlend(PC->GetPawn(), Shot.BlendOutSec, VTBlend_Cubic); }
	CameraPC.Reset();
	// The camera actor is destroyed in EndPlay, after the blend.
}
