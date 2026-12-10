// StateTree tasks for raiders (ST_Enemy_Raider = copy of ST_Enemy_Base from the enemy-ai pack):
//   Idle child     -> "DL Raid Advance"  (march with the boss / walk to the gate / smash buildings and defences)
//   Evading child  -> "DL Raid Resume"   (raiders never run home: drop the evade at once, keep HP as it was)
// Combat, Alert and Dead stay the enemy-ai tasks, so raiders fight players exactly like other enemies.
#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "DLRaidStateTreeTasks.generated.h"

class AAIController;
class APawn;

USTRUCT()
struct DEATHLESSLANDS_API FDLSTT_RaidAdvanceInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<APawn> Actor;
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<AAIController> AIController;
	UPROPERTY(EditAnywhere, Category = "Parameter") float ThinkInterval_s = 0.4f;

	double NextThink = 0.0;
	FVector LastGoal = FVector::ZeroVector;
};

USTRUCT(meta = (DisplayName = "DL Raid Advance", Category = "DeathlessLands|Raid"))
struct DEATHLESSLANDS_API FDLSTT_RaidAdvance : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FDLSTT_RaidAdvanceInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct DEATHLESSLANDS_API FDLSTT_RaidResumeInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Context") TObjectPtr<APawn> Actor;
};

USTRUCT(meta = (DisplayName = "DL Raid Resume", Category = "DeathlessLands|Raid"))
struct DEATHLESSLANDS_API FDLSTT_RaidResume : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FDLSTT_RaidResumeInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
