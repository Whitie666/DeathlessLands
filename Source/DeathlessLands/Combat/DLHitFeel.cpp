#include "Combat/DLHitFeel.h"
#include "Characters/DLCharacterBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<float> CVarDLHitStopLight(TEXT("dl.HitStop.Light"), 0.045f, TEXT("Hit-stop seconds for normal hits (0 = off)."));
static TAutoConsoleVariable<float> CVarDLHitStopHeavy(TEXT("dl.HitStop.Heavy"), 0.085f, TEXT("Hit-stop seconds for crits, heavy hits and knockbacks."));
static TAutoConsoleVariable<float> CVarDLHitShake(TEXT("dl.HitShake.Scale"), 1.f, TEXT("Camera kick scale on hits the local player gives or takes (0 = off)."));

void UDLHitShakePattern::GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const
{
	OutInfo.Duration = FCameraShakeDuration(Duration);
	OutInfo.BlendIn = 0.f;
	OutInfo.BlendOut = 0.05f;
}

void UDLHitShakePattern::StartShakePatternImpl(const FCameraShakePatternStartParams& Params)
{
	Time = 0.f;
	Dir = FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-0.5f, 1.f)).GetSafeNormal();
}

void UDLHitShakePattern::UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult)
{
	Time += Params.DeltaTime;
	const float A = FMath::Max(0.f, 1.f - Time / Duration);
	const float Wobble = FMath::Sin(Time * 90.f);
	OutResult.Location = Dir * LocationAmplitude_cm * A * Wobble;
	OutResult.Rotation = FRotator(Dir.Z, Dir.Y, 0.f) * RotationAmplitude_deg * A * Wobble;
}

UDLHitShake::UDLHitShake(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bSingleInstance = true;
	SetRootShakePattern(CreateDefaultSubobject<UDLHitShakePattern>(TEXT("HitPattern")));
}

namespace DLHitFeel
{
	static void Freeze(ADLCharacterBase* C, float Seconds)
	{
		USkeletalMeshComponent* Mesh = C ? C->GetMesh() : nullptr;
		UWorld* World = C ? C->GetWorld() : nullptr;
		if (!Mesh || !World || Seconds <= 0.f || World->GetNetMode() == NM_DedicatedServer)
		{
			return;
		}
		Mesh->GlobalAnimRateScale = 0.f;
		FTimerHandle Handle;
		TWeakObjectPtr<USkeletalMeshComponent> WeakMesh(Mesh);
		World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakMesh]()
		{
			if (WeakMesh.IsValid()) { WeakMesh->GlobalAnimRateScale = 1.f; }
		}), Seconds, false);
	}

	static void Kick(ADLCharacterBase* C, float Scale)
	{
		APlayerController* PC = C ? Cast<APlayerController>(C->GetController()) : nullptr;
		if (PC && PC->IsLocalController() && PC->PlayerCameraManager && Scale > 0.f)
		{
			PC->PlayerCameraManager->StartCameraShake(UDLHitShake::StaticClass(), Scale);
		}
	}

	void Play(ADLCharacterBase* Attacker, ADLCharacterBase* Target, bool bHeavy)
	{
		const float Stop = bHeavy ? CVarDLHitStopHeavy.GetValueOnGameThread() : CVarDLHitStopLight.GetValueOnGameThread();
		Freeze(Attacker, Stop);
		Freeze(Target, Stop);
		const float Shake = CVarDLHitShake.GetValueOnGameThread();
		Kick(Attacker, Shake * (bHeavy ? 1.f : 0.4f));
		Kick(Target, Shake * (bHeavy ? 1.4f : 0.7f));
	}
}
