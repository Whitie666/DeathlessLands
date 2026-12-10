#include "Breach/DLRaidNativeDriver.h"

#include "Breach/DLTown.h"
#include "Breach/DLTownRaid.h"
#include "AI/DLEnemyAISettings.h"
#include "AI/DLEnemyAITypes.h"
#include "AI/DLEnemyBrainComponent.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Navigation/PathFollowingComponent.h"
#include "TimerManager.h"

UDLRaidNativeDriverComponent::UDLRaidNativeDriverComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);   // server bookkeeping only
}

void UDLRaidNativeDriverComponent::AttachTo(APawn* Raider)
{
	if (!Raider || !Raider->HasAuthority() || Raider->FindComponentByClass<UDLRaidNativeDriverComponent>()) { return; }
	UDLRaidNativeDriverComponent* D = NewObject<UDLRaidNativeDriverComponent>(Raider, TEXT("RaidNativeDriver"));
	D->RegisterComponent();
}

void UDLRaidNativeDriverComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		// Spread the raiders over the interval so a 40-raider wave does not think on the same frame.
		GetWorld()->GetTimerManager().SetTimer(ThinkTimer, this, &UDLRaidNativeDriverComponent::Think, ThinkInterval_s, true, FMath::FRandRange(0.05f, ThinkInterval_s));
	}
}

void UDLRaidNativeDriverComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(ThinkTimer); }
	Super::EndPlay(Reason);
}

void UDLRaidNativeDriverComponent::Think()
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const UDLEnemyBrainComponent* Brain = Pawn ? Pawn->FindComponentByClass<UDLEnemyBrainComponent>() : nullptr;
	if (!Brain) { Advance(); return; }   // no pack brain: always march / smash
	switch (Brain->GetAIState())
	{
	case EDLEnemyAIState::Idle:
	case EDLEnemyAIState::Dormant:
		Advance();
		break;
	case EDLEnemyAIState::Evading:
		ResumeFromEvade();
		break;
	default:
		// Alert / Combat: the enemy fights players with its own tree. Drop our focus so it can turn to them.
		if (bFocusSet)
		{
			if (AAIController* AIC = Cast<AAIController>(Pawn->GetController())) { AIC->ClearFocus(EAIFocusPriority::Gameplay); }
			bFocusSet = false;
		}
		LastGoal = FVector(TNumericLimits<float>::Max());
		break;
	}
}

void UDLRaidNativeDriverComponent::MoveIfFar(const FVector& Goal, float Accept)
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	AAIController* AIC = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
	if (!AIC) { return; }
	if (FVector::Dist2D(Pawn->GetActorLocation(), Goal) <= Accept) { return; }
	// Re-issue only when the goal moved or the pawn stopped (path requests are not free).
	if (FVector::DistSquared2D(Goal, LastGoal) > FMath::Square(250.f) || AIC->GetMoveStatus() == EPathFollowingStatus::Idle)
	{
		AIC->MoveToLocation(Goal, Accept * 0.8f, true, true, true, true, nullptr, true);
		LastGoal = Goal;
	}
}

void UDLRaidNativeDriverComponent::Advance()
{
	APawn* Pawn = Cast<APawn>(GetOwner());
	AAIController* AIC = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
	UDLRaidMemberComponent* M = Pawn ? Pawn->FindComponentByClass<UDLRaidMemberComponent>() : nullptr;
	ADLTownRaid* Raid = M ? M->Raid.Get() : nullptr;
	if (!Pawn || !AIC || !Raid || Raid->IsFinished()) { return; }   // scattered raider: stand (it despawns on its life span)
	const double Now = GetWorld()->GetTimeSeconds();

	// ---- SS march: the boss walks the route, the escort keeps formation
	if (Raid->IsMarching())
	{
		if (M->bMarchLeader) { MoveIfFar(Raid->GetMarchGoal(Pawn), 300.f); }
		else if (M->bEscort) { MoveIfFar(Raid->GetEscortSlot(M->FormationIndex), 350.f); }
		return;
	}

	// ---- Town raid: through the gate, then smash buildings and defences
	if (!M->bPassedGate)
	{
		const FVector Gate = Raid->GetGateFor(M);
		if (FVector::Dist2D(Pawn->GetActorLocation(), Gate) < 800.f) { M->bPassedGate = true; }
		else { MoveIfFar(Gate, 600.f); return; }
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
		if (const ADLTown* T = Raid->GetTown()) { MoveIfFar(T->GetActorLocation(), 1500.f); }   // roam the town centre
		return;
	}

	const FVector TLoc = Target->GetOwner()->GetActorLocation();
	float Reach = Target->AttackRadius_m * 100.f;
	if (const ACharacter* C = Cast<ACharacter>(Pawn)) { Reach += C->GetCapsuleComponent()->GetScaledCapsuleRadius(); }
	if (FVector::Dist2D(Pawn->GetActorLocation(), TLoc) > Reach + 100.f)
	{
		MoveIfFar(TLoc, Reach);
		return;
	}
	AIC->StopMovement();
	AIC->SetFocalPoint(TLoc);
	bFocusSet = true;
	if (Now >= M->NextStructureHit)
	{
		M->NextStructureHit = Now + 1.0;
		Target->ApplyStructureDamage(Raid->GetStructureDamagePerSec(M), Pawn);
		M->OnStructureHit.Broadcast(Target);
	}
}

void UDLRaidNativeDriverComponent::ResumeFromEvade()
{
	// Same as DL Raid Resume: FinishEvade heals to full (a normal enemy reached home), so keep the HP it had.
	APawn* Pawn = Cast<APawn>(GetOwner());
	UDLEnemyBrainComponent* Brain = Pawn ? Pawn->FindComponentByClass<UDLEnemyBrainComponent>() : nullptr;
	if (!Brain) { return; }
	const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
	UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
	const FGameplayAttribute HealthAttr = S->GetHealthAttribute();
	const bool bHasHealth = ASC && HealthAttr.IsValid() && ASC->HasAttributeSetForAttribute(HealthAttr);
	const float Health = bHasHealth ? ASC->GetNumericAttribute(HealthAttr) : 0.f;
	Brain->FinishEvade();
	if (bHasHealth && Health > 0.f) { ASC->SetNumericAttributeBase(HealthAttr, Health); }
	LastGoal = FVector(TNumericLimits<float>::Max());
}
