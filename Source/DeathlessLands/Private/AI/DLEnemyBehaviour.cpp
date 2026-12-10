#include "AI/DLEnemyBehaviour.h"

#include "AI/DLEnemyAISettings.h"
#include "AI/DLEnemyBrainComponent.h"
#include "AI/DLEnemyDirectorSubsystem.h"
#include "AI/DLEnemySpawner.h"
#include "Characters/DLEnemyCharacter.h"
#include "Abilities/DLAbilityTags.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"

#include "AIController.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Misc/PackageName.h"
#include "NavigationSystem.h"
#include "Navigation/PathFollowingComponent.h"
#include "StateTree.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLEnemyBehaviour, Log, All);

namespace DLEnemyBehaviourPrivate
{
	/** A failed nav request is not retried for this long (straight steering meanwhile). */
	static constexpr double NavRetry_s = 2.0;
	/** Straight steering gives up after this long without reaching the goal (the next think re-issues it). */
	static constexpr double SteerSlice_s = 2.5;

	bool RandomPointNear(const UWorld* World, const FVector& Origin, float RadiusCm, FVector& Out)
	{
		const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
		FNavLocation Loc;
		if (Nav && Nav->GetRandomReachablePointInRadius(Origin, RadiusCm, Loc))
		{
			Out = Loc.Location;
			return true;
		}
		// No navmesh: a random point on the ground ring (the steering walks there in a straight line).
		const float Angle = FMath::FRandRange(0.f, 2.f * PI);
		const float Dist = FMath::FRandRange(RadiusCm * 0.3f, RadiusCm);
		Out = Origin + FVector(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist, 0.f);
		return true;
	}

	/** Stunned, frozen, rooted... (pack status effects): no AI movement. Stops what is running. */
	bool HaltIfControlled(APawn* Pawn, AAIController* AIC, FDLEnemySteer& Steer, bool* bOutHard = nullptr)
	{
		const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
		const bool bHard = DLAbilityTags::HasHardControl(ASC);
		if (bOutHard) { *bOutHard = bHard; }
		if (bHard || DLAbilityTags::IsMovementControlled(ASC))
		{
			if (Steer.bDirect || (AIC && AIC->GetMoveStatus() != EPathFollowingStatus::Idle))
			{
				Steer.Reset();
				if (AIC) { AIC->StopMovement(); }
			}
			return true;
		}
		return false;
	}

	ADLEnemyCharacter* Attacker(APawn* Pawn)
	{
		ADLEnemyCharacter* E = Cast<ADLEnemyCharacter>(Pawn);
		return (E && E->IsBrainDriven()) ? E : nullptr;
	}
}

UDLEnemyBrainComponent* DLEnemyBehaviour::BrainOf(const APawn* Pawn)
{
	return Pawn ? Pawn->FindComponentByClass<UDLEnemyBrainComponent>() : nullptr;
}

// ---------------------------------------------------------------------------------------------
// Movement
// ---------------------------------------------------------------------------------------------

bool DLEnemyBehaviour::MoveToLocation(FDLEnemySteer& Steer, AAIController* AIC, APawn* Pawn, const FVector& Goal, float Accept, double Now, float SpeedScale)
{
	if (!AIC || !Pawn)
	{
		return false;
	}
	if (Now - Steer.NavFailedAt > DLEnemyBehaviourPrivate::NavRetry_s)
	{
		const EPathFollowingRequestResult::Type R = AIC->MoveToLocation(Goal, Accept, /*bStopOnOverlap*/ true, /*bUsePathfinding*/ true,
			/*bProjectDestinationToNavigation*/ true, /*bCanStrafe*/ true, /*FilterClass*/ nullptr, /*bAllowPartialPath*/ true);
		if (R != EPathFollowingRequestResult::Failed)
		{
			Steer.Reset();
			return true;
		}
		Steer.NavFailedAt = Now;
	}
	Steer.bDirect = true;
	Steer.Goal = Goal;
	Steer.GoalActor.Reset();
	Steer.Accept = FMath::Max(Accept, 50.f);
	Steer.SpeedScale = SpeedScale;
	Steer.Until = Now + DLEnemyBehaviourPrivate::SteerSlice_s;
	Steer.StuckSince = 0.0;
	return true;
}

