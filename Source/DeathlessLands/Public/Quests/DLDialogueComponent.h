// Talking to NPCs. Add ONE to the PlayerController. The server decides what the NPC offers (offer, progress,
// hand-in, ambient chat); the client looks the text up in DT_AllDialogue and shows WBP_Dialogue.
//
// Flow: interact key -> RequestTalk(NPCActor) -> server picks the conversation -> OnDialogueOpened(View) on the client
//       -> widget plays GetLines(View) -> hero choice row? PickBranch("A") then GetBranchLines -> Accept / TurnIn / Close.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Quests/DLQuestSystemTypes.h"
#include "DLDialogueComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnDialogueOpened, const FDLDialogueView&, View);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnDialogueClosed);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLDialogueComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLDialogueComponent();

	UFUNCTION(BlueprintPure, Category = "Dialogue", meta = (WorldContext = "WorldContext")) static UDLDialogueComponent* GetLocal(const UObject* WorldContext);

	// ---------------- Client ----------------
	/** Talk to an actor with a UDLQuestNPCComponent. PreferredQuest: pick one from View.OtherQuests. */
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void RequestTalk(AActor* NPCActor, FName PreferredQuest = NAME_None);
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void Accept() { Server_Action(EDLDialogueAction::Accept, FString()); }
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void Decline() { Server_Action(EDLDialogueAction::Decline, FString()); CloseLocal(); }
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void TurnIn() { Server_Action(EDLDialogueAction::TurnIn, FString()); }
	/** Hero picked option N (0 = A) of a Choice line. Returns the branch lines (Choice_A ...) to play next. */
	UFUNCTION(BlueprintCallable, Category = "Dialogue") TArray<FDLDialogueLine> PickBranch(int32 OptionIndex);
	/** Story choice inside a conversation (View.End == StoryChoice). */
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void PickStoryChoice(const FString& Letter) { Server_Action(EDLDialogueAction::PickStoryChoice, Letter); }
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void Close() { Server_Action(EDLDialogueAction::Close, FString()); CloseLocal(); }

	/** Lines of the current view (stops after the first Choice line; the widget pauses there for the hero's pick). */
	UFUNCTION(BlueprintPure, Category = "Dialogue") TArray<FDLDialogueLine> GetLines(const FDLDialogueView& View) const;
	UFUNCTION(BlueprintPure, Category = "Dialogue") const FDLDialogueView& GetCurrentView() const { return CurrentView; }
	UFUNCTION(BlueprintPure, Category = "Dialogue") bool IsOpen() const { return bOpen; }

	UPROPERTY(BlueprintAssignable, Category = "Dialogue") FDLOnDialogueOpened OnDialogueOpened;
	UPROPERTY(BlueprintAssignable, Category = "Dialogue") FDLOnDialogueClosed OnDialogueClosed;

	/**
	 * Client, interact key: talk to the nearest quest NPC in TalkRange, else attune the nearest unattuned Waystone,
	 * else use the nearest quest prop (UDLQuestPOIComponent) the hero has an objective on. Returns true if it found one.
	 * Without a dialogue widget the conversation is printed to the hero log, and pressing again at the same NPC accepts.
	 */
	bool TryInteractNearestQuestTarget();

	/** Local player: show / hide the quest journal created from UDLQuestSettings::JournalWidgetClass. */
	UFUNCTION(BlueprintCallable, Category = "Dialogue") void ToggleQuestJournal();

	/** Server: build the conversation this hero gets from this NPC (also used by tests). */
	FDLDialogueView BuildView(class UDLQuestComponent* Quests, FName NPCId, FName PreferredQuest) const;

protected:
	UFUNCTION(Server, Reliable) void Server_BeginTalk(AActor* NPCActor, FName PreferredQuest);
	UFUNCTION(Server, Reliable) void Server_Action(EDLDialogueAction Action, const FString& Param);
	UFUNCTION(Client, Reliable) void Client_OpenDialogue(const FDLDialogueView& View);
	UFUNCTION(Client, Reliable) void Client_CloseDialogue();
	/** Quest prop or Waystone used with the interact key. The server checks the target and the distance itself. */
	UFUNCTION(Server, Reliable) void Server_InteractQuestObject(AActor* Target);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** Local player: dialogue, journal and toast widgets from UDLQuestSettings (null classes are skipped). */
	void CreateQuestWidgets();
	class UDLQuestComponent* GetQuests() const;
	bool IsNPCInRange(const AActor* NPCActor) const;
	void CloseLocal();
	FDLDialogueLine MakeLine(const struct FDLDialogueRow& Row) const;
	void AppendStage(TArray<FDLDialogueLine>& Out, FName QuestId, FName Stage, FName OnlyNPC, bool bStopAtChoice) const;

	/** No widget listens to OnDialogueOpened: print the talk to the hero log and hand in / wait for a second press. */
	void RunTextFallback(const FDLDialogueView& View);

	// Client
	FDLDialogueView CurrentView;
	bool bOpen = false;
	/** Text fallback: an offer is waiting for the second interact press at TextFallbackNPC. */
	bool bTextFallbackOffer = false;
	TWeakObjectPtr<AActor> TextFallbackNPC;
	TWeakObjectPtr<AActor> LastRequestedNPC;

	// Client: quest UI made by CreateQuestWidgets
	UPROPERTY(Transient) TObjectPtr<class UUserWidget> DialogueWidget;
	UPROPERTY(Transient) TObjectPtr<class UUserWidget> JournalWidget;
	UPROPERTY(Transient) TObjectPtr<class UUserWidget> ToastWidget;
	FTimerHandle QuestWidgetTimer;

	// Server session
	TWeakObjectPtr<AActor> SessionNPC;
	FDLDialogueView SessionView;
	FString PendingBranch;
};
