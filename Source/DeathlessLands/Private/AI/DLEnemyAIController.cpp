#include "AI/DLEnemyAIController.h"

#include "AI/DLEnemyAISettings.h"
#include "AI/DLEnemyBrainComponent.h"
#include "Breach/DLRaidNativeDriver.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/World.h"
#include "Navigation/CrowdFollowingComponent.h"
#include "StateTree.h"
#include "TimerManager.h"

ADLEnemyAIController::ADLEnemyAIController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UCrowdFollowingComponent>(TEXT("PathFollowingComponent")))
{
	StateTreeComponent = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTree"));
	StateTreeComponent->SetStartLogicAutomatically(false);
	bStartAILogicOnPossess = false;
	bWantsPlayerState = false;      // no PlayerState per mob: saves memory and replication
	bSetControlRotationFromPawnOrientation = true;
	PrimaryActorTick.bCanEverTick = true;
	SetActorTickInterval(0.1f);     // StateTree mode: controller logic at 10 Hz (the tree ticks itself)
}

void ADLEnemyAIController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	BrainComponent = nullptr;       // set by StartEnemyLogic: the StateTree when one runs, none for the native driver

	if (!bAutoStartWhenPlaced || !InPawn)
	{
		return;
	}
	// Spawner-made enemies are started by the spawner. Hand-placed ones start next frame (after brain BeginPlay).
	GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (!GetPawn() || bNativeDriver || (StateTreeComponent && StateTreeComponent->IsRunning()))
		{
			return;
		}
		const UDLEnemyBrainComponent* Brain = GetPawn()->FindComponentByClass<UDLEnemyBrainComponent>();
		if (!Brain)
		{
			return;   // a pawn without a pack brain drives itself (prototype enemies, sparring partners)
		}
		StartEnemyLogic(DLEnemyBehaviour::ResolveTree(&Brain->GetArchetype(), Brain->GetArchetype().Archetype));
	}));
}

void ADLEnemyAIController::OnUnPossess()
{
	if (StateTreeComponent && StateTreeComponent->IsRunning())
	{
		StateTreeComponent->StopLogic(TEXT("UnPossess"));
	}
	if (bNativeDriver && bNativeStarted)
	{
		NativeExit(NativeState);
	}
	bNativeDriver = false;
	bNativeStarted = false;
	BrainComponent = nullptr;
	Super::OnUnPossess();
}

void ADLEnemyAIController::StartEnemyLogic(UStateTree* Tree)
{
	if (!StateTreeComponent)
	{
		return;
	}
	if (StateTreeComponent->IsRunning())
	{
		StateTreeComponent->StopLogic(TEXT("Restart"));
	}
	if (Tree)
	{
		bNativeDriver = false;
		bNativeStarted = false;
		BrainComponent = StateTreeComponent;   // so PauseLogic / ResumeLogic / GetBrainComponent / StateTree events work
		StateTreeComponent->SetStateTree(Tree);
		StateTreeComponent->StartLogic();
		SetActorTickInterval(0.1f);
		return;
	}
	// No tree: the native driver. It ticks every frame (straight steering needs per-frame input); decisions inside are
	// throttled (idle 0.5 s, fight 0.15 s), and dormant enemies (no player within 120 m) return at once.
	BrainComponent = nullptr;
	bNativeDriver = true;
	bNativeStarted = false;
	NativeState = EDLEnemyAIState::Dormant;
	SetActorTickInterval(0.f);
}

FDLEnemyFightParams ADLEnemyAIController::MakeFightParams() const
{
	// The per-archetype tuning of STATETREE_SPEC.md, applied in code.
	FDLEnemyFightParams P;
	const UDLEnemyBrainComponent* Brain = DLEnemyBehaviour::BrainOf(GetPawn());
	switch (Brain ? Brain->GetArchetype().Archetype : EDLBehaviourArchetype::Brute)
	{
	case EDLBehaviourArchetype::Skirmisher: P.TokenRestMin_s = 1.0f; P.TokenRestMax_s = 2.0f; break;
	case EDLBehaviourArchetype::Ranged:
	case EDLBehaviourArchetype::Caster:
	case EDLBehaviourArchetype::Summoner:   P.ThinkInterval_s = 0.2f; break;
	case EDLBehaviourArchetype::Swarm:      P.ThinkInterval_s = 0.3f; break;
	case EDLBehaviourArchetype::Tank:       P.TokenRestMin_s = 0.3f; P.TokenRestMax_s = 0.8f; break;
	default: break;
	}
	return P;
}