bool DLEnemyBehaviour::MoveToActor(FDLEnemySteer& Steer, AAIController* AIC, APawn* Pawn, AActor* Goal, float Accept, double Now)
{
	if (!AIC || !Pawn || !Goal)
	{
		return false;
	}
	if (Now - Steer.NavFailedAt > DLEnemyBehaviourPrivate::NavRetry_s)
	{
		const EPathFollowingRequestResult::Type R = AIC->MoveToActor(Goal, Accept, /*bStopOnOverlap*/ true, /*bUsePathfinding*/ true,
			/*bCanStrafe*/ true, /*FilterClass*/ nullptr, /*bAllowPartialPath*/ true);
		if (R != EPathFollowingRequestResult::Failed)
		{
			Steer.Reset();
			return true;
		}
		Steer.NavFailedAt = Now;
	}
	Steer.bDirect = true;
	Steer.GoalActor = Goal;
	Steer.Goal = Goal->GetActorLocation();
	Steer.Accept = FMath::Max(Accept, 50.f);
	Steer.SpeedScale = 1.f;
	Steer.Until = Now + DLEnemyBehaviourPrivate::SteerSlice_s;
	Steer.StuckSince = 0.0;
	return true;
}

void DLEnemyBehaviour::StopMove(FDLEnemySteer& Steer, AAIController* AIC)
{
	Steer.Reset();
	if (AIC)
	{
		AIC->StopMovement();
	}
}

bool DLEnemyBehaviour::IsMoving(const FDLEnemySteer& Steer, const AAIController* AIC)
{
	return Steer.bDirect || (AIC && AIC->GetMoveStatus() != EPathFollowingStatus::Idle);
}

void DLEnemyBehaviour::TickSteer(FDLEnemySteer& Steer, APawn* Pawn, double Now)
{
	if (!Steer.bDirect || !Pawn)
	{
		return;
	}
	if (AActor* GoalActor = Steer.GoalActor.Get())
	{
		Steer.Goal = GoalActor->GetActorLocation();
	}
	const FVector Here = Pawn->GetActorLocation();
	const FVector Delta = Steer.Goal - Here;
	if (Delta.Size2D() <= Steer.Accept || Now > Steer.Until)
	{
		Steer.bDirect = false;   // arrived, or this slice is over: the next think decides again
		return;
	}
	// Blocked against a wall for a second: drop it (no navmesh means no way around; the think picks something else).
	if (FVector::DistSquared2D(Here, Steer.LastPos) < FMath::Square(2.f))
	{
		if (Steer.StuckSince <= 0.0) { Steer.StuckSince = Now; }
		else if (Now - Steer.StuckSince > 1.0) { Steer.bDirect = false; Steer.StuckSince = 0.0; return; }
	}
	else
	{
		Steer.StuckSince = 0.0;
	}
	Steer.LastPos = Here;
	Pawn->AddMovementInput(Delta.GetSafeNormal2D(), Steer.SpeedScale);
}

// ---------------------------------------------------------------------------------------------
// Idle
// ---------------------------------------------------------------------------------------------

void DLEnemyBehaviour::EnterIdle(APawn* Pawn, AAIController* AIC, FDLEnemyIdleMem& Mem, FDLEnemySteer& Steer, double Now)
{
	Mem.NextThink = 0.0;
	Mem.PauseUntil = Now + FMath::FRandRange(0.5f, 2.f);
	Mem.NextLook = Now + FMath::FRandRange(2.f, 5.f);
	Steer.Reset();
	if (AIC)
	{
		AIC->ClearFocus(EAIFocusPriority::Gameplay);
	}
}

