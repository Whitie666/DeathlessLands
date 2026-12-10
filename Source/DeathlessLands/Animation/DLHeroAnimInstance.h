// Native animation for heroes (no Animation Blueprint): idle / walk / run / sprint by speed, jump and fall, swim and
// dive, climb, slide, with skills and attacks played on top through the "DefaultSlot" montage slot
// (ADLCharacterBase::PlaySequenceFitted). Clips come from the mannequin sets in the project; all share SK_Mannequin.
// Fix pack anims (6 Dec 2026): surface vs underwater swim, glide, glide dive, high fall, landing clips and an
// upper-body one-shot layer (draw/sheathe), with clip paths from UDLHeroAnimSettings (DefaultGame.ini).
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "CharacterCreator/DLLegStretch.h"
#include "DLHeroAnimInstance.generated.h"

class UAnimSequenceBase;

UENUM()
enum class EDLHeroClip : uint8
{
	Idle, Walk, Run, Jump, Fall, SwimIdle, SwimMove, Climb, Slide,
	Downed,   // lying pose while in the revive window (DLRagdollSettings.DownedPoses), not from ClipPath
	SwimUnderIdle, SwimUnderMove, Glide, GlideDive, FallHigh,   // fix pack anims (UDLHeroAnimSettings)
	Ride,     // mounts_pets: in the saddle / seat (UDLStableSettings rider clips + procedural straddle)
	CrouchIdle, CrouchWalk, Mantle,   // crouch_climb (8 Dec): crouched locomotion, pull-up onto a ledge
	Sprint, StairsWalk, StairsRun,    // crouch_climb: Whitie's Mixamo set
	Count
};

struct FDLHeroAnimState
{
	float Speed = 0.f;          // horizontal cm/s
	float VerticalSpeed = 0.f;
	bool bInAir = false;
	bool bSwimming = false;
	bool bClimbing = false;
	bool bSliding = false;
	bool bDowned = false;       // revive window (UDLDeathComponent, replicated): lie on the ground
	bool bUnderwater = false;   // swimming with the head under water
	bool bGliding = false;
	bool bGlideDiving = false;
	bool bHighFall = false;     // falling long and fast (UDLHeroAnimSettings FallHighAfterSec / FallHighSpeed)
	bool bMounted = false;      // mounts_pets: riding (UDLMountComponent, replicated state)
	bool bCrouched = false;     // crouch_climb: ACharacter::bIsCrouched (replicated), not while sliding
	bool bMantling = false;     // crouch_climb: pulling up onto a ledge (EDLMoveMode::Mantle)
	bool bStairsUp = false;     // crouch_climb: walking up stairs / a very steep slope (height gained per distance)
	uint8 RidePose = 0;         // EDLRiderPose
	bool bBendLegs = false;     // apply the procedural straddle / kneel on top of the ride clip
	uint8 GripLeft = 0;         // weapon_grip: 0 none, 1 fist on a grip, 2 bow string hook (UDLRangedComponent::GetGripHands)
	uint8 GripRight = 0;
	bool bTwoHandIK = false;    // rebuild grips: left hand on the shaft of a two-handed weapon
	FVector TwoHandTarget = FVector::ZeroVector;   // left hand bone target, in hand_r space
	FQuat TwoHandRot = FQuat::Identity;            // left hand bone rotation, in hand_r space
};

/** weapon_grip: finger curl, copied from UDLRangedSettings on the game thread. */
struct FDLGripParams
{
	FVector AxisL = FVector::UpVector, AxisR = FVector::UpVector, ThumbAxisL = FVector::UpVector, ThumbAxisR = FVector::UpVector;
	FVector Deg = FVector::ZeroVector, ThumbDeg = FVector::ZeroVector, StringDeg = FVector::ZeroVector;
	FQuat BowWrist = FQuat::Identity, CrossbowWrist = FQuat::Identity;   // hand_pose
	bool bBowInLeftHand = true;
};

/** mounts_pets: leg rotations for the ride pose, copied from UDLStableSettings (or the dl.Stable.Rider.* CVars). */
struct FDLRiderLegs
{
	FQuat ThighL = FQuat::Identity, ThighR = FQuat::Identity, CalfL = FQuat::Identity, CalfR = FQuat::Identity;
	float BobCm = 0.f;
};

