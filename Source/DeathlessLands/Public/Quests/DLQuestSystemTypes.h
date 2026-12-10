// DeathlessLands quest system: shared enums, new row structs, replicated progress and save structs.
// The quest row itself stays FQuestRow (QuestTypes.h, unchanged from the quest thread) so there is one quest format.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "Quests/QuestTypes.h"
#include "DLQuestSystemTypes.generated.h"

class UDLQuestComponent;

// Tags owned by this pack. State.Gliding (traversal pack), State.InCombat (HUD pack) and the damage event
// (traversal pack: Event.Traversal.DamageTaken) are looked up by name, so this pack doesn't redefine them.
namespace DLQuestTags
{
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_ReturnSpell);   // Ability.ReturnSpell: the Return Spell's ability tag
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Cooldown_ReturnSpell);  // Cooldown.ReturnSpell: granted by GE_ReturnSpellCooldown
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Cooldown);         // Data.Cooldown: SetByCaller seconds for GE_ReturnSpellCooldown
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Returning);       // State.Returning: channeling the Return Spell / waiting for the town to stream in

	/** Looks a tag up by name without an ensure if it doesn't exist (tags owned by other packs). */
	DEATHLESSLANDS_API FGameplayTag Find(const TCHAR* Name);
}

// ---------------------------------------------------------------------------
// Enums
// ---------------------------------------------------------------------------

UENUM(BlueprintType)
enum class EDLQuestState : uint8
{
	Unavailable,     // level, prereqs or pool say no
	Available,       // can be accepted now
	Active,
	ReadyToTurnIn,   // all objectives done, talk to the giver (or auto-completes when the giver isn't in the world)
	Completed,       // done (repeatables: done for today)
	LockedByLevel    // red/black/milestone shown with a lock and its level
};

UENUM(BlueprintType)
enum class EDLDialogueKind : uint8
{
	Line,
	Bark,     // random one of ' | ' alternatives, speech bubble, no window
	Choice    // hero options "A: ... | B: ..."
};

UENUM(BlueprintType)
enum class EDLDialogueStage : uint8
{
	Offer, Progress, Complete, Ambient
};

/** What the dialogue window should offer at the end of the current conversation. */
UENUM(BlueprintType)
enum class EDLDialogueEnd : uint8
{
	Close,
	AcceptOrDecline,
	TurnIn,
	StoryChoice
};

UENUM(BlueprintType)
enum class EDLDialogueAction : uint8
{
	Accept, Decline, TurnIn, PickBranch, PickStoryChoice, Close
};

// ---------------------------------------------------------------------------
// New row structs (tables built by _generator/make_quest_data.py)
// ---------------------------------------------------------------------------

/** DT_AllDialogue (merged from every DT_*_Dialogue). Row name = line id. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLDialogueRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName QuestId;   // None = ambient line of the NPC
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName NPC;
	/** Offer, Progress, Complete, Ambient, Choice_A, Choice_B, Complete_A, Complete_B ... */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Stage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Order = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Speaker;   // NPC id or "Hero"
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLDialogueKind Kind = EDLDialogueKind::Line;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Text;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_AllNPCs. Row name = NPC id. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestNPCRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText NPCName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Town;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName District;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Role;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Services;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UE_X_cm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UE_Y_cm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UE_Z_cm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Yaw = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bHasLocation = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString SuggestedModel;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Voice;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Source;

	FVector GetLocation() const { return FVector(UE_X_cm, UE_Y_cm, UE_Z_cm); }
};