EDLEnemyStep DLEnemyBehaviour::TickIdle(APawn* Pawn, AAIController* AIC, const FDLEnemyIdleParams& Params, FDLEnemyIdleMem& Mem, FDLEnemySteer& Steer, double Now)
{
	if (Pawn && DLEnemyBehaviourPrivate::HaltIfControlled(Pawn, AIC, Steer))
	{
		return EDLEnemyStep::Running;
	}
	TickSteer(Steer, Pawn, Now);
	if (Now < Mem.NextThink)
	{
		return EDLEnemyStep::Running;
	}
	Mem.NextThink = Now + 0.5;

	UDLEnemyBrainComponent* Brain = BrainOf(Pawn);
	if (!Pawn || !AIC || !Brain)
	{
		return EDLEnemyStep::Running;
	}
	const FVector Home = Brain->GetHomeLocation();
	const FVector MyLoc = Pawn->GetActorLocation();
	ADLEnemySpawner* Spawner = Brain->GetSpawner();
	EDLIdleMode Mode = Brain->GetIdleMode();

	// Pack: the leader wanders, the others keep a loose ring around it.
	if (Mode == EDLIdleMode::Pack && Spawner)
	{
		APawn* Leader = Spawner->GetPackLeader();
		if (Leader && Leader != Pawn)
		{
			const int32 Index = FMath::Max(1, Spawner->GetPackIndex(Pawn));
			const float Angle = Index * 2.39996f;   // golden angle: even spacing for any pack size
			const float R = Params.PackSpacing_m * 100.f * (1.f + 0.35f * (Index / 4));
			const FVector Slot = Leader->GetActorLocation() + FVector(FMath::Cos(Angle) * R, FMath::Sin(Angle) * R, 0.f);
			if (FVector::DistSquared2D(MyLoc, Slot) > FMath::Square(150.f))
			{
				MoveToLocation(Steer, AIC, Pawn, Slot, 80.f, Now);
			}
			return EDLEnemyStep::Running;
		}
		Mode = EDLIdleMode::Wander;
	}

	switch (Mode)
	{
	case EDLIdleMode::Patrol:
		if (Spawner && Spawner->PatrolPoints.Num() > 0)
		{
			if (IsMoving(Steer, AIC) || Now < Mem.PauseUntil)
			{
				break;
			}
			const FVector Target = Spawner->GetPatrolPoint(Mem.PatrolIndex);
			if (FVector::DistSquared2D(MyLoc, Target) < FMath::Square(200.f))
			{
				// Arrived: pause, then pick the next point (loop or ping-pong).
				Mem.PauseUntil = Now + Spawner->PatrolPause_s;
				const int32 Num = Spawner->PatrolPoints.Num();
				if (Spawner->bPatrolLoop)
				{
					Mem.PatrolIndex = (Mem.PatrolIndex + 1) % Num;
				}
				else
				{
					if (Mem.PatrolIndex + Mem.PatrolDir >= Num || Mem.PatrolIndex + Mem.PatrolDir < 0) { Mem.PatrolDir = -Mem.PatrolDir; }
					Mem.PatrolIndex = FMath::Clamp(Mem.PatrolIndex + Mem.PatrolDir, 0, Num - 1);
				}
			}
			else
			{
				MoveToLocation(Steer, AIC, Pawn, Target, 100.f, Now);
			}
			break;
		}
		[[fallthrough]];
	case EDLIdleMode::Wander:
		if (!IsMoving(Steer, AIC) && Now >= Mem.PauseUntil)
		{
			FVector Dest;
			if (DLEnemyBehaviourPrivate::RandomPointNear(Pawn->GetWorld(), Home, FMath::Max(Brain->GetSpawnInit().WanderRadius_m, 3.f) * 100.f, Dest))
			{
				MoveToLocation(Steer, AIC, Pawn, Dest, 80.f, Now);
			}
			Mem.PauseUntil = Now + FMath::FRandRange(Params.WanderPauseMin_s, Params.WanderPauseMax_s);
		}
		break;

	case EDLIdleMode::Guard:
	case EDLIdleMode::Ambush:
	default:
		if (!IsMoving(Steer, AIC) && FVector::DistSquared2D(MyLoc, Home) > FMath::Square(250.f))
		{
			MoveToLocation(Steer, AIC, Pawn, Home, 80.f, Now);
		}
		else if (Mode == EDLIdleMode::Guard && !Brain->IsHidden() && !IsMoving(Steer, AIC) && Now >= Mem.NextLook)
		{
			// A guard looks around its post; the vision cone sweeps with the body (Whitie: forward cone aggro).
			const float Yaw = Brain->GetSpawnInit().HomeRotation.Yaw + FMath::FRandRange(-75.f, 75.f);
			AIC->SetFocalPoint(MyLoc + FRotator(0.f, Yaw, 0.f).Vector() * 500.f, EAIFocusPriority::Gameplay);
			Mem.NextLook = Now + FMath::FRandRange(3.f, 7.f);
		}
		break;
	}
	return EDLEnemyStep::Running;
}

