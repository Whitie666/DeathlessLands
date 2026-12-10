// World spawn points (DT_WorldSpawns + the hidden "DLSpawn" ATargetPoints of L_DeathlessLands): row struct and
// the pure parsing helpers for its text columns. Everything in FDLWorldSpawnParse is free of UObjects and world
// state, so DLWorldSpawnTests.cpp can unit test it ("DeathlessLands.WorldSpawn.*").
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "AI/DLEnemyAITypes.h"   // EDLIdleMode
#include "DLWorldSpawnTypes.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogDLWorldSpawn, Log, All);

/** The Kind column / the "Kind:<X>" tag of a spawn point. */
UENUM(BlueprintType)
enum class EDLWorldSpawnKind : uint8
{
	Unknown,
	NPC,        // quest giver / vendor / board: ADLTownNPC
	Crowd,      // ambient townsfolk (and town animals): ADLAmbientAgent areas, day/night head count
	Group,      // enemy spawn group: ADLEnemySpawner
	Named,      // named monster: ADLEnemySpawner with one named entry
	Settlement, // enemy camp outline: logged only, the camp comes from its Group rows
	Wildlife,   // passive animals: ADLAmbientAgent areas, random head count while the schedule is on
	Objective   // quest objective position: ADLWorldSpawnPOI when the quest pack has no position for it
};

