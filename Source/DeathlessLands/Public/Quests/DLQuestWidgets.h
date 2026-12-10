// C++ parents for the quest UMG widgets. Each one binds itself to the local hero's components and calls a
// Blueprint event with ready-to-draw data, so the WBP only does layout and the royal frame style (ui/main-menu/README §4).
//
//   WBP_Dialogue        parent UDLDialogueWidgetBase        (mockup: code/quests/ui/dialogue_mockup.png)
//   WBP_QuestJournal    parent UDLQuestJournalWidgetBase    (ui/02_quest_journal.png)
//   WBP_QuestTracker    parent UDLQuestTrackerWidget        (HUD pack element "QuestTracker": movable in HUD edit mode)
//   WBP_DiscoveryToast  parent UDLDiscoveryToastWidgetBase  (region / location / achievement toasts)
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HUD/DLHUDElementWidget.h"
#include "Quests/DLQuestSystemTypes.h"
#include "Quests/DLQuestUILibrary.h"
#include "DLQuestWidgets.generated.h"

class UDLDialogueComponent;
class UDLQuestComponent;
class UDLExplorationComponent;
class UDLDialoguePlayer;
class UDLQuestJournalFill;
class UDLQuestTrackerFill;
class UVerticalBox;
class UTextBlock;
class UButton;

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLDialogueWidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Show the window and play these lines (typewriter, click/Space for next). The last line may carry Options. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Dialogue") void BP_OnOpened(const FDLDialogueView& View, const TArray<FDLDialogueLine>& Lines);
	UFUNCTION(BlueprintImplementableEvent, Category = "Dialogue") void BP_OnClosed();

	/** Call from the option buttons of a Choice line; returns the branch lines to keep playing. */
	UFUNCTION(BlueprintCallable, Category = "Dialogue") TArray<FDLDialogueLine> ChooseOption(int32 Index);
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void AcceptQuest();
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void DeclineQuest();
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void TurnInQuest();
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void PickStoryChoice(const FString& Letter);
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void CloseDialogue();
	/** Switch to another quest of the same NPC (list on the right side). */
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void OpenOtherQuest(FName QuestId);

	/** Quest header for the offer panel (name, level, rewards, glowing title flag). */
	UFUNCTION(BlueprintPure, Category = "Dialogue") FDLQuestJournalEntry GetQuestInfo() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UFUNCTION() void HandleOpened(const FDLDialogueView& View);
	UFUNCTION() void HandleClosed();

	TWeakObjectPtr<UDLDialogueComponent> Dialogue;
	TWeakObjectPtr<AActor> LastNPC;

	// Voiceover pack: Royal UI shell parts. When the WBP has no BP_OnOpened graph, UDLDialoguePlayer fills Body itself
	// (one line at a time, voice lines, answer and end buttons).
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> Body;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;
	UPROPERTY(Transient) TObjectPtr<UDLDialoguePlayer> NativePlayer;
};

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLQuestJournalWidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Tab 0 Active, 1 Available nearby, 2 Completed. Entries come sorted by group (campaign first). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Quest Journal") void BP_Refresh(int32 Tab, const TArray<FDLQuestJournalEntry>& Entries);
	UFUNCTION(BlueprintCallable, Category = "Quest Journal") void SetTab(int32 Tab);
	UFUNCTION(BlueprintCallable, Category = "Quest Journal") void Refresh();
	UFUNCTION(BlueprintCallable, Category = "Quest Journal") void Track(FName QuestId, bool bTrack);
	UFUNCTION(BlueprintCallable, Category = "Quest Journal") void Abandon(FName QuestId);
	UFUNCTION(BlueprintCallable, Category = "Quest Journal") void Share(FName QuestId);
	UFUNCTION(BlueprintPure, Category = "Quest Journal") int32 GetTab() const { return CurrentTab; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UFUNCTION() void HandleChanged();
	/** Binds to the local quest component; retries every 0.5 s while the PlayerState has not replicated yet. */
	void BindQuests();

	int32 CurrentTab = 0;
	TWeakObjectPtr<UDLQuestComponent> Quests;
	FTimerHandle BindTimer;

public:
	// map_journal pack: Royal UI shell parts. When the WBP has no BP_Refresh graph (live, 7 Dec 2026: J opened an empty
	// frame), UDLQuestJournalFill builds the tabs, the quest list and the detail page in Body itself.
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> Body;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;
protected:
	UPROPERTY(Transient) TObjectPtr<UDLQuestJournalFill> NativeFill;
};

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLQuestTrackerWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	UDLQuestTrackerWidget(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest Tracker") int32 MaxEntries = 6;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Quest Tracker") float RefreshSeconds = 0.25f;

	UFUNCTION(BlueprintImplementableEvent, Category = "Quest Tracker") void BP_Refresh(const TArray<FDLQuestTrackerEntry>& Entries);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	void RefreshTracker();
	FTimerHandle Timer;