void DLEnemyBehaviour::ExitIdle(AAIController* AIC, FDLEnemySteer& Steer)
{
	StopMove(Steer, AIC);
	if (AIC)
	{
		AIC->ClearFocus(EAIFocusPriority::Gameplay);
	}
}

// ---------------------------------------------------------------------------------------------
// Alert
// ---------------------------------------------------------------------------------------------

void DLEnemyBehaviour::EnterAlert(APawn* Pawn, AAIController* AIC, FDLEnemySteer& Steer)
{
	if (UDLEnemyBrainComponent* Brain = BrainOf(Pawn); Brain && AIC)
	{
		StopMove(Steer, AIC);
		if (AActor* Target = Brain->GetCurrentTarget())
		{
			AIC->SetFocus(Target, EAIFocusPriority::Gameplay);
		}
	}
}

EDLEnemyStep DLEnemyBehaviour::TickAlert(APawn* Pawn)
{
	const UDLEnemyBrainComponent* Brain = BrainOf(Pawn);
	return (!Brain || Brain->GetAIState() != EDLEnemyAIState::Alert) ? EDLEnemyStep::Succeeded : EDLEnemyStep::Running;
}

// ---------------------------------------------------------------------------------------------
// Fight
// ---------------------------------------------------------------------------------------------

void DLEnemyBehaviour::EnterFight(FDLEnemyFightMem& Mem)
{
	Mem.NextThink = 0.0;
	Mem.CurrentAbility = NAME_None;
	Mem.bNativeAttack = false;
	Mem.bNativeAttackUsedToken = false;
	Mem.MovingTo.Reset();
	Mem.OrbitSign = FMath::RandBool() ? 1.f : -1.f;
}

