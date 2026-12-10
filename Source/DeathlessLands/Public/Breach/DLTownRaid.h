// One town raid (S overflow) or SS march + raid. Server only, not replicated (the HUD reads the marker).
//
//  SS:  March (30 min along the roads, boss + escort; killing the boss breaks it) -> Warning -> Waves
//  S:   Warning (90 s horn) -> Waves (6)
//  Waves spend the threat budget (fodder 1, ranged/caster 2, brute 4, elite 10, Warden 30); the last wave
//  always brings the Warden (S) or the Paragon boss (SS). Live raiders are capped at 60; the rest queue.
//  Outcome: Victory (all dead) -> Defender's cache (tier loot + LS_TownDefenseReward + XP) and town morale; Defeat (town abandoned for 2 min,
//  every building ruined, or 25 min passed) -> town wiped, NPCs back in 4 real hours of server time.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"
#include "Breach/DLBreachTypes.h"
#include "DLTownRaid.generated.h"

class ADLTown;
class ADLRaidLane;
class UDLRaidTargetComponent;
class UDLEnemyBrainComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLRaidStructureHit, UDLRaidTargetComponent*, Target);

/** Added to every raider pawn. The raider StateTree tasks read it. */
UCLASS(ClassGroup = (DeathlessLands), BlueprintType)
class DEATHLESSLANDS_API UDLRaidMemberComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLRaidMemberComponent();

	/** Server: the raider just hit a building / defence. Bind in the enemy BP to play an attack montage. */
	UPROPERTY(BlueprintAssignable) FDLRaidStructureHit OnStructureHit;

	TWeakObjectPtr<class ADLTownRaid> Raid;
	EDLRaidRole Role = EDLRaidRole::Fodder;
	float Cost = 1.f;
	bool bMarchLeader = false;
	bool bEscort = false;
	int32 FormationIndex = 0;
	/** Lane this raider walks in on (waves). */
	TWeakObjectPtr<ADLRaidLane> Lane;
	/** Current structure target (raid task bookkeeping). */
	TWeakObjectPtr<UDLRaidTargetComponent> StructureTarget;
	double NextStructureHit = 0.0;
	double NextRetarget = 0.0;
	bool bPassedGate = false;
};

UCLASS(NotBlueprintable)
class DEATHLESSLANDS_API ADLTownRaid : public AActor
{
	GENERATED_BODY()

public:
	ADLTownRaid();

	/** Server: called by the director right after spawning. */
	void Begin(const FDLRaidSpec& InSpec, ADLTown* InTown, ADLRaidLane* InLane, bool bFromSave);
	/** Another S/SS overflowed while this raid runs: add its budget (the caller includes the +25% bonus). */
	void StackBudget(float ExtraBudget);
	/** Admin: jump to the next phase. */
	void AdminSkipPhase();

	const FDLRaidSpec& GetSpec() const { return Spec; }
	ADLTown* GetTown() const { return Town.Get(); }
	EDLRaidPhase GetPhase() const { return Spec.Phase; }
	bool IsFinished() const { return Spec.Phase == EDLRaidPhase::Victory || Spec.Phase == EDLRaidPhase::Defeat || Spec.Phase == EDLRaidPhase::Broken; }

	// ---- For the raider StateTree tasks ----------------------------------------------------------------

	/** March leader: where to walk next (a point a little ahead on the route). */
	FVector GetMarchGoal(const APawn* Leader) const;
	APawn* GetMarchLeader() const { return MarchLeader.Get(); }
	/** Escorts: their formation slot around the leader. */
	FVector GetEscortSlot(int32 FormationIndex) const;
	bool IsMarching() const { return Spec.Phase == EDLRaidPhase::March; }
	/** Wave raiders: the gate they walk to before picking structures. */
	FVector GetGateFor(const UDLRaidMemberComponent* Member) const;
	/** Best structure for this raider (nearest, weighted by priority; defences in the way first). */
	UDLRaidTargetComponent* PickStructure(const APawn* Raider) const;
	float GetStructureDamagePerSec(const UDLRaidMemberComponent* Member) const;

	/** Route sampled from the Breach to the gate (march). */
	const TArray<FVector>& GetRoute() const { return Route; }
	float DistanceToRoute(const FVector& Location) const;

protected:
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION() void HandleRaiderDied(UDLEnemyBrainComponent* Brain, AActor* Killer);

	void EnterPhase(EDLRaidPhase NewPhase);
	void TickMarch(double Now, float Dt);
	void TickWaves(double Now);
	void BuildRoute();
	void SpawnMarch();
	void PlanWaves();
	void SpawnQueued();
	void SpawnEscort(float Points);
	void Reward();
	void ScatterSurvivors(float LifeSeconds);
	float LiveCost() const;
	float QueuedCost() const;
	void Finish(EDLRaidPhase Result);
	void UpdateMarker();
	/** Null + bOutRetry = spawn budget used up this frame (try again next tick). */
	APawn* SpawnRaider(FName EnemyId, EDLRaidRole Role, const FVector& Where, bool bMarch, bool& bOutRetry);
	FVector RoutePointAt(float Distance_cm, FVector* OutDir = nullptr) const;
	int32 LiveCount() const;
	bool AnyPlayerInTown() const;

	struct FQueuedRaider
	{
		FName EnemyId;
		EDLRaidRole Role = EDLRaidRole::Fodder;
		TWeakObjectPtr<ADLRaidLane> Lane;
	};

	FDLRaidSpec Spec;
	TWeakObjectPtr<ADLTown> Town;
	TWeakObjectPtr<ADLRaidLane> MainLane;
	TArray<TWeakObjectPtr<ADLRaidLane>> WaveLanes;

	TArray<FVector> Route;
	TArray<float> RouteCum;
	float RouteLength = 0.f;
	float MarchDistance = 0.f;
	double MarchClock = 0.0;      // seconds marched (pauses in combat)
	float MarchDuration_s = 1800.f;
	float ScheduledDistance = 0.f; // where the march should be by now (cm along the route)
	double LastActiveNow = -1.0;
	double NextVirtualMove = 0.0;
	double LeaderStuckSince = -1.0;
	float LeaderBestDistance = 0.f;
	FRandomStream Rand;
	TArray<TSubclassOf<class UGameplayEffect>> ModifierEffects;
	TArray<FDLThemeEnemy> ThemeEnemies;

	struct FLiveRaider
	{
		TWeakObjectPtr<APawn> Pawn;
		float Cost = 0.f;
	};

	TWeakObjectPtr<APawn> MarchLeader;
	TArray<FLiveRaider> Raiders;          // every live raider incl. the march leader and escort
	TArray<TArray<FQueuedRaider>> WavePlan;   // per wave
	TArray<FQueuedRaider> Queue;               // spawning now
	int32 BossWaveIndex = INDEX_NONE;
	FName BossEnemyId;
	/** Seed for the boss's affixes (from the raid id, so it is the same after a restart). */
	int32 BossAffixSeed = 0;
	void RollBossAffixes();
	double NextWaveAt = 0.0;
	double WavesStartedAt = 0.0;
	double AbandonedSince = 0.0;
	double NextMarkerUpdate = 0.0;
	bool bAnyBuildingLost = false;
	bool bBossSpawned = false;
	int32 MarkerId = 0;
	TSet<TWeakObjectPtr<APawn>> Defenders;   // players seen in town during the waves (cache recipients)
};
