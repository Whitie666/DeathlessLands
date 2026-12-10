#include "Townsfolk/DLTownsfolkAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "BonePose.h"
#include "AnimationRuntime.h"
#include "GameFramework/Actor.h"
#include "CharacterCreator/DLLegStretch.h"

void UDLTownsfolkAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const AActor* Owner = GetOwningActor();
	Speed = Owner ? float(Owner->GetVelocity().Size2D()) : 0.f;
	LegScale = DLCreator::GetLegScale(Owner);
}

void FDLTownsfolkAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	const UDLTownsfolkAnimInstance* Inst = Cast<UDLTownsfolkAnimInstance>(InAnimInstance);
	if (!Inst)
	{
		return;
	}
	Idle = Inst->IdleClip.Get();
	Walk = Inst->WalkClip.Get();
	LegScale = Inst->LegScale;
	if (!bStarted)
	{
		bStarted = true;
		IdleTime = Idle ? Inst->Phase * Idle->GetPlayLength() : 0.f;
		WalkTime = Walk ? Inst->Phase * Walk->GetPlayLength() : 0.f;
	}
	const float Target = Walk && Inst->Speed > 10.f ? 1.f : 0.f;
	WalkWeight = FMath::FInterpTo(WalkWeight, Target, DeltaSeconds, 8.f);
	if (Idle)
	{
		IdleTime = FMath::Fmod(IdleTime + DeltaSeconds * Inst->Rate, FMath::Max(Idle->GetPlayLength(), 0.01f));
	}
	if (Walk)
	{
		const float WalkRate = Inst->Speed > 10.f ? FMath::Clamp(Inst->Speed / FMath::Max(Inst->WalkClipSpeed, 1.f), 0.5f, 1.6f) : Inst->Rate;
		WalkTime = FMath::Fmod(WalkTime + DeltaSeconds * WalkRate, FMath::Max(Walk->GetPlayLength(), 0.01f));
	}
}

bool FDLTownsfolkAnimProxy::Evaluate(FPoseContext& Output)
{
	const bool bIdle = Idle && WalkWeight < 0.999f;
	const bool bWalk = Walk && WalkWeight > 0.001f;
	if (bIdle)
	{
		FAnimationPoseData IdleData(Output);
		Idle->GetAnimationPose(IdleData, FAnimExtractContext((double)IdleTime, false, {}, true));
	}
	if (bWalk && bIdle)
	{
		// Same blend as the hero anim instance: the first pose keeps the weight given as the last argument.
		FPoseContext WalkPose(Output);
		FAnimationPoseData WalkData(WalkPose);
		Walk->GetAnimationPose(WalkData, FAnimExtractContext((double)WalkTime, false, {}, true));
		FAnimationPoseData Out(Output);
		const FAnimationPoseData In(WalkPose);
		FAnimationRuntime::BlendTwoPosesTogetherInPlace(Out, In, 1.f - WalkWeight);
	}
	else if (bWalk)
	{
		FAnimationPoseData Data(Output);
		Walk->GetAnimationPose(Data, FAnimExtractContext((double)WalkTime, false, {}, true));
	}
	else if (!bIdle)
	{
		Output.ResetToRefPose();
	}
	DLCreator::StretchLegs(Output.Pose, LegScale);
	return true;
}
