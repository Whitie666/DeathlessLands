// Project Settings > Game > DeathlessLands World Spawns. Saved to Config/DefaultGame.ini
// ([/Script/DeathlessLands.DLWorldSpawnSettings], see worldspawn/Config/DefaultGame_WorldSpawn.ini).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/SoftObjectPtr.h"
#include "DLWorldSpawnSettings.generated.h"

class UDataTable;
class UAnimInstance;
class UAnimSequenceBase;
class UStaticMesh;

/** Animation for bodies whose mesh path starts with MeshPathPrefix (longest prefix wins). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLWorldSpawnAnimRule
{
	GENERATED_BODY()

	/** "/Game/Warrior/" or a full mesh path. Case-insensitive. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") FString MeshPathPrefix;
	/** Anim Blueprint. It reads speed from GetOwningActor()->GetVelocity() (agents set their root velocity). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") TSoftClassPtr<UAnimInstance> AnimClass;
	/** Without an AnimClass: looping single-node idle and walk clips (agents switch between them). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") TSoftObjectPtr<UAnimSequenceBase> IdleAnim;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") TSoftObjectPtr<UAnimSequenceBase> WalkAnim;
	/** Mesh yaw relative to the actor (-90 for meshes that face +Y like the UE mannequin, 0 for +X). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") float MeshYaw = -90.f;
	/** Wander speed for agents with this body (cm/s). 0 = AgentWalkSpeed_cms. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") float WalkSpeed_cms = 0.f;
	/** >= 0: hold IdleAnim still at this time (s) instead of looping it. For bodies that only have a pose sheet
	 *  (AssetsvilleTown A_characterPoses), so they stand in a natural pose instead of a T-pose. -1 = play normally. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") float IdlePoseTime = -1.f;

	// ---- farm_animals (8 Dec): livelier single-node animals, no AnimBP needed ----
	/** Extra standing clips (graze, chew, look around, idle break). While standing the agent plays one of them once
	 *  every IdleVariantEvery_s (random 0.6x..1.4x), then returns to the IdleAnim loop. Local only, never replicated. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") TArray<TSoftObjectPtr<UAnimSequenceBase>> IdleVariants;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body", meta = (Units = "s")) float IdleVariantEvery_s = 9.f;
	/** Agents in a water area ("On" = water) loop this instead of WalkAnim while moving (and IdleAnim while still). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") TSoftObjectPtr<UAnimSequenceBase> SwimAnim;
	/** Ground speed (cm/s) at which WalkAnim's feet do not slide. > 0: the walk clip plays at Speed / WalkAnimSpeed_cms
	 *  (clamped 0.6..1.6). 0 = rate 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body", meta = (Units = "cm/s")) float WalkAnimSpeed_cms = 0.f;
};

/** spawn_models.json: the Body column holds the first mesh of a rule; any of its meshes may be used for variety. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLWorldSpawnBodyVariants
{
	GENERATED_BODY()

	/** Exactly as in the Body column ("/Game/AssetsvilleTown/Meshes/Characters/SK_farmer_male_01"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") FString Body;
	/** Other meshes picked at random together with Body (package or object paths). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") TArray<FString> Alternatives;
};

/** Schedule keyword ("Storm", "Sandstorm", "Snow" from "Snow weather") to the DT_WeatherTypes rows that switch it on. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLWorldSpawnWeatherKeyword
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule") FName Keyword;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Schedule") TArray<FName> Weathers;
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands World Spawns"))
class DEATHLESSLANDS_API UDLWorldSpawnSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLWorldSpawnSettings();

	static const UDLWorldSpawnSettings* Get() { return GetDefault<UDLWorldSpawnSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** Rule for a concrete mesh path (longest matching prefix), or nullptr. */
	const FDLWorldSpawnAnimRule* FindAnimRule(const FString& MeshObjectPath) const;
	/** Does Weather (a DT_WeatherTypes row) switch on schedules with this keyword? */
	bool WeatherMatchesKeyword(FName Keyword, FName Weather) const;
	/** Body plus its alternatives (object paths), or just Body when no variants are listed. */
	void GetBodyChoices(const FString& Body, TArray<FString>& OutObjectPaths) const;

	// ---- Master switches ----------------------------------------------------------------------

	UPROPERTY(Config, EditAnywhere, Category = "General") bool bEnabled = true;
	/** Tag every world spawn point carries. */
	UPROPERTY(Config, EditAnywhere, Category = "General") FName SpawnPointTag = TEXT("DLSpawn");
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bSpawnGroups = true;
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bSpawnNamed = true;
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bSpawnNPCs = true;
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bSpawnCrowds = true;
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bSpawnWildlife = true;
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bSpawnObjectivePOIs = true;
	/**
	 * World spawns own the animals (owner decision 6): on a map that has world spawn points, the old local wildlife
	 * (UDLWildlifeSubsystem: deer, foxes, crows, town pigs around Hearthmere) spawns nothing, so animals are never
	 * doubled. Needs bEnabled and bSpawnWildlife. Off = the old wildlife runs next to the Wildlife rows again.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bWorldSpawnOwnsAnimals = true;
	/** Log every point (Verbose) on top of the startup summary. */
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bLogEveryPoint = false;

	// ---- Tables -------------------------------------------------------------------------------

	/** DT_WorldSpawns (row struct DLWorldSpawnRow). */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLWorldSpawnRow"))
	TSoftObjectPtr<UDataTable> WorldSpawnsTable;

	/** Optional: DT_AllNamedMonsters (FSA_NamedMonstersRow, all DT_<R>_NamedMonsters). Gives named monsters their scale,
	 *  stars, HP/damage mults, drop chance, aggro profile and colour, and resolves NM_ parts of Group compositions. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.SA_NamedMonstersRow"))
	TSoftObjectPtr<UDataTable> NamedMonstersTable;

	/** Region code (Region column, "SA") to region row (DT_WorldRegions, "R_Hearthmere"): spawner RegionId and weather lookups. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TMap<FName, FName> RegionIdByCode;

	// ---- Performance --------------------------------------------------------------------------

	/** Startup is time-sliced: at most this many spawn points are turned into actors per server frame. */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (ClampMin = "1")) int32 PointsPerTick = 16;
	/** Crowd/wildlife areas checked per frame (distance + head count). */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (ClampMin = "1")) int32 AreasPerTick = 48;
	/** A full pass over the areas starts at most this often. */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "s")) float AreaPassInterval_s = 0.5f;
	/** Agents spawned per frame, all areas together. */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (ClampMin = "1")) int32 AgentSpawnsPerTick = 2;
	/** Navmesh path queries for wandering agents per frame. */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (ClampMin = "1")) int32 PathQueriesPerTick = 6;
	/** Real seconds between clock/weather samples; the schedules re-evaluate when the game hour, night, season or weather changed. */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "s")) float ScheduleCheckInterval_s = 5.f;

	// ---- Enemies (Group, Named) ---------------------------------------------------------------

	/** Skip a row when an ADLEnemySpawner with SourceRow == Id is already in the level (placed by place_enemy_spawners.py). */
	UPROPERTY(Config, EditAnywhere, Category = "Enemies") bool bSkipRowsWithPlacedSpawner = true;
	/** Respawn_s "0" (one-off waves): seconds until a killed member comes back. Large = never during the event. */
	UPROPERTY(Config, EditAnywhere, Category = "Enemies", meta = (Units = "s")) float NoRespawnSeconds = 10000000.f;
	/** Activate radius for Role = WorldBoss groups and standalone named monsters (enemy-ai generator values). */
	UPROPERTY(Config, EditAnywhere, Category = "Enemies", meta = (Units = "m")) float WorldBossActivateRadius_m = 260.f;
	UPROPERTY(Config, EditAnywhere, Category = "Enemies", meta = (Units = "m")) float NamedActivateRadius_m = 220.f;
	/** Named monsters with no DT_AllNamedMonsters row: mesh scale (same model, bigger). */
	UPROPERTY(Config, EditAnywhere, Category = "Enemies") float NamedFallbackMeshScale = 1.5f;

	// ---- Schedules ----------------------------------------------------------------------------

	/** Weather schedules: keyword -> weather rows. A keyword with no entry matches a weather row named W_<Keyword>. */
	UPROPERTY(Config, EditAnywhere, Category = "Schedule") TArray<FDLWorldSpawnWeatherKeyword> WeatherKeywords;
	UPROPERTY(Config, EditAnywhere, Category = "Schedule") float DawnStartHour = 5.f;
	UPROPERTY(Config, EditAnywhere, Category = "Schedule") float DawnEndHour = 8.f;
	UPROPERTY(Config, EditAnywhere, Category = "Schedule") float DuskStartHour = 17.f;
	UPROPERTY(Config, EditAnywhere, Category = "Schedule") float DuskEndHour = 21.f;
	/** Game hour used when the world has no UDLWorldEnvironmentComponent (test maps). */
	UPROPERTY(Config, EditAnywhere, Category = "Schedule") float FallbackHour = 12.f;

	// ---- Placement ----------------------------------------------------------------------------

	/** UE yaw = YawSign x Yaw column (the table is Y north, UE Y points south). */
	UPROPERTY(Config, EditAnywhere, Category = "Placement") float YawSign = -1.f;
	/** A target point rotated by hand in the editor (yaw not 0) wins over the Yaw column. */
	UPROPERTY(Config, EditAnywhere, Category = "Placement") bool bPreferPointRotation = true;
	/** On = ground: search this far up and down for the navmesh / terrain under the point. */
	UPROPERTY(Config, EditAnywhere, Category = "Placement", meta = (Units = "cm")) float GroundSnapUp_cm = 1000.f;
	UPROPERTY(Config, EditAnywhere, Category = "Placement", meta = (Units = "cm")) float GroundSnapDown_cm = 5000.f;

	// ---- Bodies -------------------------------------------------------------------------------

	UPROPERTY(Config, EditAnywhere, Category = "Body") TArray<FDLWorldSpawnAnimRule> AnimRules;
	/** Used when no rule matches (or the rule has no anim). */
	UPROPERTY(Config, EditAnywhere, Category = "Body") TSoftClassPtr<UAnimInstance> DefaultAnimClass;
	UPROPERTY(Config, EditAnywhere, Category = "Body") float DefaultMeshYaw = -90.f;
	UPROPERTY(Config, EditAnywhere, Category = "Body") TArray<FDLWorldSpawnBodyVariants> BodyVariants;
	/** Skeletal mesh visible distance (cm, 0 = engine default). */
	UPROPERTY(Config, EditAnywhere, Category = "Body", meta = (Units = "cm")) float BodyCullDistance_cm = 15000.f;

	// ---- Town NPCs ----------------------------------------------------------------------------

	/** Actor tag on NPCs and crowd agents (ADLTown hides "TownNPC" actors when a town falls). Empty = none. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC") FName TownFolkTag = TEXT("TownNPC");
	UPROPERTY(Config, EditAnywhere, Category = "NPC", meta = (Units = "cm")) float NPCCapsuleRadius_cm = 34.f;
	UPROPERTY(Config, EditAnywhere, Category = "NPC", meta = (Units = "cm")) float NPCCapsuleHalfHeight_cm = 88.f;
	UPROPERTY(Config, EditAnywhere, Category = "NPC", meta = (Units = "m")) float NPCNetCullDistance_m = 200.f;
	/** Quest boards (Model "Prop" or Services "Board"): shown with this mesh instead of a body. Empty = invisible board. */
	UPROPERTY(Config, EditAnywhere, Category = "NPC") TSoftObjectPtr<UStaticMesh> BoardMesh;

	// ---- Ambient agents (Crowd, Wildlife) ------------------------------------------------------

	/** An area fills when a player is within this distance of its centre... */
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (Units = "m")) float AgentSpawnDistance_m = 150.f;
	/** ...and empties when every player is farther than this. */
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (Units = "m")) float AgentDespawnDistance_m = 180.f;
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (ClampMin = "0")) int32 MaxAgentsPerArea = 12;
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (ClampMin = "0")) int32 MaxAgentsTotal = 250;
	/** Wildlife areas and animal crowds (Model "Animal pack ...": pigs, chickens, dogs, goats...) stay out of safe towns
	 *  (DT_WorldLocations Kind = Town radius + TownAnimalMargin_m). Carts, sleds and bird swarms are not animals here. */
	UPROPERTY(Config, EditAnywhere, Category = "Agents") bool bNoAnimalsInTowns = true;
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (Units = "m")) float TownAnimalMargin_m = 30.f;
	/** Crowd areas whose centre is this close to the hero start spot (Ember Square)... */
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (Units = "m")) float StartCrowdRadius_m = 45.f;
	/** ...get their head counts scaled by this (rounded up). Ember Square had ~28 townsfolk + pigeons around the start. */
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (ClampMin = "0", ClampMax = "1")) float StartCrowdScale = 0.35f;
	/** Crowd rows are a district point: agents wander this far around it (Radius_m wins when set). */
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (Units = "m")) float CrowdRadius_m = 35.f;
	UPROPERTY(Config, EditAnywhere, Category = "Agents") float AgentWalkSpeed_cms = 110.f;
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (Units = "s")) float AgentIdleMin_s = 4.f;
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (Units = "s")) float AgentIdleMax_s = 14.f;
	/** Longest single wander leg (cm); keeps paths short and cheap. */
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (Units = "cm")) float AgentMaxLeg_cm = 2500.f;
	UPROPERTY(Config, EditAnywhere, Category = "Agents", meta = (Units = "m")) float AgentNetCullDistance_m = 160.f;

	// ---- Quest objectives ---------------------------------------------------------------------

	/** Objective targets with these prefixes already have a live position (NPCs, enemies, items...): no POI. */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") TArray<FString> NonPlaceTargetPrefixes;
	/** Objective types (Label column) that never need a place. */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") TArray<FName> ObjectiveTypesWithoutPOI;
	/** Also spawn a POI when DT_QuestPOIs already has a table position for the target (off: the table is enough). */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") bool bPOIEvenWithTablePosition = false;
};
