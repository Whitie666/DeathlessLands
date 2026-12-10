// The World Director: one per world, server only. Holds every world-event timer and roll in one place.
//  - active clock: only runs while at least one player is online (Whitie: offline = nothing progresses)
//  - Breaches: one roll per occupied region per hour at a random moment, opening in that region or up to
//    2 regions away, tier / level / theme / modifiers from one seed; swell at 50%; expire -> collapse or overflow
//  - overflow: S 10% town raid, SS always marches on town (ADLTownRaid)
//  - rare bosses (15% every 30 min) and the fixed world bosses on their game-hour timers
//  - save / load of all of it (own SaveGame slot)
// Replicates nothing itself: map markers and announcements go through UDLWorldEventsComponent on the GameState.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Subsystems/WorldSubsystem.h"
#include "Breach/DLBreachTypes.h"
#include "Loot/DLLootTypes.h"
#include "Breach/DLWorldEventsSave.h"
#include "DLWorldDirectorSubsystem.generated.h"

class ADLBreachAnchor;
class ADLBreachPortal;
class ADLTown;
class ADLTownRaid;
class ADLRaidLane;
class UDataTable;
class UDLWorldEventsComponent;
struct FWorldRegionsRow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLBreachEvent, const FDLBreachSpec&, Spec);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLBreachClearedEvent, const FDLBreachSpec&, Spec, const TArray<APawn*>&, Players);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLRaidEvent, const FDLRaidSpec&, Raid);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLTownEvent, ADLTown*, Town, EDLTownState, NewState);
/** A chest / boss / cache rolled loot. BroadcastLoot already hands it out through UDLLootDistributionSubsystem
 *  (pickups, Need/Greed on Rare+, gold split): listeners are for UI and logs only, never grant it again. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FDLLootRolledEvent, const FDLLootResult&, Result, FVector, Location, const TArray<APawn*>&, Recipients, FName, SourceTag);
/** XP reward in flat units (balance 4 Dec): each player gets XPUnits x XPUnit (1000) x LevelDiffMult(Level - hero level).
 *  DLBalance::GrantFlatXPToPawns already grants it right after the broadcast; listeners are for UI and logs only. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FDLXPRewardEvent, const TArray<APawn*>&, Players, int32, Level, float, XPUnits, FName, SourceTag);

/** Optional: implement on your PlayerState (or pawn) when the level is not a GAS attribute. */
UINTERFACE(MinimalAPI, BlueprintType)
class UDLPlayerLevelSource : public UInterface { GENERATED_BODY() };
class DEATHLESSLANDS_API IDLPlayerLevelSource
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "Breach") int32 GetHeroLevel() const;
};

