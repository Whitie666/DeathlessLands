// DeathlessLands core systems: shared enums, row structs and gameplay tags.
// Revive/permadeath, weather + real-calendar seasons, server story states.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "NativeGameplayTags.h"
#include "DLCoreTypes.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogDLCore, Log, All);

namespace DLSave
{
	/** Server world / Breach / social save slots: editor (PIE) sessions use their own "<Base>_PIE" slots, so a test never
	 *  loads or overwrites the live server's state (Host Server.bat runs -server, where GIsEditor is false). Same idea as
	 *  the hero save's PIE slots. GIsEditor, not the world type: saves also run in Deinitialize, with no world.
	 *  Play Solo (standalone, not a dedicated server) keeps its own "<Base>_Solo" world, so solo play never changes the
	 *  friends' server world (Whitie 5 Dec, "fix all": Solo uses its own world save). */
	inline FString WorldSlot(const FString& Base)
	{
		if (GIsEditor) { return Base + TEXT("_PIE"); }
		return IsRunningDedicatedServer() ? Base : Base + TEXT("_Solo");
	}
}

// ---------------------------------------------------------------------------
// Gameplay tags (defined in DLCoreTypes.cpp, no ini entry needed)
// ---------------------------------------------------------------------------
namespace DLTags
{
	// Life state (replicated loose tags on the hero's ASC)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Downed);          // State.Downed: in the 60 s revive window
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Dead);            // State.Dead: permadeath, waiting for character deletion
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Channeling);      // State.Channeling: casting lock (combat rule: no buffering)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_ReviveProtection); // State.ReviveProtection: no damage for a few s after a revive

	// Weather / extreme events
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Weather_Protected); // protected outdoors during an extreme event (+20% XP, +5% rarity)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Weather_Exposed);   // max stacks reached (HP loss running)

	// Fallback equipment tags (used only if the pawn does not implement IDLEnvironmentGear)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Equipment_Hand_Torch);  // a torch is held in either hand (Item.Torch)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Equipment_Slot_Chest);  // chest armor equipped
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Equipment_Slot_Coat);   // coat equipped (counts as chest cover, guess)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Trait_Warm);            // any gear with the Warm (cold) trait

	// SetByCaller data
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_ReviveHealthFraction); // Data.ReviveHealthFraction (0..1)

	// Gameplay events
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Downed);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Revived);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Permadeath);
}

// ---------------------------------------------------------------------------
// Enums
// ---------------------------------------------------------------------------
UENUM(BlueprintType)
enum class EDLLifeState : uint8
{
	Alive,
	Downed,   // revive window: free revive (self) or an ally's Revive skill
	Dead      // permadeath; grave spawned, character is deleted by the save system
};

UENUM(BlueprintType)
enum class EDLReviveSource : uint8
{
	FreeRevive,   // the character's own free revive (1 per life, +1 from the lvl 50 black quest)
	ReviveSkill,  // an ally's Revive skill
	Admin
};

UENUM(BlueprintType)
enum class EDLSeason : uint8
{
	Spring = 0,
	Summer = 1,
	Fall   = 2,
	Winter = 3
};

UENUM(BlueprintType)
enum class EDLHazardType : uint8
{
	None,
	Freezing,     // Deep Frost: torch / Warm trait / heat source / indoors protect
	Overheating   // Heatwave: no chest armor / shade or roof / standing in water protect
};

UENUM(BlueprintType)
enum class EDLStoryTriggerType : uint8
{
	QuestComplete,
	Choice
};

// ---------------------------------------------------------------------------
// Row structs for the NEW tables shipped in this pack (Data/*.csv).
// The existing world tables (FSeasonsRow, FWeatherTypesRow, FRegionSeasonWeatherRow,
// FExtremeEventsRow, FWorldRegionsRow) come from world/cpp/WorldTypes.h.
// ---------------------------------------------------------------------------

