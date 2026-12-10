// Townsfolk animation (no Animation Blueprint): idle and walk blended by the owning actor's velocity, with the
// creator's leg length slider applied to the pose. Works on any actor (ADLAmbientAgent sets its root velocity;
// ADLTownNPC stands still). Cheap: two clips, no state machine, no montage slots.
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "DLTownsfolkAnimInstance.generated.h"

class UAnimSequenceBase;

USTRUCT()
struct FDLTownsfolkAnimProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FDLTownsfolkAnimProxy() {}
	FDLTownsfolkAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	const UAnimSequenceBase* Idle = nullptr;
	const UAnimSequenceBase* Walk = nullptr;
	float IdleTime = 0.f;
	float WalkTime = 0.f;
	float WalkWeight = 0.f;
	float LegScale = 1.f;
	bool bStarted = false;
};

UCLASS(Transient, NotBlueprintable)
class DEATHLESSLANDS_API UDLTownsfolkAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> IdleClip;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> WalkClip;

	/** Set by UDLTownsfolkAppearanceComponent from the rolled look. */
	float Rate = 1.f;
	float Phase = 0.f;
	float WalkClipSpeed = 230.f;

	// Game-thread values copied to the proxy.
	float Speed = 0.f;
	float LegScale = 1.f;

	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FDLTownsfolkAnimProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete InProxy; }
};
