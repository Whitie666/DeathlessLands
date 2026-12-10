// DeathlessLands - hud_round2. See header.
#include "HUD/DLHeroPortrait.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/MeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "ShowFlags.h"
#include "TimerManager.h"
#include "UI/DLRoyalSlateStyle.h"

namespace DLHeroPortraitPrivate
{
	static TAutoConsoleVariable<int32> CVarPortraits(TEXT("dl.HUD.Portraits"), 1,
		TEXT("hud_round2: 1 = live hero portraits in the hero frame, party frames and profile; 0 = off."), ECVF_Default);
	static TAutoConsoleVariable<float> CVarPortraitHz(TEXT("dl.HUD.PortraitHz"), 4.f,
		TEXT("hud_round2: portrait captures per second (party members use half)."), ECVF_Default);
	static TAutoConsoleVariable<int32> CVarPortraitMode(TEXT("dl.HUD.PortraitMode"), 0,
		TEXT("hud_round2: 0 = lit portrait, 1 = flat colours (no lighting, always readable)."), ECVF_Default);
	static TAutoConsoleVariable<float> CVarPortraitExposure(TEXT("dl.HUD.PortraitExposure"), 0.5f,
		TEXT("hud_round2: exposure bias of the lit portrait."), ECVF_Default);

	static TAutoConsoleVariable<int32> CVarPortraitStill(TEXT("dl.HUD.PortraitStill"), 1,
		TEXT("ui_modern: 1 = portraits are still pictures, taken when the hero appears and again only when its look changes (default). 0 = live portrait at dl.HUD.PortraitHz."), ECVF_Default);

	// Still mode: shots after (re)arming, in seconds: the first quickly, two more for meshes that stream in late.
	static const float StillShotTimes[] = { 0.25f, 1.5f, 5.f };
	static constexpr float StillTickSeconds = 0.25f;

	static const FName HeadSockets[] = { TEXT("head"), TEXT("Head"), TEXT("FACIAL_C_FacialRoot"), TEXT("neck_02"), TEXT("neck_01") };
}

UTextureRenderTarget2D* UDLHeroPortrait::Watch(APawn* Pawn, int32 Size, float InHzScale)
{
	using namespace DLHeroPortraitPrivate;
	if (IsRunningDedicatedServer() || !Pawn || CVarPortraits.GetValueOnGameThread() == 0)
	{
		Stop();
		return nullptr;
	}
	HzScale = FMath::Clamp(InHzScale, 0.1f, 2.f);
	Size = FMath::Clamp(Size, 32, 512);
	if (!Target || Target->SizeX != Size)
	{
		Target = NewObject<UTextureRenderTarget2D>(this);
		Target->RenderTargetFormat = RTF_RGBA8_SRGB;
		Target->ClearColor = FLinearColor(0.012f, 0.006f, 0.02f, 1.f);   // deep plum, like the frame
		Target->InitAutoFormat(Size, Size);
		Target->UpdateResourceImmediate(true);
	}
	if (WatchedPawn.Get() != Pawn)
	{
		Stop();
		WatchedPawn = Pawn;
	}
	EnsureCapture(Pawn);

	UWorld* World = Pawn->GetWorld();
	const bool bStill = CVarPortraitStill.GetValueOnGameThread() != 0;
	if (World && (!Timer.IsValid() || TimerWorld.Get() != World || bStill != bStillMode))
	{
		if (UWorld* Old = TimerWorld.Get()) Old->GetTimerManager().ClearTimer(Timer);
		bStillMode = bStill;
		if (bStillMode)
		{
			// ui_modern: still picture. A light timer (no capture) checks the look; captures happen only in StillTick.
			World->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateUObject(this, &UDLHeroPortrait::StillTick), StillTickSeconds, true, 0.05f);
			RequestRecapture();
		}
		else
		{
			const float Hz = FMath::Clamp(CVarPortraitHz.GetValueOnGameThread() * HzScale, 0.5f, 30.f);
			World->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateUObject(this, &UDLHeroPortrait::Tick), 1.f / Hz, true, 0.05f);
		}
		TimerWorld = World;
	}
	return Target;
}