/**
 * One row of DT_WorldSpawns (datatables/DT_WorldSpawns.csv, a copy of the world thread's spawns.csv).
 * The row name is the spawn Id (the CSV "Name" column, first column, as in every other DeathlessLands table);
 * the 15 NPC names that appear in several regions get "<Name>__<Region>" as row name (see the README).
 * Every other column is a property with the same name. Text columns that hold ranges ("3-5", "14/2",
 * "20-45 min", "06-19") are strings so that every one of the 1,483 rows imports; FDLWorldSpawnParse reads them.
 */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLWorldSpawnRow : public FTableRowBase
{
	GENERATED_BODY()

	/** Region code (SA, GV, MW ... GK). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FName Region;
	/** NPC, Crowd, Group, Named, Settlement, Wildlife, Objective. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FName Kind;
	/** Table metres, Y north (UE cm = X*100, -Y*100, Z*100). The level's target point is the authority. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") float X_m = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") float Y_m = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") float Z_m = 0.f;
	/** Table-space degrees (Y north). UE yaw = YawSign (settings, -1) x Yaw. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") float Yaw = 0.f;
	/** Group spread / wander radius / objective radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") float Radius_m = 0.f;
	/** ground (snap to navmesh/terrain), table (keep the table height: roofs, decks, rails), water (keep, no snap). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FName On;
	/** Display name (NPC, Named), composition (Group), objective type (Objective), AmbientLife label (Crowd). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Label;
	/** NPC role / Group formation (Solo, Camp, Pack...) / Crowd behaviour text / Objective quest id. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Role;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Services;
	/** "3-5", "1", or "14/2" (Crowd: day/night head count). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Count;
	/** "4-6" or "41". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Level;
	/** Seconds ("60") or "20-45 min" (Named). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Respawn_s;
	/** Always, Day, Night, Dawn+Dusk, Dusk+Night, Event, Storm, Sandstorm, "Day (summer)", or an hour span "06-19". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Schedule;
	/** NPC routines (display only). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Day;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Night;
	/** Named: base enemy row. NPC/Crowd: look notes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Model;
	/** Skeletal mesh path, or "@Folder/Prefix*" = any SkeletalMesh matching /Game/Folder/Prefix*. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Body;
	/** Named: named item. Objective: target id (NPC_x, Prop_x, Route_x...). Group: free note. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "World Spawn") FString Note;
};

/** One "Mob_Deserter x8" part of a Group composition. */
struct DEATHLESSLANDS_API FDLWorldSpawnCompositionEntry
{
	FName EnemyId;
	int32 CountMin = 1;
	int32 CountMax = 1;
	/** NM_ row: a named monster, resolved through DT_AllNamedMonsters / the Named rows. */
	bool bNamed = false;
};

enum class EDLWorldSpawnScheduleType : uint8
{
	Always,
	Day,
	Night,
	Dawn,       // "Dawn"
	Dusk,       // "Dusk"
	DawnDusk,   // "Dawn+Dusk", "Dusk+Dawn"
	DuskNight,  // "Dusk+Night", "Dusk-Night"
	Hours,      // "06-19", wraps past midnight when Start > End ("16-03")
	Event,      // quest / raid only: never auto-spawned
	Weather     // "Storm", "Sandstorm", "Snow weather": while that weather is on in the row's region
};

/** Hours of the dawn and dusk windows (game time, 24 h). */
struct DEATHLESSLANDS_API FDLWorldSpawnDayParts
{
	float DawnStart = 5.f;
	float DawnEnd = 8.f;
	float DuskStart = 17.f;
	float DuskEnd = 21.f;
};

/** A parsed Schedule column. */
struct DEATHLESSLANDS_API FDLWorldSpawnSchedule
{
	EDLWorldSpawnScheduleType Type = EDLWorldSpawnScheduleType::Always;
	int32 StartHour = 0;
	int32 EndHour = 24;
	/** Weather schedules: the keyword (Storm, Sandstorm, Snow...). UDLWorldSpawnSettings::WeatherKeywords maps it to weather rows. */
	FName WeatherKeyword;
	/** Bit per EDLSeason (Spring 1, Summer 2, Fall 4, Winter 8). "Day (summer)" = Day + Summer only, "Winter" = Always in winter. */
	uint8 SeasonMask = 0x0F;
	/** False when the text was not understood (treated as Always, logged once). */
	bool bRecognised = true;

	bool IsEvent() const { return Type == EDLWorldSpawnScheduleType::Event; }
	bool IsWeather() const { return Type == EDLWorldSpawnScheduleType::Weather; }
	/** True when the schedule never changes (no clock, weather or season needed). */
	bool IsAlways() const { return Type == EDLWorldSpawnScheduleType::Always && SeasonMask == 0x0F; }

	/**
	 * Pure. Hour = game time 0..24, bNight from the environment clock, bWeatherActive = the row's weather is on in
	 * its region, SeasonIndex = (int32)EDLSeason or INDEX_NONE (unknown: season notes are ignored).
	 * Event schedules are never active here: they spawn only through UDLWorldSpawnSubsystem::SpawnEventById.
	 */
	bool IsActive(float Hour, bool bNight, bool bWeatherActive, int32 SeasonIndex = INDEX_NONE,
		const FDLWorldSpawnDayParts& Parts = FDLWorldSpawnDayParts()) const;
};

/** Pure text parsers for DT_WorldSpawns columns and spawn point tags. */
struct DEATHLESSLANDS_API FDLWorldSpawnParse
{
	/** "3-5" -> 3,5. "6" -> 6,6. "20-45 min" -> 20,45 (unit words ignored). "" / "14/2" / junk -> false. Max >= Min. */
	static bool ParseRange(const FString& Text, int32& OutMin, int32& OutMax);

	/** Respawn text to seconds: "60" -> 60,60. "20-45 min" -> 1200,2700. "2 h" -> 7200. Empty -> false. */
	static bool ParseDurationRange(const FString& Text, float& OutMinSeconds, float& OutMaxSeconds);

	/** Crowd head count "14/2" -> 14 day, 2 night. A single number counts for both. */
	static bool ParseDayNightCount(const FString& Text, int32& OutDay, int32& OutNight);

	/**
	 * Schedule column (see FDLWorldSpawnSchedule). Empty = Always. Understood: Always, Day, Night, Dawn, Dusk, Dawn+Dusk,
	 * Dusk+Dawn, Dusk+Night, Dusk-Night, Event, Storm, Sandstorm, "<Word> weather", a season alone (Spring, Winter...),
	 * an hour span "06-19" / "20-06", each optionally followed by a season note "(summer)", "(not winter)".
	 */
	static FDLWorldSpawnSchedule ParseSchedule(const FString& Text);

	/** True when Hour (0..24) is inside [Start, End), wrapping past midnight when Start > End. Start == End = all day. */
	static bool IsHourInSpan(float Hour, float Start, float End);

	/**
	 * Group composition ("Mob_Deserter x8, Elite_DeserterCaptain x1", "NM_SC_Widowmaker + Mob_BreachRaider x2",
	 * "Mob_RestlessDead (3 waves of 4/6/8)"). Text in brackets is dropped; parts split on ',' and '+'.
	 * A part with "xN" spawns N; a lone part with no count uses the row's Count range (GroupMin..GroupMax);
	 * parts without a count in a multi-part list spawn 1 (the enemy-ai pack's generator rules).
	 * The keyword "elite" (pick the region's elite) is skipped and reported through OutSkipped.
	 */
	static void ParseComposition(const FString& Label, int32 GroupMin, int32 GroupMax,
		TArray<FDLWorldSpawnCompositionEntry>& Out, TArray<FString>* OutSkipped = nullptr);

	/** Group formation (Role column) to the spawner's idle mode: Solo/Camp/Nest/Den/WorldBoss... Guard, Roam/Scatter Wander, Pack, Ambush. */
	static EDLIdleMode RoleToIdleMode(const FString& Role);

	/** Kind column / tag text to the enum (case-insensitive). */
	static EDLWorldSpawnKind ParseKind(const FString& Text);

	/**
	 * Reads the spawn point tags: SpawnTag ("DLSpawn") must be present; "Kind:<X>", "Id:<Name>", "Region:<code>".
	 * Returns false when the tag or the Id is missing.
	 */
	static bool ParsePointTags(const TArray<FName>& Tags, FName SpawnTag, EDLWorldSpawnKind& OutKind, FName& OutId, FName& OutRegion);

	/** Drops the characters a DataTable row name cannot hold (the CSV importer strips " ' , space tab newline). */
	static FString SanitizeRowKey(const FString& Name);

	/** DataTable row name for a spawn: Name, or "Name__Region" for a name used in several regions (sanitized). */
	static FName MakeRowKey(const FString& Name, const FString& Region, bool bNameUsedInSeveralRegions);

	/** "@Folder/Prefix*" body pattern? */
	static bool IsBodyPattern(const FString& Body);

	/** "@AssetsvilleTown/Meshes/Characters/SK_citizen_female_*" -> "/Game/AssetsvilleTown/Meshes/Characters", "SK_citizen_female_*". */
	static bool SplitBodyPattern(const FString& Body, FString& OutPackagePath, FString& OutNameWildcard);

	/** "/Game/Warrior/Mesh/SK_Warrior" -> "/Game/Warrior/Mesh/SK_Warrior.SK_Warrior" (already dotted paths are kept). */
	static FString ToObjectPath(const FString& PackageOrObjectPath);
};
