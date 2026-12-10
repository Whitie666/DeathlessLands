#include "Animation/DLHeroAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimMontage.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerState.h"
#include "Characters/DLCharacterBase.h"
#include "Characters/DLRagdollSettings.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Audio/DLFootstepComponent.h"
#include "Audio/DLAudioTypes.h"
#include "DeathlessLands.h"
#include "CharacterCreator/DLLegStretch.h"
#include "Animation/DLHeroAnimSettings.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "Traversal/DLMountComponent.h"
#include "Stable/DLStableSettings.h"
#include "Combat/DLRangedComponent.h"
#include "TwoBoneIK.h"
#include "Characters/DLHeroCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Loot/DLWeaponModels.h"
#include "Combat/DLRangedSettings.h"

namespace
{
	const FName HeroAnimSlotName(TEXT("DefaultSlot"));

	const TCHAR* ClipPath(EDLHeroClip Clip)
	{
		switch (Clip)
		{
		case EDLHeroClip::Idle:     return TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Idle.MM_Idle");
		case EDLHeroClip::Walk:     return TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Walk_Fwd.MM_Walk_Fwd");
		case EDLHeroClip::Run:      return TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Run_Fwd.MM_Run_Fwd");
		case EDLHeroClip::Jump:     return TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Jump.MM_Jump");
		case EDLHeroClip::Fall:     return TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Fall_Loop.MM_Fall_Loop");
		case EDLHeroClip::SwimIdle: return TEXT("/Game/FreeAnimationsPack/Animations/AS_FlyingUp.AS_FlyingUp");
		case EDLHeroClip::SwimMove: return TEXT("/Game/FreeAnimationsPack/Animations/AS_GoForward.AS_GoForward");
		case EDLHeroClip::Climb:    return TEXT("/Game/FreeAnimationsPack/Animations/AS_FlyingUp.AS_FlyingUp");
		case EDLHeroClip::Slide:    return TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Fall_Loop.MM_Fall_Loop");
		default:                    return nullptr;
		}
	}

	// Speeds the clips were authored at (cm/s), so feet do not slide.
	constexpr float WalkClipSpeed = 230.f;
	constexpr float RunClipSpeed = 500.f;
}

// ===================== Game thread =====================

void UDLHeroAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	ClipAssets.SetNum((int32)EDLHeroClip::Count);
	for (int32 i = 0; i < (int32)EDLHeroClip::Count; ++i)
	{
		const TCHAR* Path = ClipPath((EDLHeroClip)i);
		ClipAssets[i] = Path ? Cast<UAnimSequenceBase>(StaticLoadObject(UAnimSequenceBase::StaticClass(), nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet)) : nullptr;
	}
	// The dodge moves the capsule itself; the rolls only animate the body.
	RootMotionMode = ERootMotionMode::IgnoreRootMotion;
	static const TCHAR* Rolls[] = { TEXT("RM_Roll_front"), TEXT("RM_Roll_front_right_45"), TEXT("RM_Roll_right"), TEXT("RM_Roll_back_right_45"),
		TEXT("RM_Roll_back"), TEXT("RM_Roll_back_left_45"), TEXT("RM_Roll_left"), TEXT("RM_Roll_front_left_45") };
	RollClips.Reset();
	for (const TCHAR* Name : Rolls)
	{
		const FString Path = FString::Printf(TEXT("/Game/DynamicFalling/Animation/%s.%s"), Name, Name);
		RollClips.Add(Cast<UAnimSequenceBase>(StaticLoadObject(UAnimSequenceBase::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet)));
	}
	// Downed: lying poses from the DeadBodies pack (UE5 mannequin skeleton, compatible with SK_DL_Body).
	DownedPoseClips.Reset();
	TArray<FSoftObjectPath> Poses = UDLRagdollSettings::Get()->DownedPoses;
	if (Poses.Num() == 0)
	{
		Poses.Add(FSoftObjectPath(TEXT("/Game/DeadBodies_Poses_nikoff/Animations/AS_DeadBody_Pose_Lie_01.AS_DeadBody_Pose_Lie_01")));
	}
	for (const FSoftObjectPath& Pose : Poses)
	{
		if (UAnimSequenceBase* Clip = Cast<UAnimSequenceBase>(Pose.TryLoad()))
		{
			DownedPoseClips.Add(Clip);
		}
	}
	if (DownedPoseClips.Num() > 0)
	{
		ClipAssets[(int32)EDLHeroClip::Downed] = DownedPoseClips[0];
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("DLHeroAnimInstance: no downed pose loaded (DLRagdollSettings.DownedPoses); downed heroes keep the idle pose."));
	}

	// Fix pack anims: swim / glide / fall / climb / slide clips from UDLHeroAnimSettings (first path that loads wins).
	auto Use = [this](EDLHeroClip Clip, EDLHeroLoco Loco)
	{
		if (UAnimSequenceBase* Found = UDLHeroAnimSettings::LoadFirst(UDLHeroAnimSettings::Get()->GetLoco(Loco)))
		{
			ClipAssets[(int32)Clip] = Found;
		}
	};
	Use(EDLHeroClip::SwimIdle, EDLHeroLoco::SwimSurfaceIdle);
	Use(EDLHeroClip::SwimMove, EDLHeroLoco::SwimSurfaceMove);
	Use(EDLHeroClip::SwimUnderIdle, EDLHeroLoco::SwimUnderIdle);
	Use(EDLHeroClip::SwimUnderMove, EDLHeroLoco::SwimUnderMove);
	Use(EDLHeroClip::Glide, EDLHeroLoco::Glide);
	Use(EDLHeroClip::GlideDive, EDLHeroLoco::GlideDive);
	Use(EDLHeroClip::FallHigh, EDLHeroLoco::FallHigh);
	Use(EDLHeroClip::Climb, EDLHeroLoco::Climb);
	Use(EDLHeroClip::Slide, EDLHeroLoco::Slide);
	// crouch_climb (8 Dec): crouched idle / walk and the ledge pull-up. Missing clips keep the old look (standing
	// locomotion while crouched, the climb clip while mantling): nothing borrows here on purpose.
	Use(EDLHeroClip::CrouchIdle, EDLHeroLoco::CrouchIdle);
	Use(EDLHeroClip::CrouchWalk, EDLHeroLoco::CrouchWalk);
	Use(EDLHeroClip::Mantle, EDLHeroLoco::Mantle);
	{
		const UDLHeroAnimSettings* S = UDLHeroAnimSettings::Get();
		CrouchEnterClip = UDLHeroAnimSettings::LoadFirst(S->CrouchEnter);
		CrouchExitClip = UDLHeroAnimSettings::LoadFirst(S->CrouchExit);
		ClimbStandClip = S->ClimbStand.Num() > 0 ? UDLHeroAnimSettings::LoadFirst(S->ClimbStand) : nullptr;
		if (!ClimbStandClip)
		{
			ClimbStandClip = CrouchExitClip;
		}
		if (!ClipAssets[(int32)EDLHeroClip::CrouchIdle] || !ClipAssets[(int32)EDLHeroClip::Mantle])
		{
			UE_LOG(LogTemp, Log, TEXT("DLHeroAnimInstance: crouch idle %s, crouch walk %s, pull-up %s (Tools/anims Run_HeroAnims.bat mixamo,fix makes them)."),
				ClipAssets[(int32)EDLHeroClip::CrouchIdle] ? TEXT("ok") : TEXT("missing"),
				ClipAssets[(int32)EDLHeroClip::CrouchWalk] ? TEXT("ok") : TEXT("missing"),
				ClipAssets[(int32)EDLHeroClip::Mantle] ? TEXT("ok") : TEXT("missing"));
		}
	}
	{
		// crouch_climb (Whitie 8 Dec "use all this"): Mixamo idle / walk / run / sprint, stairs, running jumps,
		// run-to-stop and idle fidgets. Anything not made yet keeps the Manny clip (or simply does not play).
		const UDLHeroAnimSettings* S = UDLHeroAnimSettings::Get();
		const EDLHeroClip Ground[4] = { EDLHeroClip::Idle, EDLHeroClip::Walk, EDLHeroClip::Run, EDLHeroClip::Sprint };
		const EDLHeroLoco GroundLoco[4] = { EDLHeroLoco::LocoIdle, EDLHeroLoco::LocoWalk, EDLHeroLoco::LocoRun, EDLHeroLoco::LocoSprint };
		for (int32 g = 0; g < 4; ++g)
		{
			UAnimSequenceBase* Found = UDLHeroAnimSettings::LoadFirst(S->GetLoco(GroundLoco[g]));
			bLocoFromSettings[g] = Found != nullptr;
			if (Found)
			{
				ClipAssets[(int32)Ground[g]] = Found;
			}
		}
		Use(EDLHeroClip::StairsWalk, EDLHeroLoco::StairsWalk);
		Use(EDLHeroClip::StairsRun, EDLHeroLoco::StairsRun);
		auto LoadAll = [](const TArray<FSoftObjectPath>& Paths, TArray<TObjectPtr<UAnimSequenceBase>>& Out)
		{
			Out.Reset();
			for (const FSoftObjectPath& P : Paths)
			{
				if (UAnimSequenceBase* Clip = UDLHeroAnimSettings::LoadClip(P))
				{
					Out.Add(Clip);
				}
			}
		};
		LoadAll(S->JumpRun, JumpRunClips);
		LoadAll(S->IdleFidgets, IdleFidgetClips);
		RunStopClip = UDLHeroAnimSettings::LoadFirst(S->RunStop);
		NextFidget = S->IdleFidgetAfterSec;
		UE_LOG(LogTemp, Log, TEXT("DLHeroAnimInstance: Mixamo loco idle %d walk %d run %d sprint %d, stairs %d/%d, running jumps %d, run-stop %d, fidgets %d."),
			(int32)bLocoFromSettings[0], (int32)bLocoFromSettings[1], (int32)bLocoFromSettings[2], (int32)bLocoFromSettings[3],
			(int32)(ClipAssets[(int32)EDLHeroClip::StairsWalk] != nullptr), (int32)(ClipAssets[(int32)EDLHeroClip::StairsRun] != nullptr),
			JumpRunClips.Num(), (int32)(RunStopClip != nullptr), IdleFidgetClips.Num());
	}
	BaseIdleClip = ClipAssets[(int32)EDLHeroClip::Idle];
	TwoHandIdleClip = UDLHeroAnimSettings::LoadClip(FSoftObjectPath(TEXT("/Game/Hero/Animations/Spear/A_2H_Idle_01.A_2H_Idle_01")));
	// A state without its own clip borrows the nearest old one, so the hero never drops to the reference pose.
	auto Borrow = [this](EDLHeroClip Clip, EDLHeroClip From)
	{
		if (!ClipAssets[(int32)Clip])
		{
			ClipAssets[(int32)Clip] = ClipAssets[(int32)From];
		}
	};
	Borrow(EDLHeroClip::SwimUnderIdle, EDLHeroClip::SwimIdle);
	Borrow(EDLHeroClip::SwimUnderMove, EDLHeroClip::SwimMove);
	Borrow(EDLHeroClip::Glide, EDLHeroClip::Fall);
	Borrow(EDLHeroClip::GlideDive, EDLHeroClip::Glide);
	Borrow(EDLHeroClip::FallHigh, EDLHeroClip::Fall);
	LandClips.Reset();
	for (EDLHeroLoco Loco : { EDLHeroLoco::LandSoft, EDLHeroLoco::LandMedium, EDLHeroLoco::LandHard })
	{
		LandClips.Add(UDLHeroAnimSettings::LoadFirst(UDLHeroAnimSettings::Get()->GetLoco(Loco)));
	}
	// mounts_pets: rider clips per pose (Saddle, Seat, Stand, Kneel). Null = idle bent into a seat by ApplyRiderLegs.
	const UDLStableSettings* Stable = UDLStableSettings::Get();
	RideClips.Reset();
	for (const TArray<FSoftObjectPath>* List : { &Stable->SaddleClips, &Stable->SeatClips, &Stable->StandClips, &Stable->KneelClips })
	{
		RideClips.Add(UDLHeroAnimSettings::LoadFirst(*List));
	}
}