void UDLHeroPortrait::EnsureCapture(APawn* Pawn)
{
	using namespace DLHeroPortraitPrivate;
	if (Capture && IsValid(Capture) && Capture->GetOwner() == Pawn)
	{
		return;
	}
	Capture = NewObject<USceneCaptureComponent2D>(Pawn, NAME_None, RF_Transient);
	Capture->SetUsingAbsoluteLocation(true);
	Capture->SetUsingAbsoluteRotation(true);
	Capture->SetUsingAbsoluteScale(true);
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->bAlwaysPersistRenderingState = true;   // keeps eye adaptation history between the few captures a second
	Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Capture->CaptureSource = CVarPortraitMode.GetValueOnGameThread() == 1 ? ESceneCaptureSource::SCS_BaseColor : ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->FOVAngle = 24.f;
	Capture->TextureTarget = Target;
	for (const TCHAR* Flag : { TEXT("Fog"), TEXT("VolumetricFog"), TEXT("Atmosphere"), TEXT("Cloud"), TEXT("MotionBlur"), TEXT("Bloom"),
		TEXT("LumenGlobalIllumination"), TEXT("LumenReflections"), TEXT("ScreenSpaceReflections"), TEXT("TemporalAA"), TEXT("LensFlares"), TEXT("Particles") })
	{
		const int32 Index = FEngineShowFlags::FindIndexByName(Flag);
		if (Index != INDEX_NONE) Capture->ShowFlags.SetSingleFlag(Index, false);
	}
	Capture->PostProcessSettings.bOverride_AutoExposureBias = true;
	Capture->PostProcessSettings.AutoExposureBias = CVarPortraitExposure.GetValueOnGameThread();
	Capture->PostProcessSettings.bOverride_VignetteIntensity = true;
	Capture->PostProcessSettings.VignetteIntensity = 0.f;
	Capture->PostProcessBlendWeight = 1.f;
	Capture->RegisterComponent();
}

bool UDLHeroPortrait::PlaceCamera()
{
	using namespace DLHeroPortraitPrivate;
	APawn* Pawn = WatchedPawn.Get();
	if (!Pawn || !Capture) return false;

	FVector Head = Pawn->GetActorLocation() + FVector(0.f, 0.f, Pawn->BaseEyeHeight);
	if (const ACharacter* C = Cast<ACharacter>(Pawn))
	{
		if (const USkeletalMeshComponent* Mesh = C->GetMesh())
		{
			for (const FName& Socket : HeadSockets)
			{
				if (Mesh->DoesSocketExist(Socket))
				{
					Head = Mesh->GetSocketLocation(Socket) + FVector(0.f, 0.f, 4.f);   // bone sits low in the skull
					break;
				}
			}
		}
	}
	// Three-quarter front view, slightly from above; follows where the hero faces.
	const FVector Fwd = Pawn->GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd);
	const FVector Eye = Head + Fwd * 92.f + Right * 26.f + FVector(0.f, 0.f, 6.f);
	const FVector LookAt = Head - FVector(0.f, 0.f, 6.f);
	Capture->SetWorldLocationAndRotation(Eye, (LookAt - Eye).Rotation());

	// Only this hero: the pawn and everything attached to it (hair, clothes, held weapons).
	Capture->ShowOnlyActors.Reset();
	Capture->ShowOnlyActors.Add(Pawn);
	TArray<AActor*> Attached;
	Pawn->GetAttachedActors(Attached, true, true);
	for (AActor* A : Attached) if (A) Capture->ShowOnlyActors.Add(A);
	return true;
}

void UDLHeroPortrait::Tick()
{
	using namespace DLHeroPortraitPrivate;
	if (CVarPortraits.GetValueOnGameThread() == 0 || !WatchedPawn.IsValid())
	{
		Stop();
		return;
	}
	if (!Capture || !IsValid(Capture))
	{
		EnsureCapture(WatchedPawn.Get());
	}
	CaptureNow();
}

void UDLHeroPortrait::RequestRecapture()
{
	StillShotsLeft = UE_ARRAY_COUNT(DLHeroPortraitPrivate::StillShotTimes);
	StillClock = 0.f;
	NextShotAt = DLHeroPortraitPrivate::StillShotTimes[0];
	LastSignature = LookSignature();
}

