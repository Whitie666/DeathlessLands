#include "CharacterCreator/DLPreviewAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "CharacterCreator/DLLegStretch.h"

void UDLPreviewAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	Proportions = DLCreator::GetProportions(GetOwningActor());
}

void FDLPreviewAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	if (const UDLPreviewAnimInstance* Preview = Cast<UDLPreviewAnimInstance>(InAnimInstance))
	{
		if (Clip != Preview->Clip.Get())
		{
			Clip = Preview->Clip.Get();
			Time = 0.f;
		}
		Proportions = Preview->Proportions;
	}
	if (Clip)
	{
		Time = FMath::Fmod(Time + DeltaSeconds, FMath::Max(Clip->GetPlayLength(), 0.01f));
	}
}

bool FDLPreviewAnimProxy::Evaluate(FPoseContext& Output)
{
	if (Clip)
	{
		FAnimationPoseData Pose(Output);
		Clip->GetAnimationPose(Pose, FAnimExtractContext((double)Time, false, {}, true));
	}
	else
	{
		Output.ResetToRefPose();
	}
	DLCreator::ApplyProportions(Output.Pose, Proportions);
	return true;
}