/** DT_QuestPOIs: every place an objective Target/Location can name (locations, props, landmarks, outskirts, camps, NPCs). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestPOIRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Region;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Kind;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UE_X_cm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UE_Y_cm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UE_Z_cm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Radius_m = 15.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Source;

	FVector GetLocation() const { return FVector(UE_X_cm, UE_Y_cm, UE_Z_cm); }
};

/** DT_Waystones: one per bigger town (Return Spell destinations). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLWaystoneRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TownId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText TownName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Region;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UE_X_cm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UE_Y_cm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UE_Z_cm = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bStartAttuned = false;

	FVector GetLocation() const { return FVector(UE_X_cm, UE_Y_cm, UE_Z_cm); }
};

/** DT_AllAchievements (DT_Achievements + DT_WorldAchievements). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLAchievementRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText AchievementName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Condition;
	/** Free text, e.g. "Title: Wanderer", "Return Spell cooldown -50% for that life". Parsed by the hero interface. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Reward;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Category;
};

/** DT_QuestChoices: story choices (from DT_ServerStoryStates). Row name = QuestId_Letter. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestChoiceRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName QuestId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Letter;       // A, B, C
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Label;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Effect;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString StoryOption;  // passed to UDLStoryStateComponent::ResolveChoice
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName StoryState;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ObjectiveTarget;
	/** HF1: extra rewards for this letter, ';'-separated: item ids with _xN (Mat_FoxFur_x3) or Gold_N. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Grants;
	/** HF1: this letter does not get the quest's ExtraItems (a Decline skips the Afterglow buff). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bSkipRewardItems = false;
};

/** DT_QuestLootTables (quest thread table, unchanged). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestLootTableRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Rolls = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool PerPartyMember = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName MinRarity = TEXT("Common");
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RarityBonusPct = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName GuaranteedExtra;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Notes;
};

/** DT_FogCells: 512 rows (R000 = north edge), 512 chars each (column 0 = west edge).
 *  '.' sea (not counted for %), '#' land outside every region, 'a'.. = region index in DT_FogRegionLegend. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLFogCellRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Cells;
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLFogRegionLegendRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Letter;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText RegionName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 LandCells = 0;
};

// ---------------------------------------------------------------------------
// Replicated quest progress (owner only)
// ---------------------------------------------------------------------------

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestProgress : public FFastArraySerializerItem
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, SaveGame) FName QuestId;
	UPROPERTY(BlueprintReadOnly, SaveGame) EDLQuestState State = EDLQuestState::Active;
	/** Index into FQuestRow::Objectives. Objectives run in order (the tables' Step column). */
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 Step = 0;
	/** Progress of the current objective (0..Count). */
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 Count = 0;
	/** Level the quest runs at: RecLevel for static quests, the hero's level at accept for synced (blue) quests. */
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 QuestLevel = 1;
	/** Story/branch choice taken ("A", "B" ...), used for Complete_A/B dialogue. */
	UPROPERTY(BlueprintReadOnly, SaveGame) FString ChoiceLetter;
	/** True if the server's history had already decided this story choice ("the world has already chosen"). */
	UPROPERTY(BlueprintReadOnly, SaveGame) bool bChoiceWasDecided = false;
	UPROPERTY(BlueprintReadOnly, SaveGame) bool bTracked = true;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 AcceptedUnix = 0;

	void PreReplicatedRemove(const struct FDLQuestProgressArray& InArray);
	void PostReplicatedAdd(const struct FDLQuestProgressArray& InArray);
	void PostReplicatedChange(const struct FDLQuestProgressArray& InArray);
};

USTRUCT()
struct DEATHLESSLANDS_API FDLQuestProgressArray : public FFastArraySerializer
{
	GENERATED_BODY()

	UPROPERTY() TArray<FDLQuestProgress> Items;
	UPROPERTY(NotReplicated) TObjectPtr<UDLQuestComponent> Owner = nullptr;

	/** Owning client: runs after a replicated bunch is applied, so the quest log refreshes once without removed quests. */
	void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters);

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FDLQuestProgress, FDLQuestProgressArray>(Items, DeltaParms, *this);
	}
};

template<>
struct TStructOpsTypeTraits<FDLQuestProgressArray> : public TStructOpsTypeTraitsBase2<FDLQuestProgressArray>
{
	enum { WithNetDeltaSerializer = true };
};

/** Repeatable quest done at this time; available again after the next daily reset. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLRepeatableRecord
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, SaveGame) FName QuestId;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 LastCompletedUnix = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 TimesCompleted = 0;
};

/** Red / black pools: the hero gets one random quest of each pool (25% each, no reroll). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestPoolPick
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, SaveGame) FName Pool;     // e.g. RedPool_Ultimate24, BlackPool_50
	UPROPERTY(BlueprintReadOnly, SaveGame) FName QuestId;
};

/** Everything the quest component saves with the character. Wiped on permadeath (a new hero starts clean). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestSaveData
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) int32 Version = 1;
	UPROPERTY(SaveGame) TArray<FDLQuestProgress> Active;
	UPROPERTY(SaveGame) TArray<FName> Completed;
	UPROPERTY(SaveGame) TArray<FDLRepeatableRecord> Repeatables;
	UPROPERTY(SaveGame) TArray<FDLQuestPoolPick> Pools;
};

/** Everything the exploration component saves with the character (fog, discoveries, waystones, achievements). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLExplorationSaveData
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) int32 Version = 1;
	UPROPERTY(SaveGame) int32 GridSize = 512;
	/** GridSize*GridSize bits, LSB first. ~32 KB at 512. */
	UPROPERTY(SaveGame) TArray<uint8> FogBits;
	UPROPERTY(SaveGame) TArray<FName> Discovered;
	UPROPERTY(SaveGame) TArray<FName> Waystones;
	UPROPERTY(SaveGame) TArray<FName> Achievements;
	UPROPERTY(SaveGame) TArray<FName> RegionsCompleted;
};

// ---------------------------------------------------------------------------
// Events, dialogue and UI views
// ---------------------------------------------------------------------------