/** DT_ServerStoryStates (world/regions/_shared). Column names match the CSV. */
USTRUCT(BlueprintType)
struct FDLServerStoryStateRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Region;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TriggerQuest;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLStoryTriggerType TriggerType = EDLStoryTriggerType::QuestComplete;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Option;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Scope;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool Permanent = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Effect;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Systems;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_ExtremeEventRegions: which regions an extreme event hits and how hard. Strength 0 = region is spared. */
USTRUCT(BlueprintType)
struct FDLExtremeEventRegionRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Event;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Region;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Strength = 1.f;
};

/** DT_StoryWeatherOverrides: story states (or always, if StoryState is None) changing a region's weather roll. */
USTRUCT(BlueprintType)
struct FDLStoryWeatherOverrideRow : public FTableRowBase
{
	GENERATED_BODY()
	/** None = always applies. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName StoryState;
	/** True: applies while the state IS set. False: applies while it is NOT set yet. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool ApplyWhenSet = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Region;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Weather;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WeightMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float NightWeightMult = 1.f;
	/** Region is locked to this weather (e.g. Stormcrown's permanent storm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool Force = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// ---------------------------------------------------------------------------
// Replicated / saved state structs
// ---------------------------------------------------------------------------

/** One region's live weather. Replicated in UDLWorldEnvironmentComponent::RegionWeather (16 entries, changes rarely). */
USTRUCT(BlueprintType)
struct FDLRegionWeatherState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FName Region;
	UPROPERTY(BlueprintReadOnly) FName Weather;
	UPROPERTY(BlueprintReadOnly) FName PreviousWeather;
	/** Server world time (GameState->GetServerWorldTimeSeconds) the blend from PreviousWeather started. */
	UPROPERTY(BlueprintReadOnly) float BlendStartServerTime = 0.f;
	UPROPERTY(BlueprintReadOnly) float BlendSeconds = 90.f;
	/** Quantized 0..255 so replication only fires on visible change. */
	UPROPERTY(BlueprintReadOnly) uint8 SnowAmount = 0;
	UPROPERTY(BlueprintReadOnly) uint8 Wetness = 0;

	// Server only (not replicated, but saved)
	UPROPERTY(NotReplicated) double SnowExact = 0.0;
	UPROPERTY(NotReplicated) double WetnessExact = 0.0;
	/** Real seconds of this weather left. Only counts down while players are online. */
	UPROPERTY(NotReplicated) double SecondsRemaining = 0.0;
};

/** An extreme event (Deep Frost / Heatwave) that is warned or running. */
USTRUCT(BlueprintType)
struct FDLActiveExtremeEvent
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName Event;             // NAME_None = nothing scheduled within the warning window
	UPROPERTY(BlueprintReadOnly) int64 StartUnixSeconds = 0;
	UPROPERTY(BlueprintReadOnly) int64 EndUnixSeconds = 0;
	UPROPERTY(BlueprintReadOnly) bool bRunning = false;   // false = warning phase

	bool IsValid() const { return !Event.IsNone(); }
	bool operator==(const FDLActiveExtremeEvent& O) const
	{
		return Event == O.Event && StartUnixSeconds == O.StartUnixSeconds && bRunning == O.bRunning;
	}
};

/** A story state that has flipped on this server. */
USTRUCT(BlueprintType)
struct FDLStoryStateRecord
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, SaveGame) FName State;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 SetUnixSeconds = 0;
	/** Display name of the hero/party that flipped it (for a server history / "world chronicle" UI). */
	UPROPERTY(BlueprintReadOnly, SaveGame) FString SetBy;
};

/** Saved environment state (server). */
USTRUCT()
struct FDLEnvironmentSaveData
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) double TimeOfDayHours = 8.0;
	UPROPERTY(SaveGame) int64 SavedUnixSeconds = 0;
	UPROPERTY(SaveGame) TArray<FName> Regions;
	UPROPERTY(SaveGame) TArray<FName> Weathers;
	UPROPERTY(SaveGame) TArray<double> WeatherSecondsRemaining;
	UPROPERTY(SaveGame) TArray<float> Snow;
	UPROPERTY(SaveGame) TArray<float> Wetness;
};
