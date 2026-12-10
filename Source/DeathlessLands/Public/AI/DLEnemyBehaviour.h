// DeathlessLands (enemy_ai_fix, R6) - the HOW of enemy behaviour, shared by the StateTree nodes and the native C++ driver.
//
// The brain (UDLEnemyBrainComponent) decides WHO to fight and WHEN (cone / 360 aggro, assist, leash, passive). These
// functions decide HOW: idle (guard / wander / pack / patrol / ambush), the "!" alert beat, the fight (tokens, orbit,
// kite, flee, attacks) and the run home after a leash. Two drivers call them:
//   - the DL Enemy StateTree tasks, when a StateTree asset exists for the archetype (optional), and
//   - ADLEnemyAIController's native mode, when no tree loads (the default: no StateTree assets are needed).
//
// Movement uses the navmesh when there is one and falls back to straight steering (AddMovementInput) when a path
// request fails, so enemies still chase on maps without a built navmesh (the big map has none yet).
//
// Attacks: a granted GAS ability first (DT_EnemyAbilities row with AbilityClass or Settings.FallbackAbilities). With
// none, a pawn that implements the basic attacker hooks (ADLEnemyCharacter) plays the row natively (Melee / Ranged /
// AoE / Charge rows, with their DamageMult and Telegraph_s) or its own basic swing / shot / boss slam.
#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPtr.h"
#include "AI/DLEnemyAITypes.h"

class AActor;
class APawn;
class AAIController;
class UStateTree;
class UDLEnemyBrainComponent;

/** Straight-line steering used when the navmesh has no path (no navmesh built, off-mesh spot, Breach room not baked). */
struct DEATHLESSLANDS_API FDLEnemySteer
{
	bool bDirect = false;
	FVector Goal = FVector::ZeroVector;
	TWeakObjectPtr<AActor> GoalActor;
	float Accept = 100.f;
	float SpeedScale = 1.f;
	double Until = 0.0;
	/** Last time a nav path request failed here; while recent, skip the nav request and steer straight away. */
	double NavFailedAt = -1000.0;
	FVector LastPos = FVector::ZeroVector;
	double StuckSince = 0.0;

	void Reset() { bDirect = false; GoalActor.Reset(); StuckSince = 0.0; }
};

struct DEATHLESSLANDS_API FDLEnemyIdleParams
{
	float WanderPauseMin_s = 3.f;
	float WanderPauseMax_s = 9.f;
	float PackSpacing_m = 3.f;
};

struct DEATHLESSLANDS_API FDLEnemyIdleMem
{
	double NextThink = 0.0;
	double PauseUntil = 0.0;
	double NextLook = 0.0;
	int32 PatrolIndex = 0;
	int32 PatrolDir = 1;
};

struct DEATHLESSLANDS_API FDLEnemyFightParams
{
	/** Decision rate. Movement runs every frame; only choices are throttled. */
	float ThinkInterval_s = 0.15f;
	/** After an attack, a token user gives the token back and waits this long (others get their turn). */
	float TokenRestMin_s = 0.6f;
	float TokenRestMax_s = 1.6f;
	/** A reserved token is given back after this long without a swing (target unreachable). */
	float TokenHoldMax_s = 6.f;
};

struct DEATHLESSLANDS_API FDLEnemyFightMem
{
	double NextThink = 0.0;
	double TokenRestUntil = 0.0;
	double NextOrbitMove = 0.0;
	double NextFleeMove = 0.0;
	/** When the current attack token was reserved (0 = none held). */
	double TokenSince = 0.0;
	/** GAS ability running (its GA owns montage, telegraph and recovery). */
	FName CurrentAbility;
	/** A native attack (prototype swing / shot / slam) is running on the pawn. */
	bool bNativeAttack = false;
	bool bNativeAttackUsedToken = false;
	TWeakObjectPtr<AActor> MovingTo;
	float OrbitSign = 1.f;
};

struct DEATHLESSLANDS_API FDLEnemyReturnParams
{
	/** Stuck or no path for this long: teleport home. */
	float Timeout_s = 20.f;
};

struct DEATHLESSLANDS_API FDLEnemyReturnMem
{
	double StartTime = 0.0;
	double NextRepath = 0.0;
};

/** Result of one behaviour tick (maps 1:1 to EStateTreeRunStatus in the StateTree nodes). */
enum class EDLEnemyStep : uint8
{
	Running,
	Succeeded,
	Failed
};

