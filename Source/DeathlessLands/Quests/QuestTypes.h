// DeathlessLands quest DataTable row structs. Matches quests/datatables/*.json and *.csv.
// Drop into Source/DeathlessLands/Public/Quests/ and import the JSON files as DataTables using these row types.
#pragma once
#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "QuestTypes.generated.h"

UENUM(BlueprintType) enum class EQuestMarker : uint8 { Yellow, Green, Blue, Red, Black };
UENUM(BlueprintType) enum class EQuestLevelMode : uint8 { Static, Synced };

USTRUCT(BlueprintType) struct FQuestObjective
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Type;     // Kill, KillTag, Talk, Reach, Collect, Interact, Escort, Defend, Survive, DefeatBoss, ClearDungeon, CloseBreach, Attune, CastReturn, Discover, Choice, ...
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Target;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Count = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Location;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Note;
};

USTRUCT(BlueprintType) struct FQuestRewards
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float XPFrac = 0.f;   // fraction of XP needed for the quest level (player level if Synced)
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 GoldMin = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 GoldMax = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName LootTable;      // row in DT_QuestLootTables
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString ExtraItems;   // ';'-separated item ids
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Unlocks;      // ';'-separated unlock ids
};

USTRUCT(BlueprintType) struct FQuestRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText QuestName; // display name; JSON/CSV field "Name" is the row id
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EQuestMarker Marker = EQuestMarker::Green;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) EQuestLevelMode LevelMode = EQuestLevelMode::Static;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Act = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Region;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Giver;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RecLevel = 1;   // 0 = synced
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 UnlockLevel = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PartySize = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool SoloOnly = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Prereqs;      // ';'-separated quest ids
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool Repeatable = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 EstMinutes = 10;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Tags;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Cutscene;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText Summary;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText GiverLine;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FQuestObjective> Objectives;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FQuestRewards Rewards;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool InTestArea = false;
};
