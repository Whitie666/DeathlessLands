// Creator preview: loops one idle clip, with the bone proportions (leg length, head size, neck, shoulders) applied (DLLegStretch).
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "CharacterCreator/DLLegStretch.h"
#include "DLPreviewAnimInstance.generated.h"

class UAnimSequenceBase;

USTRUCT()
struct FDLPreviewAnimProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FDLPreviewAnimProxy() {}
	FDLPreviewAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	const UAnimSequenceBase* Clip = nullptr;
	float Time = 0.f;
	DLCreator::FBodyProportions Proportions;
};

UCLASS(Transient, NotBlueprintable)
class DEATHLESSLANDS_API UDLPreviewAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> Clip;

	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	DLCreator::FBodyProportions Proportions;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FDLPreviewAnimProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete InProxy; }
};
