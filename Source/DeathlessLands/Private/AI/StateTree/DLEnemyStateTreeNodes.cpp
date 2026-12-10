#include "AI/StateTree/DLEnemyStateTreeNodes.h"

#include "AI/DLEnemyBrainComponent.h"
#include "AIController.h"
#include "StateTreeExecutionContext.h"

// enemy_ai_fix: every node forwards to AI/DLEnemyBehaviour (shared with the native C++ driver in ADLEnemyAIController).

namespace
{
	double NowOf(const FStateTreeExecutionContext& Context)
	{
		return Context.GetWorld() ? Context.GetWorld()->GetTimeSeconds() : 0.0;
	}

	EStateTreeRunStatus ToStatus(EDLEnemyStep Step)
	{
		switch (Step)
		{
		case EDLEnemyStep::Succeeded: return EStateTreeRunStatus::Succeeded;
		case EDLEnemyStep::Failed:    return EStateTreeRunStatus::Failed;
		default:                      return EStateTreeRunStatus::Running;
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Condition
// ---------------------------------------------------------------------------------------------

bool FDLSTC_EnemyState::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const UDLEnemyBrainComponent* Brain = DLEnemyBehaviour::BrainOf(Data.Actor);
	const bool bMatch = Brain && Brain->GetAIState() == State;
	return bInvert ? !bMatch : bMatch;
}

// ---------------------------------------------------------------------------------------------
// Idle
// ---------------------------------------------------------------------------------------------

EStateTreeRunStatus FDLSTT_EnemyIdle::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	DLEnemyBehaviour::EnterIdle(Data.Actor, Data.AIController, Data.Mem, Data.Steer, NowOf(Context));
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FDLSTT_EnemyIdle::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	FDLEnemyIdleParams Params;
	Params.WanderPauseMin_s = Data.WanderPauseMin_s;
	Params.WanderPauseMax_s = Data.WanderPauseMax_s;
	Params.PackSpacing_m = Data.PackSpacing_m;
	return ToStatus(DLEnemyBehaviour::TickIdle(Data.Actor, Data.AIController, Params, Data.Mem, Data.Steer, NowOf(Context)));
}

void FDLSTT_EnemyIdle::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	DLEnemyBehaviour::ExitIdle(Data.AIController, Data.Steer);
}

// ---------------------------------------------------------------------------------------------
// Alert
// ---------------------------------------------------------------------------------------------

EStateTreeRunStatus FDLSTT_EnemyAlert::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	DLEnemyBehaviour::EnterAlert(Data.Actor, Data.AIController, Data.Steer);
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FDLSTT_EnemyAlert::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	return ToStatus(DLEnemyBehaviour::TickAlert(Data.Actor));
}

// ---------------------------------------------------------------------------------------------
// Fight
// ---------------------------------------------------------------------------------------------

EStateTreeRunStatus FDLSTT_EnemyFight::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	DLEnemyBehaviour::EnterFight(Data.Mem);
	Data.Steer.Reset();
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FDLSTT_EnemyFight::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	FDLEnemyFightParams Params;
	Params.ThinkInterval_s = Data.ThinkInterval_s;
	Params.TokenRestMin_s = Data.TokenRestMin_s;
	Params.TokenRestMax_s = Data.TokenRestMax_s;
	Params.TokenHoldMax_s = Data.TokenHoldMax_s;
	return ToStatus(DLEnemyBehaviour::TickFight(Data.Actor, Data.AIController, Params, Data.Mem, Data.Steer, NowOf(Context)));
}

void FDLSTT_EnemyFight::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	DLEnemyBehaviour::ExitFight(Data.Actor, Data.AIController, Data.Mem, Data.Steer);
}

// ---------------------------------------------------------------------------------------------
// Return home
// ---------------------------------------------------------------------------------------------

EStateTreeRunStatus FDLSTT_EnemyReturnHome::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	DLEnemyBehaviour::EnterReturn(Data.AIController, Data.Mem, Data.Steer, NowOf(Context));
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FDLSTT_EnemyReturnHome::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	FDLEnemyReturnParams Params;
	Params.Timeout_s = Data.Timeout_s;
	return ToStatus(DLEnemyBehaviour::TickReturn(Data.Actor, Data.AIController, Params, Data.Mem, Data.Steer, NowOf(Context)));
}

// ---------------------------------------------------------------------------------------------
// Hold
// ---------------------------------------------------------------------------------------------

EStateTreeRunStatus FDLSTT_EnemyHold::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	DLEnemyBehaviour::EnterHold(Data.AIController, Data.Steer);
	return EStateTreeRunStatus::Running;
}
