// Per-hero quest log. Add ONE to the PlayerState (CreateDefaultSubobject). Server-authoritative, owner-only replication.
// Feeds: the journal (J), the HUD tracker, NPC markers, enemy kill markers, the dialogue window.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Quests/DLQuestSystemTypes.h"
#include "DLQuestComponent.generated.h"

class APlayerState;
class UDLQuestDatabase;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnQuestLogChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnQuestUpdated, FName, QuestId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FDLOnQuestCompleted, FName, QuestId, int64, XP, int64, Gold, bool, bRepeatable);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnQuestShareOffered, FName, QuestId, const FString&, FromHeroName);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FDLOnStoryChoiceResult, FName, QuestId, const FString&, Letter, bool, bWorldHadAlreadyChosen);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnStoryChoicePrompt, FName, QuestId, const TArray<FDLStoryChoiceOption>&, Options);
/** quest_markers_autostart: owning client, the hero took a quest (bAuto = given on spawn, no NPC). */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnQuestStarted, FName, QuestId, bool, bAuto);

/** How the hero getting credit relates to the one who caused the event. */
UENUM(BlueprintType)
enum class EDLCreditRelation : uint8
{
	Self, Party, Alliance
};

/** One quest event: "any of these types, any of these targets, +Count". Built by UDLQuestEvents. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestEvent
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite) TArray<FName> Types;
	UPROPERTY(BlueprintReadWrite) TArray<FName> Targets;
	UPROPERTY(BlueprintReadWrite) int32 Count = 1;
	/** Optional: the event's Location must match the objective's Location when the objective names one (e.g. ClearDungeon in a region). */
	UPROPERTY(BlueprintReadWrite) FName Location;
	/** Tutorial inputs (Dodge, TabTarget ...): count for the current objective whatever its target names. */
	UPROPERTY(BlueprintReadWrite) bool bAnyTarget = false;
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLQuestComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLQuestComponent();

	/** From a PlayerState, pawn or controller. */
	UFUNCTION(BlueprintPure, Category = "Quests") static UDLQuestComponent* FindFor(const AActor* Actor);
	/** The local player's quest log (client UI). */
	UFUNCTION(BlueprintPure, Category = "Quests", meta = (WorldContext = "WorldContext")) static UDLQuestComponent* GetLocal(const UObject* WorldContext);

	// ---------------- Queries (server + owning client) ----------------
	UFUNCTION(BlueprintPure, Category = "Quests") EDLQuestState GetQuestState(FName QuestId) const;
	UFUNCTION(BlueprintPure, Category = "Quests") bool IsQuestActive(FName QuestId) const { return FindProgress(QuestId) != nullptr; }
	UFUNCTION(BlueprintPure, Category = "Quests") bool IsQuestCompleted(FName QuestId) const;
	UFUNCTION(BlueprintPure, Category = "Quests") bool GetProgress(FName QuestId, FDLQuestProgress& Out) const;
	UFUNCTION(BlueprintPure, Category = "Quests") TArray<FDLQuestProgress> GetActiveQuests() const { return Progress.Items; }
	UFUNCTION(BlueprintPure, Category = "Quests") TArray<FName> GetCompletedQuests() const { return Completed; }
	/** Reason is filled when false ("Requires level 24", "Finish Names in Stone first", "Quest log full"). */
	UFUNCTION(BlueprintPure, Category = "Quests") bool CanAccept(FName QuestId, FText& OutReason) const;
	/** Quests this NPC can give the hero right now, and quests ready to turn in there. */
	UFUNCTION(BlueprintPure, Category = "Quests") void GetQuestsAtNPC(FName NPCId, TArray<FName>& OutAvailable, TArray<FName>& OutTurnIn, TArray<FName>& OutLocked) const;
	/** Is the current objective of any active quest a Talk to this NPC? */
	UFUNCTION(BlueprintPure, Category = "Quests") FName GetQuestWaitingForTalk(FName NPCId) const;
	UFUNCTION(BlueprintPure, Category = "Quests") FDLNPCMarkerState GetMarkerForNPC(FName NPCId) const;
	/** Pool pick (RedPool_Ultimate24 -> Q_R24_Tide). None if not rolled yet. */
	UFUNCTION(BlueprintPure, Category = "Quests") FName GetPoolPick(FName Pool) const;
	/** For kill markers above enemies: current Kill / KillTag / DefeatBoss targets with "current/required". */
	UFUNCTION(BlueprintPure, Category = "Quests") void GetActiveKillTargets(TArray<FName>& OutTargets, TArray<FName>& OutQuestIds) const;
	/** Seconds until the next daily reset (blue quests). */
	UFUNCTION(BlueprintPure, Category = "Quests") int64 GetSecondsUntilDailyReset() const;

	FDLQuestProgress* FindProgressMutable(FName QuestId);
	const FDLQuestProgress* FindProgress(FName QuestId) const;
	int32 GetHeroLevel() const;
	APlayerState* GetPlayerState() const;

	// ---------------- Client -> server ----------------
	UFUNCTION(BlueprintCallable, Category = "Quests") void RequestAbandon(FName QuestId) { Server_Abandon(QuestId); }
	UFUNCTION(BlueprintCallable, Category = "Quests") void RequestSetTracked(FName QuestId, bool bTracked) { Server_SetTracked(QuestId, bTracked); }
	/** Offer the quest to every party member who can take it (popup on their side, 30 s). */
	UFUNCTION(BlueprintCallable, Category = "Quests") void RequestShare(FName QuestId) { Server_Share(QuestId); }
	UFUNCTION(BlueprintCallable, Category = "Quests") void RespondToShare(FName QuestId, bool bAccept) { Server_RespondShare(QuestId, bAccept); }
	/** Pick a story choice (Choice objective prompt). */
	UFUNCTION(BlueprintCallable, Category = "Quests") void RequestStoryChoice(FName QuestId, const FString& Letter) { Server_StoryChoice(QuestId, Letter); }
	/** Tutorial events only the client sees (OpenUI, TabTarget, Dodge, LandingRoll, UseSkill, ComboInstant, SwapSkill, Emote). */
	UFUNCTION(BlueprintCallable, Category = "Quests") void ReportClientEvent(FName Type, FName Target) { Server_ClientEvent(Type, Target); }
	/** Client, hero input (Dodge, TabTarget ...): reports it only while a current objective waits for that input. */
	void ReportTutorialInput(FName Type);

	// ---------------- Server API ----------------
	/** Accept. FromNPC may be null for shared quests and admin. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests") bool AcceptQuest(FName QuestId, bool bIgnoreRequirements = false);
	/** quest_markers_autostart: server, after the hero is set up (ADLHeroCharacter::InitializeHero, new or loaded).
	 *  Gives UDLQuestSettings::StarterQuests that the hero never had (once per hero; see the setting). Returns how many. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests") int32 GrantStarterQuests(bool bLoadedHero);
	/** Owning client: quests started since the last call, oldest first (the HUD banner drains this). */
	struct FStartedBanner { FName QuestId; bool bAuto = false; };
	void PopStartedBanners(TArray<FStartedBanner>& Out) { Out.Append(PendingStartedBanners); PendingStartedBanners.Reset(); }
	/** Hand in a ReadyToTurnIn quest (dialogue "Complete" stage, at the giver). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests") bool TurnInQuest(FName QuestId);
	/** Apply one event to this hero's log. Returns true if anything advanced. Use UDLQuestEvents to fan out to the group. */
	bool ApplyEvent(const FDLQuestEvent& Event, EDLCreditRelation Relation);
	/** Called by the dialogue when a conversation with NPCId finished (completes Talk objectives). */
	void NotifyTalkedTo(FName NPCId, const AActor* NPCActor = nullptr);
	/** The progression system calls this on every level up (and once after loading). Rolls red/black pools. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests") void NotifyLevelChanged(int32 NewLevel);
	/** Store a branch letter picked in dialogue (Choice rows at Offer); used later for Complete_A/B lines. */
	void SetBranchLetter(FName QuestId, const FString& Letter);
	/** Re-check objectives that depend on state (Discover, Attune, ReachLevel, WaitForNight, Collect...). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests") void RecheckObjectives();
	/** Server: a current 'CloseBreach <scripted id>' step (Q_Y04 Breach_Scripted_TierI) opens its Breach at the step's
	 *  Location if none with that quest tag is open (it may have expired). Safe to call often. */
	void EnsureScriptedBreaches();
	/** Server, exploration tick: hand in ReadyToTurnIn quests whose giver has a place in the quest data but no actor
	 *  there after the hero has stood next to that place for a few seconds (giver not placed in this world). */
	void TurnInWhereGiverMissing(const FVector& HeroLocation);

	/** Admin / debug. */
	void AdminCompleteQuest(FName QuestId);
	void AdminAdvanceStep(FName QuestId);
	void AdminResetQuest(FName QuestId);

	/** Permadeath: a new hero starts clean (nothing carries over). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests") void ResetAll();

	// ---------------- Save ----------------
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests|Save") FDLQuestSaveData ExportSave() const;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests|Save") void ImportSave(const FDLQuestSaveData& Data);

	// ---------------- Events (bind in UI) ----------------
	UPROPERTY(BlueprintAssignable, Category = "Quests") FDLOnQuestLogChanged OnQuestLogChanged;
	UPROPERTY(BlueprintAssignable, Category = "Quests") FDLOnQuestUpdated OnQuestUpdated;
	UPROPERTY(BlueprintAssignable, Category = "Quests") FDLOnQuestCompleted OnQuestCompleted;
	UPROPERTY(BlueprintAssignable, Category = "Quests") FDLOnQuestShareOffered OnQuestShareOffered;
	UPROPERTY(BlueprintAssignable, Category = "Quests") FDLOnStoryChoicePrompt OnStoryChoicePrompt;
	UPROPERTY(BlueprintAssignable, Category = "Quests") FDLOnStoryChoiceResult OnStoryChoiceResult;
	UPROPERTY(BlueprintAssignable, Category = "Quests") FDLOnQuestStarted OnQuestStarted;

	// Fast array callbacks
	void HandleItemChanged(const FDLQuestProgress& Item, bool bRemoved);
	/** FDLQuestProgressArray::PostReplicatedReceive: after the bunch is applied (removed quests are gone). */
	void HandleProgressReceived();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(Server, Reliable) void Server_Abandon(FName QuestId);
	UFUNCTION(Server, Reliable) void Server_SetTracked(FName QuestId, bool bTracked);
	UFUNCTION(Server, Reliable) void Server_Share(FName QuestId);
	UFUNCTION(Server, Reliable) void Server_RespondShare(FName QuestId, bool bAccept);
	UFUNCTION(Server, Reliable) void Server_StoryChoice(FName QuestId, const FString& Letter);
	UFUNCTION(Server, Reliable) void Server_ClientEvent(FName Type, FName Target);

	UFUNCTION(Client, Reliable) void Client_ShareOffered(FName QuestId, const FString& FromHeroName);
	UFUNCTION(Client, Reliable) void Client_StoryChoicePrompt(FName QuestId, const TArray<FDLStoryChoiceOption>& Options);
	UFUNCTION(Client, Reliable) void Client_StoryChoiceResult(FName QuestId, const FString& Letter, bool bWorldHadAlreadyChosen);
	UFUNCTION(Client, Reliable) void Client_QuestCompleted(FName QuestId, int64 XP, int64 Gold, bool bRepeatable);
	UFUNCTION(Client, Reliable) void Client_QuestStarted(FName QuestId, bool bAuto);

	UFUNCTION() void OnRep_Completed();
	UFUNCTION() void OnRep_Pools();