namespace DLHeroRiderPrivate
{
	// Live tuning for the ride pose (no restart): "Pitch Yaw Roll" in degrees; empty = UDLStableSettings.
	TAutoConsoleVariable<FString> CVarThigh(TEXT("dl.Stable.Rider.Thigh"), TEXT(""), TEXT("Left thigh rotation P Y R for the saddle pose (right is mirrored in pitch)."), ECVF_Cheat);
	TAutoConsoleVariable<FString> CVarCalf(TEXT("dl.Stable.Rider.Calf"), TEXT(""), TEXT("Calf rotation P Y R for the saddle pose (both legs)."), ECVF_Cheat);

	bool ParseRot(const FString& In, FRotator& Out)
	{
		TArray<FString> Parts;
		In.ParseIntoArrayWS(Parts);
		if (Parts.Num() != 3) return false;
		Out = FRotator(FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]));
		return true;
	}
}

void UDLHeroAnimInstance::UpdateRider()
{
	const ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner());
	const UDLMountComponent* Mount = Character ? UDLMountComponent::FindFor(Character) : nullptr;
	GameState.bMounted = Mount && Mount->IsMounted();
	if (!GameState.bMounted)
	{
		GameState.bBendLegs = false;
		return;
	}
	const EDLRiderPose Pose = Mount->GetRiderPose();
	GameState.RidePose = (uint8)Pose;
	UAnimSequenceBase* Clip = RideClips.IsValidIndex((int32)Pose) ? RideClips[(int32)Pose].Get() : nullptr;
	ClipAssets[(int32)EDLHeroClip::Ride] = Clip ? Clip : ClipAssets[(int32)EDLHeroClip::Idle].Get();
	const UDLStableSettings* S = UDLStableSettings::Get();
	const bool bSaddle = Pose == EDLRiderPose::Saddle;
	const bool bKneel = Pose == EDLRiderPose::Kneel;
	GameState.bBendLegs = (bSaddle && (!Clip || S->bAlwaysBendSaddle)) || (bKneel && !Clip);
	FRotator ThighL = bKneel ? S->KneelThighL : S->SaddleThighL;
	FRotator ThighR = bKneel ? S->KneelThighR : S->SaddleThighR;
	FRotator CalfL = bKneel ? S->KneelCalfL : S->SaddleCalfL;
	FRotator CalfR = bKneel ? S->KneelCalfR : S->SaddleCalfR;
	FRotator Live = FRotator::ZeroRotator;
	if (bSaddle && DLHeroRiderPrivate::ParseRot(DLHeroRiderPrivate::CVarThigh.GetValueOnGameThread(), Live))
	{
		ThighL = Live;
		ThighR = FRotator(-Live.Pitch, Live.Yaw, Live.Roll);
	}
	if (bSaddle && DLHeroRiderPrivate::ParseRot(DLHeroRiderPrivate::CVarCalf.GetValueOnGameThread(), Live))
	{
		CalfL = CalfR = Live;
	}
	RiderLegs.ThighL = ThighL.Quaternion();
	RiderLegs.ThighR = ThighR.Quaternion();
	RiderLegs.CalfL = CalfL.Quaternion();
	RiderLegs.CalfR = CalfR.Quaternion();
	RiderLegs.BobCm = Pose == EDLRiderPose::Seat ? 0.f : S->RiderBobCm;
}

bool UDLHeroAnimInstance::IsMovementClip(const UAnimSequenceBase* Clip) const
{
	return Clip && (LandClips.Contains(Clip) || RollClips.Contains(Clip)
		|| Clip == CrouchEnterClip || Clip == CrouchExitClip || Clip == ClimbStandClip        // crouch_climb
		|| Clip == RunStopClip || IdleFidgetClips.Contains(Clip));
}

void UDLHeroAnimInstance::PlayUpperBodyOneShot(UAnimSequenceBase* Clip, float Rate, bool bHoldLastFrame)
{
	if (!Clip)
	{
		return;
	}
	UpperClip = Clip;
	UpperRate = FMath::Max(0.05f, Rate);
	++UpperSerial;
	const UWorld* World = GetWorld();
	UpperEndTime = (World ? World->GetTimeSeconds() : 0.f) + Clip->GetPlayLength() / UpperRate;
	bUpperHold = bHoldLastFrame;
	if (bUpperHold)
	{
		UpperEndTime = TNumericLimits<float>::Max();   // held until StopUpperBodyOneShot or the next clip
	}
}

void UDLHeroAnimInstance::StopUpperBodyOneShot()
{
	if (UpperClip)
	{
		UpperClip = nullptr;
		++UpperSerial;
	}
}

void UDLHeroAnimInstance::UpdateLanding(float DeltaSeconds)
{
	if (GameState.bGliding || GameState.bSwimming || GameState.bClimbing || GameState.bDowned || GameState.bMounted)
	{
		// Water, ledges, the glider and the saddle catch the fall: no landing clip afterwards.
		bLandWasInAir = false;
		LandMinVz = 0.f;
		return;
	}
	if (GameState.bInAir)
	{
		LandMinVz = bLandWasInAir ? FMath::Min(LandMinVz, GameState.VerticalSpeed) : GameState.VerticalSpeed;
		bLandWasInAir = true;
		return;
	}
	if (!bLandWasInAir)
	{
		return;
	}
	bLandWasInAir = false;
	const UDLHeroAnimSettings* S = UDLHeroAnimSettings::Get();
	const int32 Pick = LandMinVz <= S->LandHardSpeed ? 2 : (LandMinVz <= S->LandMediumSpeed ? 1 : (LandMinVz <= S->LandSoftSpeed ? 0 : -1));
	LandMinVz = 0.f;
	if (Pick < 0 || !LandClips.IsValidIndex(Pick) || !LandClips[Pick])
	{
		return;
	}
	// Hard landings always show; lighter ones never cut an attack and never stop a hero who keeps running.
	if (Pick < 2 && (IsAnyMontagePlaying() || GameState.Speed > (Pick == 0 ? 60.f : S->LandMaxMoveSpeed)))
	{
		return;
	}
	PlaySlotAnimationAsDynamicMontage(LandClips[Pick], TEXT("DefaultSlot"), 0.05f, Pick == 2 ? 0.3f : 0.2f, 1.f);
}

