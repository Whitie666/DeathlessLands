// Turns the world thread's spawn points (hidden ATargetPoints tagged "DLSpawn", "Kind:<X>", "Id:<Name>", "Region:<code>")
// into actors, on the server only:
//   Group / Named  -> ADLEnemySpawner (its own lazy activation, respawn and level range; schedules gate it through
//                     a per-row director event key "WS_<Id>")
//   NPC            -> ADLTownNPC (UDLQuestNPCComponent, NPCId = Id)
//   Crowd/Wildlife -> areas of ADLAmbientAgent, filled within 150 m of a player and emptied beyond 180 m,
//                     head count by schedule, capped per area and overall
//   Objective      -> ADLWorldSpawnPOI, only when the quest pack has no position for the objective target
//   Settlement     -> logged; the camp comes from its Group rows
// Startup is time-sliced (PointsPerTick). Schedule rows are re-evaluated when the game hour, night, season or the
// weather of their region changes (UDLWorldEnvironmentComponent). "Event" rows wait for SpawnEventById.
// Console: DL.Spawns (stats), DL.Spawns Event <Id>, DL.Spawns Despawn <Id>.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WorldSpawn/DLWorldSpawnTypes.h"
#include "DLWorldSpawnSubsystem.generated.h"

class ATargetPoint;
class ADLAmbientAgent;
class ADLEnemySpawner;
class UDataTable;
class ULevel;
class UDLEnemyDirectorSubsystem;
struct FDLSpawnEntry;

UCLASS()
class DEATHLESSLANDS_API UDLWorldSpawnSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLWorldSpawnSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/**
	 * Server: spawns an "Event" row (quest wave, raid, ferry ambush) by its spawn Id. Works for every kind; a Group or
	 * Named row gets an always-on spawner that wakes at once. Returns false for an unknown Id or one already spawned.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "World Spawns")
	bool SpawnEventById(FName Id);

	/** Server: removes what SpawnEventById made (living members of a spawner go with it). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "World Spawns")
	bool DespawnEventById(FName Id);

	/** True once every spawn point has been processed. */
	UFUNCTION(BlueprintPure, Category = "World Spawns")
	bool IsStartupComplete() const { return bStarted && PendingCursor >= Pending.Num(); }

	/** The enemy spawner made for a Group / Named row (nullptr when none, or placed by the editor script). */
	UFUNCTION(BlueprintPure, Category = "World Spawns")
	ADLEnemySpawner* FindSpawnerForRow(FName Id) const;

	/** Stats text for DL.Spawns. */
	FString BuildStatsString() const;

	/**
	 * Any machine (server, listen host, client): true when world spawns place the animals on this map, so the old local
	 * wildlife (UDLWildlifeSubsystem) must not spawn any. Settings bWorldSpawnOwnsAnimals + bEnabled + bSpawnWildlife,
	 * and the map has world spawn points (or replicated ambient agents). Latched once seen; rescans at most every 5 s.
	 */
	bool OwnsAmbientAnimals() const;

	/** OwnsAmbientAnimals() for the world of WorldContext; false when world spawns are off (no subsystem). */
	static bool DoesWorldSpawnOwnAnimals(const UObject* WorldContext);

	/**
	 * Wandering agents ask for their next leg here (shared per-frame budget of path queries).
	 * Navmesh path to a random point within Radius_cm of Home, or a ground-traced straight leg without navmesh,
	 * or a flat leg at Home's height on water. False when the budget is used up or no point was found.
	 */
	bool RequestWanderPath(const FVector& From, const FVector& Home, float Radius_cm, bool bWater, TArray<FVector>& OutPoints);

