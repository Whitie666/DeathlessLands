// DeathlessLands - the hero's skills, cards and drafts. Add to the PlayerState (one per hero life).
//
//  - 12 skill slots on keys 1-8, Q, E, R, 9 (InputID 1..12, 12 = ultimate; 9 was F before R4), weapon/set spells 21..25 (Z X C V G),
//    relic spells 101..108 (Shift+1..8, granted by UDLRelicBarComponent). Same ids as the HUD pack.
//  - Level 1: one spell from the starting weapon's Starting pool. Even levels 2-20: pick 1 of 3 from general + weapon pool.
//    Odd levels 3-23 and EVERY level from 25 on: card draft (pick a spell or General, then 1 of 3 cards, Magic+).
//    Level 24: the red quest unlocks the ultimate (1 of 3 of that boss's 5). All in DT_LevelSchedule.
//  - Drafts are stored and opened by the player (guess). While a draft is open the hero is immortal and can't act (Whitie).
//  - Reroll Crystal: rerolls all 3 once per draft; per reroll 15% that one card goes up a quality and 15% that an
//    optional Cursed card is ADDED next to the 3 (owner decision 4 Dec: never a draft of only cursed cards).
//  - Cursed cards: hero-wide picks; their Curse.* tags drive the behaviours in DLCurses.h (runtime part in DLCurses.cpp).
//  - Own cooldown + charges per skill. No global cooldown anywhere (Whitie 3 Dec).
//  - Permadeath: ResetForNewLife() wipes everything (nothing carries over).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayAbilitySpecHandle.h"
#include "GameplayEffectTypes.h"
#include "ActiveGameplayEffectHandle.h"
#include "Abilities/DLAbilityTypes.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "DLSkillComponent.generated.h"

class UAbilitySystemComponent;
struct FGameplayEventData;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnSkillsChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnDraftChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnPendingRewardsChanged, int32, PendingCount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnCardPicked, const FDLCardPick&, Pick, bool, bRerolled);