void UDLHeroAnimInstance::UpdateCrouchAndClimbFinish(const UDLCharacterMovementComponent* Move, float DeltaSeconds)
{
	// crouch_climb (Whitie 8 Dec): a short one-shot when crouching or standing up on the spot, and after a pull-up onto
	// a ledge a stand-up from the crouch (or a forward roll when a move key is held), so the hero never ends a climb
	// frozen in the climbing pose. All on DefaultSlot; cut as soon as the hero walks off.
	const UDLHeroAnimSettings* S = UDLHeroAnimSettings::Get();
	SinceSlide = GameState.bSliding ? 0.f : SinceSlide + DeltaSeconds;
	const bool bCrouched = GameState.bCrouched;
	const bool bMantling = GameState.bMantling;
	const bool bMoveKey = Move && !Move->GetCurrentAcceleration().IsNearlyZero();
	const bool bFree = !GameState.bInAir && !GameState.bSwimming && !GameState.bClimbing && !GameState.bGliding
		&& !GameState.bDowned && !GameState.bMounted && !GameState.bSliding;

	UAnimMontage* Active = TransitionMontage.Get();
	if (Active && Montage_IsPlaying(Active) && (GameState.Speed > 60.f || !bFree))
	{
		Montage_Stop(0.15f, Active);   // walking off / jumping: locomotion takes over, no feet sliding
		TransitionMontage.Reset();
	}

	if (bWasMantlingGT && !bMantling && bFree && Move && Move->IsMovingOnGround() && !IsAnyMontagePlaying())
	{
		UAnimSequenceBase* Roll = RollClips.Num() > 0 ? RollClips[0].Get() : nullptr;   // RM_Roll_front
		if (S->bClimbFinishRoll && bMoveKey && Roll)
		{
			const float Rate = FMath::Clamp(Roll->GetPlayLength() / 0.65f, 1.f, 2.2f);
			PlaySlotAnimationAsDynamicMontage(Roll, TEXT("DefaultSlot"), 0.06f, 0.2f, Rate);   // keeps going: not cut by speed
		}
		else if (ClimbStandClip)
		{
			TransitionMontage = PlaySlotAnimationAsDynamicMontage(ClimbStandClip, TEXT("DefaultSlot"), 0.06f, 0.25f, FMath::Max(0.2f, S->ClimbStandRate));
		}
	}
	else if (S->bCrouchTransitions && bCrouched != bWasCrouched && bFree && SinceSlide > 0.3f && GameState.Speed < 40.f
		&& !bMoveKey && !IsAnyMontagePlaying() && !bMantling && !bWasMantlingGT)
	{
		UAnimSequenceBase* Clip = bCrouched ? CrouchEnterClip.Get() : CrouchExitClip.Get();
		if (Clip)
		{
			TransitionMontage = PlaySlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), 0.08f, 0.2f, FMath::Max(0.2f, S->CrouchTransitionRate));
		}
	}
	bWasCrouched = bCrouched;
	bWasMantlingGT = bMantling;
}

void UDLHeroAnimInstance::UpdateLocoExtras(const UDLCharacterMovementComponent* Move, float DeltaSeconds)
{
	const UDLHeroAnimSettings* S = UDLHeroAnimSettings::Get();
	const AActor* Owner = GetOwningActor();
	const bool bMoveKey = Move && !Move->GetCurrentAcceleration().IsNearlyZero();
	const bool bGround = Move && Move->IsMovingOnGround() && !GameState.bInAir && !GameState.bSwimming && !GameState.bClimbing
		&& !GameState.bGliding && !GameState.bDowned && !GameState.bMounted && !GameState.bSliding;
	const float Dt = FMath::Max(DeltaSeconds, 1e-3f);

	// Stairs: height gained per cm walked, smoothed over ~0.25 s (single steps are jumpy), with hysteresis.
	const float Z = Owner ? Owner->GetActorLocation().Z : 0.f;
	if (bGround && bHaveLastZ && GameState.Speed > 60.f)
	{
		const float Rise = (Z - LastZ) / FMath::Max(1.f, GameState.Speed * Dt);
		RisePerCm = FMath::Lerp(RisePerCm, FMath::Clamp(Rise, -2.f, 2.f), FMath::Clamp(Dt / 0.25f, 0.f, 1.f));
	}
	else
	{
		RisePerCm = 0.f;
	}
	LastZ = Z;
	bHaveLastZ = Owner != nullptr;
	GameState.bStairsUp = bGround && !GameState.bCrouched && GameState.Speed > 60.f
		&& RisePerCm > (GameState.bStairsUp ? S->StairsRiseOff : S->StairsRiseOn);

	// Run-to-stop: the keys let go at a run. Cut by the next move key, not by the slow-down itself.
	SinceFast = (bGround && GameState.Speed >= S->RunStopMinSpeed) ? 0.f : SinceFast + DeltaSeconds;
	UAnimMontage* Stop = RunStopMontage.Get();
	if (Stop && Montage_IsPlaying(Stop) && (bMoveKey || !bGround))
	{
		Montage_Stop(0.15f, Stop);
		RunStopMontage.Reset();
	}
	else if (RunStopClip && bGround && !bMoveKey && !GameState.bCrouched && SinceFast < 0.25f && GameState.Speed < 200.f
		&& !IsAnyMontagePlaying())
	{
		RunStopMontage = PlaySlotAnimationAsDynamicMontage(RunStopClip, TEXT("DefaultSlot"), 0.08f, 0.25f, FMath::Max(0.2f, S->RunStopRate));
		SinceFast = 10.f;
	}

	// Idle fidgets: standing still, nothing else playing, for a while.
	UAnimMontage* Fidget = FidgetMontage.Get();
	const bool bFidgeting = Fidget && Montage_IsPlaying(Fidget);
	if (bFidgeting && (bMoveKey || GameState.Speed > 30.f || !bGround || GameState.bCrouched))
	{
		Montage_Stop(0.25f, Fidget);
		FidgetMontage.Reset();
	}
	const bool bStill = S->bIdleFidgets && bGround && !bMoveKey && GameState.Speed < 5.f && !GameState.bCrouched
		&& !IsAnyMontagePlaying() && !UpperClip;
	StillTime = bStill ? StillTime + DeltaSeconds : 0.f;
	if (bStill && StillTime >= NextFidget && IdleFidgetClips.Num() > 0 && !GameState.bTwoHandIK)
	{
		int32 Pick = FMath::RandRange(0, IdleFidgetClips.Num() - 1);
		if (Pick == LastFidget && IdleFidgetClips.Num() > 1)
		{
			Pick = (Pick + 1) % IdleFidgetClips.Num();
		}
		LastFidget = Pick;
		FidgetMontage = PlaySlotAnimationAsDynamicMontage(IdleFidgetClips[Pick], TEXT("DefaultSlot"), 0.4f, 0.4f, 1.f);
		StillTime = 0.f;
		NextFidget = FMath::Max(3.f, S->IdleFidgetAfterSec) + FMath::FRand() * FMath::Max(0.f, S->IdleFidgetJitterSec);
	}
}

void UDLHeroAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	Proportions = DLCreator::GetProportions(GetOwningActor());
	const ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner());
	const UDLCharacterMovementComponent* Move = Character ? Cast<UDLCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;
	if (!Move)
	{
		GameState = FDLHeroAnimState();
		return;
	}
	GameState.Speed = Move->Velocity.Size2D();
	GameState.VerticalSpeed = Move->Velocity.Z;
	GameState.bSwimming = Move->IsSwimmingDL();
	GameState.bClimbing = Move->IsClimbing() || Move->IsMantling();
	GameState.bSliding = Move->IsSliding();
	GameState.bInAir = Move->IsFalling();
	GameState.bUnderwater = GameState.bSwimming && Move->IsUnderwater();
	const UDLTraversalMovementComponent* GlideMove = Cast<UDLTraversalMovementComponent>(Move);
	GameState.bGliding = GlideMove && GlideMove->IsGliding();
	GameState.bGlideDiving = GameState.bGliding && GlideMove->IsDiving();
	GameState.bMantling = Move->IsMantling();                                   // crouch_climb
	GameState.bCrouched = Character->bIsCrouched && !GameState.bSliding && !GameState.bSwimming;
	UpdateRider();   // mounts_pets
	{
		const UDLHeroAnimSettings* S = UDLHeroAnimSettings::Get();
		AirTime = (GameState.bInAir && !GameState.bGliding) ? AirTime + DeltaSeconds : 0.f;
		bHighFallLatched = AirTime > 0.f && (bHighFallLatched || (AirTime > S->FallHighAfterSec && GameState.VerticalSpeed < S->FallHighSpeed));
		GameState.bHighFall = bHighFallLatched;
	}
	const ADLCharacterBase* DLChar = Cast<ADLCharacterBase>(Character);
	GameState.bDowned = DLChar && DLChar->IsDowned() && !DLChar->IsDead();
	GameState.GripLeft = 0;
	GameState.GripRight = 0;
	if (const UDLRangedComponent* Ranged = GameState.bDowned ? nullptr : UDLRangedComponent::Get(Character))
	{
		Ranged->GetGripHands(GameState.GripLeft, GameState.GripRight);   // weapon_grip
	}
	// rebuild grips: two-handed melee weapons get the left hand on the shaft (IK in the proxy).
	GameState.bTwoHandIK = false;
	if (const ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(Character))
	{
		const EDLWeaponType T = Hero->GetSlotWeaponType(EDLEquipSlot::MainHand);
		const bool bLong = T == EDLWeaponType::Polearm || T == EDLWeaponType::BattleStaff || T == EDLWeaponType::MagicStaff
			|| T == EDLWeaponType::Halberd || T == EDLWeaponType::Scythe || T == EDLWeaponType::Lance || T == EDLWeaponType::Twinblade;
		const bool bHeavy = T == EDLWeaponType::Greatsword || T == EDLWeaponType::GreatHammer || T == EDLWeaponType::Greataxe
			|| T == EDLWeaponType::Greatclub || T == EDLWeaponType::Anchor;
		const UStaticMeshComponent* W = Hero->DebugHandMesh(false);
		USkeletalMeshComponent* Body = Hero->GetMesh();
		static IConsoleVariable* DbgTwoHand = IConsoleManager::Get().RegisterConsoleVariable(TEXT("dl.Debug.TwoHand"), 0, TEXT("Log the two-hand grip state each second."));
		static double LastTwoHandLog = 0.0;
		if (DbgTwoHand->GetInt() != 0 && FPlatformTime::Seconds() - LastTwoHandLog > 1.0)
		{
			LastTwoHandLog = FPlatformTime::Seconds();
			UE_LOG(LogTemp, Log, TEXT("DLTEST TwoHand %s type=%d long=%d heavy=%d mesh=%s vis=%d socket=%s downed=%d swim=%d climb=%d mount=%d"),
				*Hero->GetName(), (int32)T, (int32)bLong, (int32)bHeavy, W && W->GetStaticMesh() ? *W->GetStaticMesh()->GetName() : TEXT("none"),
				W ? (int32)W->IsVisible() : -1, W ? *W->GetAttachSocketName().ToString() : TEXT("-"), (int32)GameState.bDowned,
				(int32)GameState.bSwimming, (int32)GameState.bClimbing, (int32)GameState.bMounted);
		}
		if ((bLong || bHeavy) && !GameState.bDowned && !GameState.bSwimming && !GameState.bClimbing && !GameState.bMounted
			&& W && W->IsVisible() && W->GetStaticMesh() && Body && W->GetAttachSocketName() == FName(TEXT("hand_r")))
		{
			// Shaft: the mesh's longest local axis, pointing from the hand to the far end.
			const FBox Box = W->GetStaticMesh()->GetBoundingBox();
			const FVector E = Box.GetExtent();
			const int32 A = (E.X >= E.Y && E.X >= E.Z) ? 0 : (E.Y >= E.Z ? 1 : 2);
			const FTransform WT = W->GetComponentTransform();
			FVector LocalLo = Box.GetCenter(), LocalHi = Box.GetCenter();
			LocalLo[A] = Box.Min[A];
			LocalHi[A] = Box.Max[A];
			FVector Lo = WT.TransformPosition(LocalLo), Hi = WT.TransformPosition(LocalHi);
			const FTransform HandR = Body->GetSocketTransform(TEXT("hand_r"));
			const FVector HandPos = HandR.GetLocation();
			if (FVector::DistSquared(HandPos, Lo) > FVector::DistSquared(HandPos, Hi)) { Swap(Lo, Hi); }
			const FVector Dir = (Hi - Lo).GetSafeNormal();
			const FVector OnShaft = Lo + Dir * FVector::DotProduct(HandPos - Lo, Dir);
			const float ToNear = FVector::DotProduct(OnShaft - Lo, Dir);
			const float Gap = bLong ? 38.f : 15.f;
			// Heavy weapons: the second hand goes toward the pommel when there is room, else up the grip.
			const FVector Along = bLong || ToNear < Gap ? Dir * Gap : -Dir * Gap;
			// Left fist: knuckle line along the shaft (index side toward the head), palm opposite the right palm on long
			// shafts and the same way on heavy hilts; the bone goes where its fist hollow sits on the shaft.
			FVector GripL, BladeL, PalmL, GripR, BladeR, PalmR;
			FVector Target = HandPos + Along;
			FQuat RotL = Body->GetSocketQuaternion(TEXT("hand_l"));
			if (DLWeaponModels::FistFrame(Body, true, GripL, BladeL, PalmL) && DLWeaponModels::FistFrame(Body, false, GripR, BladeR, PalmR))
			{
				const FVector PalmRW = HandR.TransformVectorNoScale(PalmR);
				FVector PalmW = bLong ? -PalmRW : PalmRW;
				PalmW = (PalmW - Dir * FVector::DotProduct(PalmW, Dir)).GetSafeNormal();
				const FMatrix Local = FRotationMatrix::MakeFromXY(BladeL, PalmL);
				const FMatrix World = FRotationMatrix::MakeFromXY(Dir, PalmW);
				RotL = (World.ToQuat() * Local.ToQuat().Inverse()).GetNormalized();
				Target = OnShaft + Along - RotL.RotateVector(GripL * HandR.GetScale3D().X);
			}
			GameState.TwoHandTarget = HandR.InverseTransformPosition(Target);
			GameState.TwoHandRot = HandR.GetRotation().Inverse() * RotL;
			GameState.bTwoHandIK = !Dir.IsNearlyZero();
			if (GameState.bTwoHandIK && GameState.GripLeft == 0) { GameState.GripLeft = 1; }
		}
	}
	if (BaseIdleClip && ClipAssets.IsValidIndex((int32)EDLHeroClip::Idle))
	{
		ClipAssets[(int32)EDLHeroClip::Idle] = (GameState.bTwoHandIK && TwoHandIdleClip) ? TwoHandIdleClip.Get() : BaseIdleClip.Get();
	}
	if (GameState.bDowned)
	{
		GameState.bInAir = GameState.bSwimming = GameState.bClimbing = GameState.bSliding = false;
		GameState.bUnderwater = GameState.bGliding = GameState.bGlideDiving = GameState.bHighFall = false;
		GameState.bCrouched = GameState.bMantling = false;
		GameState.Speed = 0.f;
		if (!bWasDowned)
		{
			// Collapse: drop whatever attack or skill was playing, pick this hero's lying pose.
			StopAllMontages(0.2f);
			if (DownedPoseClips.Num() > 0 && ClipAssets.IsValidIndex((int32)EDLHeroClip::Downed))
			{
				const APlayerState* PS = Character->GetPlayerState();
				const int32 Pick = PS ? FMath::Abs(PS->GetPlayerId()) % DownedPoseClips.Num() : 0;
				ClipAssets[(int32)EDLHeroClip::Downed] = DownedPoseClips[Pick];
			}
		}
	}
	bWasDowned = GameState.bDowned;
	UpdateFootsteps(DeltaSeconds);
	UpdateLanding(DeltaSeconds);
	UpdateCrouchAndClimbFinish(Move, DeltaSeconds);   // crouch_climb
	UpdateLocoExtras(Move, DeltaSeconds);             // crouch_climb: stairs, run-to-stop, idle fidgets
	if (UpperClip && GetWorld() && GetWorld()->GetTimeSeconds() >= UpperEndTime)
	{
		UpperClip = nullptr;   // the proxy has already blended it out over the clip's last moments
	}

	// A spent dodge charge means a dodge just started: roll in the direction of travel relative to facing.
	const int32 Charges = Move->GetDodgeCharges();
	if (LastDodgeCharges >= 0 && Charges < LastDodgeCharges && !GameState.bDowned && !GameState.bSwimming && !GameState.bClimbing && !GameState.bGliding && !GameState.bMounted && RollClips.Num() == 8)
	{
		const FVector Vel = Move->Velocity.GetSafeNormal2D();
		const float Rel = FRotator::NormalizeAxis(FMath::RadiansToDegrees(FMath::Atan2(Vel.Y, Vel.X)) - Character->GetActorRotation().Yaw);
		const int32 Dir = Vel.IsNearlyZero() ? 4 : (FMath::RoundToInt((Rel < 0.f ? Rel + 360.f : Rel) / 45.f) % 8);
		if (UAnimSequenceBase* Roll = RollClips[Dir])
		{
			// Fit the roll's tumble into roughly the dodge plus a short recovery.
			const float Rate = FMath::Clamp(Roll->GetPlayLength() / 0.65f, 1.f, 2.2f);
			PlaySlotAnimationAsDynamicMontage(Roll, TEXT("DefaultSlot"), 0.05f, 0.2f, Rate);
		}
	}
	LastDodgeCharges = Charges;
}