EDLEnemyStep DLEnemyBehaviour::TickFight(APawn* Pawn, AAIController* AIC, const FDLEnemyFightParams& Params, FDLEnemyFightMem& Mem, FDLEnemySteer& Steer, double Now)
{
	UDLEnemyBrainComponent* Brain = BrainOf(Pawn);
	if (!Pawn || !AIC || !Brain)
	{
		return EDLEnemyStep::Failed;
	}
	if (Brain->GetAIState() != EDLEnemyAIState::Combat)
	{
		return EDLEnemyStep::Succeeded;   // evade / death transitions take over
	}
	bool bHardControlled = false;
	const bool bRooted = DLEnemyBehaviourPrivate::HaltIfControlled(Pawn, AIC, Steer, &bHardControlled);
	if (bHardControlled)
	{
		return EDLEnemyStep::Running;   // stunned / frozen: nothing until it wears off
	}
	if (!bRooted)
	{
		TickSteer(Steer, Pawn, Now);
	}

	const FDLEnemyArchetypeRow& Arch = Brain->GetArchetype();
	UDLEnemyDirectorSubsystem* Director = UDLEnemyDirectorSubsystem::Get(Pawn);
	ADLEnemyCharacter* Native = DLEnemyBehaviourPrivate::Attacker(Pawn);

	// Let a running attack finish (GA: its montage, telegraph and recovery; native: windup + recover on the pawn).
	if (!Mem.CurrentAbility.IsNone() || Mem.bNativeAttack)
	{
		bool bBusy = false;
		bool bUsedToken = false;
		if (!Mem.CurrentAbility.IsNone())
		{
			bBusy = Brain->IsAbilityActive(Mem.CurrentAbility);
			const FDLEnemyAbilityRow* Row = Brain->FindAbilityRow(Mem.CurrentAbility);
			bUsedToken = Arch.UsesAttackTokens && Row && Row->NeedsToken;
		}
		else
		{
			bBusy = Native && Native->IsBrainAttackBusy();
			bUsedToken = Mem.bNativeAttackUsedToken;
		}
		if (bBusy)
		{
			return EDLEnemyStep::Running;
		}
		if (bUsedToken)
		{
			// Pack rule: give the token back so a pack mate gets the next swing.
			if (Director) { Director->ReleaseAttackToken(Brain); }
			Mem.TokenRestUntil = Now + FMath::FRandRange(Params.TokenRestMin_s, Params.TokenRestMax_s);
			Mem.TokenSince = 0.0;
		}
		Mem.CurrentAbility = NAME_None;
		Mem.bNativeAttack = false;
		Mem.bNativeAttackUsedToken = false;
		Brain->ClearCurrentAbility();
	}

	if (Now < Mem.NextThink)
	{
		return EDLEnemyStep::Running;
	}
	Mem.NextThink = Now + Params.ThinkInterval_s;

	AActor* Target = Brain->GetCurrentTarget();
	if (!Target)
	{
		return EDLEnemyStep::Running;   // the brain will pick a new one or evade
	}
	AIC->SetFocus(Target, EAIFocusPriority::Gameplay);

	const FVector MyLoc = Pawn->GetActorLocation();
	const FVector TargetLoc = Target->GetActorLocation();
	const float Dist_m = FVector::Dist2D(MyLoc, TargetLoc) / 100.f;
	const FVector Away = (MyLoc - TargetLoc).GetSafeNormal2D();

	// Where this enemy likes to stand: the archetype row, stretched to what the pawn can actually reach.
	float PreferredRange_m = FMath::Max(Arch.PreferredRange_m, 1.f);
	if (Native)
	{
		const float Basic_m = Native->GetBasicAttackRange_m();
		PreferredRange_m = Native->IsRangedAttacker() ? FMath::Max(PreferredRange_m, Basic_m * 0.85f) : FMath::Min(PreferredRange_m, Basic_m * 0.9f);
	}
	const bool bKeepsDistance = Arch.Archetype == EDLBehaviourArchetype::Ranged || Arch.Archetype == EDLBehaviourArchetype::Caster
		|| Arch.Archetype == EDLBehaviourArchetype::Summoner || (Native && Native->IsRangedAttacker());

	// Flee at low HP (rats, goblins, skirmishers): run to a point away from the target.
	if (!bRooted && Arch.FleeHPFrac > 0.f && Brain->GetHealthFraction() < Arch.FleeHPFrac)
	{
		if (Now >= Mem.NextFleeMove)
		{
			MoveToLocation(Steer, AIC, Pawn, MyLoc + Away * 1200.f, 100.f, Now);
			Mem.NextFleeMove = Now + 2.0;
			Mem.MovingTo.Reset();
		}
		return EDLEnemyStep::Running;
	}

	// 1) Attack if something is ready and in range: a granted GA first, then the native swing / shot / slam.
	{
		FName GAAbility = Brain->PickAbility(Dist_m);
		const FDLEnemyAbilityRow* Row = GAAbility.IsNone() ? nullptr : Brain->FindAbilityRow(GAAbility);
		FName NativeAbility;
		const FDLEnemyAbilityRow* NativeRow = nullptr;
		bool bNativeBasic = false;
		if (GAAbility.IsNone() && Native)
		{
			NativeAbility = Brain->PickNativeAbility(Dist_m, Native->GetBasicAttackRange_m(), Native->IsRangedAttacker(), !bRooted);
			NativeRow = NativeAbility.IsNone() ? nullptr : Brain->FindAbilityRow(NativeAbility);
			bNativeBasic = !NativeRow && Dist_m <= Native->GetBasicAttackRange_m();
		}
		const FDLEnemyAbilityRow* UseRow = Row ? Row : NativeRow;
		if (!GAAbility.IsNone() || NativeRow || bNativeBasic)
		{
			const bool bRanged = UseRow ? (UseRow->Kind == EDLEnemyAbilityKind::Ranged) : (Native && Native->IsRangedAttacker());
			const bool bNeedsToken = Arch.UsesAttackTokens && (UseRow ? UseRow->NeedsToken : true);
			const bool bHasToken = !bNeedsToken || (Now >= Mem.TokenRestUntil && Director && Director->RequestAttackToken(Brain, Target, bRanged));
			if (bHasToken)
			{
				if (!GAAbility.IsNone())
				{
					StopMove(Steer, AIC);
					Mem.MovingTo.Reset();
					if (Brain->TryActivateAbility(GAAbility))
					{
						Mem.CurrentAbility = GAAbility;
						return EDLEnemyStep::Running;
					}
				}
				else
				{
					const EDLEnemyAbilityKind Kind = NativeRow ? NativeRow->Kind : (Native->IsRangedAttacker() ? EDLEnemyAbilityKind::Ranged : EDLEnemyAbilityKind::Melee);
					const float Mult = NativeRow ? FMath::Max(NativeRow->DamageMult, 0.f) : 1.f;   // v2: utility rows may deal 0
					const float Telegraph = NativeRow ? NativeRow->Telegraph_s : 0.f;
					StopMove(Steer, AIC);
					Mem.MovingTo.Reset();
					if (Native->BrainStartAttack(Target, Kind, Mult, Telegraph, NativeAbility))
					{
						Brain->NoteNativeAbilityUsed(NativeAbility);   // cooldown + current ability (None for the basic attack)
						Mem.bNativeAttack = true;
						Mem.bNativeAttackUsedToken = bNeedsToken;
						return EDLEnemyStep::Running;
					}
				}
				if (bNeedsToken && Director) { Director->ReleaseAttackToken(Brain); }
			}
		}
	}

	if (bRooted)
	{
		return EDLEnemyStep::Running;   // rooted: may still attack what is in reach, but does not move
	}

	// 2) Ranged and casters keep their distance: back off when the player closes in.
	if (bKeepsDistance && Dist_m < PreferredRange_m * 0.5f)
	{
		if (Now >= Mem.NextFleeMove)
		{
			MoveToLocation(Steer, AIC, Pawn, TargetLoc + Away * PreferredRange_m * 100.f, 150.f, Now);
			Mem.NextFleeMove = Now + 1.5;
			Mem.MovingTo.Reset();
		}
		return EDLEnemyStep::Running;
	}

	// 3) Token users near the target reserve a token before they close in (2 melee per player). A free token = go in and
	//    swing; none free = circle at OrbitRadius and wait for a turn (pack behaviour, readable fights). A token held for
	//    TokenHoldMax_s without a swing (target out of reach) is given back so a pack mate can try.
	bool bHoldsToken = Director && Director->HasAttackToken(Brain);
	if (bHoldsToken && Mem.TokenSince > 0.0 && Now - Mem.TokenSince > Params.TokenHoldMax_s)
	{
		Director->ReleaseAttackToken(Brain);
		Mem.TokenRestUntil = Now + FMath::FRandRange(Params.TokenRestMin_s, Params.TokenRestMax_s);
		Mem.TokenSince = 0.0;
		bHoldsToken = false;
	}
	const bool bTokenUser = Arch.UsesAttackTokens && Director && !bKeepsDistance;
	if (bTokenUser && !bHoldsToken && Dist_m <= Arch.OrbitRadius_m + 3.f && Now >= Mem.TokenRestUntil
		&& Director->RequestAttackToken(Brain, Target, false))
	{
		bHoldsToken = true;
		Mem.TokenSince = Now;
	}
	if (!bHoldsToken) { Mem.TokenSince = 0.0; }
	const bool bWaitsForToken = bTokenUser && !bHoldsToken;
	if (bWaitsForToken && Dist_m <= Arch.OrbitRadius_m + 3.f)
	{
		if (Now >= Mem.NextOrbitMove || !IsMoving(Steer, AIC))
		{
			const float StepDeg = FMath::FRandRange(25.f, 45.f) * Mem.OrbitSign;
			const FVector Dir = Away.RotateAngleAxis(StepDeg, FVector::UpVector);
			MoveToLocation(Steer, AIC, Pawn, TargetLoc + Dir * Arch.OrbitRadius_m * 100.f, 80.f, Now);
			Mem.NextOrbitMove = Now + FMath::FRandRange(0.8f, 1.6f);
			Mem.MovingTo.Reset();
			if (FMath::FRand() < 0.2f) { Mem.OrbitSign = -Mem.OrbitSign; }
		}
		return EDLEnemyStep::Running;
	}

	// 4) Close in to preferred range (the path follows the target as it moves).
	if (Dist_m > PreferredRange_m * 0.9f && (Mem.MovingTo.Get() != Target || !IsMoving(Steer, AIC)))
	{
		const float Accept = FMath::Max(PreferredRange_m * 100.f * 0.8f, 60.f);
		MoveToActor(Steer, AIC, Pawn, Target, Accept, Now);
		Mem.MovingTo = Target;
	}
	return EDLEnemyStep::Running;
}