private:
	struct FPendingPoint
	{
		TWeakObjectPtr<ATargetPoint> Point;
		EDLWorldSpawnKind TagKind = EDLWorldSpawnKind::Unknown;
		FName Id;
		FName Region;
		FString Path;   // "Id|Region|X|Y|Z" (10 cm grid), key of GatheredPointPaths
	};

	/** One processed spawn point. */
	struct FRecord
	{
		FName Id;
		FName RowKey;
		FName RegionCode;
		FName EnvRegion;          // DT_WorldRegions row, for weather
		EDLWorldSpawnKind Kind = EDLWorldSpawnKind::Unknown;
		FDLWorldSpawnSchedule Schedule;
		FTransform Transform;
		TWeakObjectPtr<AActor> Actor;   // spawner / NPC / POI
		FName GateKey;                  // director event key for scheduled spawners
		int32 AreaIndex = INDEX_NONE;
		bool bEventPending = false;     // Event row not spawned yet
		bool bScheduleActive = true;
		bool bOneOffWave = false;       // Group with Respawn_s "0": a fresh wave each time its schedule switches on
		/** False while the actor stands at the table height because no ground was found (its World Partition cell was not
		 *  streamed in at startup). TickGrounding puts it on the ground once a player is near. */
		bool bGrounded = true;
		FName On;                       // the row's On column (ground / water / table)
		float GroundLift_cm = 0.f;      // capsule half height (NPCs), 0 for spawners and POIs
	};

	/** A Crowd or Wildlife row: the agents it keeps around its point. */
	struct FArea
	{
		int32 RecordIndex = INDEX_NONE;
		FName Id;
		FVector Center = FVector::ZeroVector;
		float Radius_cm = 3500.f;
		FString Body;
		bool bCrowd = true;
		bool bWater = false;
		bool bNear = false;
		bool bCenterGrounded = false;   // Center traced onto the ground (done when a player first comes near)
		FName On;
		bool bEnabled = true;           // false for Event rows until SpawnEventById
		int32 DayCount = 0;
		int32 NightCount = 0;
		int32 CountMin = 0;
		int32 CountMax = 0;
		int32 Rolled = -1;              // wildlife: count rolled for the current activation
		int32 LookSerial = 0;           // townsfolk: next look slot for this crowd (every new agent is a new person)
		bool bAnimal = false;           // Model "Animal pack ...": kept out of safe towns
		bool bTownRulesChecked = false; // town / start rules applied (when a player first comes near: places are loaded then)
		bool bBlockedInTown = false;    // wildlife or animals inside a safe town: never fills
		float CountScale = 1.f;         // < 1 near the hero start spot
		TArray<TWeakObjectPtr<ADLAmbientAgent>> Agents;
	};

	/** Clock sample from UDLWorldEnvironmentComponent. */
	struct FEnvSample
	{
		float Hour = 12.f;
		bool bNight = false;
		int32 Season = INDEX_NONE;
		uint32 WeatherHash = 0;
		bool bValid = false;
	};

	// Startup
	void LoadTables();
	void GatherPoints(UWorld& World);
	/** Queues a tagged target point once (keyed by id, region and position, so a World Partition cell that streams in again adds nothing). */
	bool AddPendingPoint(ATargetPoint* TP, int32& InOutBroken);
	/** World Partition / level streaming: points in a level (cell) added after begin play are processed too. */
	void HandleLevelAddedToWorld(ULevel* Level, UWorld* InWorld);
	/** The enemy director's night flag changed (environment sync or dl.EnemyAI.Night): re-sample the schedules now. */
	UFUNCTION()
	void HandleDirectorNightChanged(bool bIsNight);
	void ProcessPendingPoints(int32 Budget);
	void ProcessPoint(const FPendingPoint& P);
	const FDLWorldSpawnRow* FindRow(FName Id, FName Region, FName& OutRowKey) const;
	void Dispatch(int32 RecordIndex, const FDLWorldSpawnRow& Row);

	// Kinds
	bool SpawnEnemySpawner(int32 RecordIndex, const FDLWorldSpawnRow& Row, bool bForEvent);
	bool BuildGroupEntries(const FDLWorldSpawnRow& Row, FName Id, TArray<FDLSpawnEntry>& OutEntries) const;
	bool BuildNamedEntry(FName NamedId, int32 Count, const FDLWorldSpawnRow* NamedRow, FDLSpawnEntry& OutEntry) const;
	bool SpawnTownNPC(int32 RecordIndex, const FDLWorldSpawnRow& Row);
	bool SpawnObjectivePOI(int32 RecordIndex, const FDLWorldSpawnRow& Row);
	bool CreateArea(int32 RecordIndex, const FDLWorldSpawnRow& Row);

	// Areas
	void TickAreas(float DeltaTime);
	void UpdateArea(int32 AreaIndex, int32& SpawnBudget);
	int32 DesiredCount(FArea& Area) const;
	/** Town rules for an area: wildlife/animals refused inside safe towns, thinner crowds at the hero start. */
	void ApplyTownRules(FArea& Area);
	bool SpawnAgent(int32 AreaIndex);
	void ClearArea(FArea& Area);
	void RefreshPlayerLocations();
	float NearestPlayerDistSq(const FVector& Location) const;

	// Schedules
	void TickSchedules(float DeltaTime);
	FEnvSample SampleEnvironment() const;
	void LogSummary() const;
	bool IsWeatherOnFor(const FRecord& R) const;
	bool IsRecordActiveNow(const FRecord& R) const;
	void ApplySchedules();

	// Grounding (World Partition: the terrain under far points is not loaded at startup)
	void TickGrounding(float DeltaTime);
	/** Terrain / static mesh under Location within the snap range; water surfaces are skipped (the ocean under the
	 *  islands is a WorldStatic water body at sea level and used to catch every trace over unloaded terrain). */
	bool TraceGround(const FVector& Location, FVector& OutGround) const;

	// Helpers
	/** bOutGrounded (optional): false when neither navmesh nor ground was found and the table height was kept. */
	FVector PlaceOnGround(const FVector& Location, FName On, float LiftAbove_cm, bool* bOutGrounded = nullptr) const;
	bool PickRandomPointNear(const FVector& Home, float Radius_cm, bool bWater, FVector& Out) const;
	FSoftObjectPath ResolveBody(const FString& Body);
	FName RegionIdFor(FName RegionCode) const;
	/** Point location placed per the On column, raised by LiftAbove_cm; yaw from the row (or a hand-rotated point). */
	FTransform MakeSpawnTransform(const FRecord& R, const FDLWorldSpawnRow& Row, float LiftAbove_cm, bool* bOutGrounded = nullptr) const;
	/** Records the grounding result of a freshly spawned record (queued for TickGrounding when not grounded). */
	void NoteGrounding(int32 RecordIndex, FName On, float LiftAbove_cm, bool bGrounded);
	int32 FindRecordIndex(FName Id) const;

	UPROPERTY(Transient) TObjectPtr<UDataTable> SpawnTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> NamedTable;

	TArray<FPendingPoint> Pending;
	int32 PendingCursor = 0;
	TArray<FRecord> Records;
	TMultiMap<FName, int32> RecordsById;
	TArray<FArea> Areas;
	int32 AreaCursor = 0;
	float AreaPassTimer = 0.f;
	bool bAreaPassRunning = false;
	TArray<FVector> PlayerLocations;
	int32 TotalAgents = 0;
	TArray<int32> UngroundedRecords;
	float GroundingTimer = 0.f;
	int32 GroundedLater = 0;
	/** Areas kept empty by the town rules (wildlife / animals in a safe town). */
	int32 AreasBlockedInTowns = 0;
	int32 PathQueriesThisFrame = 0;

	TSet<FName> PlacedSpawnerRows;   // SourceRow of spawners already in the level
	TSet<FName> NamedInGroups;       // NM_ rows used inside a Group composition
	TSet<FName> SpawnedPOIIds;
	TSet<FName> WeatherRegions;      // regions with weather-scheduled rows (sampled for changes)
	TMap<FString, TArray<FSoftObjectPath>> BodyPatternCache;

	FEnvSample LastEnv;
	float ScheduleTimer = 0.f;
	/** Set once the director broadcast a night change; from then on its flag is the day/night source. */
	bool bDirectorNightKnown = false;
	TWeakObjectPtr<UDLEnemyDirectorSubsystem> NightDirector;

	// World Partition / level streaming
	FDelegateHandle LevelAddedHandle;
	TSet<FString> GatheredPointPaths;

	// Animal ownership (OwnsAmbientAnimals), also used on clients
	mutable bool bMapHasSpawnPoints = false;
	mutable double NextSpawnPointScanAt = 0.0;
	bool bStarted = false;
	bool bSummaryLogged = false;
	double StartupBeganAt = 0.0;

	// Stats
	int32 CountByKind[8] = {};
	int32 SpawnedByKind[8] = {};
	int32 SkippedByKind[8] = {};
	int32 MissingRows = 0;
	int32 KindMismatches = 0;
	int32 UnknownSchedules = 0;
};