void UDLHeroAnimInstance::UpdateFootsteps(float DeltaSeconds)
{
	if (!Footstep.IsValid())
	{
		const AActor* OwnerActor = GetOwningActor();
		if (!OwnerActor)
		{
			return;
		}
		Footstep = OwnerActor->FindComponentByClass<UDLFootstepComponent>();
		if (!Footstep.IsValid())
		{
			return;
		}
	}
	UDLFootstepComponent* Steps = Footstep.Get();

	// Jump and landing.
	if (GameState.bInAir)
	{
		if (!bFootWasInAir && GameState.VerticalSpeed > 50.f)
		{
			Steps->OnFootContact(TEXT("foot_l"), EDLFootstepKind::Jump);
		}
		AirMinVerticalSpeed = bFootWasInAir ? FMath::Min(AirMinVerticalSpeed, GameState.VerticalSpeed) : GameState.VerticalSpeed;
		bFootWasInAir = true;
		StepAccum = 0.f;
		return;
	}
	if (bFootWasInAir)
	{
		bFootWasInAir = false;
		if (!GameState.bSwimming && !GameState.bClimbing && AirMinVerticalSpeed < -300.f)
		{
			Steps->OnFootContact(TEXT("foot_r"), AirMinVerticalSpeed < -1000.f ? EDLFootstepKind::LandHeavy : EDLFootstepKind::Land);
		}
		AirMinVerticalSpeed = 0.f;
	}

	// Ground steps by distance travelled (none in the saddle: the rider's feet do not touch the ground).
	if (GameState.bSwimming || GameState.bClimbing || GameState.bSliding || GameState.bMounted || GameState.Speed < 10.f)
	{
		StepAccum = 0.f;
		return;
	}
	StepAccum += GameState.Speed * DeltaSeconds;
	const float Stride = GameState.Speed < WalkClipSpeed ? 75.f : 115.f;
	if (StepAccum >= Stride)
	{
		StepAccum = FMath::Fmod(StepAccum, Stride);
		const EDLFootstepKind Kind = GameState.Speed < WalkClipSpeed ? EDLFootstepKind::Walk
			: (GameState.Speed < RunClipSpeed + 100.f ? EDLFootstepKind::Run : EDLFootstepKind::Sprint);
		Steps->OnFootContact(bLeftFootNext ? FName(TEXT("foot_l")) : FName(TEXT("foot_r")), Kind);
		bLeftFootNext = !bLeftFootNext;
	}
}

// ===================== Worker thread =====================

void FDLHeroAnimProxy::Initialize(UAnimInstance* InAnimInstance)
{
	FAnimInstanceProxy::Initialize(InAnimInstance);
	RegisterSlotNodeWithAnimInstance(HeroAnimSlotName);
	Weights[(int32)EDLHeroClip::Idle] = 1.f;
}

void FDLHeroAnimProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
	DeltaTime = DeltaSeconds;
	if (const UDLHeroAnimInstance* Hero = Cast<UDLHeroAnimInstance>(InAnimInstance))
	{
		State = Hero->GameState;
		Proportions = Hero->Proportions;
		RiderLegs = Hero->RiderLegs;   // mounts_pets
		{
			// weapon_grip: settings and the blend weights (game thread).
			const UDLRangedSettings* Set = UDLRangedSettings::Get();
			const FVector Scale = Set->RightGripAxisScale;
			Grip.AxisL = Set->GripAxis.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			Grip.AxisR = (Set->GripAxis * Scale).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			Grip.ThumbAxisL = Set->ThumbAxis.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			Grip.ThumbAxisR = (Set->ThumbAxis * Scale).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			Grip.Deg = Set->GripDegrees;
			Grip.ThumbDeg = Set->ThumbDegrees;
			Grip.StringDeg = Set->StringHandDegrees;
			Grip.BowWrist = Set->BowWristRotation.Quaternion();          // hand_pose
			Grip.CrossbowWrist = Set->CrossbowWristRotation.Quaternion();
			Grip.bBowInLeftHand = Set->bBowInLeftHand;
			// rebuild hands (10 Dec): an empty hand takes a relaxed, slightly closed pose (style 4) instead of the clips'
			// spread, claw-like fingers on this rig.
			const uint8 Want[2] = { State.GripLeft, State.GripRight };   // 10 Dec: Whitie rejected the forced half-closed empty hand; empty hands follow the clip
			for (int32 h = 0; h < 2; ++h)
			{
				if (Want[h] != 0)
				{
					GripStyle[h] = Want[h];
				}
				GripWeight[h] = FMath::FInterpConstantTo(GripWeight[h], Want[h] != 0 ? 1.f : 0.f, DeltaSeconds, FMath::Max(0.5f, Set->GripBlendSpeed));
			}
			TwoHandWeight = FMath::FInterpConstantTo(TwoHandWeight, State.bTwoHandIK ? 1.f : 0.f, DeltaSeconds, 5.f);
		}
		for (int32 i = 0; i < (int32)EDLHeroClip::Count; ++i)
		{
			Clips[i] = Hero->ClipAssets.IsValidIndex(i) ? Hero->ClipAssets[i].Get() : nullptr;
		}
		SwimStrokeSpeed = FMath::Max(1.f, UDLHeroAnimSettings::Get()->SwimStrokeSpeed);
		{
			// crouch_climb: the pull-up clip is squeezed into about MantleFitSec (never slower than authored, max 3x).
			const UDLHeroAnimSettings* AS = UDLHeroAnimSettings::Get();
			const UAnimSequenceBase* Pull = Clips[(int32)EDLHeroClip::Mantle];
			const float From = FMath::Clamp(AS->MantleFromFrac, 0.f, 0.95f);
			const float To = FMath::Clamp(AS->MantleToFrac, From + 0.05f, 1.f);
			const float Len = Pull ? Pull->GetPlayLength() : 0.f;
			MantleFrom = Len * From;
			MantleRate = Pull ? FMath::Clamp(Len * (To - From) / FMath::Max(0.1f, AS->MantleFitSec), 1.f, FMath::Max(1.f, AS->MantleMaxRate)) : 1.f;
			CrouchWalkClipSpeed = FMath::Max(20.f, AS->CrouchWalkClipSpeed);
			// Ground clip speeds: the settings' (Mixamo) speeds where that clip came from the settings, else Manny's.
			WalkSpeedC = Hero->bLocoFromSettings[1] ? FMath::Max(50.f, AS->WalkClipSpeed) : WalkClipSpeed;
			RunSpeedC = Hero->bLocoFromSettings[2] ? FMath::Max(WalkSpeedC + 50.f, AS->RunClipSpeed) : RunClipSpeed;
			SprintSpeedC = FMath::Max(RunSpeedC, AS->SprintClipSpeed);
			SprintFrom = FMath::Max(RunSpeedC, AS->SprintBlendFrom);
			SprintTo = FMath::Max(SprintFrom + 10.f, AS->SprintBlendTo);
			StairsWalkSpeedC = FMath::Max(30.f, AS->StairsWalkClipSpeed);
			StairsRunSpeedC = FMath::Max(StairsWalkSpeedC + 30.f, AS->StairsRunClipSpeed);
			RunningJumpMinSpeed = AS->RunningJumpMinSpeed;
			JumpRunClips[0] = Hero->JumpRunClips.IsValidIndex(0) ? Hero->JumpRunClips[0].Get() : nullptr;
			JumpRunClips[1] = Hero->JumpRunClips.IsValidIndex(1) ? Hero->JumpRunClips[1].Get() : JumpRunClips[0];
			if (JumpPick)
			{
				Clips[(int32)EDLHeroClip::Jump] = JumpPick;   // a running jump keeps its clip until landing
			}
		}
		if (Hero->UpperSerial != UpperSerial)
		{
			UpperSerial = Hero->UpperSerial;
			if (Hero->UpperClip)
			{
				UpperClip = Hero->UpperClip.Get();   // a new one-shot cross-fades from the current weight
				UpperRate = Hero->UpperRate;
				bUpperHold = Hero->bUpperHold;
				UpperTime = 0.f;
				bUpperOn = true;
			}
			else
			{
				bUpperOn = false;                     // stopped: blend out what is showing
			}
		}
	}
}