UCLASS()
class DEATHLESSLANDS_API UDLWorldDirectorSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLWorldDirectorSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bServer; }
	virtual bool IsTickableWhenPaused() const override { return false; }

	// ---- Clock ----------------------------------------------------------------------------------

	/** Seconds the world has run with at least one player online (saved). */
	double GetActiveTime() const { return ActiveTime; }
	/** Seconds since the current session started (first player joined an empty server). */
	double GetSessionAge() const { return ActiveTime - SessionStart; }
	int32 NumPlayersOnline() const { return PlayerPawns.Num(); }

	// ---- Players and regions ----------------------------------------------------------------------

	const TArray<TWeakObjectPtr<APawn>>& GetPlayerPawns() const { return PlayerPawns; }
	int32 GetHeroLevel(const APawn* Pawn) const;
	int32 GetHighestHeroLevel() const;
	/** Level gate (Whitie 7 Dec): true when a hero online has at least UDLBreachSettings::MinHeroLevelForBreaches. */
	bool IsBreachGateOpen() const;
	/** Pure rule behind IsBreachGateOpen (automation test DeathlessLands.Breach.LevelGate). MinLevel <= 1 = gate off. */
	static bool PassesBreachLevelGate(int32 HighestOnlineHeroLevel, int32 MinLevel) { return MinLevel <= 1 || HighestOnlineHeroLevel >= MinLevel; }
	/** Region id at a world location (DT_WorldRegions bounds; the smallest region that contains it). */
	FName GetRegionAt(const FVector& Location) const;
	const FWorldRegionsRow* GetRegionRow(FName RegionId) const;
	/** Steps between two regions in the "regions that touch" graph (INDEX_NONE if unreachable). */
	int32 RegionDistance(FName A, FName B) const;
	float DistanceToNearestPlayer(const FVector& Location) const;

	// ---- Tables -----------------------------------------------------------------------------------

	const FDLBreachTierRow* GetTierRow(EDLBreachTier Tier) const;
	const FDLBreachModifierRow* GetModifierRow(FName Id) const;
	const FDLBreachThemeRow* GetThemeRow(FName Id) const;
	UDataTable* GetRoomsTable() const { return RoomsTable; }
	UDataTable* GetDefensesTable() const { return DefensesTable; }
	UDataTable* GetDefenseBehavioursTable() const { return DefenseBehavioursTable; }
	UDataTable* GetServicesTable() const { return ServicesTable; }

	// ---- Breaches -----------------------------------------------------------------------------------

	void RegisterAnchor(ADLBreachAnchor* Anchor);
	void UnregisterAnchor(ADLBreachAnchor* Anchor);

	/** Open a Breach now. Tier None-equivalent: pass bForceTier=false to roll. Region NAME_None = pick near players. */
	ADLBreachPortal* OpenBreach(FName OwnerRegion, FName ForcedRegion = NAME_None, bool bForceTier = false, EDLBreachTier ForcedTier = EDLBreachTier::I);
	/** Quest / scripted Breach at a fixed spot (quests pack: Q_Y04 "Breach_Scripted_TierI"). Level 0 = region level.
	 *  Never swells or overflows; when it expires it simply reopens on the next call. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Breach")
	ADLBreachPortal* OpenScriptedBreach(FName QuestTag, FVector Location, EDLBreachTier Tier = EDLBreachTier::I, int32 Level = 0, float Timer_min = 120.f);
	/** Called by the portal when the Heart dies. */
	void NotifyBreachCleared(ADLBreachPortal* Portal, const TArray<APawn*>& Players);
	/** Admin / tests: run the expiry rules now. */
	void ForceExpire(int32 BreachId);
	ADLBreachPortal* FindPortal(int32 BreachId) const;
	const TArray<FDLBreachSpec>& GetOpenBreaches() const { return Breaches; }

	int32 AcquireInteriorSlot();
	void ReleaseInteriorSlot(int32 Slot);
	FVector GetSlotOrigin(int32 Slot) const;

	// ---- Raids and towns -----------------------------------------------------------------------------

	void RegisterTown(ADLTown* Town);
	void UnregisterTown(ADLTown* Town);
	void RegisterLane(ADLRaidLane* Lane);
	void UnregisterLane(ADLRaidLane* Lane);
	ADLTown* FindTown(FName TownId) const;
	/** Nearest raidable town in the same region, else the nearest raidable town (Hearthmere). */
	ADLTown* PickTownForRaid(const FVector& From, FName RegionId) const;
	ADLRaidLane* PickLane(ADLTown* Town, const FVector& From, FName FromRegion) const;
	const TArray<TWeakObjectPtr<ADLRaidLane>>& GetLanes() const { return Lanes; }
	const TArray<TWeakObjectPtr<ADLTown>>& GetTowns() const { return Towns; }

	/** Start a raid from a Breach (S overflow or SS march). Returns the raid (or the existing raid it stacked onto). */
	ADLTownRaid* StartRaid(const FDLBreachSpec& FromBreach, ADLTown* ForcedTown = nullptr);
	void NotifyRaidEnded(ADLTownRaid* Raid);
	const TArray<TWeakObjectPtr<ADLTownRaid>>& GetRaids() const { return Raids; }
	/** True if a point is within MarchRoutePlaceDistance of any active march route (defence placement). */
	bool IsNearMarchRoute(const FVector& Location, float Distance_cm) const;

	// ---- Rare / world bosses ---------------------------------------------------------------------------

	APawn* SpawnRareBoss(FName RowName = NAME_None);

	// ---- Loot / XP helpers ----------------------------------------------------------------------------

	void BroadcastLoot(const FDLLootResult& Result, const FVector& Location, const TArray<APawn*>& Recipients, FName SourceTag);
	int32 AllocateEventId() { return ++LastEventId; }

	// ---- Markers / announcements ----------------------------------------------------------------------

	UDLWorldEventsComponent* GetEvents() const;

	// ---- Save -----------------------------------------------------------------------------------------

	void RequestSave() { bSaveDirty = true; }
	/** bSync: write on this thread (shutdown / map change, where an async write may never finish). */
	void SaveNow(bool bSync = false);

	// ---- Delegates (server) ------------------------------------------------------------------------------

	UPROPERTY(BlueprintAssignable) FDLBreachEvent OnBreachOpened;
	UPROPERTY(BlueprintAssignable) FDLBreachClearedEvent OnBreachCleared;
	UPROPERTY(BlueprintAssignable) FDLBreachEvent OnBreachClosed;
	UPROPERTY(BlueprintAssignable) FDLRaidEvent OnRaidStarted;
	UPROPERTY(BlueprintAssignable) FDLRaidEvent OnRaidEnded;
	UPROPERTY(BlueprintAssignable) FDLTownEvent OnTownStateChanged;
	UPROPERTY(BlueprintAssignable) FDLLootRolledEvent OnLootRolled;
	UPROPERTY(BlueprintAssignable) FDLXPRewardEvent OnXPReward;

	// Debug
	FString DebugDump() const;
	void AdminAdvance(double Seconds);
	/** Admin / tests: a raid of this tier from a fake Breach at From (TownId None = picked like a real overflow). */
	ADLTownRaid* AdminStartRaid(EDLBreachTier Tier, FName TownId, const FVector& From);

