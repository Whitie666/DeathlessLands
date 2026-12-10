#include "Stable/DLMountAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Traversal/DLMountLibrary.h"
#include "Traversal/DLTraversalTypes.h"

namespace DLMountAnimPrivate
{
	const FName MountSlotName(TEXT("DefaultSlot"));
	const FName ExtraMeshTag(TEXT("DLMountExtra"));
}

// ===================== Game thread =====================

void UDLMountAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	ClipAssets.SetNum((int32)EDLMountClip::Count);
	RootMotionMode = ERootMotionMode::IgnoreRootMotion;   // movement moves the capsule; clips only animate the body
}

void UDLMountAnimInstance::SetMount(FName InMountId)
{
	MountId = InMountId;
	ClipAssets.SetNum((int32)EDLMountClip::Count);
	for (TObjectPtr<UAnimSequenceBase>& C : ClipAssets) { C = nullptr; }
	AttackClip = nullptr;
	const FDLMountDefRow* Def = UDLMountLibrary::FindMount(MountId);
	if (!Def)
	{
		return;
	}
	ClipAssets[(int32)EDLMountClip::Idle] = Def->IdleAnim.LoadSynchronous();
	ClipAssets[(int32)EDLMountClip::Walk] = Def->WalkAnim.LoadSynchronous();
	ClipAssets[(int32)EDLMountClip::Run] = Def->RunAnim.LoadSynchronous();
	ClipAssets[(int32)EDLMountClip::Swim] = Def->SwimAnim.LoadSynchronous();
	ClipAssets[(int32)EDLMountClip::Jump] = Def->JumpAnim.LoadSynchronous();
	AttackClip = Def->AttackAnim.LoadSynchronous();
	// A missing clip borrows the nearest one, so the creature never drops to its reference pose.
	auto Borrow = [this](EDLMountClip To, EDLMountClip From)
	{
		if (!ClipAssets[(int32)To]) ClipAssets[(int32)To] = ClipAssets[(int32)From];
	};
	Borrow(EDLMountClip::Walk, EDLMountClip::Run);
	Borrow(EDLMountClip::Run, EDLMountClip::Walk);
	Borrow(EDLMountClip::Idle, EDLMountClip::Walk);
	Borrow(EDLMountClip::Swim, EDLMountClip::Walk);
	Borrow(EDLMountClip::Jump, EDLMountClip::Run);
	GameState.WalkClipSpeed = Def->WalkClipSpeed > 1.f ? Def->WalkClipSpeed : 200.f;
	GameState.RunClipSpeed = FMath::Max(GameState.WalkClipSpeed + 50.f, Def->RunClipSpeed > 1.f ? Def->RunClipSpeed : 600.f);
}

void UDLMountAnimInstance::PlayAttack()
{
	if (AttackClip)
	{
		PendingOneShot = AttackClip;
		++OneShotSerial;
	}
}

void UDLMountAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	if (ForcedSpeed >= 0.f)
	{
		GameState.Speed = ForcedSpeed;
		GameState.bInAir = GameState.bSwimming = false;
		return;
	}
	// Pet: the pet pawn's own movement. Ridden mesh: the owning actor is the rider, whose movement carries both.
	const ACharacter* C = Cast<ACharacter>(GetOwningActor());
	const UCharacterMovementComponent* Move = C ? C->GetCharacterMovement() : nullptr;
	if (!Move)
	{
		GameState.Speed = 0.f;
		GameState.bInAir = GameState.bSwimming = false;
		return;
	}
	GameState.Speed = Move->Velocity.Size2D();
	GameState.bSwimming = Move->IsSwimming();
	GameState.bInAir = Move->IsFalling();
}

// ===================== Worker thread =====================

void FDLMountAnimProxy::Initialize(UAnimInstance* InAnimInstance)
{
	FAnimInstanceProxy::Initialize(InAnimInstance);
	RegisterSlotNodeWithAnimInstance(DLMountAnimPrivate::MountSlotName);
	Weights[(int32)EDLMountClip::Idle] = 1.f;
}

void FDLMountAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	DeltaTime = DeltaSeconds;
	if (const UDLMountAnimInstance* Mount = Cast<UDLMountAnimInstance>(InAnimInstance))
	{
		State = Mount->GameState;
		for (int32 i = 0; i < (int32)EDLMountClip::Count; ++i)
		{
			Clips[i] = Mount->ClipAssets.IsValidIndex(i) ? Mount->ClipAssets[i].Get() : nullptr;
		}
		if (Mount->OneShotSerial != OneShotSerial)
		{
			OneShotSerial = Mount->OneShotSerial;
			OneShot = Mount->PendingOneShot.Get();
			OneShotTime = 0.f;
			bOneShotOn = OneShot != nullptr;
		}
	}
}

void FDLMountAnimProxy::UpdateAnimationNode(const FAnimationUpdateContext& InContext)
{
	float Target[(int32)EDLMountClip::Count] = {};
	float Rate[(int32)EDLMountClip::Count];
	for (float& R : Rate) { R = 1.f; }

	const float S = State.Speed;
	if (State.bSwimming && Clips[(int32)EDLMountClip::Swim])
	{
		Target[(int32)EDLMountClip::Swim] = 1.f;
		Rate[(int32)EDLMountClip::Swim] = FMath::Clamp(S / FMath::Max(1.f, State.WalkClipSpeed), 0.5f, 1.5f);
	}
	else if (State.bInAir)
	{
		Target[(int32)EDLMountClip::Jump] = 1.f;
	}
	else if (S < 15.f)
	{
		Target[(int32)EDLMountClip::Idle] = 1.f;
	}
	else if (S < State.WalkClipSpeed)
	{
		const float A = S / State.WalkClipSpeed;
		Target[(int32)EDLMountClip::Idle] = 1.f - A;
		Target[(int32)EDLMountClip::Walk] = A;
	}
	else if (S < State.RunClipSpeed)
	{
		const float A = (S - State.WalkClipSpeed) / (State.RunClipSpeed - State.WalkClipSpeed);
		Target[(int32)EDLMountClip::Walk] = 1.f - A;
		Target[(int32)EDLMountClip::Run] = A;
	}
	else
	{
		Target[(int32)EDLMountClip::Run] = 1.f;
	}
	Rate[(int32)EDLMountClip::Walk] = FMath::Clamp(S / State.WalkClipSpeed, 0.5f, 1.7f);
	Rate[(int32)EDLMountClip::Run] = FMath::Clamp(S / State.RunClipSpeed, 0.6f, 2.2f);   // mounts run fast: speed up the gallop

	const float Blend = FMath::Clamp(DeltaTime * 8.f, 0.f, 1.f);
	for (int32 i = 0; i < (int32)EDLMountClip::Count; ++i)
	{
		Weights[i] = FMath::Lerp(Weights[i], Target[i], Blend);
		if (Weights[i] < 0.01f && Target[i] == 0.f) Weights[i] = 0.f;
		if (const UAnimSequenceBase* Clip = Clips[i])
		{
			if (Weights[i] > 0.f)
			{
				const float Length = FMath::Max(Clip->GetPlayLength(), 0.01f);
				Times[i] = FMath::Fmod(Times[i] + DeltaTime * Rate[i], Length);
			}
		}
	}

	GetSlotWeight(DLMountAnimPrivate::MountSlotName, SlotNodeWeight, SourceWeight, TotalNodeWeight);
	UpdateSlotNodeWeight(DLMountAnimPrivate::MountSlotName, SlotNodeWeight, 1.f);

	// Full-body one-shot (attack): 0.1 s in, out over its last 0.2 s.
	if (OneShot)
	{
		const float Length = FMath::Max(OneShot->GetPlayLength(), 0.01f);
		OneShotTime = FMath::Min(OneShotTime + DeltaTime, Length);
		const bool bIn = bOneShotOn && OneShotTime < Length - 0.2f;
		OneShotWeight = bIn ? FMath::Min(1.f, OneShotWeight + DeltaTime / 0.1f) : FMath::Max(0.f, OneShotWeight - DeltaTime / 0.2f);
		if (!bIn && OneShotWeight <= 0.f)
		{
			OneShot = nullptr;
			bOneShotOn = false;
		}
	}
	else
	{
		OneShotWeight = 0.f;
	}
}