void FDLHeroAnimProxy::UpdateAnimationNode(const FAnimationUpdateContext& InContext)
{
	// Which clips should be showing, and how strongly.
	float Target[(int32)EDLHeroClip::Count] = {};
	float Rate[(int32)EDLHeroClip::Count];
	for (float& R : Rate) { R = 1.f; }

	const bool bJustLeftGround = State.bInAir && !bWasInAir;
	bWasInAir = State.bInAir;
	if (bJustLeftGround)
	{
		Times[(int32)EDLHeroClip::Jump] = 0.f;
		// crouch_climb: a real jump (going up) taken at speed uses a running jump clip, alternating between the two.
		JumpPick = nullptr;
		if (JumpRunClips[0] && State.Speed >= RunningJumpMinSpeed && State.VerticalSpeed > 50.f)
		{
			JumpPick = JumpRunClips[(JumpCount++) & 1];
			Clips[(int32)EDLHeroClip::Jump] = JumpPick;
		}
	}
	else if (!State.bInAir)
	{
		JumpPick = nullptr;
	}

	if (State.bDowned && Clips[(int32)EDLHeroClip::Downed])
	{
		Target[(int32)EDLHeroClip::Downed] = 1.f;
		Rate[(int32)EDLHeroClip::Downed] = 0.f;   // a held pose
	}
	else if (State.bMounted && Clips[(int32)EDLHeroClip::Ride])
	{
		// mounts_pets: the rider sits whatever the capsule does (the mount mesh below shows the gait).
		Target[(int32)EDLHeroClip::Ride] = 1.f;
		RideBobPhase = FMath::Fmod(RideBobPhase + DeltaTime * FMath::Clamp(State.Speed / 120.f, 0.f, 9.f), 2.f * PI);
	}
	else if (State.bSwimming)
	{
		// Surface: tread water / stroke. Head under water: underwater idle / swim.
		const EDLHeroClip IdleClip = State.bUnderwater ? EDLHeroClip::SwimUnderIdle : EDLHeroClip::SwimIdle;
		const EDLHeroClip MoveClip = State.bUnderwater ? EDLHeroClip::SwimUnderMove : EDLHeroClip::SwimMove;
		const float Move = FMath::Clamp(State.Speed / SwimStrokeSpeed, 0.f, 1.f);
		Target[(int32)MoveClip] = Move;
		Target[(int32)IdleClip] = 1.f - Move;
		Rate[(int32)MoveClip] = FMath::Clamp(State.Speed / 300.f, 0.6f, 1.6f);
	}
	else if (State.bMantling && Clips[(int32)EDLHeroClip::Mantle])
	{
		// crouch_climb: pull up onto the ledge, from the start of the clip each time, held on its last (crouched) frame.
		if (!bWasMantling)
		{
			Times[(int32)EDLHeroClip::Mantle] = MantleFrom;   // skip the hang / run-in part of the clip
		}
		Target[(int32)EDLHeroClip::Mantle] = 1.f;
		Rate[(int32)EDLHeroClip::Mantle] = MantleRate;
	}
	else if (State.bClimbing)
	{
		Target[(int32)EDLHeroClip::Climb] = 1.f;
	}
	else if (State.bGliding)
	{
		Target[(int32)(State.bGlideDiving ? EDLHeroClip::GlideDive : EDLHeroClip::Glide)] = 1.f;
	}
	else if (State.bSliding)
	{
		Target[(int32)EDLHeroClip::Slide] = 1.f;
	}
	else if (State.bInAir)
	{
		// Rising: the jump clip; coming down: the fall loop; a long fast fall: the high-fall clip.
		if (State.bHighFall)
		{
			Target[(int32)EDLHeroClip::FallHigh] = 1.f;
		}
		else
		{
			const float Up = (JumpPick || State.VerticalSpeed > 50.f) ? 1.f : 0.f;   // a running jump plays to the end
			Target[(int32)EDLHeroClip::Jump] = Up;
			Target[(int32)EDLHeroClip::Fall] = 1.f - Up;
		}
	}
	else if (State.bCrouched && Clips[(int32)EDLHeroClip::CrouchIdle])
	{
		// crouch_climb: crouched idle / walk (MaxWalkSpeedCrouched 280); the walk clip follows the speed.
		const float S = State.Speed;
		const bool bWalkClip = Clips[(int32)EDLHeroClip::CrouchWalk] != nullptr;
		const float A = FMath::Clamp((S - 15.f) / 60.f, 0.f, 1.f);
		Target[(int32)EDLHeroClip::CrouchIdle] = 1.f - A;
		// No crouch walk clip yet: the plain walk while moving (no sliding crouched idle).
		const EDLHeroClip MoveClip = bWalkClip ? EDLHeroClip::CrouchWalk : EDLHeroClip::Walk;
		Target[(int32)MoveClip] = A;
		Rate[(int32)MoveClip] = FMath::Clamp(S / (bWalkClip ? CrouchWalkClipSpeed : WalkSpeedC), 0.5f, 2.f);
	}
	else
	{
		const float S = State.Speed;
		const float WalkS = WalkSpeedC;
		const float RunS = RunSpeedC;
		if (S < 20.f)
		{
			Target[(int32)EDLHeroClip::Idle] = 1.f;
		}
		else if (S < WalkS)
		{
			const float A = S / WalkS;
			Target[(int32)EDLHeroClip::Idle] = 1.f - A;
			Target[(int32)EDLHeroClip::Walk] = A;
		}
		else if (S < RunS)
		{
			const float A = (S - WalkS) / (RunS - WalkS);
			Target[(int32)EDLHeroClip::Walk] = 1.f - A;
			Target[(int32)EDLHeroClip::Run] = A;
		}
		else
		{
			Target[(int32)EDLHeroClip::Run] = 1.f;
		}
		// crouch_climb: sprint clip above the run (Mixamo "Fast Run").
		if (Clips[(int32)EDLHeroClip::Sprint] && S > SprintFrom)
		{
			const float A = FMath::Clamp((S - SprintFrom) / (SprintTo - SprintFrom), 0.f, 1.f);
			Target[(int32)EDLHeroClip::Sprint] = A;
			Target[(int32)EDLHeroClip::Run] *= 1.f - A;
		}
		// Walk and run share the footfall rate of the speed, so the feet stay planted.
		Rate[(int32)EDLHeroClip::Walk] = FMath::Clamp(S / WalkS, 0.5f, 1.6f);
		Rate[(int32)EDLHeroClip::Run] = FMath::Clamp(S / RunS, 0.7f, 1.8f);
		Rate[(int32)EDLHeroClip::Sprint] = FMath::Clamp(S / SprintSpeedC, 0.7f, 1.8f);
		// crouch_climb: up stairs, the walk / run weight moves to the stairs clips.
		if (State.bStairsUp)
		{
			if (Clips[(int32)EDLHeroClip::StairsWalk])
			{
				Target[(int32)EDLHeroClip::StairsWalk] = Target[(int32)EDLHeroClip::Walk];
				Target[(int32)EDLHeroClip::Walk] = 0.f;
				Rate[(int32)EDLHeroClip::StairsWalk] = FMath::Clamp(S / StairsWalkSpeedC, 0.6f, 1.6f);
			}
			if (Clips[(int32)EDLHeroClip::StairsRun])
			{
				Target[(int32)EDLHeroClip::StairsRun] = Target[(int32)EDLHeroClip::Run] + Target[(int32)EDLHeroClip::Sprint];
				Target[(int32)EDLHeroClip::Run] = Target[(int32)EDLHeroClip::Sprint] = 0.f;
				Rate[(int32)EDLHeroClip::StairsRun] = FMath::Clamp(S / StairsRunSpeedC, 0.7f, 1.8f);
			}
		}
	}

	bWasMantling = State.bMantling;   // crouch_climb

	// Ease towards the target weights (about 0.15 s), and play every clip that shows.
	// Going down and getting back up blend slower (a collapse, not a snap): DLRagdollSettings.DownedBlendIn_s / Out_s.
	float BlendSpeed = 9.f;
	const float DownedWeight = Weights[(int32)EDLHeroClip::Downed];
	if (State.bDowned || DownedWeight > 0.f)
	{
		const UDLRagdollSettings* RS = UDLRagdollSettings::Get();
		BlendSpeed = 3.f / FMath::Max(0.05f, State.bDowned ? RS->DownedBlendIn_s : RS->DownedBlendOut_s);
	}
	else if (State.bMantling)
	{
		BlendSpeed = 20.f;   // crouch_climb: a mantle lasts 0.2-0.65 s, the pull-up must show at once
	}
	const float Blend = FMath::Clamp(DeltaTime * BlendSpeed, 0.f, 1.f);
	for (int32 i = 0; i < (int32)EDLHeroClip::Count; ++i)
	{
		Weights[i] = FMath::Lerp(Weights[i], Target[i], Blend);
		if (Weights[i] < 0.01f && Target[i] == 0.f)
		{
			Weights[i] = 0.f;
		}
		const UAnimSequenceBase* Clip = Clips[i];
		if (Clip && Weights[i] > 0.f)
		{
			const float Length = FMath::Max(Clip->GetPlayLength(), 0.01f);
			Times[i] += DeltaTime * Rate[i];
			const bool bOnce = i == (int32)EDLHeroClip::Jump || i == (int32)EDLHeroClip::Mantle;   // crouch_climb: pull-up holds its end
			Times[i] = bOnce ? FMath::Min(Times[i], Length) : FMath::Fmod(Times[i], Length);
		}
	}

	// Montages (attacks, skills) on the default slot, over the whole body.
	GetSlotWeight(HeroAnimSlotName, SlotNodeWeight, SourceWeight, TotalNodeWeight);
	UpdateSlotNodeWeight(HeroAnimSlotName, SlotNodeWeight, 1.f);

	// Upper-body one-shot: 0.12 s in, out over the clip's last 0.2 s (or 0.2 s after a stop).
	if (UpperClip)
	{
		const float Length = FMath::Max(UpperClip->GetPlayLength(), 0.01f);
		UpperTime = FMath::Min(UpperTime + DeltaTime * UpperRate, Length);
		const bool bIn = bUpperOn && (bUpperHold || UpperTime < Length - 0.2f * UpperRate);
		UpperWeight = bIn ? FMath::Min(1.f, UpperWeight + DeltaTime / 0.12f) : FMath::Max(0.f, UpperWeight - DeltaTime / 0.2f);
		if (!bIn && UpperWeight <= 0.f)
		{
			UpperClip = nullptr;
			bUpperOn = false;
		}
	}
	else
	{
		UpperWeight = 0.f;
	}
}