private:
	bool bLastBreachGateOpen = true;   // only for the open/closed log line

	struct FRegionClock
	{
		double PeriodStart = 0.0;
		double RollOffset = 0.0;
		bool bRolledThisPeriod = false;
		double LastOccupied = -1e9;
	};
	struct FRareBossLive
	{
		TWeakObjectPtr<APawn> Pawn;
		int32 MarkerId = 0;
		double LeaveAt = 0.0;
		bool bEngaged = false;
		FName WorldBossRow;   // set for fixed world bosses
	};
	struct FWorldBossClock
	{
		double NextSpawnAt = 0.0;
		bool bWarned = false;
	};

	void LoadTables();
	void BuildRegionGraph();
	void RefreshPlayers();
	void TickRegions();
	void TickBreaches(float DeltaActive);
	void TickRareBosses();
	void TickWorldBosses();
	void ExpireBreach(int32 Index);
	void SwellBreach(FDLBreachSpec& Spec);
	bool RollTier(FName RegionId, EDLBreachTier& OutTier, FRandomStream& Rand) const;
	int32 ComputeLevel(FName RegionId, EDLBreachTier Tier) const;
	FName RollTheme(FName RegionId, FRandomStream& Rand) const;
	void RollModifiers(EDLBreachTier Tier, FRandomStream& Rand, TArray<FName>& Out) const;
	/** bRareBossOnly: only anchors flagged as rare-boss spots. */
	ADLBreachAnchor* PickAnchor(FName RegionId, FRandomStream& Rand, bool bRareBossOnly = false) const;
	FName PickRegionNear(FName FromRegion, FRandomStream& Rand) const;
	ADLBreachPortal* SpawnPortal(const FDLBreachSpec& Spec);
	void UpdateBreachMarker(const FDLBreachSpec& Spec);
	bool IsRegionOccupiedNearby(FName RegionId) const;
	void Load();
	void ApplyLoaded();
	/** Before any actor's EndPlay (map change, PIE end, shutdown): save while towns, buildings and raids are still registered. */
	void HandleWorldBeginTearDown(UWorld* InWorld);
	static FDLTownSave MakeTownSave(const ADLTown* Town);
	FDelegateHandle TearDownHandle;
	bool bShutdownSaved = false;
	/** Towns that unregistered (EndPlay) while the server still runs: kept so a later save does not drop them. */
	TMap<FName, FDLTownSave> DepartedTowns;

	bool bServer = false;
	bool bLoaded = false;
	double ActiveTime = 0.0;
	double SessionStart = 0.0;
	double NextPlayerRefresh = 0.0;
	double NextAutoSave = 0.0;
	double LastSaveAt = -1e9;
	double NextRareBossRoll = 0.0;
	double NextMarkerRefresh = 0.0;
	bool bSaveDirty = false;
	int32 LastEventId = 0;
	int32 LastOnlineCount = 0;

	TArray<TWeakObjectPtr<APawn>> PlayerPawns;
	TMap<FName, FRegionClock> RegionClocks;
	TMap<FName, TArray<FName>> RegionNeighbours;
	TArray<FName> RegionIds;

	TArray<TWeakObjectPtr<ADLBreachAnchor>> Anchors;
	TArray<FDLBreachSpec> Breaches;
	TMap<int32, TWeakObjectPtr<ADLBreachPortal>> Portals;
	TArray<bool> SlotsInUse;
	TArray<FDLRaidSpec> PendingRaids;   // overflow waiting for the 15-minute session rule

	TArray<TWeakObjectPtr<ADLTown>> Towns;
	TArray<TWeakObjectPtr<ADLRaidLane>> Lanes;
	TArray<TWeakObjectPtr<ADLTownRaid>> Raids;
	TArray<FRareBossLive> Bosses;
	TMap<FName, FWorldBossClock> WorldBossClocks;

	UPROPERTY(Transient) TObjectPtr<UDataTable> TiersTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ModifiersTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ThemesTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> RoomsTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> DefensesTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> DefenseBehavioursTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ServicesTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> RareBossTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> RegionsTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> WorldBossTable;
	UPROPERTY(Transient) TObjectPtr<class UDLWorldEventsSave> Loaded;
};