public:
	// map_journal pack: the layout's Rows box. Without a BP_Refresh graph (live, 7 Dec 2026: empty tracker frame)
	// UDLQuestTrackerFill draws the tracked quests there (glowing names, objective, distance + arrow).
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> Rows;
protected:
	UPROPERTY(Transient) TObjectPtr<UDLQuestTrackerFill> NativeFill;
	FTimerHandle GlowTimer;
	void TickGlow();
};

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLDiscoveryToastWidgetBase : public UUserWidget
{
	GENERATED_BODY()

public:
	/** "Location discovered · Kitsune Vale · +12,500 XP" (+ achievement name if any). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Toasts") void BP_Discovered(const FText& Name, int64 XP, const FText& AchievementName);
	UFUNCTION(BlueprintImplementableEvent, Category = "Toasts") void BP_Achievement(const FText& Name, const FText& Condition, const FString& Reward);
	UFUNCTION(BlueprintImplementableEvent, Category = "Toasts") void BP_RegionUncovered(const FText& RegionName);
	UFUNCTION(BlueprintImplementableEvent, Category = "Toasts") void BP_QuestCompleted(const FText& QuestName, EQuestMarker Type, int64 XP, int64 Gold);
	UFUNCTION(BlueprintImplementableEvent, Category = "Toasts") void BP_StoryChoiceResult(const FText& QuestName, bool bWorldHadAlreadyChosen);
	UFUNCTION(BlueprintImplementableEvent, Category = "Toasts") void BP_ShareOffered(FName QuestId, const FText& QuestName, const FString& From);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UFUNCTION() void HandleDiscovered(FName LocationId, FText DisplayName, int64 XP, FName AchievementId);
	UFUNCTION() void HandleAchievement(FName AchievementId, const FDLAchievementRow& Row);
	UFUNCTION() void HandleRegion(FName RegionId);
	UFUNCTION() void HandleQuestCompleted(FName QuestId, int64 XP, int64 Gold, bool bRepeatable);
	UFUNCTION() void HandleChoice(FName QuestId, const FString& Letter, bool bWorldHadAlreadyChosen);
	UFUNCTION() void HandleShare(FName QuestId, const FString& From);
	/** Binds to the local exploration / quest components; retries every 0.5 s until both exist. */
	void BindComponents();

	/** Toast fix 7 Dec: the shipped WBP is a layout shell (full-screen box, no BP graphs). The toast stays collapsed
	 *  and only pops up for ToastShowSeconds when something happens; with no BP graph for the event the first
	 *  TextBlock of the layout gets the message. */
	void ShowToast(FName BPEvent, const FText& Message);
	void HideToast();
	UPROPERTY(EditAnywhere, Category = "Toasts", meta = (ClampMin = 0.5)) float ToastShowSeconds = 4.5f;

	TWeakObjectPtr<UDLExplorationComponent> Explore;
	TWeakObjectPtr<UDLQuestComponent> Quests;
	FTimerHandle BindTimer;
	FTimerHandle HideTimer;
};