void FDLHeroAnimProxy::BuildUpperMask(const FBoneContainer& Bones)
{
	const FReferenceSkeleton& Ref = Bones.GetReferenceSkeleton();
	const int32 Spine = Ref.FindBoneIndex(TEXT("spine_01"));
	const int32 Num = Bones.GetCompactPoseNumBones();
	UpperMask.Init(0, Num);
	if (Spine != INDEX_NONE)
	{
		for (int32 i = 0; i < Num; ++i)
		{
			int32 MeshIndex = Bones.MakeMeshPoseIndex(FCompactPoseBoneIndex(i)).GetInt();
			while (MeshIndex != INDEX_NONE && MeshIndex != Spine)
			{
				MeshIndex = Ref.GetParentIndex(MeshIndex);
			}
			UpperMask[i] = MeshIndex == Spine ? 1 : 0;
		}
	}
	UpperMaskSerial = Bones.GetSerialNumber();
	bUpperMaskValid = true;
}

void FDLHeroAnimProxy::ApplyUpperBody(FPoseContext& Output)
{
	if (!UpperClip || UpperWeight <= ZERO_ANIMWEIGHT_THRESH)
	{
		return;
	}
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	if (!bUpperMaskValid || UpperMaskSerial != Bones.GetSerialNumber() || UpperMask.Num() != Bones.GetCompactPoseNumBones())
	{
		BuildUpperMask(Bones);
	}
	FPoseContext Upper(Output);
	FAnimationPoseData UpperData(Upper);
	UpperClip->GetAnimationPose(UpperData, FAnimExtractContext((double)UpperTime, false, {}, false));
	for (const FCompactPoseBoneIndex Index : Output.Pose.ForEachBoneIndex())
	{
		if (UpperMask.IsValidIndex(Index.GetInt()) && UpperMask[Index.GetInt()])
		{
			Output.Pose[Index].BlendWith(Upper.Pose[Index], UpperWeight);
			Output.Pose[Index].NormalizeRotation();
		}
	}
}

void FDLHeroAnimProxy::EvaluateBase(FPoseContext& Output)
{
	float Accumulated = 0.f;
	FPoseContext Clip(Output);
	for (int32 i = 0; i < (int32)EDLHeroClip::Count; ++i)
	{
		if (Weights[i] <= 0.f || !Clips[i])
		{
			continue;
		}
		FAnimationPoseData Target = Accumulated > 0.f ? FAnimationPoseData(Clip) : FAnimationPoseData(Output);
		Clips[i]->GetAnimationPose(Target, FAnimExtractContext((double)Times[i], false, {}, i != (int32)EDLHeroClip::Jump));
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
}

bool FDLHeroAnimProxy::Evaluate(FPoseContext& Output)
{
	if (SlotNodeWeight <= ZERO_ANIMWEIGHT_THRESH)
	{
		EvaluateBase(Output);
		ApplyUpperBody(Output);
		ApplyGrip(Output);        // weapon_grip
		ApplyTwoHandIK(Output);
		ApplyRiderLegs(Output);   // mounts_pets
		DLCreator::ApplyProportions(Output.Pose, Proportions);
		return true;
	}
	FPoseContext Source(Output);
	if (SourceWeight > ZERO_ANIMWEIGHT_THRESH)
	{
		EvaluateBase(Source);
	}
	else
	{
		Source.ResetToRefPose();
	}
	const FAnimationPoseData SourceData(Source);
	FAnimationPoseData OutData(Output);
	SlotEvaluatePose(HeroAnimSlotName, SourceData, SourceWeight, OutData, SlotNodeWeight, TotalNodeWeight);
	ApplyUpperBody(Output);
	ApplyGrip(Output);        // weapon_grip
	ApplyTwoHandIK(Output);
	ApplyRiderLegs(Output);   // mounts_pets: legs stay in the saddle during saddle attacks (legendary mounts)
	DLCreator::ApplyProportions(Output.Pose, Proportions);
	return true;
}

void FDLHeroAnimProxy::ApplyGrip(FPoseContext& Output)
{
	if (GripWeight[0] <= ZERO_ANIMWEIGHT_THRESH && GripWeight[1] <= ZERO_ANIMWEIGHT_THRESH)
	{
		return;
	}
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	if (!bGripBonesValid || GripBonesSerial != Bones.GetSerialNumber())
	{
		static const TCHAR* Fingers[5] = { TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky"), TEXT("thumb") };
		static const TCHAR* Sides[2] = { TEXT("l"), TEXT("r") };
		const FReferenceSkeleton& Ref = Bones.GetReferenceSkeleton();
		for (int32 h = 0; h < 2; ++h)
		{
			const int32 HandIndex = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("hand_%s"), Sides[h])));   // hand_pose
			WristBones[h] = HandIndex == INDEX_NONE ? INDEX_NONE : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(HandIndex)).GetInt();
			GripBones[h].Reset();
			for (int32 f = 0; f < 5; ++f)
			{
				for (int32 j = 1; j <= 3; ++j)
				{
					const int32 MeshIndex = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("%s_0%d_%s"), Fingers[f], j, Sides[h])));
					const FCompactPoseBoneIndex Compact = MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
					GripBones[h].Add(Compact.GetInt());
				}
			}
		}
		// rebuild grips: work out each finger joint's curl axis from the skeleton itself (any rig, either hand),
		// instead of one hand-tuned local axis: axis = finger direction x palm normal, in the bone's own space.
		for (int32 h = 0; h < 2; ++h)
		{
			CurlAxes[h].Init(FVector::UpVector, 15);
			auto RefCS = [&Ref](const FString& Name, FTransform& Out)
			{
				const int32 I = Ref.FindBoneIndex(FName(*Name));
				if (I == INDEX_NONE) { return false; }
				Out = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, I);
				return true;
			};
			FTransform Hand, Idx, Pnk, Mid, Thm;
			if (!RefCS(FString::Printf(TEXT("hand_%s"), Sides[h]), Hand) || !RefCS(FString::Printf(TEXT("index_01_%s"), Sides[h]), Idx)
				|| !RefCS(FString::Printf(TEXT("pinky_01_%s"), Sides[h]), Pnk) || !RefCS(FString::Printf(TEXT("middle_01_%s"), Sides[h]), Mid)
				|| !RefCS(FString::Printf(TEXT("thumb_01_%s"), Sides[h]), Thm))
			{
				continue;
			}
			const FVector FingerDir = (Mid.GetLocation() - Hand.GetLocation()).GetSafeNormal();
			FVector Knuckles = Idx.GetLocation() - Pnk.GetLocation();
			Knuckles = (Knuckles - FingerDir * FVector::DotProduct(Knuckles, FingerDir)).GetSafeNormal();
			FVector Palm = FVector::CrossProduct(FingerDir, Knuckles).GetSafeNormal();
			if (FVector::DotProduct(Palm, Thm.GetLocation() - Hand.GetLocation()) < 0.f) { Palm = -Palm; }
			for (int32 f = 0; f < 5; ++f)
			{
				for (int32 j = 1; j <= 3; ++j)
				{
					FTransform B, Child;
					if (!RefCS(FString::Printf(TEXT("%s_0%d_%s"), Fingers[f], j, Sides[h]), B)) { continue; }
					FVector Dir;
					if (j < 3 && RefCS(FString::Printf(TEXT("%s_0%d_%s"), Fingers[f], j + 1, Sides[h]), Child)) { Dir = Child.GetLocation() - B.GetLocation(); }
					else { Dir = B.GetLocation() - Hand.GetLocation(); }
					Dir.Normalize();
					// The thumb closes across the palm toward the fingers; the fingers close toward the palm.
					const FVector Toward = f == 4 ? (Mid.GetLocation() - B.GetLocation()).GetSafeNormal() : Palm;
					const FVector AxisCS = FVector::CrossProduct(Dir, Toward).GetSafeNormal();
					if (!AxisCS.IsNearlyZero())
					{
						CurlAxes[h][f * 3 + (j - 1)] = B.GetRotation().UnrotateVector(AxisCS);
					}
				}
			}
		}
		GripBonesSerial = Bones.GetSerialNumber();
		bGripBonesValid = true;
	}
	for (int32 h = 0; h < 2; ++h)
	{
		const float W = FMath::Clamp(GripWeight[h], 0.f, 1.f);
		if (W <= ZERO_ANIMWEIGHT_THRESH || GripStyle[h] == 0)
		{
			continue;
		}
		// hand_pose: wrist turn of the hand that holds the weapon (bow: the fist hand; crossbow: the trigger hand, right).
		// UDLRangedComponent::OnWeaponVisualsUpdated turns the held model back by the same amount, so it keeps its angle.
		if (WristBones[h] != INDEX_NONE && GripStyle[h] == 1)
		{
			const bool bBow = GripStyle[1 - h] == 2;
			const bool bWristHand = bBow ? (h == (Grip.bBowInLeftHand ? 0 : 1)) : (h == 1);
			const FQuat& Wrist = bBow ? Grip.BowWrist : Grip.CrossbowWrist;
			if (bWristHand && !Wrist.Equals(FQuat::Identity, 1.e-4f))
			{
				FTransform& T = Output.Pose[FCompactPoseBoneIndex(WristBones[h])];
				T.SetRotation(FQuat::Slerp(T.GetRotation(), T.GetRotation() * Wrist, W).GetNormalized());
			}
		}
		static const FVector RelaxDeg(22.f, 30.f, 18.f);
		static const FVector RelaxThumb(8.f, 12.f, 8.f);
		const bool bRelax = GripStyle[h] == 4;
		const FVector& Deg = bRelax ? RelaxDeg : (GripStyle[h] == 2 ? Grip.StringDeg : Grip.Deg);
		const FVector& Axis = h == 0 ? Grip.AxisL : Grip.AxisR;
		const FVector& ThumbAxis = h == 0 ? Grip.ThumbAxisL : Grip.ThumbAxisR;
		for (int32 i = 0; i < GripBones[h].Num(); ++i)
		{
			const int32 Compact = GripBones[h][i];
			if (Compact == INDEX_NONE)
			{
				continue;
			}
			const FCompactPoseBoneIndex Index(Compact);
			const bool bThumb = i >= 12;
			const int32 Joint = i % 3;
			// Relaxed: pinky side curls a little more than the index, like a resting hand.
			const float Angle = bThumb ? (bRelax ? RelaxThumb[Joint] : Grip.ThumbDeg[Joint]) : Deg[Joint] * (bRelax ? 1.f + 0.12f * (i / 3) : 1.f);
			const FVector& RigAxis = CurlAxes[h].IsValidIndex(i) ? CurlAxes[h][i] : (bThumb ? ThumbAxis : Axis);
			const FQuat Curl(RigAxis, FMath::DegreesToRadians(Angle));
			const FQuat Target = Bones.GetRefPoseTransform(Index).GetRotation() * Curl;
			FTransform& T = Output.Pose[Index];
			T.SetRotation(FQuat::Slerp(T.GetRotation(), Target, W).GetNormalized());
		}
	}
}