/** What a kill means for quests. Built from the enemy brain (DLQuestEvents::ReportEnemyKilled) or by hand. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestKillInfo
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName EnemyId;    // DT_EnemyArchetypes row (Mob_Bandit, Boss_Bellwraith, Elite_TollMaster)
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName NamedId;    // named monster id (NM_HM_Ashmane)
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Family;   // enemy family
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName RegionId;   // R_Greenvale ("Family_Greenvale" KillTag targets match this)
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FGameplayTagContainer Tags;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Level = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Location = FVector::ZeroVector;
	/** R5: EDLEnemyRank as a number (0 Critter, 1 Normal, 2 Elite, 3 Named, 4 Boss). Dungeon clears and camp chiefs read it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) uint8 RankValue = 1;
	/** R5: shown name ("Grub the Chief"): camp Break matches it against DT_EnemySettlements.Chief. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
};

/** One line in the dialogue window (client resolves the text from DT_AllDialogue or the quest row). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLDialogueLine
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName SpeakerId;     // NPC id, or "Hero"
	UPROPERTY(BlueprintReadOnly) FText SpeakerName;
	UPROPERTY(BlueprintReadOnly) FText Text;
	UPROPERTY(BlueprintReadOnly) bool bIsHero = false;
	/** Choice lines: the options ("I'll end it.", "What is he carrying?"); empty for normal lines. */
	UPROPERTY(BlueprintReadOnly) TArray<FText> Options;
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLStoryChoiceOption
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FString Letter;
	UPROPERTY(BlueprintReadOnly) FText Label;
	UPROPERTY(BlueprintReadOnly) FText Effect;
};

/** What the server opens on the client when the hero talks to an NPC. Small: ids only, text is looked up locally. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLDialogueView
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName NPCId;
	UPROPERTY(BlueprintReadOnly) FName QuestId;       // None = ambient chat / quest list
	UPROPERTY(BlueprintReadOnly) EDLDialogueStage Stage = EDLDialogueStage::Ambient;
	UPROPERTY(BlueprintReadOnly) EDLDialogueEnd End = EDLDialogueEnd::Close;
	/** Branch picked earlier ("A"/"B") for Complete_A/B rows. */
	UPROPERTY(BlueprintReadOnly) FString BranchLetter;
	/** Other quests this NPC can give or take right now (the "quest list" when an NPC has several). */
	UPROPERTY(BlueprintReadOnly) TArray<FName> OtherQuests;
	UPROPERTY(BlueprintReadOnly) TArray<FDLStoryChoiceOption> StoryChoices;
};

/** One row of the journal / tracker. Built client-side by UDLQuestUILibrary. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestObjectiveView
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FText Text;
	UPROPERTY(BlueprintReadOnly) int32 Current = 0;
	UPROPERTY(BlueprintReadOnly) int32 Required = 1;
	UPROPERTY(BlueprintReadOnly) bool bDone = false;
	UPROPERTY(BlueprintReadOnly) bool bActive = false;
	UPROPERTY(BlueprintReadOnly) bool bHasLocation = false;
	UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestJournalEntry
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName QuestId;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) EQuestMarker Marker = EQuestMarker::Green;
	UPROPERTY(BlueprintReadOnly) EDLQuestState State = EDLQuestState::Available;
	UPROPERTY(BlueprintReadOnly) int32 Level = 1;
	UPROPERTY(BlueprintReadOnly) int32 UnlockLevel = 1;
	UPROPERTY(BlueprintReadOnly) int32 PartySize = 1;
	UPROPERTY(BlueprintReadOnly) bool bTracked = false;
	UPROPERTY(BlueprintReadOnly) bool bRepeatable = false;
	UPROPERTY(BlueprintReadOnly) FText GiverName;
	UPROPERTY(BlueprintReadOnly) FName Region;
	UPROPERTY(BlueprintReadOnly) FText Summary;
	UPROPERTY(BlueprintReadOnly) TArray<FDLQuestObjectiveView> Objectives;
	UPROPERTY(BlueprintReadOnly) float RewardLevels = 0.f;   // XP as a fraction of a level (journal shows "+0.25 lvl")
	UPROPERTY(BlueprintReadOnly) int64 RewardXP = 0;
	UPROPERTY(BlueprintReadOnly) int32 GoldMin = 0;
	UPROPERTY(BlueprintReadOnly) int32 GoldMax = 0;
	UPROPERTY(BlueprintReadOnly) FName LootTable;
	UPROPERTY(BlueprintReadOnly) TArray<FName> Unlocks;
	UPROPERTY(BlueprintReadOnly) FLinearColor Colour = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly) bool bGlowText = false;     // yellow + red names use M_QuestTextGlow
	UPROPERTY(BlueprintReadOnly) bool bCanAbandon = true;    // campaign can't be abandoned
	/** Group heading in the journal ("Campaign", "Side", "Town board · Millbrook", "Ultimate", "The Second Breath"). */
	UPROPERTY(BlueprintReadOnly) FText Group;
	UPROPERTY(BlueprintReadOnly) int32 GroupOrder = 0;
};

/** What the marker above an NPC shows for the local hero (UMG spec §7a). */
UENUM(BlueprintType)
enum class EDLMarkerGlyph : uint8
{
	None,
	Available,      // !
	TurnIn,         // ? in colour
	InProgress,     // grey ?
	Locked          // dim + lock + "Lv N"
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLNPCMarkerState
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) EDLMarkerGlyph Glyph = EDLMarkerGlyph::None;
	UPROPERTY(BlueprintReadOnly) EQuestMarker Type = EQuestMarker::Green;
	UPROPERTY(BlueprintReadOnly) FName QuestId;
	UPROPERTY(BlueprintReadOnly) int32 LockedLevel = 0;
};