uint32 UDLHeroPortrait::LookSignature() const
{
	// What the hero looks like, from the meshes it wears: the pawn's own skeletal / static mesh components and every
	// attached actor's (hair, clothes, armour pieces, weapons). Cheap: a few pointers hashed, no rendering.
	const APawn* P = WatchedPawn.Get();
	if (!P) return 0;
	uint32 Hash = 0;
	auto AddActor = [&Hash](const AActor* A)
	{
		if (!A) return;
		Hash = HashCombine(Hash, GetTypeHash(A));
		TArray<UMeshComponent*, TInlineAllocator<16>> Meshes;
		A->GetComponents(Meshes);
		for (const UMeshComponent* M : Meshes)
		{
			if (!M || !M->IsVisible()) continue;
			if (const USkinnedMeshComponent* Sk = Cast<USkinnedMeshComponent>(M)) Hash = HashCombine(Hash, GetTypeHash(Sk->GetSkinnedAsset()));
			else if (const UStaticMeshComponent* St = Cast<UStaticMeshComponent>(M)) Hash = HashCombine(Hash, GetTypeHash(St->GetStaticMesh()));
			for (int32 i = 0; i < M->GetNumMaterials(); ++i) Hash = HashCombine(Hash, GetTypeHash(M->GetMaterial(i)));
		}
	};
	AddActor(P);
	TArray<AActor*> Attached;
	P->GetAttachedActors(Attached, true, true);
	for (const AActor* A : Attached) AddActor(A);
	return Hash;
}

void UDLHeroPortrait::StillTick()
{
	using namespace DLHeroPortraitPrivate;
	if (CVarPortraits.GetValueOnGameThread() == 0 || !WatchedPawn.IsValid())
	{
		Stop();
		return;
	}
	StillClock += StillTickSeconds;
	if (StillShotsLeft <= 0)
	{
		// Once a second: has the look changed (new helmet, hair, weapon)? Then take new pictures.
		if (FMath::Fmod(StillClock, 1.f) < StillTickSeconds && LookSignature() != LastSignature)
		{
			RequestRecapture();
		}
		return;
	}
	if (StillClock + KINDA_SMALL_NUMBER >= NextShotAt)
	{
		if (!Capture || !IsValid(Capture))
		{
			EnsureCapture(WatchedPawn.Get());
		}
		CaptureNow();
		--StillShotsLeft;
		const int32 Next = UE_ARRAY_COUNT(StillShotTimes) - StillShotsLeft;
		NextShotAt = StillShotsLeft > 0 ? StillShotTimes[Next] : 0.f;
		if (StillShotsLeft <= 0)
		{
			LastSignature = LookSignature();
			// The render target keeps the last picture; the capture component is not needed until the next change.
			if (Capture && IsValid(Capture)) Capture->DestroyComponent();
			Capture = nullptr;
		}
	}
}

void UDLHeroPortrait::CaptureNow()
{
	if ((!Capture || !IsValid(Capture)) && WatchedPawn.IsValid())
	{
		EnsureCapture(WatchedPawn.Get());   // ui_modern: still mode removes the component between pictures
	}
	if (Capture && IsValid(Capture) && Target && PlaceCamera())
	{
		Capture->TextureTarget = Target;
		Capture->CaptureScene();
	}
}

void UDLHeroPortrait::Stop()
{
	if (UWorld* World = TimerWorld.Get())
	{
		World->GetTimerManager().ClearTimer(Timer);
	}
	Timer.Invalidate();
	TimerWorld.Reset();
	if (Capture && IsValid(Capture))
	{
		Capture->DestroyComponent();
	}
	Capture = nullptr;
	WatchedPawn.Reset();
	StillShotsLeft = 0;
	bStillMode = false;
}

void UDLHeroPortrait::BeginDestroy()
{
	// GC: the timer delegate is weak (CreateUObject), the capture component belongs to the pawn and goes with it.
	if (UWorld* World = TimerWorld.Get())
	{
		World->GetTimerManager().ClearTimer(Timer);
	}
	Super::BeginDestroy();
}

FSlateBrush UDLHeroPortrait::MakeRoundBrush(UObject* Texture, float Size, float RingWidth)
{
	FSlateBrush B;
	B.DrawAs = ESlateBrushDrawType::RoundedBox;
	B.ImageSize = FVector2D(Size, Size);
	B.SetResourceObject(Texture);
	B.TintColor = FSlateColor(Texture ? FLinearColor::White : DLRoyalSlate::Plum());
	B.OutlineSettings = FSlateBrushOutlineSettings(FVector4(Size * 0.5f, Size * 0.5f, Size * 0.5f, Size * 0.5f), FSlateColor(DLRoyalSlate::Gold()), RingWidth);
	B.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
	return B;
}
