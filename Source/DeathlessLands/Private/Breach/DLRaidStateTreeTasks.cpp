#include "Breach/DLRaidStateTreeTasks.h"

#include "Breach/DLTown.h"
#include "Breach/DLTownRaid.h"
#include "AI/DLEnemyAISettings.h"
#include "AI/DLEnemyBrainComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "Navigation/PathFollowingComponent.h"
#include "StateTreeExecutionContext.h"

namespace
{
	double RaidNowOf(const FStateTreeExecutionContext& Context)
	{
		return Context.GetWorld() ? Context.GetWorld()->GetTimeSeconds() : 0.0;
	}

	void MoveIfFar(AAIController* AIC, const APawn* Pawn, const FVector& Goal, float Accept, FVector& LastGoal)
	{
		if (!AIC || !Pawn) { return; }
		if (FVector::Dist2D(Pawn->GetActorLocation(), Goal) <= Accept) { return; }
		// Re-issue only when the goal moved or the pawn stopped (path requests are not free).
		if (FVector::DistSquared2D(Goal, LastGoal) > FMath::Square(250.f) || AIC->GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			AIC->MoveToLocation(Goal, Accept * 0.8f, true, true, true, true, nullptr, true);
			LastGoal = Goal;
		}
	}
}

// =====================================================================================================
// DL Raid Advance
// =====================================================================================================

EStateTreeRunStatus FDLSTT_RaidAdvance::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.NextThink = 0.0;
	Data.LastGoal = FVector(TNumericLimits<float>::Max());
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FDLSTT_RaidAdvance::Tick(FStateTreeExecutionContext& Context, const float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	const double Now = RaidNowOf(Context);
	if (Now < Data.NextThink) { return EStateTreeRunStatus::Running; }
	Data.NextThink = Now + Data.ThinkInterval_s;

	APawn* Pawn = Data.Actor;
	AAIController* AIC = Data.AIController;
	UDLRaidMemberComponent* M = Pawn ? Pawn->FindComponentByClass<UDLRaidMemberComponent>() : nullptr;
	ADLTownRaid* Raid = M ? M->Raid.Get() : nullptr;
	if (!Pawn || !AIC || !Raid || Raid->IsFinished())
	{
		return EStateTreeRunStatus::Running;   // scattered raider: stand (it despawns on its life span)
	}

	// ---- SS march: the boss walks the route, the escort keeps formation ----------------------------------
	if (Raid->IsMarching())
	{
		if (M->bMarchLeader) { MoveIfFar(AIC, Pawn, Raid->GetMarchGoal(Pawn), 300.f, Data.LastGoal); }
		else if (M->bEscort) { MoveIfFar(AIC, Pawn, Raid->GetEscortSlot(M->FormationIndex), 350.f, Data.LastGoal); }
		return EStateTreeRunStatus::Running;
	}

	// ---- Town raid: through the gate, then smash buildings and defences ------------------------------------
	if (!M->bPassedGate)
	{
		const FVector Gate = Raid->GetGateFor(M);
		if (FVector::Dist2D(Pawn->GetActorLocation(), Gate) < 800.f) { M->bPassedGate = true; }
		else { MoveIfFar(AIC, Pawn, Gate, 600.f, Data.LastGoal); return EStateTreeRunStatus::Running; }
	}

	UDLRaidTargetComponent* Target = M->StructureTarget.Get();
	if (!Target || Target->IsRuined() || Now >= M->NextRetarget)
	{
		Target = Raid->PickStructure(Pawn);
		M->StructureTarget = Target;
		M->NextRetarget = Now + 3.0;
	}
	if (!Target || !Target->GetOwner())
	{
		// Nothing left standing: roam the town centre (the brain engages any player it sees).
		if (const ADLTown* T = Raid->GetTown()) { MoveIfFar(AIC, Pawn, T->GetActorLocation(), 1500.f, Data.LastGoal); }
		return EStateTreeRunStatus::Running;
	}

	const FVector TLoc = Target->GetOwner()->GetActorLocation();
	float Reach = Target->AttackRadius_m * 100.f;
	if (const ACharacter* C = Cast<ACharacter>(Pawn)) { Reach += C->GetCapsuleComponent()->GetScaledCapsuleRadius(); }
	if (FVector::Dist2D(Pawn->GetActorLocation(), TLoc) > Reach + 100.f)
	{
		MoveIfFar(AIC, Pawn, TLoc, Reach, Data.LastGoal);
		return EStateTreeRunStatus::Running;
	}

	AIC->StopMovement();
	AIC->SetFocalPoint(TLoc);
	if (Now >= M->NextStructureHit)
	{
		M->NextStructureHit = Now + 1.0;
		Target->ApplyStructureDamage(Raid->GetStructureDamagePerSec(M), Pawn);
		M->OnStructureHit.Broadcast(Target);
	}
	return EStateTreeRunStatus::Running;
}

void FDLSTT_RaidAdvance::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (AAIController* AIC = Data.AIController)
	{
		AIC->ClearFocus(EAIFocusPriority::Gameplay);
	}
}

// =====================================================================================================
// DL Raid Resume
// =====================================================================================================

EStateTreeRunStatus FDLSTT_RaidResume::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	// Raiders never run home. FinishEvade heals to full (a normal enemy reached home), so keep the HP it had.
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APawn* Pawn = Data.Actor;
	UDLEnemyBrainComponent* Brain = Pawn ? Pawn->FindComponentByClass<UDLEnemyBrainComponent>() : nullptr;
	if (!Brain) { return EStateTreeRunStatus::Failed; }

	const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
	const bool bHasHealth = ASC && S->HealthAttribute.IsValid();
	const float Health = bHasHealth ? ASC->GetNumericAttribute(S->HealthAttribute) : 0.f;

	Brain->FinishEvade();   // back to Idle; sends Event_EvadeDone, the tree moves on to DL Raid Advance

	if (bHasHealth && Health > 0.f) { ASC->SetNumericAttributeBase(S->HealthAttribute, Health); }
	return EStateTreeRunStatus::Running;
}