void DLEnemyBehaviour::ExitFight(APawn* Pawn, AAIController* AIC, FDLEnemyFightMem& Mem, FDLEnemySteer& Steer)
{
	if (AIC)
	{
		AIC->ClearFocus(EAIFocusPriority::Gameplay);
	}
	StopMove(Steer, AIC);
	if (UDLEnemyBrainComponent* Brain = BrainOf(Pawn))
	{
		if (UDLEnemyDirectorSubsystem* D = UDLEnemyDirectorSubsystem::Get(Pawn)) { D->ReleaseAttackToken(Brain); }
		Brain->ClearCurrentAbility();
	}
	Mem.CurrentAbility = NAME_None;
	Mem.bNativeAttack = false;
	Mem.bNativeAttackUsedToken = false;
	Mem.MovingTo.Reset();
}

// ---------------------------------------------------------------------------------------------
// Return home
// ---------------------------------------------------------------------------------------------

void DLEnemyBehaviour::EnterReturn(AAIController* AIC, FDLEnemyReturnMem& Mem, FDLEnemySteer& Steer, double Now)
{
	Mem.StartTime = Now;
	Mem.NextRepath = 0.0;
	Steer.Reset();
	if (AIC)
	{
		AIC->ClearFocus(EAIFocusPriority::Gameplay);
	}
}