private:
	/** Owning client: the replicated Progress list changed; OnQuestLogChanged fires once in HandleProgressReceived. */
	bool bRepLogDirty = false;
	/** quest_markers_autostart: server, true while GrantStarterQuests accepts (keeps the first "Talk to giver" step). */
	bool bAutoStartingQuest = false;
	/** playtest_8dec_b: one try of GrantStarterQuests; retries on a timer while the quest tables or the hero are not ready. */
	int32 GrantStarterQuestsTry(bool bLoadedHero, int32 Attempt);
	/** Owning client: banners waiting for the HUD (PopStartedBanners). */
	TArray<FStartedBanner> PendingStartedBanners;
	/** Server: tell the owner about a started quest (delayed for quests given on spawn). */
	void SendStartedBanner(FName QuestId, bool bAuto);

	const UDLQuestDatabase* DB() const;
	bool CheckRequirements(FName QuestId, FText& OutReason, bool bForUI) const;
	bool ArePrereqsDone(FName QuestId) const;
	bool IsRepeatableReady(FName QuestId) const;
	int64 GetLastDailyResetUnix() const;

	/** Moves to the next objective, runs auto checks, marks ready / completes. */
	void AdvanceStep(FDLQuestProgress& P);
	/** State-based objectives that may already be satisfied when the step starts. Returns true if it advanced. */
	bool TryAutoComplete(FDLQuestProgress& P);
	void OnAllObjectivesDone(FDLQuestProgress& P);
	void CompleteQuest(FName QuestId);
	/** ChoiceLetter: the hero's story/personal choice in this quest (its Grants and bSkipRewardItems apply). */
	void GrantRewards(FName QuestId, int32 QuestLevel, int64& OutXP, int64& OutGold, const FString& ChoiceLetter = FString());
	void RollQuestLoot(FName LootTableId, int32 ItemLevel, UObject* Hero);
	void PromptStoryChoiceIfNeeded(const FDLQuestProgress& P);
	void MarkDirty(FDLQuestProgress& P);
	void BroadcastLocalChange(FName QuestId);
	bool IsGiverInWorld(FName QuestId) const;
	/** The giver's DT NPC row has a location (it should stand there once its World Partition cell is loaded). */
	bool FindGiverDataLocation(FName QuestId, FVector& OutLocation) const;

	UPROPERTY(Replicated) FDLQuestProgressArray Progress;
	UPROPERTY(ReplicatedUsing = OnRep_Completed) TArray<FName> Completed;
	UPROPERTY(Replicated) TArray<FDLRepeatableRecord> Repeatables;
	UPROPERTY(ReplicatedUsing = OnRep_Pools) TArray<FDLQuestPoolPick> Pools;

	TSet<FName> CompletedSet;   // server + client mirror of Completed for fast lookups

	struct FPendingShare { FName QuestId; double ExpireTime = 0.0; };
	TArray<FPendingShare> PendingShares;
	int32 LastKnownLevel = 1;
	/** Server: quest id -> time the hero first stood at its giver's data location with no giver actor loaded. */
	TMap<FName, double> GiverMissingSince;
	/** Server, HF1: 'Talk <NPC> x N' (talk to 5 cultists) counts each NPC actor once per quest step. Key "<QuestId>#<Step>". */
	TMap<FString, TSet<TWeakObjectPtr<const AActor>>> TalkedActors;
};
