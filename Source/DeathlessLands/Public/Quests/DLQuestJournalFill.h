// DeathlessLands - map_journal pack (7 Dec 2026): native fill for the Royal UI shells of the quest journal (J) and the
// HUD quest tracker. In live both WBPs are layout-only (no BP_Refresh graph), so the journal opened an empty frame and
// the tracker showed nothing. Same approach as UDLDialoguePlayer (voiceover pack) for the dialogue window.
//
// Journal (WBP_QuestJournal: TitleText, CloseButton, Body):
//   tabs Active / Nearby / Completed, quest list grouped by type (Campaign first) with glowing yellow/red names,
//   detail page: giver, region, level, summary, objectives (done / current / next), rewards, Track / Abandon / Share
//   (Abandon asks once more; campaign quests cannot be abandoned).
// Tracker (WBP_QuestTracker: Rows): up to 6 tracked quests, name (glow), current objective with count, distance + arrow.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Quests/DLQuestSystemTypes.h"
#include "Quests/DLQuestUILibrary.h"
#include "DLQuestJournalFill.generated.h"

class UDLQuestJournalWidgetBase;
class UDLQuestTrackerWidget;
class UVerticalBox;
class UHorizontalBox;
class UScrollBox;
class UTextBlock;
class UButton;
class UImage;

UCLASS()
class DEATHLESSLANDS_API UDLQuestJournalFill : public UObject
{
	GENERATED_BODY()
public:
	void Init(UDLQuestJournalWidgetBase* InOwner, UVerticalBox* InBody, UTextBlock* InTitle, UButton* InClose);
	void Refresh(int32 Tab, const TArray<FDLQuestJournalEntry>& InEntries);

private:
	void Build();
	void BuildList();
	void BuildDetails();
	UButton* MakeButton(const FText& Label, int32 FontSize, bool bFlat);
	UTextBlock* MakeText(const FText& T, const FSlateFontInfo& F, const FLinearColor& C, bool bWrap = false);

	UFUNCTION() void OnTabActive();
	UFUNCTION() void OnTabNearby();
	UFUNCTION() void OnTabDone();
	UFUNCTION() void OnEntryClicked();
	UFUNCTION() void OnTrack();
	UFUNCTION() void OnAbandon();
	UFUNCTION() void OnShare();
	UFUNCTION() void OnClose();

	TWeakObjectPtr<UDLQuestJournalWidgetBase> Owner;
	TWeakObjectPtr<UVerticalBox> Body;
	TWeakObjectPtr<UTextBlock> Title;

	UPROPERTY(Transient) TArray<TObjectPtr<UButton>> TabButtons;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> ListBox;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> DetailBox;
	UPROPERTY(Transient) TMap<TObjectPtr<UButton>, FName> EntryButtons;
	UPROPERTY(Transient) TObjectPtr<UButton> AbandonButton;

	TArray<FDLQuestJournalEntry> Entries;
	FName Selected;
	int32 Tab = 0;
	bool bBuilt = false;
	bool bConfirmAbandon = false;
};

UCLASS()
class DEATHLESSLANDS_API UDLQuestTrackerFill : public UObject
{
	GENERATED_BODY()
public:
	void Init(UDLQuestTrackerWidget* InOwner, UVerticalBox* InRows);
	void Refresh(const TArray<FDLQuestTrackerEntry>& InEntries);
	/** 20 Hz: glow on yellow / red names. */
	void TickGlow(double Time);

private:
	struct FRow
	{
		TWeakObjectPtr<UVerticalBox> Box;
		TWeakObjectPtr<UTextBlock> Name;
		TWeakObjectPtr<UTextBlock> Objective;
		TWeakObjectPtr<UTextBlock> Distance;
		TWeakObjectPtr<UImage> Arrow;
	};
	FRow& EnsureRow(int32 Index);

	TWeakObjectPtr<UDLQuestTrackerWidget> Owner;
	TWeakObjectPtr<UVerticalBox> Rows;
	UPROPERTY(Transient) TArray<TObjectPtr<UObject>> Keep;   // row widgets (GC)
	UPROPERTY(Transient) TObjectPtr<UTextBlock> EmptyText;
	TArray<FRow> RowWidgets;
	TArray<FDLQuestTrackerEntry> Shown;
};