USTRUCT()
struct FDLHeroAnimProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FDLHeroAnimProxy() {}
	FDLHeroAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void Initialize(UAnimInstance* InAnimInstance) override;
	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
	virtual void UpdateAnimationNode(const FAnimationUpdateContext& InContext) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	void EvaluateBase(FPoseContext& Output);

	const UAnimSequenceBase* Clips[(int32)EDLHeroClip::Count] = {};
	float Weights[(int32)EDLHeroClip::Count] = {};
	float Times[(int32)EDLHeroClip::Count] = {};
	FDLHeroAnimState State;
	bool bWasInAir = false;
	bool bWasMantling = false;        // crouch_climb: restart the pull-up clip on each mantle
	float MantleRate = 1.f;
	float MantleFrom = 0.f;           // seconds into the pull-up clip where the mantle starts
	float CrouchWalkClipSpeed = 160.f;
	// crouch_climb: speeds of the ground clips in use (settings clips or the Manny fallbacks), running jump.
	float WalkSpeedC = 230.f, RunSpeedC = 500.f, SprintSpeedC = 570.f, SprintFrom = 540.f, SprintTo = 720.f;
	float StairsWalkSpeedC = 150.f, StairsRunSpeedC = 380.f, RunningJumpMinSpeed = 350.f;
	const UAnimSequenceBase* JumpRunClips[2] = { nullptr, nullptr };
	const UAnimSequenceBase* JumpPick = nullptr;   // running jump picked at take-off, kept until landing
	uint32 JumpCount = 0;
	float DeltaTime = 0.f;
	float SlotNodeWeight = 0.f;
	float SourceWeight = 1.f;
	float TotalNodeWeight = 0.f;
	DLCreator::FBodyProportions Proportions;

	// mounts_pets: ride pose legs (thigh / calf local rotations) and a gait bob on the pelvis.
	void ApplyRiderLegs(FPoseContext& Output);
	FDLRiderLegs RiderLegs;
	float RideBobPhase = 0.f;
	int32 RiderBones[5] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };   // compact: thigh_l, thigh_r, calf_l, calf_r, pelvis
	uint16 RiderBonesSerial = 0;
	bool bRiderBonesValid = false;

	// weapon_grip: fingers of the gripping hands take a fist / string hook over whatever the clip did.
	void ApplyGrip(FPoseContext& Output);
	FDLGripParams Grip;
	float GripWeight[2] = { 0.f, 0.f };   // left, right
	uint8 GripStyle[2] = { 0, 0 };        // last non-zero style, so the blend-out keeps its shape
	TArray<int32> GripBones[2];           // compact indices: 4 fingers x 3 joints, then thumb x 3 (INDEX_NONE if missing)
	int32 WristBones[2] = { INDEX_NONE, INDEX_NONE };   // hand_pose: compact index of hand_l, hand_r
	TArray<FVector> CurlAxes[2];          // rebuild grips: per finger bone, local axis that closes it toward the palm (from the rig)
	uint16 GripBonesSerial = 0;
	bool bGripBonesValid = false;

	// rebuild grips: two-bone IK of the left arm onto the shaft of a two-handed weapon.
	void ApplyTwoHandIK(FPoseContext& Output);
	float TwoHandWeight = 0.f;
	int32 ArmBones[4] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };   // upperarm_l, lowerarm_l, hand_l, hand_r
	uint16 ArmBonesSerial = 0;
	bool bArmBonesValid = false;

	// Upper-body one-shot (draw/sheathe): spine_01 and everything under it.
	void BuildUpperMask(const FBoneContainer& Bones);
	void ApplyUpperBody(FPoseContext& Output);
	bool bUpperOn = false;
	bool bUpperHold = false;          // fix pack "bows": stay on the clip's last frame until stopped or replaced
	float SwimStrokeSpeed = 250.f;
	const UAnimSequenceBase* UpperClip = nullptr;
	int32 UpperSerial = -1;
	float UpperRate = 1.f;
	float UpperTime = 0.f;
	float UpperWeight = 0.f;
	TArray<uint8> UpperMask;          // by compact pose index
	uint16 UpperMaskSerial = 0;
	bool bUpperMaskValid = false;
};