namespace DLEnemyBehaviour
{
	DEATHLESSLANDS_API UDLEnemyBrainComponent* BrainOf(const APawn* Pawn);

	// ---- Movement with navmesh, straight-steer fallback ----------------------------------------
	/** Starts a move. Returns false only when neither a path nor steering is possible (no pawn / controller). */
	DEATHLESSLANDS_API bool MoveToLocation(FDLEnemySteer& Steer, AAIController* AIC, APawn* Pawn, const FVector& Goal, float Accept, double Now, float SpeedScale = 1.f);
	DEATHLESSLANDS_API bool MoveToActor(FDLEnemySteer& Steer, AAIController* AIC, APawn* Pawn, AActor* Goal, float Accept, double Now);
	DEATHLESSLANDS_API void StopMove(FDLEnemySteer& Steer, AAIController* AIC);
	DEATHLESSLANDS_API bool IsMoving(const FDLEnemySteer& Steer, const AAIController* AIC);
	/** Call every frame: applies the straight steering input while it is active. */
	DEATHLESSLANDS_API void TickSteer(FDLEnemySteer& Steer, APawn* Pawn, double Now);

	// ---- States ----------------------------------------------------------------------------------
	DEATHLESSLANDS_API void EnterIdle(APawn* Pawn, AAIController* AIC, FDLEnemyIdleMem& Mem, FDLEnemySteer& Steer, double Now);
	DEATHLESSLANDS_API EDLEnemyStep TickIdle(APawn* Pawn, AAIController* AIC, const FDLEnemyIdleParams& Params, FDLEnemyIdleMem& Mem, FDLEnemySteer& Steer, double Now);
	DEATHLESSLANDS_API void ExitIdle(AAIController* AIC, FDLEnemySteer& Steer);

	DEATHLESSLANDS_API void EnterAlert(APawn* Pawn, AAIController* AIC, FDLEnemySteer& Steer);
	DEATHLESSLANDS_API EDLEnemyStep TickAlert(APawn* Pawn);

	DEATHLESSLANDS_API void EnterFight(FDLEnemyFightMem& Mem);
	DEATHLESSLANDS_API EDLEnemyStep TickFight(APawn* Pawn, AAIController* AIC, const FDLEnemyFightParams& Params, FDLEnemyFightMem& Mem, FDLEnemySteer& Steer, double Now);
	DEATHLESSLANDS_API void ExitFight(APawn* Pawn, AAIController* AIC, FDLEnemyFightMem& Mem, FDLEnemySteer& Steer);

	DEATHLESSLANDS_API void EnterReturn(AAIController* AIC, FDLEnemyReturnMem& Mem, FDLEnemySteer& Steer, double Now);
	DEATHLESSLANDS_API EDLEnemyStep TickReturn(APawn* Pawn, AAIController* AIC, const FDLEnemyReturnParams& Params, FDLEnemyReturnMem& Mem, FDLEnemySteer& Steer, double Now);

	DEATHLESSLANDS_API void EnterHold(AAIController* AIC, FDLEnemySteer& Steer);

	// ---- Pure rules (unit tested in DLEnemyAITests.cpp) --------------------------------------------
	/** 2D vision cone test. HalfAngleDeg >= 180 = all round. */
	DEATHLESSLANDS_API bool InCone(const FVector& Forward, const FVector& ToTarget, float HalfAngleDeg);
	/** Whitie's assist rule without the line of sight: the helper is within AssistRadius of the fighting ally and SEES it
	 *  (ally inside the helper's cone, 360 vision, or closer than CloseSense). Pack mates of one spawner skip the cone. */
	DEATHLESSLANDS_API bool AssistCanSee(const FDLEnemyAggroProfileRow& HelperProfile, const FVector& HelperLoc, const FVector& HelperForward,
		const FVector& CallerLoc, bool bSameSpawner, bool bNeedsCone);

	// ---- Assets -----------------------------------------------------------------------------------
	/** Loads a StateTree only when its package exists. A missing asset is logged once per path (no load warnings on every
	 *  spawn) and returns nullptr, so the caller runs the native driver instead. */
	DEATHLESSLANDS_API UStateTree* LoadTreeIfExists(const TSoftObjectPtr<UStateTree>& Tree);
	/** The tree an enemy should run: archetype row, then Settings.DefaultStateTrees[Archetype]. nullptr = native driver. */
	DEATHLESSLANDS_API UStateTree* ResolveTree(const FDLEnemyArchetypeRow* Arch, EDLBehaviourArchetype Kind);
}
