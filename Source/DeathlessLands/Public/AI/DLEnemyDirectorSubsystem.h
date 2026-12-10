// One per world, server only. Runs every enemy's senses on a budget so hundreds of mobs stay cheap:
//  - dormancy: enemies with no player within WakeRadius sleep (no perception, StateTree paused)
//  - time-sliced cone checks + async LOS traces (no AIPerception component per mob)
//  - assist propagation through a 25 m spatial grid
//  - attack tokens per player (packs take turns, the rest circle)
//  - day/night: applies DT_NightModifiers per region
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WorldCollision.h"
#include "AI/DLEnemyAITypes.h"
#include "DLEnemyDirectorSubsystem.generated.h"

class UDLEnemyBrainComponent;
class UDataTable;
struct FNightModifiersRow;
struct FSA_EnemiesRow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLNightChanged, bool, bIsNight);

UCLASS()
class DEATHLESSLANDS_API UDLEnemyDirectorSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLEnemyDirectorSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableWhenPaused() const override { return false; }

	void RegisterBrain(UDLEnemyBrainComponent* Brain);
	void UnregisterBrain(UDLEnemyBrainComponent* Brain);

	/** Living player pawns, refreshed twice a second. */
	const TArray<TWeakObjectPtr<APawn>>& GetPlayers() const { return Players; }
	float DistanceToNearestPlayerSq(const FVector& Loc) const;

	// ---- Assist -------------------------------------------------------------------------------

	/** Caller is fighting Target: every ally that can see it (radius, group, LOS) joins after its delay. */
	void BroadcastAssist(UDLEnemyBrainComponent* Caller, AActor* Target, int32 HopsLeft);
	/** Sentry alarm: every non-passive ally within Radius joins now, no LOS. */
	void RaiseAlarm(UDLEnemyBrainComponent* Caller, AActor* Target, float Radius_m);

	// ---- Attack tokens ------------------------------------------------------------------------

	bool RequestAttackToken(UDLEnemyBrainComponent* Brain, AActor* Target, bool bRanged);
	void ReleaseAttackToken(UDLEnemyBrainComponent* Brain);
	bool HasAttackToken(const UDLEnemyBrainComponent* Brain) const;

	// ---- Day / night / weather / events (call these from the time-of-day and weather system) ---

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy AI")
	void SetNight(bool bInNight, float ExtraMult = 1.f);

	UFUNCTION(BlueprintPure, Category = "Enemy AI") bool IsNight() const { return bNight; }
	float GetNightExtraMult() const { return NightExtraMult; }
	const FNightModifiersRow* GetNightRuleForRegion(FName RegionId) const;

	/** Weather keys from DT_WeatherTypes (Storm, Sandstorm, BloodMoon...). Spawners with Schedule=Weather use them. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy AI")
	void SetWeatherActive(FName WeatherKey, bool bActive);
	bool IsWeatherActive(FName WeatherKey) const { return ActiveWeather.Contains(WeatherKey); }

	/** Event keys (Breach ids, quest waves). Spawners with Schedule=Event use them. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy AI")
	void SetEventActive(FName EventKey, bool bActive);
	bool IsEventActive(FName EventKey) const { return ActiveEvents.Contains(EventKey); }

	UPROPERTY(BlueprintAssignable) FDLNightChanged OnNightChanged;

	// ---- Spawn budget -------------------------------------------------------------------------

	bool ConsumeSpawnBudget();

	// ---- Table access (loaded once) -----------------------------------------------------------

	const FDLEnemyAggroProfileRow* FindAggroProfile(FName Name) const;
	const FDLEnemyArchetypeRow* FindArchetype(FName EnemyId) const;
	const FDLEnemyAbilityRow* FindAbility(FName AbilityId) const;
	UDataTable* GetEnemiesTable() const { return EnemiesTable; }
	/** The region's own DT_<CODE>_Enemies row first, then DT_AllEnemies. Several ids (Mob_RiftHorror, Mob_VoidSpawn,
	 *  Mob_Bandit...) exist in more than one region with different stars / levels / HP, and the composite keeps only
	 *  the last region's copy. RegionId may be a DT_WorldRegions row (R_Greenvale) or a spawn code (GV). */
	const FSA_EnemiesRow* FindEnemyRow(FName EnemyId, FName RegionId) const;
	/** The region's own enemies table, or nullptr. */
	UDataTable* GetRegionEnemiesTable(FName RegionId) const;
	UDataTable* GetPrefixesTable() const { return PrefixesTable; }

	// Debug
	int32 NumRegistered() const { return Brains.Num(); }
	int32 NumAwake() const { return AwakeCount; }

private:
	struct FPendingTrace
	{
		TWeakObjectPtr<UDLEnemyBrainComponent> Brain;
		TWeakObjectPtr<AActor> Target;     // player (sight) or the fighting ally's target (assist)
		TWeakObjectPtr<AActor> LookAt;     // what the trace aims at
		EDLAggroReason Reason = EDLAggroReason::Sight;
		int32 Hops = 0;
	};

	void RefreshPlayers();
	void UpdateDormancyAndGrid();
	void RunPerception(double Now);
	void RunCombat(double Now);
	void StartLOSTrace(UDLEnemyBrainComponent* Brain, AActor* LookAt, AActor* Target, EDLAggroReason Reason, int32 Hops);
	void OnLOSTraceDone(const FTraceHandle& Handle, FTraceDatum& Datum);
	void GatherNearby(const FVector& Loc, float Radius_m, TArray<UDLEnemyBrainComponent*>& Out) const;
	void LoadTables();
	FIntPoint CellOf(const FVector& Loc) const;

	UPROPERTY(Transient) TArray<TObjectPtr<UDLEnemyBrainComponent>> Brains;
	TArray<TWeakObjectPtr<APawn>> Players;
	TMap<FIntPoint, TArray<TWeakObjectPtr<UDLEnemyBrainComponent>>> Grid;
	TMap<uint32, FPendingTrace> PendingTraces;
	FTraceDelegate TraceDelegate;
	uint32 NextTraceId = 1;
	int32 TracesThisFrame = 0;
	int32 SpawnsThisFrame = 0;
	bool bLoggedSpawnCap = false;
	int32 PerceptionCursor = 0;
	int32 AwakeCount = 0;
	double NextPlayerRefresh = 0.0;
	double NextDormancyPass = 0.0;
	double NextCombatPass = 0.0;

	struct FTokenSet { TArray<TWeakObjectPtr<UDLEnemyBrainComponent>> Melee; TArray<TWeakObjectPtr<UDLEnemyBrainComponent>> Ranged; };
	TMap<TWeakObjectPtr<AActor>, FTokenSet> Tokens;

	bool bNight = false;
	float NightExtraMult = 1.f;
	TSet<FName> ActiveWeather;
	TSet<FName> ActiveEvents;
	TMap<FName, FName> RegionToNightRule;

	UPROPERTY(Transient) TObjectPtr<UDataTable> EnemiesTable;
	/** Region id (R_Greenvale) and spawn code (GV) -> DT_<CODE>_Enemies next to DT_AllEnemies. */
	UPROPERTY(Transient) TMap<FName, TObjectPtr<UDataTable>> RegionEnemiesTables;
	UPROPERTY(Transient) TObjectPtr<UDataTable> AggroTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ArchetypeTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> AbilityTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> PrefixesTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> NightTable;

	static constexpr float CellSize_cm = 2500.f;
};