/** HUD notifications of the draft queue (UDLSkillComponent::OnDraftNotify, sent by the server to the owning client). */
UENUM(BlueprintType)
enum class EDLDraftNotify : uint8
{
	/** A new draft joined the queue (level up, free draft, or a quest/NPC draft that could not open right away). */
	DraftQueued,
	/** The open window is limited because the hero is in combat: it closes on its own after Seconds. */
	CombatTimeLimit,
	/** The in-combat time ran out: the window closed and the draft stays queued with the same offers. */
	ClosedByCombatLimit,
	/** Opening was refused: in combat the next window can open after Seconds. */
	ReopenOnCooldown,
	/** Opening was refused for another reason (nothing queued, downed, dead, or in-combat drafting turned off). */
	OpenRefused,
	/** The fight ended and drafts are waiting ("take them after the fight"). */
	CombatEndedDraftsWaiting,
};
/** Queued draft count or the window/cooldown times changed. QueuedCount does not include the open window. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnDraftQueueChanged, int32, QueuedCount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FDLOnDraftNotify, EDLDraftNotify, Kind, int32, QueuedCount, float, Seconds);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLSkillComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLSkillComponent();

	/** Works with the PlayerState, its pawn or its controller. */
	UFUNCTION(BlueprintPure, Category = "Skills") static UDLSkillComponent* FindFor(const AActor* Actor);

	static constexpr int32 FirstSkillInput = 1;
	static constexpr int32 UltimateInput = 12;
	static constexpr int32 FirstWeaponSpellInput = 21;
	static constexpr int32 FirstRelicInput = 101;

	// ================================================================== server: life cycle
	/** New hero: archetype weapon (Sword, Dagger... or "Random") + starting spell(s) + level 1 rewards. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void InitNewHero(FName ArchetypeWeapon, int32 Seed = 0);
	/** Permadeath: wipe skills, cards, drafts, crystals. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void ResetForNewLife();
	/** Call on every level up (also forwards to the quest component). Queues every reward between the last level and this one. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void HandleLevelUp(int32 NewLevel);
	/** The ASC lives on the pawn or PlayerState; call after possession / respawn so abilities are (re)granted. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void RefreshGrantedAbilities();
	/** Gives the paired-ultimate spec (no InputID) if this ASC does not have it yet. Safe to call repeatedly. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void EnsurePairedUltimateGranted();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") FDLSkillSaveData ExportSave() const;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void ImportSave(const FDLSkillSaveData& Save);

	// ================================================================== server: items, quests, NPC
	/** Weapon spells (21..25) and anything item-granted. Cooldown left is restored (relics keep it on the item). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") bool GrantItemSkill(FName Skill, int32 InputID, FGuid ItemId, float CooldownLeft = 0.f);
	/** Returns the cooldown left so the item can store it. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") float RevokeItemSkill(int32 InputID);
	/** Red quest reward "Skill_Slot12_Ultimate": offer 1 of 3 of the theme's ultimates (Ember, Tide, Iron, Mirror). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void OpenUltimateDraft(FName Theme);
	/** Tests / admin (DL.Test.LearnUltimate): learn Skill as the ultimate (slot 12) at once, like picking it in the ultimate
	 *  draft (an old ultimate is replaced and its upgrades dropped). The meter is left as it is. False if Skill has no tuning row. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") bool LearnUltimateNow(FName Skill);
	/** Red upgrade quests (29, 34, ...): offer 1 of 3 of that boss's 5 upgrades (UPG_<Theme>_n). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void OpenUltimateUpgradeDraft(FName Theme);
	/** Tutorial quest Q_Y00_06: free draft (3 Magic cards). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void GrantFreeDraft(EDLCardQuality MinQuality = EDLCardQuality::Magic);
	/** Server. Quest 'Unlocks' owned by the skill system (Feature_CardDraft, Skill_Slot12_Ultimate, UltimateUpgradeDraft_<Theme>).
	 *  Returns true if handled; the quest component then does not pass it to IDLQuestHeroInterface::GrantUnlock. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") bool HandleQuestUnlock(FName UnlockId, FName Source);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void AddRerollCrystals(int32 Count);
	/** Town trainer NPC (spell swap): roll 3 replacements for the skill in this slot. Its cards are lost (guess). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") bool OpenTrainerSwap(int32 InputID);
	/** Equipment: weapon type in hand (montage choice) and gear changes (cached numbers). */
	UFUNCTION(BlueprintCallable, Category = "Skills") void SetEquippedWeaponType(FName WeaponType) { EquippedWeaponType = WeaponType; }
	UFUNCTION(BlueprintCallable, Category = "Skills") void InvalidateParams();

	// ================================================================== client -> server (draft UI)
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Skills|Draft") void Server_OpenDraft();
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Skills|Draft") void Server_CloseDraft();
	/** ChooseNewSkill stage: index into Draft.SkillChoices. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Skills|Draft") void Server_ChooseSkill(int32 Index);
	/** ChooseTargetSpell stage: a learned skill, or None for General cards. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Skills|Draft") void Server_ChooseTarget(FName Skill);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Skills|Draft") void Server_PickCard(int32 Index);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Skills|Draft") void Server_Reroll();
	/** Rearrange the bar (drag a skill onto another key). Only 1..11 (the ultimate stays on 12). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Skills") void Server_SwapSlots(int32 InputA, int32 InputB);
	/** Tab target: targeting code calls SetTarget on the owning client (sets it locally for prediction + tells the server). */
	UFUNCTION(BlueprintCallable, Category = "Skills") void SetTarget(AActor* NewTarget);
	UFUNCTION(Server, Reliable) void Server_SetTarget(AActor* NewTarget);
	/** Consent toggle for paired ultimates (Gameplay settings). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Skills") void Server_SetPairedOptIn(bool bOptIn);

	// ================================================================== draft queue (owner decision 5: drafts in combat, no pause)
	// Level-ups stack in a server-side queue (PendingRewards + quest/NPC drafts); the player opens the next one at any time
	// (HUD badge or key). In combat the window closes after DraftCombatMaxOpenSeconds and re-opens only after
	// DraftCombatReopenCooldown (UDLAbilitySettings); a closed draft stays queued with the same offers.
	/** Owning client (HUD badge, key K): open the next queued draft. Checks the in-combat cooldown locally so the HUD can
	 *  answer at once (OnDraftNotify), then asks the server, which checks again. True if the request was sent or a draft is open. */
	UFUNCTION(BlueprintCallable, Category = "Skills|Draft") bool RequestOpenNextDraft();
	/** Drafts waiting in the queue, not counting the open window (owner only; 0 on other clients). */
	UFUNCTION(BlueprintPure, Category = "Skills|Draft") int32 GetQueuedDraftCount() const { return QueuedDraftCount; }
	UFUNCTION(BlueprintPure, Category = "Skills|Draft") bool IsDraftOpen() const { return Draft.Stage != EDLDraftStage::None; }
	/** Seconds until the open window closes on its own (combat limit); 0 = no limit. */
	UFUNCTION(BlueprintPure, Category = "Skills|Draft") float GetDraftWindowTimeLeft() const;
	/** Seconds until a draft can open in combat; always 0 out of combat. */
	UFUNCTION(BlueprintPure, Category = "Skills|Draft") float GetDraftReopenCooldownLeft() const;
	/** The server rules mirrored for the HUD: something queued, nothing open, not downed/dead, in-combat cooldown over. */
	UFUNCTION(BlueprintPure, Category = "Skills|Draft") bool CanOpenDraftNow() const;

	// ================================================================== input (owning client)
	/** Enhanced Input: IA_Skill01..12 -> 1..12, IA_Relic1..8 -> 101..108. Press during a lock = ignored (no buffer). */
	UFUNCTION(BlueprintCallable, Category = "Skills|Input") void InputPressed(int32 InputID);
	UFUNCTION(BlueprintCallable, Category = "Skills|Input") void InputReleased(int32 InputID);

	// ================================================================== queries
	UFUNCTION(BlueprintPure, Category = "Skills") const TArray<FDLLearnedSkill>& GetLearnedSkills() const { return Learned.Items; }
	UFUNCTION(BlueprintPure, Category = "Skills") FName GetSkillInSlot(int32 InputID) const;
	UFUNCTION(BlueprintPure, Category = "Skills") const TArray<FDLCardPick>& GetPicks() const { return Picks; }
	UFUNCTION(BlueprintPure, Category = "Skills") TArray<FDLCardPick> GetPicksForSkill(FName Skill) const;
	UFUNCTION(BlueprintPure, Category = "Skills") const FDLDraftState& GetDraft() const { return Draft; }
	UFUNCTION(BlueprintPure, Category = "Skills") int32 GetPendingRewardCount() const { return PendingRewards.Num(); }
	UFUNCTION(BlueprintPure, Category = "Skills") TArray<FDLLevelReward> GetPendingRewards() const { return PendingRewards; }
	UFUNCTION(BlueprintPure, Category = "Skills") int32 GetRerollCrystals() const { return RerollCrystals; }
	UFUNCTION(BlueprintPure, Category = "Skills") FName GetArchetypeWeapon() const { return ArchetypeWeapon; }
	UFUNCTION(BlueprintPure, Category = "Skills") FName GetEquippedWeaponType() const { return EquippedWeaponType.IsNone() ? ArchetypeWeapon : EquippedWeaponType; }
	UFUNCTION(BlueprintPure, Category = "Skills") AActor* GetCurrentTarget() const { return CurrentTarget.Get(); }
	UFUNCTION(BlueprintPure, Category = "Skills") float GetUltimateCharge() const { return UltimateCharge; }
	UFUNCTION(BlueprintPure, Category = "Skills") int32 CountStacks(FName CardRow) const;
	UFUNCTION(BlueprintPure, Category = "Skills") bool GetPairedOptIn() const { return bPairedOptIn; }
	/** Closest living, friendly hero in PairedRangeCm who also opted in (GA_PairedUltimate uses it as the partner). */
	UFUNCTION(BlueprintPure, Category = "Skills") APawn* FindPairedPartner() const;
	/** Same numbers combat uses (tuning + cards + gems + gear). */
	UFUNCTION(BlueprintPure, Category = "Skills") FDLSkillParams GetResolvedParams(FName Skill) const;
	/** UI preview: numbers as they would be with one extra card. */
	UFUNCTION(BlueprintPure, Category = "Skills") FDLSkillParams PreviewWithCard(FName Skill, const FDLCardOffer& Offer) const;

	// cooldowns / charges (abilities call these)
	bool HasChargeReady(FName Skill, int32 InputID) const;
	void ConsumeCharge(FName Skill, int32 InputID, float CooldownSec, int32 MaxCharges);
	UFUNCTION(BlueprintPure, Category = "Skills") void GetCooldown(FName Skill, int32 InputID, float& Remaining, float& Duration) const;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Skills") void ResetCooldown(FName Skill);

	void AddUltimateCharge(float Amount);
	float GetUltimateChargePerHit() const { return UltimateChargePerHit; }
	/** Server (boss_ultimates): the cooldown left on OnlySkill shrinks by Fraction of its duration (negative = longer).
	 *  NAME_None = every learned skill. Charges that come due are settled at once. */
	void ReduceCooldownsByFraction(FName OnlySkill, float Fraction);

	// cursed cards (DLCurses.cpp)
	/** Server: Frenzy stacks (+5% damage each, 10 s after the last kill). */
	int32 GetFrenzyStacks() const { return FrenzyStacks; }
	/** A dodge started (movement: server, and the owning client outside move replays). Mirror Dance, Death Dancer. */
	void NotifyDodge();
	/** A skill cast committed (server and predicting client). Mirror Dance recasts the last one. */
	void NotifySkillCast(FName Skill, int32 InputID);
	/** Mirror Dance: this cast is the dodge's free recast (no cost, no cooldown). */
	bool IsFreeCast(FName Skill) const;

	// ================================================================== events
	UPROPERTY(BlueprintAssignable) FDLOnSkillsChanged OnSkillsChanged;
	UPROPERTY(BlueprintAssignable) FDLOnDraftChanged OnDraftChanged;
	UPROPERTY(BlueprintAssignable) FDLOnPendingRewardsChanged OnPendingRewardsChanged;
	UPROPERTY(BlueprintAssignable) FDLOnCardPicked OnCardPicked;
	/** HUD "Draft ready" badge: queued count or window timers changed (owning client and listen host). */
	UPROPERTY(BlueprintAssignable) FDLOnDraftQueueChanged OnDraftQueueChanged;
	/** HUD toasts: draft queued, combat time limit, closed by the limit, re-open cooldown, drafts waiting after the fight. */
	UPROPERTY(BlueprintAssignable) FDLOnDraftNotify OnDraftNotify;

	// tuning
	/** Ultimate meter: seconds to fill from 0 with no hits, and meter per primary hit. */
	UPROPERTY(EditDefaultsOnly, Category = "Ultimate") float UltimateFillSeconds = 90.f;
	UPROPERTY(EditDefaultsOnly, Category = "Ultimate") float UltimateChargePerHit = 0.5f;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// called by FDLLearnedSkillArray
	void OnLearnedReplicated();

