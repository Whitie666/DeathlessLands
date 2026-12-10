// AI controller for every enemy. Runs the enemy's StateTree (picked per archetype) when that asset exists, otherwise the
// native C++ driver (enemy_ai_fix): the same idle / alert / fight / return-home / hold behaviour from AI/DLEnemyBehaviour.h,
// so no StateTree asset is needed. Uses Detour crowd avoidance so packs flow around each other instead of stacking.
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "AI/DLEnemyAITypes.h"
#include "AI/DLEnemyBehaviour.h"
#include "DLEnemyAIController.generated.h"

class UStateTreeAIComponent;
class UStateTree;

UCLASS()
class DEATHLESSLANDS_API ADLEnemyAIController : public AAIController
{
	GENERATED_BODY()

public:
	ADLEnemyAIController(const FObjectInitializer& ObjectInitializer);

	/** Called by the spawner after the brain is initialised (so the tree starts with correct data).
	 *  Tree = nullptr runs the native driver (the default while no StateTree assets exist). */
	void StartEnemyLogic(UStateTree* Tree);

	UStateTreeAIComponent* GetStateTreeComponent() const { return StateTreeComponent; }

	/** True when the native C++ driver runs this enemy (no StateTree). */
	bool IsNativeDriver() const { return bNativeDriver; }
	/** Native driver: the state it is acting on (for dl.EnemyAI.Inspect). */
	EDLEnemyAIState GetNativeState() const { return NativeState; }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	UPROPERTY(VisibleAnywhere, Category = "AI")
	TObjectPtr<UStateTreeAIComponent> StateTreeComponent;

	/** Used when the pawn is placed by hand (no spawner): tree from settings for the brain's archetype, else native. */
	UPROPERTY(EditAnywhere, Category = "AI")
	bool bAutoStartWhenPlaced = true;

	// ---- Native driver tuning (same defaults as the StateTree task parameters) --------------------
	UPROPERTY(EditAnywhere, Category = "AI|Native") float WanderPauseMin_s = 3.f;
	UPROPERTY(EditAnywhere, Category = "AI|Native") float WanderPauseMax_s = 9.f;
	UPROPERTY(EditAnywhere, Category = "AI|Native") float PackSpacing_m = 3.f;
	UPROPERTY(EditAnywhere, Category = "AI|Native") float ReturnTimeout_s = 20.f;

private:
	void NativeEnter(EDLEnemyAIState State, double Now);
	void NativeExit(EDLEnemyAIState State);
	FDLEnemyFightParams MakeFightParams() const;
	bool HasRaidDriver() const;

	bool bNativeDriver = false;
	bool bNativeStarted = false;
	bool bRaidDriver = false;
	TWeakObjectPtr<class UDLEnemyBrainComponent> CachedBrain;
	EDLEnemyAIState NativeState = EDLEnemyAIState::Dormant;

	FDLEnemySteer Steer;
	FDLEnemyIdleMem IdleMem;
	FDLEnemyFightMem FightMem;
	FDLEnemyReturnMem ReturnMem;
};