void FDLMountAnimProxy::EvaluateBase(FPoseContext& Output)
{
	float Accumulated = 0.f;
	FPoseContext Clip(Output);
	for (int32 i = 0; i < (int32)EDLMountClip::Count; ++i)
	{
		if (Weights[i] <= 0.f || !Clips[i]) continue;
		FAnimationPoseData Target = Accumulated > 0.f ? FAnimationPoseData(Clip) : FAnimationPoseData(Output);
		Clips[i]->GetAnimationPose(Target, FAnimExtractContext((double)Times[i], false, {}, true));
		if (Accumulated > 0.f)
		{
			FAnimationPoseData Out(Output);
			const FAnimationPoseData In(Clip);
			FAnimationRuntime::BlendTwoPosesTogetherInPlace(Out, In, Accumulated / (Accumulated + Weights[i]));
		}
		Accumulated += Weights[i];
	}
	if (Accumulated <= 0.f)
	{
		Output.ResetToRefPose();
	}
	if (OneShot && OneShotWeight > ZERO_ANIMWEIGHT_THRESH)
	{
		FPoseContext Shot(Output);
		FAnimationPoseData ShotData(Shot);
		OneShot->GetAnimationPose(ShotData, FAnimExtractContext((double)OneShotTime, false, {}, false));
		FAnimationPoseData Out(Output);
		const FAnimationPoseData In(Shot);
		FAnimationRuntime::BlendTwoPosesTogetherInPlace(Out, In, 1.f - OneShotWeight);
	}
}

bool FDLMountAnimProxy::Evaluate(FPoseContext& Output)
{
	if (SlotNodeWeight <= ZERO_ANIMWEIGHT_THRESH)
	{
		EvaluateBase(Output);
		return true;
	}
	FPoseContext Source(Output);
	if (SourceWeight > ZERO_ANIMWEIGHT_THRESH) EvaluateBase(Source);
	else Source.ResetToRefPose();
	const FAnimationPoseData SourceData(Source);
	FAnimationPoseData OutData(Output);
	SlotEvaluatePose(DLMountAnimPrivate::MountSlotName, SourceData, SourceWeight, OutData, SlotNodeWeight, TotalNodeWeight);
	return true;
}

// ===================== Look helpers =====================

void DLStableLook::SyncExtraMeshes(USkeletalMeshComponent* Mesh, const FDLMountDefRow& Def)
{
	if (!Mesh || !Mesh->GetOwner()) return;
	TArray<USceneComponent*> Children;
	Mesh->GetChildrenComponents(false, Children);
	TArray<USkeletalMeshComponent*> Existing;
	for (USceneComponent* Child : Children)
	{
		if (USkeletalMeshComponent* SK = Cast<USkeletalMeshComponent>(Child))
		{
			if (SK->ComponentHasTag(DLMountAnimPrivate::ExtraMeshTag)) Existing.Add(SK);
		}
	}
	int32 Used = 0;
	for (const TSoftObjectPtr<USkeletalMesh>& Soft : Def.ExtraMeshes)
	{
		USkeletalMesh* Part = Soft.LoadSynchronous();
		if (!Part) continue;
		USkeletalMeshComponent* Comp = Existing.IsValidIndex(Used) ? Existing[Used] : nullptr;
		if (!Comp)
		{
			Comp = NewObject<USkeletalMeshComponent>(Mesh->GetOwner());
			Comp->ComponentTags.Add(DLMountAnimPrivate::ExtraMeshTag);
			Comp->SetupAttachment(Mesh);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetGenerateOverlapEvents(false);
			Comp->SetCastShadow(Mesh->CastShadow);
			Comp->RegisterComponent();
		}
		Comp->SetSkeletalMesh(Part);
		// Same skeleton: follow the body bone for bone. Own skeleton (Barghest mane / tail): keep the part's own
		// post-process anim graph and just ride along on the body.
		const USkeletalMesh* Body = Mesh->GetSkeletalMeshAsset();
		if (Body && Part->GetSkeleton() == Body->GetSkeleton()) Comp->SetLeaderPoseComponent(Mesh);
		else Comp->SetLeaderPoseComponent(nullptr);
		Comp->SetVisibility(Mesh->IsVisible(), true);
		++Used;
	}
	for (int32 i = Used; i < Existing.Num(); ++i)
	{
		Existing[i]->DestroyComponent();
	}
}
