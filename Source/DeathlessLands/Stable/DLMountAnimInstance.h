// DeathlessLands - mounts_pets pack (6 Dec 2026): native animation for mounts and pets, so the owned animal packs
// (Wolf, Lion, Zebra, Barghest, Griffon...) need no Animation Blueprint. Idle / walk / run / swim / jump by speed from
// the DT_Mounts row, a full-body one-shot for the pet's attack, and the "DefaultSlot" for montages (AttackMontage).
// Works on the pet pawn (its own movement) and on the ridden mesh under the rider (the rider's movement).
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "DLMountAnimInstance.generated.h"

class UAnimSequenceBase;
class USkeletalMeshComponent;
struct FDLMountDefRow;

UENUM()
enum class EDLMountClip : uint8 { Idle, Walk, Run, Swim, Jump, Count };

struct FDLMountAnimState
{
	float Speed = 0.f;
	bool bInAir = false;
	bool bSwimming = false;
	float WalkClipSpeed = 200.f;
	float RunClipSpeed = 600.f;
};

USTRUCT()
struct FDLMountAnimProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FDLMountAnimProxy() {}
	FDLMountAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void Initialize(UAnimInstance* InAnimInstance) override;
	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual void UpdateAnimationNode(const FAnimationUpdateContext& InContext) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	void EvaluateBase(FPoseContext& Output);

	const UAnimSequenceBase* Clips[(int32)EDLMountClip::Count] = {};
	float Weights[(int32)EDLMountClip::Count] = {};
	float Times[(int32)EDLMountClip::Count] = {};
	FDLMountAnimState State;
	float DeltaTime = 0.f;
	float SlotNodeWeight = 0.f;
	float SourceWeight = 1.f;
	float TotalNodeWeight = 0.f;

	const UAnimSequenceBase* OneShot = nullptr;
	int32 OneShotSerial = -1;
	float OneShotTime = 0.f;
	float OneShotWeight = 0.f;
	bool bOneShotOn = false;
};

UCLASS(Transient, NotBlueprintable)
class DEATHLESSLANDS_API UDLMountAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** Loads the clips of a DT_Mounts row (game thread). Safe to call again when the mount changes. */
	void SetMount(FName InMountId);
	FName GetMountId() const { return MountId; }
	/** Full-body attack clip from the row (pets with the Fighter trait). */
	void PlayAttack();
	/** The clip a stable preview holds still on (idle). */
	UAnimSequenceBase* GetIdleClip() const { return ClipAssets.IsValidIndex(0) ? ClipAssets[0].Get() : nullptr; }

	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	FDLMountAnimState GameState;

	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequenceBase>> ClipAssets;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> AttackClip;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> PendingOneShot;
	int32 OneShotSerial = 0;

	/** Preview stages (stable window) force a speed instead of reading movement: <0 = off. */
	float ForcedSpeed = -1.f;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FDLMountAnimProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete InProxy; }

	FName MountId;
	friend struct FDLMountAnimProxy;
};

/** Shared look helpers (also used by ADLPetCharacter::ApplyMountLook and the portrait stage). */
namespace DLStableLook
{
	/** Creates / updates / removes the leader-posed extra meshes (mane, tail) under Mesh for this row. */
	DEATHLESSLANDS_API void SyncExtraMeshes(USkeletalMeshComponent* Mesh, const FDLMountDefRow& Def);
}