EDLEnemyStep DLEnemyBehaviour::TickReturn(APawn* Pawn, AAIController* AIC, const FDLEnemyReturnParams& Params, FDLEnemyReturnMem& Mem, FDLEnemySteer& Steer, double Now)
{
	UDLEnemyBrainComponent* Brain = BrainOf(Pawn);
	if (!Pawn || !AIC || !Brain)
	{
		return EDLEnemyStep::Failed;
	}
	if (Brain->GetAIState() != EDLEnemyAIState::Evading)
	{
		return EDLEnemyStep::Succeeded;
	}
	if (!DLEnemyBehaviourPrivate::HaltIfControlled(Pawn, AIC, Steer))
	{
		TickSteer(Steer, Pawn, Now);
	}
	const FVector Home = Brain->GetHomeLocation();
	if (FVector::DistSquared2D(Pawn->GetActorLocation(), Home) < FMath::Square(200.f))
	{
		StopMove(Steer, AIC);
		Brain->FinishEvade();
		return EDLEnemyStep::Succeeded;
	}
	if (Now - Mem.StartTime > Params.Timeout_s)
	{
		StopMove(Steer, AIC);
		Pawn->TeleportTo(Home, Brain->GetSpawnInit().HomeRotation);   // stuck, or no way back without a navmesh
		Brain->FinishEvade();
		return EDLEnemyStep::Succeeded;
	}
	if (Now >= Mem.NextRepath && !IsMoving(Steer, AIC))
	{
		MoveToLocation(Steer, AIC, Pawn, Home, 100.f, Now);
		Mem.NextRepath = Now + 1.0;
	}
	return EDLEnemyStep::Running;
}

