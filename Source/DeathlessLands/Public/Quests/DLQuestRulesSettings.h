// DeathlessLands - Project Settings > Game > DeathlessLands Quest Rules (R5 group 5, quests-crafting gaps).
// Server rules that report quest objectives no other system reports (dungeon / raid clears, camp Break, Escort,
// Chase, Avoid, Catch, Herd, Emote, LandingRoll) and the dungeon / raid lockout gate. Stored in DefaultGame.ini under
// [/Script/DeathlessLands.DLQuestRulesSettings]. Every value has a working default, nothing has to be set.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLQuestRulesSettings.generated.h"

class UDataTable;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Quest Rules"))
class DEATHLESSLANDS_API UDLQuestRulesSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLQuestRulesSettings() { CategoryName = TEXT("Game"); }
	static const UDLQuestRulesSettings* Get() { return GetDefault<UDLQuestRulesSettings>(); }

	// ---------------- Dungeons and raids ----------------
	/** Master switch for the dungeon / raid clear + lockout rules. */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") bool bDungeonRules = true;
	/** Area of a dungeon when its location row has no DiscoverRadius_m (metres, 2D around the location). */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") float DefaultDungeonRadius_m = 120.f;
	/**
	 * Extra dungeons (or overrides) by id: DungeonId -> location id (DT_WorldLocations / DT_QuestPOIs / Waystone).
	 * Every ClearDungeon / ClearRaid quest step with a Location is added automatically.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") TMap<FName, FName> ExtraDungeonLocations;
	/**
	 * The final boss of a dungeon, by enemy id or named id -> DungeonId. A kill of that enemy anywhere clears the dungeon.
	 * Without an entry, the first Boss-rank kill inside the dungeon area clears it.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") TMap<FName, FName> DungeonFinalBosses;
	/** Ids that are raids (weekly lockout, ClearRaid). Ids starting with RAID_ are raids too. */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") TArray<FName> RaidIds = { TEXT("D_HeartOfTheScar") };
	/** Start the lockout when the dungeon is cleared (Whitie: "24 real hours after looting"). */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") bool bLockoutOnClear = true;
	/** Also start it when a hero enters (off: entering is free, only the clear locks you out). */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") bool bLockoutOnEntry = false;
	/** Heroes inside the area when it is cleared get the lockout (and group credit through the quest fan-out). */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") bool bLockoutWholeAreaOnClear = true;
	/** A locked-out hero inside a dungeon area is put back this far outside its edge (metres). */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") float LockoutPushOut_m = 15.f;
	/** Red / upgrade dungeons (D_Red*) are repeatable trials: no lockout. */
	UPROPERTY(Config, EditAnywhere, Category = "Dungeons") bool bNoLockoutForRedDungeons = true;

	// ---------------- Camps ----------------
	/** DT_EnemySettlements (row = settlement id S_GV_Hollowstead, the Break target). */
	UPROPERTY(Config, EditAnywhere, Category = "Camps", meta = (AllowedClasses = "/Script/Engine.DataTable"))
	FSoftObjectPath SettlementsTable = FSoftObjectPath(TEXT("/Game/Data/World/DT_EnemySettlements.DT_EnemySettlements"));
	/** README rule: a camp is Broken when its chief is dead and this share of its population was killed. */
	UPROPERTY(Config, EditAnywhere, Category = "Camps", meta = (ClampMin = 0, ClampMax = 1)) float BreakKillFraction = 0.8f;
	/** Kills inside a camp count for this long (seconds) before the camp is considered restocked. 0 = RespawnMinutes. */
	UPROPERTY(Config, EditAnywhere, Category = "Camps") float BreakMemorySeconds = 0.f;

	// ---------------- Objectives ----------------
	/** Escort without a destination: seconds spent near the escorted NPC (or in the step's area) that complete it. */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") float EscortSeconds = 45.f;
	/** Escort / Herd / Catch / Avoid / Emote: radius of a place that has no radius of its own (metres). */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") float DefaultPlaceRadius_m = 40.f;
	/** Chase: seconds inside the chase area that complete it when the quarry never spawned (killing it also completes it). */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") float ChaseFallbackSeconds = 40.f;
	/** Catch: touch distance to an ambient animal (metres). */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") float CatchTouch_m = 2.5f;
	/** Herd: distance at which an animal counts as pushed (metres). */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") float HerdPush_m = 6.f;
	/** Herd / Catch without any matching ambient animal around: one credit per this many seconds inside the area. */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") float AnimalFallbackSeconds = 4.f;
	/** Avoid: seconds in the area without harming the target that complete the step. */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") float AvoidSeconds = 20.f;
	/** Emote (key T): reach of an Emote step's place (metres) when it has a Location. */
	UPROPERTY(Config, EditAnywhere, Category = "Objectives") float EmoteRange_m = 30.f;
};