UCLASS(Transient, NotBlueprintable)
class DEATHLESSLANDS_API UDLHeroAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	FDLHeroAnimState GameState;

	// Bone proportions of the hero's appearance (leg length, head size, neck, shoulders), applied to the evaluated pose.
	DLCreator::FBodyProportions Proportions;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> ClipAssets;

	// Dodge rolls (Dynamic Falling pack), 8 directions starting forward and going clockwise (front, front-right, ...).
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> RollClips;
	int32 LastDodgeCharges = -1;

	// Downed poses (one picked per player id so every machine shows the same one).
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> DownedPoseClips;
	bool bWasDowned = false;

	/** Plays a clip on the upper body only (spine and up) over whatever the legs do. Rate > 0. */
	/** bHoldLastFrame (fix pack "bows", a drawn bow): the pose stays on the last frame until stopped or replaced. */
	void PlayUpperBodyOneShot(UAnimSequenceBase* Clip, float Rate = 1.f, bool bHoldLastFrame = false);
	void StopUpperBodyOneShot();
	bool IsUpperBodyOneShotPlaying() const { return UpperClip != nullptr; }

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> UpperClip;
	int32 UpperSerial = 0;
	float UpperRate = 1.f;
	float UpperEndTime = 0.f;
	bool bUpperHold = false;

	// mounts_pets: rider clips per EDLRiderPose (Saddle, Seat, Stand, Kneel); empty = idle + procedural legs.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> RideClips;
	FDLRiderLegs RiderLegs;
	void UpdateRider();

	// Landing clips (UDLHeroAnimSettings LandSoft/Medium/Hard), picked by the fall's fastest downward speed.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequenceBase>> LandClips;
	float AirTime = 0.f;
	float LandMinVz = 0.f;
	bool bLandWasInAir = false;
	void UpdateLanding(float DeltaSeconds);
	bool bHighFallLatched = false;

	// crouch_climb (8 Dec): crouch enter/exit one-shots on the spot, and the climb finish (stand up or roll) after a
	// pull-up. They play on DefaultSlot like landings and are cut as soon as the hero moves.
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> CrouchEnterClip;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> CrouchExitClip;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> ClimbStandClip;
	TWeakObjectPtr<class UAnimMontage> TransitionMontage;
	bool bWasCrouched = false;
	bool bWasMantlingGT = false;
	float SinceSlide = 10.f;
	void UpdateCrouchAndClimbFinish(const class UDLCharacterMovementComponent* Move, float DeltaSeconds);

	// crouch_climb (Whitie 8 Dec "use all this"): running jumps, run-to-stop, stairs, idle fidgets.
	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequenceBase>> JumpRunClips;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> RunStopClip;
	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequenceBase>> IdleFidgetClips;
	// rebuild grips: drawn two-handers stand in a two-hand guard instead of the relaxed idle.
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> BaseIdleClip;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> TwoHandIdleClip;
	TWeakObjectPtr<class UAnimMontage> RunStopMontage;
	TWeakObjectPtr<class UAnimMontage> FidgetMontage;
	bool bLocoFromSettings[4] = { false, false, false, false };   // idle, walk, run, sprint came from UDLHeroAnimSettings
	float LastZ = 0.f;
	bool bHaveLastZ = false;
	float RisePerCm = 0.f;      // smoothed height gained per cm walked
	float SinceFast = 10.f;     // seconds since the hero last ran at RunStopMinSpeed or more
	float StillTime = 0.f;
	float NextFidget = 14.f;
	int32 LastFidget = -1;
	void UpdateLocoExtras(const class UDLCharacterMovementComponent* Move, float DeltaSeconds);

public:
	/** Landing clips and dodge rolls are movement, not fighting: ADLHeroCharacter::UpdateWeaponDrawn skips them. */
	bool IsMovementClip(const UAnimSequenceBase* Clip) const;

	// Footsteps: the proxy samples clips by hand, so clip notifies never fire. A stride timer drives
	// UDLFootstepComponent instead (walk/run/sprint steps, jump and land).
	TWeakObjectPtr<class UDLFootstepComponent> Footstep;
	float StepAccum = 0.f;
	bool bLeftFootNext = true;
	bool bFootWasInAir = false;
	float AirMinVerticalSpeed = 0.f;

protected:
	void UpdateFootsteps(float DeltaSeconds);

	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FDLHeroAnimProxy(this); }
	virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override { delete InProxy; }

	friend struct FDLHeroAnimProxy;
};
