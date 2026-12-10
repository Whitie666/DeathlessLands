// Client-side helpers that turn quest data into what the journal, tracker, markers and map draw (UMG spec §7, §7a, §8).
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Quests/DLQuestSystemTypes.h"
#include "DLQuestUILibrary.generated.h"

class UDLQuestComponent;

/** One icon for the world map / minimap (same set as the NPC markers, static and small). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestMapMarker
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) float Radius_m = 0.f;              // > 0: draw an area circle (kill zones, camps)
	UPROPERTY(BlueprintReadOnly) EQuestMarker Type = EQuestMarker::Green;
	UPROPERTY(BlueprintReadOnly) EDLMarkerGlyph Glyph = EDLMarkerGlyph::None;
	UPROPERTY(BlueprintReadOnly) FName QuestId;
	UPROPERTY(BlueprintReadOnly) FName Id;                          // NPC / POI / Waystone id
	UPROPERTY(BlueprintReadOnly) FText Label;
	UPROPERTY(BlueprintReadOnly) bool bTracked = false;
	UPROPERTY(BlueprintReadOnly) bool bWaystone = false;
	UPROPERTY(BlueprintReadOnly) bool bAttuned = false;
};

/** HUD tracker row: quest name, the active objective, distance and direction. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestTrackerEntry
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FDLQuestJournalEntry Quest;
	UPROPERTY(BlueprintReadOnly) FDLQuestObjectiveView Objective;
	UPROPERTY(BlueprintReadOnly) bool bHasDistance = false;
	UPROPERTY(BlueprintReadOnly) float Distance_m = 0.f;
	/** Screen arrow angle in degrees relative to the camera's forward (0 = ahead, 90 = right). */
	UPROPERTY(BlueprintReadOnly) float ArrowAngle = 0.f;
};

UCLASS()
class DEATHLESSLANDS_API UDLQuestUILibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Journal tabs: 0 Active, 1 Available nearby (givers in the loaded world), 2 Completed. Sorted by group then level. */
	UFUNCTION(BlueprintCallable, Category = "Quest UI", meta = (WorldContext = "WorldContext"))
	static TArray<FDLQuestJournalEntry> BuildJournal(const UObject* WorldContext, int32 Tab);

	UFUNCTION(BlueprintCallable, Category = "Quest UI", meta = (WorldContext = "WorldContext"))
	static FDLQuestJournalEntry MakeJournalEntry(const UObject* WorldContext, FName QuestId);

	/** Tracked quests for WBP_QuestTracker (up to MaxEntries; campaign first). */
	UFUNCTION(BlueprintCallable, Category = "Quest UI", meta = (WorldContext = "WorldContext"))
	static TArray<FDLQuestTrackerEntry> BuildTracker(const UObject* WorldContext, int32 MaxEntries = 6);

	/** Markers for the world map / minimap: givers, turn-ins, tracked objectives, Waystones. */
	UFUNCTION(BlueprintCallable, Category = "Quest UI", meta = (WorldContext = "WorldContext"))
	static TArray<FDLQuestMapMarker> BuildMapMarkers(const UObject* WorldContext, bool bIncludeGivers = true, bool bOnlyTracked = false);

	/** Small marker above an enemy nameplate (⚔ 9/15, ! named, ☠ boss). False = no marker. */
	UFUNCTION(BlueprintCallable, Category = "Quest UI", meta = (WorldContext = "WorldContext"))
	static bool GetEnemyKillMarker(const UObject* WorldContext, const FDLQuestKillInfo& Enemy, EQuestMarker& OutType, FText& OutCounter, bool& bOutBoss, bool& bOutNamed);

	/** "Kill Bandits 3/6", "Talk to Reeve Tilda", "Reach Millbrook", "Climb the Mill Tower". */
	UFUNCTION(BlueprintPure, Category = "Quest UI", meta = (WorldContext = "WorldContext"))
	static FText DescribeObjective(const UObject* WorldContext, const FQuestObjective& Objective, int32 Current);

	/** Spec colours: yellow #F2D14B, green #6FD36F, blue #5AA8FF, red #FF3B30, black (silver plate), orange #FF8A3D for world events. */
	UFUNCTION(BlueprintPure, Category = "Quest UI") static FLinearColor GetMarkerColour(EQuestMarker Type);
	UFUNCTION(BlueprintPure, Category = "Quest UI") static FLinearColor GetWorldEventColour() { return FLinearColor::FromSRGBColor(FColor(0xFF, 0x8A, 0x3D)); }
	/** Glow parameters for M_QuestTextGlow (yellow 3.2 s / 2.0 s, red 2.6 s / 1.1 s + flicker). */
	UFUNCTION(BlueprintPure, Category = "Quest UI") static void GetGlowParams(EQuestMarker Type, bool& bGlow, FLinearColor& Base, FLinearColor& Shine, float& ShinePeriod, float& PulsePeriod, float& Flicker);

	/** Display name of any id (NPC, POI, location, Waystone, quest). */
	UFUNCTION(BlueprintPure, Category = "Quest UI", meta = (WorldContext = "WorldContext"))
	static FText GetDisplayName(const UObject* WorldContext, FName Id);
};