// ---------------------------------------------------------------------------------------------
// Hold
// ---------------------------------------------------------------------------------------------

void DLEnemyBehaviour::EnterHold(AAIController* AIC, FDLEnemySteer& Steer)
{
	StopMove(Steer, AIC);
	if (AIC)
	{
		AIC->ClearFocus(EAIFocusPriority::Gameplay);
	}
}

// ---------------------------------------------------------------------------------------------
// Pure rules
// ---------------------------------------------------------------------------------------------

bool DLEnemyBehaviour::InCone(const FVector& Forward, const FVector& ToTarget, float HalfAngleDeg)
{
	if (HalfAngleDeg >= 180.f)
	{
		return true;
	}
	const FVector F = Forward.GetSafeNormal2D();
	const FVector T = ToTarget.GetSafeNormal2D();
	if (T.IsNearlyZero())
	{
		return true;   // standing on it
	}
	return FVector::DotProduct(F, T) >= FMath::Cos(FMath::DegreesToRadians(HalfAngleDeg));
}

bool DLEnemyBehaviour::AssistCanSee(const FDLEnemyAggroProfileRow& P, const FVector& HelperLoc, const FVector& HelperForward,
	const FVector& CallerLoc, bool bSameSpawner, bool bNeedsCone)
{
	const double DistSq = FVector::DistSquared(HelperLoc, CallerLoc);
	if (P.AssistRadius_m <= 0.f || DistSq > FMath::Square(P.AssistRadius_m * 100.0))
	{
		return false;
	}
	if (!bNeedsCone || bSameSpawner || P.Omni)
	{
		return true;
	}
	if (P.CloseSense_m > 0.f && DistSq <= FMath::Square(P.CloseSense_m * 100.0))
	{
		return true;
	}
	return InCone(HelperForward, CallerLoc - HelperLoc, P.ConeHalfAngle_deg);
}

// ---------------------------------------------------------------------------------------------
// Assets
// ---------------------------------------------------------------------------------------------

UStateTree* DLEnemyBehaviour::LoadTreeIfExists(const TSoftObjectPtr<UStateTree>& Tree)
{
	if (Tree.IsNull())
	{
		return nullptr;
	}
	if (UStateTree* Loaded = Tree.Get())
	{
		return Loaded;
	}
	// One check per path per session: a missing tree must not cost a failed load (and a warning) on every spawn.
	static TMap<FSoftObjectPath, bool> Known;
	const FSoftObjectPath Path = Tree.ToSoftObjectPath();
	bool* bExists = Known.Find(Path);
	if (!bExists)
	{
		const bool bFound = FPackageName::DoesPackageExist(Path.GetLongPackageName());
		bExists = &Known.Add(Path, bFound);
		if (!bFound)
		{
			UE_LOG(LogDLEnemyBehaviour, Log, TEXT("StateTree %s does not exist: enemies use the native C++ driver (same behaviour, no asset needed)."), *Path.ToString());
		}
	}
	return *bExists ? Tree.LoadSynchronous() : nullptr;
}

UStateTree* DLEnemyBehaviour::ResolveTree(const FDLEnemyArchetypeRow* Arch, EDLBehaviourArchetype Kind)
{
	if (Arch && !Arch->StateTree.IsNull())
	{
		if (UStateTree* Tree = LoadTreeIfExists(Arch->StateTree))
		{
			return Tree;
		}
	}
	if (const TSoftObjectPtr<UStateTree>* Def = UDLEnemyAISettings::Get()->DefaultStateTrees.Find(Kind))
	{
		return LoadTreeIfExists(*Def);
	}
	return nullptr;
}