void FDLHeroAnimProxy::ApplyTwoHandIK(FPoseContext& Output)
{
	const float Alpha = FMath::Clamp(TwoHandWeight, 0.f, 1.f);
	if (Alpha <= ZERO_ANIMWEIGHT_THRESH)
	{
		return;
	}
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	if (!bArmBonesValid || ArmBonesSerial != Bones.GetSerialNumber())
	{
		static const TCHAR* Names[4] = { TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("hand_r") };
		const FReferenceSkeleton& Ref = Bones.GetReferenceSkeleton();
		for (int32 i = 0; i < 4; ++i)
		{
			const int32 MeshIndex = Ref.FindBoneIndex(Names[i]);
			ArmBones[i] = MeshIndex == INDEX_NONE ? INDEX_NONE : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex)).GetInt();
		}
		ArmBonesSerial = Bones.GetSerialNumber();
		bArmBonesValid = true;
	}
	for (int32 i = 0; i < 4; ++i)
	{
		if (ArmBones[i] == INDEX_NONE) { return; }
	}
	const FCompactPoseBoneIndex UI(ArmBones[0]), LI(ArmBones[1]), HI(ArmBones[2]), RI(ArmBones[3]);
	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	const FTransform U = CS.GetComponentSpaceTransform(UI);
	const FTransform L = CS.GetComponentSpaceTransform(LI);
	const FTransform H = CS.GetComponentSpaceTransform(HI);
	const FTransform R = CS.GetComponentSpaceTransform(RI);
	const FVector Goal = FMath::Lerp(H.GetLocation(), R.TransformPosition(State.TwoHandTarget), Alpha);
	// Pole: keep the elbow bending the way the clip bent it, pushed a little down and out.
	const FVector Mid = (U.GetLocation() + H.GetLocation()) * 0.5f;
	const FVector Pole = L.GetLocation() + (L.GetLocation() - Mid).GetSafeNormal() * 30.f + FVector(0.f, 0.f, -15.f);
	FVector OutJoint, OutEnd;
	AnimationCore::SolveTwoBoneIK(U.GetLocation(), L.GetLocation(), H.GetLocation(), Pole, Goal, OutJoint, OutEnd, false, 1.f, 1.f);
	FTransform NewU = U, NewL = L, NewH = H;
	const FQuat DU = FQuat::FindBetweenNormals((L.GetLocation() - U.GetLocation()).GetSafeNormal(), (OutJoint - U.GetLocation()).GetSafeNormal());
	NewU.SetRotation((DU * U.GetRotation()).GetNormalized());
	const FQuat DL = FQuat::FindBetweenNormals((H.GetLocation() - L.GetLocation()).GetSafeNormal(), (OutEnd - OutJoint).GetSafeNormal());
	NewL.SetLocation(OutJoint);
	NewL.SetRotation((DL * DU * L.GetRotation()).GetNormalized());
	NewH.SetLocation(OutEnd);
	NewH.SetRotation(FQuat::Slerp((DL * DU * H.GetRotation()).GetNormalized(), (R.GetRotation() * State.TwoHandRot).GetNormalized(), Alpha).GetNormalized());
	TArray<FBoneTransform> Out;
	Out.Add(FBoneTransform(UI, NewU));
	Out.Add(FBoneTransform(LI, NewL));
	Out.Add(FBoneTransform(HI, NewH));
	CS.SafeSetCSBoneTransforms(Out);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
}

void FDLHeroAnimProxy::ApplyRiderLegs(FPoseContext& Output)
{
	const float W = Weights[(int32)EDLHeroClip::Ride];
	if (!State.bMounted || W <= ZERO_ANIMWEIGHT_THRESH)
	{
		return;
	}
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	if (!bRiderBonesValid || RiderBonesSerial != Bones.GetSerialNumber())
	{
		static const FName Names[5] = { TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"), TEXT("pelvis") };
		const FReferenceSkeleton& Ref = Bones.GetReferenceSkeleton();
		for (int32 i = 0; i < 5; ++i)
		{
			const int32 MeshIndex = Ref.FindBoneIndex(Names[i]);
			RiderBones[i] = MeshIndex == INDEX_NONE ? INDEX_NONE : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex)).GetInt();
		}
		RiderBonesSerial = Bones.GetSerialNumber();
		bRiderBonesValid = true;
	}
	auto Rotate = [&Output, W](int32 Compact, const FQuat& Delta)
	{
		if (Compact == INDEX_NONE) return;
		FTransform& T = Output.Pose[FCompactPoseBoneIndex(Compact)];
		const FQuat Bent = T.GetRotation() * Delta;
		T.SetRotation(FQuat::Slerp(T.GetRotation(), Bent, W).GetNormalized());
	};
	if (State.bBendLegs)
	{
		Rotate(RiderBones[0], RiderLegs.ThighL);
		Rotate(RiderBones[1], RiderLegs.ThighR);
		Rotate(RiderBones[2], RiderLegs.CalfL);
		Rotate(RiderBones[3], RiderLegs.CalfR);
	}
	if (RiderBones[4] != INDEX_NONE && RiderLegs.BobCm > 0.f && State.Speed > 30.f)
	{
		FTransform& Pelvis = Output.Pose[FCompactPoseBoneIndex(RiderBones[4])];
		const float Gait = FMath::Clamp(State.Speed / 900.f, 0.f, 1.f);
		Pelvis.AddToTranslation(FVector(0.f, 0.f, FMath::Sin(RideBobPhase * 2.f) * RiderLegs.BobCm * W * Gait));
	}
}
