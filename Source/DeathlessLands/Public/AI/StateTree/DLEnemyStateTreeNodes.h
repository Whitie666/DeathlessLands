// StateTree nodes for enemies (schema: StateTree AI Component). See code/enemy-ai/STATETREE_SPEC.md for the tree layout.
// The brain decides WHO to fight and WHEN (aggro, assist, leash). These nodes decide HOW (move, circle, attack, go home).
// enemy_ai_fix: the HOW lives in AI/DLEnemyBehaviour.h and is shared with the native C++ driver, so a StateTree asset is
// optional. These nodes are thin wrappers for anyone who wants to author trees later (bosses with phase states).
#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "StateTreeConditionBase.h"
#include "AI/DLEnemyAITypes.h"
#include "AI/DLEnemyBehaviour.h"
#include "DLEnemyStateTreeNodes.generated.h"

class AAIController;
class APawn;

// ---------------------------------------------------------------------------------------------
// Condition: brain state
// ---------------------------------------------------------------------------------------------

USTRUCT()
struct DEATHLESSLANDS_API FDLSTC_EnemyStateInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<APawn> Actor;
};

/** True when the enemy brain is in State (Idle, Alert, Combat, Evading, Dead). */
USTRUCT(meta = (DisplayName = "DL Enemy State Is", Category = "DeathlessLands|Enemy"))
struct DEATHLESSLANDS_API FDLSTC_EnemyState : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FDLSTC_EnemyStateInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

	UPROPERTY(EditAnywhere, Category = "Parameter") EDLEnemyAIState State = EDLEnemyAIState::Combat;
	UPROPERTY(EditAnywhere, Category = "Parameter") bool bInvert = false;
};

// ---------------------------------------------------------------------------------------------
// Task: idle (guard / wander / pack follow / patrol / ambush)
// ---------------------------------------------------------------------------------------------

USTRUCT()
struct DEATHLESSLANDS_API FDLSTT_EnemyIdleInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<APawn> Actor;
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<AAIController> AIController;

	UPROPERTY(EditAnywhere, Category = "Parameter") float WanderPauseMin_s = 3.f;
	UPROPERTY(EditAnywhere, Category = "Parameter") float WanderPauseMax_s = 9.f;
	UPROPERTY(EditAnywhere, Category = "Parameter") float PackSpacing_m = 3.f;

	FDLEnemyIdleMem Mem;
	FDLEnemySteer Steer;
};

/** Runs forever. Leave it via transitions (Enemy.Event.Noticed / EnterCombat / Evade or the state condition). */
USTRUCT(meta = (DisplayName = "DL Enemy Idle", Category = "DeathlessLands|Enemy"))
struct DEATHLESSLANDS_API FDLSTT_EnemyIdle : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FDLSTT_EnemyIdleInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

// ---------------------------------------------------------------------------------------------
// Task: alert beat ("!" — turn to the player, play the notice montage in the pawn BP)
// ---------------------------------------------------------------------------------------------

USTRUCT()
struct DEATHLESSLANDS_API FDLSTT_EnemyAlertInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<APawn> Actor;
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<AAIController> AIController;

	FDLEnemySteer Steer;
};

/** Faces the target and holds until the brain flips to Combat. Succeeds then. */
USTRUCT(meta = (DisplayName = "DL Enemy Alert", Category = "DeathlessLands|Enemy"))
struct DEATHLESSLANDS_API FDLSTT_EnemyAlert : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FDLSTT_EnemyAlertInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

// ---------------------------------------------------------------------------------------------
// Task: fight (approach, take turns via attack tokens, circle, kite, flee, use abilities)
// ---------------------------------------------------------------------------------------------

USTRUCT()
struct DEATHLESSLANDS_API FDLSTT_EnemyFightInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<APawn> Actor;
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<AAIController> AIController;

	/** Decision rate. Movement and abilities run every frame; only choices are throttled. */
	UPROPERTY(EditAnywhere, Category = "Parameter") float ThinkInterval_s = 0.15f;
	/** After an attack, a token user gives the token back and waits this long (others get their turn). */
	UPROPERTY(EditAnywhere, Category = "Parameter") float TokenRestMin_s = 0.6f;
	UPROPERTY(EditAnywhere, Category = "Parameter") float TokenRestMax_s = 1.6f;
	/** A reserved attack token is given back after this long without a swing. */
	UPROPERTY(EditAnywhere, Category = "Parameter") float TokenHoldMax_s = 6.f;

	FDLEnemyFightMem Mem;
	FDLEnemySteer Steer;
};

USTRUCT(meta = (DisplayName = "DL Enemy Fight", Category = "DeathlessLands|Enemy"))
struct DEATHLESSLANDS_API FDLSTT_EnemyFight : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FDLSTT_EnemyFightInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

// ---------------------------------------------------------------------------------------------
// Task: return home after a leash (immune, fast), heal to full on arrival
// ---------------------------------------------------------------------------------------------

USTRUCT()
struct DEATHLESSLANDS_API FDLSTT_EnemyReturnHomeInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<APawn> Actor;
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<AAIController> AIController;

	/** Stuck or no path for this long: teleport home. */
	UPROPERTY(EditAnywhere, Category = "Parameter") float Timeout_s = 20.f;

	FDLEnemyReturnMem Mem;
	FDLEnemySteer Steer;
};

USTRUCT(meta = (DisplayName = "DL Enemy Return Home", Category = "DeathlessLands|Enemy"))
struct DEATHLESSLANDS_API FDLSTT_EnemyReturnHome : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FDLSTT_EnemyReturnHomeInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
};

// ---------------------------------------------------------------------------------------------
// Task: hold (dead, hidden ambusher). Stops movement and runs forever.
// ---------------------------------------------------------------------------------------------

USTRUCT()
struct DEATHLESSLANDS_API FDLSTT_EnemyHoldInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<AAIController> AIController;

	FDLEnemySteer Steer;
};

USTRUCT(meta = (DisplayName = "DL Enemy Hold", Category = "DeathlessLands|Enemy"))
struct DEATHLESSLANDS_API FDLSTT_EnemyHold : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FDLSTT_EnemyHoldInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