protected:
	/** What the open draft is for (server bookkeeping). */
	enum class EDraftKind : uint8 { None, Level, UltimateUnlock, UltimateUpgrade, Free, TrainerSwap };

	UAbilitySystemComponent* GetASC() const;
	APlayerState* GetPlayerState() const;
	float ServerNow() const;
	FRandomStream& Rng();

	FDLLearnedSkill* FindLearned(int32 InputID);
	const FDLLearnedSkill* FindLearned(int32 InputID) const;
	const FDLLearnedSkill* FindLearnedBySkill(FName Skill, int32 InputID) const;
	int32 NextFreeSkillSlot() const;
	bool LearnSkill(FName Skill, int32 InputID, int32 Level, FGuid ItemId = FGuid(), float CooldownLeft = 0.f);
	void GrantSpec(FDLLearnedSkill& Entry);
	void ClearSpec(int32 InputID);
	void ProcessNextReward();
	void OpenDraftForReward(const FDLLevelReward& Reward);
	void FinishDraft();
	void SetDrafting(bool bOn);
	void RebuildCardAttributes();
	void RechargeTick();
	void UltimateTick();
	void OnKillEvent(const FGameplayEventData* Payload);
	void OnGearAttributeChanged(const struct FOnAttributeChangeData& Data);
	void ReportQuestChoice(const FString& Target);
	void ReportQuestClientEvent(FName Type, FName Target);
	bool TryPairedUltimate();
	void BindToASC();
	void UnbindASC();
	/** Turn elapsed recharge time into charges (server; clients project the same math without writing). */
	static void SettleCharges(FDLLearnedSkill& E, float Now);
	static int32 ProjectedCharges(const FDLLearnedSkill& E, float Now, float* OutRemaining = nullptr);
	void SeedDraftStream(int32 Salt);
	// cursed cards (DLCurses.cpp)
	void RefreshCurseRuntime();
	void CurseTick();
	void CurseBodyTick();
	void CurseOnKill(const FGameplayEventData* Payload);
	void UpdateCurseConditionalAttributes(UAbilitySystemComponent* ASC, uint8 Mask);
	void StartEruption();
	void LightningRodStrike(bool bThunderstorm);
	void MirrorDanceRecast();
	TArray<FDLCardOffer> RollUltimateUpgrades(FName Theme, int32 Count);
	void OpenSpecialDraft(EDraftKind Kind, FName Theme, EDLCardQuality MinQuality, int32 SwapInput);
	void MarkLearnedDirty(FDLLearnedSkill& E);

	UFUNCTION() void OnRep_Picks();
	UFUNCTION() void OnRep_Draft();
	UFUNCTION() void OnRep_Pending();
	UFUNCTION() void HandleSupportsChanged();
	/** PlayerState got a (new) hero pawn: bind that pawn's ASC (clients have no other hook; RefreshGrantedAbilities is server-only). */
	UFUNCTION() void HandlePawnSet(APlayerState* InPlayerState, APawn* NewPawn, APawn* OldPawn);
	UFUNCTION() void OnRep_DraftQueue();
	UFUNCTION(Client, Reliable) void Client_DraftNotify(EDLDraftNotify Kind, int32 QueuedCount, float Seconds);

	// draft queue / in-combat window (owner decision 5)
	bool IsHeroInCombat() const;
	bool IsHeroDownedOrDead() const;
	/** Server: may a draft window open now? OutCooldownLeft > 0 when the in-combat re-open cooldown is the reason. */
	bool CanOpenDraftWindow(float* OutCooldownLeft = nullptr) const;
	/** Server: start or stop the in-combat time limit of the open window (window opened, combat started or ended). */
	void UpdateDraftCombatLimit();
	void OnDraftCombatLimitReached();
	/** Server: close the open window but keep the draft queued with the same offers (level/free: ParkedDraft;
	 *  quest/NPC: back to the front of QueuedDrafts). */
	void ParkOpenDraft();
	/** Server: a window closed (pick, Later, time limit): stops the limit and starts the in-combat re-open cooldown. */
	void OnDraftWindowClosed();
	/** Server: the window just opened (all open paths): starts the limit if in combat. */
	void OnDraftWindowOpened();
	void OnInCombatTagChanged(const FGameplayTag Tag, int32 NewCount);
	/** Server: recompute QueuedDraftCount (replicated to the owner). */
	void UpdateDraftQueueInfo();
	void NotifyDraft(EDLDraftNotify Kind, float Seconds = 0.f);

	UPROPERTY(Replicated) FDLLearnedSkillArray Learned;
	UPROPERTY(ReplicatedUsing = OnRep_Picks) TArray<FDLCardPick> Picks;
	UPROPERTY(ReplicatedUsing = OnRep_Draft) FDLDraftState Draft;
	UPROPERTY(ReplicatedUsing = OnRep_Pending) TArray<FDLLevelReward> PendingRewards;
	UPROPERTY(Replicated) int32 RerollCrystals = 0;
	UPROPERTY(Replicated) FName ArchetypeWeapon;
	UPROPERTY(Replicated) FName EquippedWeaponType;
	UPROPERTY(Replicated) float UltimateCharge = 0.f;
	UPROPERTY(Replicated) bool bPairedOptIn = false;
	/** Server: the player's own choice arrived (Server_SetPairedOptIn); BeginPlay then keeps it instead of the default. */
	bool bPairedOptInFromPlayer = false;

	TWeakObjectPtr<AActor> CurrentTarget;
	int32 LastProcessedLevel = 0;
	/** What the open draft is for (not replicated, server bookkeeping). */
	EDraftKind DraftKind = EDraftKind::None;
	FName DraftTheme;
	int32 DraftSwapInput = INDEX_NONE;
	/** Per-draft cache of rolled cards for each target spell (going back and forth can't fish for better rolls). */
	TMap<FName, TArray<FDLCardOffer>> DraftOfferCache;
	/** A level draft the player closed without picking: reopened as it was. */
	FDLDraftState ParkedDraft;
	/** Quest/NPC drafts that arrived while another draft was open. */
	/** Parked: a quest/NPC draft whose window closed in combat (time limit); reopened as it was when still valid. */
	struct FQueuedDraft { EDraftKind Kind; FName Theme; EDLCardQuality MinQuality; int32 SwapInput; FDLDraftState Parked; };
	TArray<FQueuedDraft> QueuedDrafts;
	/** Owner only: drafts waiting (not the open one), for the HUD badge. */
	UPROPERTY(ReplicatedUsing = OnRep_DraftQueue) int32 QueuedDraftCount = 0;
	/** Owner only: server time when the open window closes (in-combat limit); 0 = no limit. */
	UPROPERTY(ReplicatedUsing = OnRep_DraftQueue) float DraftWindowCloseServerTime = 0.f;
	/** Owner only: server time from which a window may open in combat again; checked only while State.InCombat. */
	UPROPERTY(ReplicatedUsing = OnRep_DraftQueue) float DraftReopenServerTime = 0.f;
	/** Server: the open window was open while the hero was in combat (its close starts the re-open cooldown). */
	bool bDraftWindowSawCombat = false;
	FTimerHandle DraftCombatLimitTimer;
	FDelegateHandle InCombatTagHandle;
	int32 HeroSeed = 0;
	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;

	TMap<int32, FGameplayAbilitySpecHandle> GrantedSpecs;
	FGameplayAbilitySpecHandle PairedSpec;
	FActiveGameplayEffectHandle CardAttributesHandle;
	FActiveGameplayEffectHandle DraftingHandle;
	FGameplayTagContainer AppliedCurses;
	FDelegateHandle KillEventHandle;
	TArray<FDelegateHandle> AttributeHandles;
	FTimerHandle RechargeTimer;
	FTimerHandle UltimateTimer;
	FTimerHandle DraftAutoPickTimer;
	// cursed cards
	FTimerHandle CurseTimer;
	FTimerHandle CurseBodyTimer;
	FTimerHandle MirrorDanceTimer;
	/** Second card-attributes GE for curse parts that switch on and off (Red Mist attack speed, Nightborn lifesteal). */
	FActiveGameplayEffectHandle CurseConditionalHandle;
	uint8 CurseConditionalMask = 0;
	int32 FrenzyStacks = 0;
	float FrenzyExpireTime = 0.f;
	bool bFrenzyHoldsCombat = false;
	float EruptionClock = 0.f;
	float LightningClock = 0.f;
	FName LastCastSkill;
	int32 LastCastInput = INDEX_NONE;
	FName FreeCastSkill;
	float FreeCastUntil = 0.f;
	/** Body change bookkeeping, per pawn (a respawned pawn starts from its own defaults). */
	TWeakObjectPtr<APawn> CurseBodyPawn;
	FVector CurseBodyBaseScale = FVector::OneVector;
	float CurseBodyBaseJumpZ = 0.f;
	float CurseBodyScaleMult = 1.f;
	float CurseBodyJumpMult = 1.f;
	FRandomStream Stream;
	bool bStreamSeeded = false;

	mutable TMap<FName, FDLSkillParams> ParamsCache;
};