bool ADLEnemyAIController::HasRaidDriver() const
{
	// Raiders march and smash with UDLRaidNativeDriverComponent while Idle and never run home: leave those states to it.
	return GetPawn() && GetPawn()->FindComponentByClass<UDLRaidNativeDriverComponent>() != nullptr;
}

void ADLEnemyAIController::NativeEnter(EDLEnemyAIState State, double Now)
{
	APawn* P = GetPawn();
	switch (State)
	{
	case EDLEnemyAIState::Idle:
		if (!bRaidDriver) { DLEnemyBehaviour::EnterIdle(P, this, IdleMem, Steer, Now); }
		break;
	case EDLEnemyAIState::Alert:   DLEnemyBehaviour::EnterAlert(P, this, Steer); break;
	case EDLEnemyAIState::Combat:  DLEnemyBehaviour::EnterFight(FightMem); break;
	case EDLEnemyAIState::Evading:
		if (!bRaidDriver) { DLEnemyBehaviour::EnterReturn(this, ReturnMem, Steer, Now); }
		break;
	case EDLEnemyAIState::Dead:    DLEnemyBehaviour::EnterHold(this, Steer); break;
	case EDLEnemyAIState::Dormant: DLEnemyBehaviour::StopMove(Steer, this); break;
	default: break;
	}
}

void ADLEnemyAIController::NativeExit(EDLEnemyAIState State)
{
	switch (State)
	{
	case EDLEnemyAIState::Idle:
		if (!bRaidDriver) { DLEnemyBehaviour::ExitIdle(this, Steer); }
		break;
	case EDLEnemyAIState::Combat:  DLEnemyBehaviour::ExitFight(GetPawn(), this, FightMem, Steer); break;
	default:                       Steer.Reset(); break;
	}
}

void ADLEnemyAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bNativeDriver || !HasAuthority())
	{
		return;
	}
	APawn* P = GetPawn();
	UDLEnemyBrainComponent* Brain = CachedBrain.Get();
	if (!Brain || Brain->GetOwner() != P)
	{
		Brain = DLEnemyBehaviour::BrainOf(P);
		CachedBrain = Brain;
	}
	if (!P || !Brain || !Brain->IsInitialized())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const EDLEnemyAIState State = Brain->GetAIState();
	if (!bNativeStarted || State != NativeState)
	{
		if (bNativeStarted)
		{
			NativeExit(NativeState);
		}
		NativeState = State;
		bNativeStarted = true;
		bRaidDriver = HasRaidDriver();   // re-checked on every state change (the raid adds its driver after the spawn)
		NativeEnter(State, Now);
		// Asleep or dead: look again twice a second. Awake: every frame (steering input, attack timing).
		SetActorTickInterval((State == EDLEnemyAIState::Dormant || State == EDLEnemyAIState::Dead) ? 0.5f : 0.f);
	}

	switch (State)
	{
	case EDLEnemyAIState::Idle:
		if (!bRaidDriver)
		{
			FDLEnemyIdleParams Params;
			Params.WanderPauseMin_s = WanderPauseMin_s;
			Params.WanderPauseMax_s = WanderPauseMax_s;
			Params.PackSpacing_m = PackSpacing_m;
			DLEnemyBehaviour::TickIdle(P, this, Params, IdleMem, Steer, Now);
		}
		break;
	case EDLEnemyAIState::Alert:
		DLEnemyBehaviour::TickAlert(P);
		break;
	case EDLEnemyAIState::Combat:
		DLEnemyBehaviour::TickFight(P, this, MakeFightParams(), FightMem, Steer, Now);
		break;
	case EDLEnemyAIState::Evading:
		if (!bRaidDriver)
		{
			FDLEnemyReturnParams Params;
			Params.Timeout_s = ReturnTimeout_s;
			DLEnemyBehaviour::TickReturn(P, this, Params, ReturnMem, Steer, Now);
		}
		break;
	default:
		break;   // Dormant (asleep, no player near) and Dead: nothing to do
	}
}
