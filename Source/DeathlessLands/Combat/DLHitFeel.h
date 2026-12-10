// Rebuild M1 hit feel: animation hit-stop on attacker and target plus a short camera kick for the local players involved.
// Cosmetic only: it freezes the meshes' animation (GlobalAnimRateScale), never movement or ticking, so it cannot
// desync the server and clients. Triggered from ADLCharacterBase::Multicast_HitFeel.
#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraShakeBase.h"
#include "DLHitFeel.generated.h"

class ADLCharacterBase;

/** One sharp decaying kick, 0.16 s. */
UCLASS()
class DEATHLESSLANDS_API UDLHitShakePattern : public UCameraShakePattern
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Hit") float LocationAmplitude_cm = 3.f;
	UPROPERTY(EditAnywhere, Category = "Hit") float RotationAmplitude_deg = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Hit") float Duration = 0.16f;

protected:
	virtual void GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const override;
	virtual void StartShakePatternImpl(const FCameraShakePatternStartParams& Params) override;
	virtual void UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult) override;
	virtual bool IsFinishedImpl() const override { return Time >= Duration; }

private:
	float Time = 0.f;
	FVector Dir = FVector::ZeroVector;
};

UCLASS()
class DEATHLESSLANDS_API UDLHitShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UDLHitShake(const FObjectInitializer& ObjectInitializer);
};

namespace DLHitFeel
{
	/** Runs on every machine. bHeavy = crit, heavy/charged attack or knockback. */
	void Play(ADLCharacterBase* Attacker, ADLCharacterBase* Target, bool bHeavy);
}
