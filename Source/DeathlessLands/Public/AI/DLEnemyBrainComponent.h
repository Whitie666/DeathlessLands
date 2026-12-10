// The enemy's brain: aggro, threat, assist, leash, night rage, named/prefix identity.
// Add to every enemy pawn (C++ base or BP). Server runs the logic; clients get the replicated visuals.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "GameplayAbilitySpec.h"
#include "ActiveGameplayEffectHandle.h"
#include "AI/DLEnemyAITypes.h"
#include "DLEnemyBrainComponent.generated.h"

class UAbilitySystemComponent;
class UDLEnemyDirectorSubsystem;
class ADLEnemySpawner;
struct FGameplayEffectSpec;
struct FNightModifiersRow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLEnemyVisualsChanged, UDLEnemyBrainComponent*, Brain);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FDLEnemyStateChanged, UDLEnemyBrainComponent*, Brain, EDLEnemyAIState, OldState, EDLEnemyAIState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLEnemyDied, UDLEnemyBrainComponent*, Brain, AActor*, Killer);

USTRUCT()
struct FDLThreatEntry
{
	GENERATED_BODY()

	TWeakObjectPtr<AActor> Actor;
	float Threat = 0.f;
	/** Leash clock: reset when this enemy lands a hit on Actor (and when the fight with Actor starts). */
	double LastHitLandedTime = 0.0;
	/** Time Actor first went beyond LoseSight_m (0 = in range). */
	double OutOfRangeSince = 0.0;
};

UCLASS(ClassGroup = (AI), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLEnemyBrainComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLEnemyBrainComponent();

	// ---- Replicated visuals (health bar, target frame, nameplate) -----------------------------

	UFUNCTION(BlueprintPure, Category = "Enemy") EDLEnemyAIState GetAIState() const { return AIState; }
	UFUNCTION(BlueprintPure, Category = "Enemy") EDLEnemyDisposition GetDisposition() const { return Disposition; }
	UFUNCTION(BlueprintPure, Category = "Enemy") EDLEnemyRank GetRank() const { return Rank; }
	/** Star badge before the bar: normal 1, elite and named 2, boss 3. */
	UFUNCTION(BlueprintPure, Category = "Enemy") int32 GetStars() const { return Stars; }
	/** Kill XP in flat units from the spawn row (server only; 0 when the spawn had no row). */
	float GetXPFracAtLevel() const { return SpawnInit.XPFracAtLevel; }
	UFUNCTION(BlueprintPure, Category = "Enemy") int32 GetLevel() const { return Level; }
	UFUNCTION(BlueprintPure, Category = "Enemy") const FString& GetDisplayName() const { return DisplayName; }
	UFUNCTION(BlueprintPure, Category = "Enemy") FLinearColor GetNameColour() const { return NameColour; }
	UFUNCTION(BlueprintPure, Category = "Enemy") bool IsEnraged() const { return bEnraged; }
	UFUNCTION(BlueprintPure, Category = "Enemy") bool IsHidden() const { return bHiddenAmbush; }
	UFUNCTION(BlueprintPure, Category = "Enemy") AActor* GetCurrentTarget() const { return CurrentTarget; }
	/** Red bar = Hostile. Yellow = Neutral or Passive. */
	UFUNCTION(BlueprintPure, Category = "Enemy") bool ShowsAggressiveBar() const { return Disposition == EDLEnemyDisposition::Hostile; }
	/** Aggro ring shown on tab target: radius in cm and cone half-angle (180 = full circle). */
	UFUNCTION(BlueprintPure, Category = "Enemy") void GetAggroRing(float& OutRadiusCm, float& OutConeHalfAngleDeg) const;

	/** Any replicated visual changed (bind your nameplate/health bar widget here). */
	UPROPERTY(BlueprintAssignable) FDLEnemyVisualsChanged OnVisualsChanged;
	UPROPERTY(BlueprintAssignable) FDLEnemyStateChanged OnAIStateChanged;
	/** Server only. */
	UPROPERTY(BlueprintAssignable) FDLEnemyDied OnDied;

	/** Used only when the pawn is placed by hand (not by ADLEnemySpawner). */
	UPROPERTY(EditAnywhere, Category = "Enemy") FName PlacedAggroProfile = TEXT("AP_Normal");
	UPROPERTY(EditAnywhere, Category = "Enemy") FName PlacedEnemyId;

	// ---- Server API ---------------------------------------------------------------------------

	/** Called by ADLEnemySpawner right after spawning (or by hand for placed bosses). */
	void InitFromSpawn(const FDLEnemySpawnInit& Init, ADLEnemySpawner* InSpawner);

	/** Start or join a fight. Hops = how many more times this aggro may chain to allies. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy")
	void Engage(AActor* Target, EDLAggroReason Reason, int32 AssistHopsLeft = -1);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy")
	void AddThreat(AActor* Source, float Amount);

	/** Call from the damage execution when this enemy damages a player (done automatically via GAS if DamageEffectTag is set). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy")
	void NotifyHitLanded(AActor* Victim);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy")
	void NotifyDamagedBy(AActor* Instigator, float Amount);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy")
	void StartEvade();

	/** ReturnHome StateTree task calls this when it arrives. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy")
	void FinishEvade();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy")
	void HandleDeath(AActor* Killer);

	/** Ambushers: pop out (burrow/water/disguise). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Enemy")
	void Reveal();

	// ---- Read by StateTree tasks ----------------------------------------------------------------

	const FDLEnemyAggroProfileRow& GetProfile() const { return Profile; }
	const FDLEnemyArchetypeRow& GetArchetype() const { return Archetype; }
	const FDLEnemySpawnInit& GetSpawnInit() const { return SpawnInit; }
	FVector GetHomeLocation() const { return SpawnInit.HomeLocation; }
	ADLEnemySpawner* GetSpawner() const { return Spawner.Get(); }
	EDLIdleMode GetIdleMode() const { return SpawnInit.IdleMode; }
	float GetHealthFraction() const;
	UAbilitySystemComponent* GetASC() const;
	APawn* GetPawn() const;

	/** Picks a ready ability for the current target (range, cooldown, HP gate, weight). None = no ability usable now. */
	FName PickAbility(float DistanceToTarget_m) const;
	bool TryActivateAbility(FName AbilityId);
	bool IsAbilityActive(FName AbilityId) const;
	const FDLEnemyAbilityRow* FindAbilityRow(FName AbilityId) const;
	float GetMaxAbilityRange_m() const;
	/** enemy_ai_fix: a DT_EnemyAbilities row of this enemy that no GA was granted for, which a native attacker can play.
	 *  Melee within MeleeReach_m, Ranged when bCanShoot, AoE, Charge (lunge, row range), Control, Buff, Summon (not for a
	 *  summoned add, and only below the live add cap) and Movement (Charge / Movement only when bCanMove). Passive never.
	 *  Range, HP gate, cooldown and weight as PickAbility. */
	FName PickNativeAbility(float DistanceToTarget_m, float MeleeReach_m, bool bCanShoot, bool bCanMove = true) const;

	// ---- enemy_ai_fix v2: native Summon rows ----------------------------------------------------------
	/** Marks this enemy as an add summoned by Summoner: no XP, loot or kill credit, never summons itself. */
	void SetSummonedAdd(AActor* Summoner) { bSummonedAdd = true; SummonedBy = Summoner; }
	bool IsSummonedAdd() const { return bSummonedAdd; }
	void NoteSummonedAdd(APawn* Add) { if (Add) { SummonedAdds.Add(Add); } }
	/** Living adds this enemy summoned (dead / destroyed ones are dropped from the list). */
	int32 NumLiveSummons() const;
	/** Live add cap for this enemy's rank (normal 2, elite 4, boss 6). */
	int32 GetSummonCap() const;
	/** Owner died: its adds crumble (destroyed, no loot). */
	void DespawnSummons();
	/** enemy_ai_fix: a native attack started (None = the pawn's basic attack). Sets CurrentAbility and the row cooldown. */
	void NoteNativeAbilityUsed(FName AbilityId);
	void ClearCurrentAbility() { CurrentAbility = NAME_None; }
	/** True once InitFromSpawn ran (spawner, Breach, or the hand-placed fallback). */
	bool IsInitialized() const { return bInitialized; }
	/** enemy_ai_fix: an Evading enemy nobody brings home (no driver) is sent home after Settings.EvadeWatchdog_s. */
	void CheckEvadeWatchdog(double Now);

	/** The ability being used right now, for generic fallback GAs (montage, damage mult, telegraph). */
	UFUNCTION(BlueprintPure, Category = "Enemy") FName GetCurrentAbility() const { return CurrentAbility; }
	UFUNCTION(BlueprintPure, Category = "Enemy") float GetDamageMult() const { return SpawnInit.DamageMult; }

	// ---- Director hooks (server) ----------------------------------------------------------------

	/** Fast cone + distance test. Returns true if worth an LOS trace. */
	bool WantsLOSTo(const AActor* Player, const FVector& PlayerLoc) const;
	void OnSightConfirmed(AActor* Player, EDLAggroReason Reason);
	void CombatUpdate(double Now);
	void SetDormant(bool bInDormant);
	bool IsDormant() const { return AIState == EDLEnemyAIState::Dormant; }
	bool CanAnswerAssist() const;
	FName GetAssistGroup() const { return Archetype.AssistGroup; }
	int32 GetAssistHopsLeft() const { return AssistHopsLeft; }
	double GetNextPerceptionTime() const { return NextPerceptionTime; }
	void SetNextPerceptionTime(double T) { NextPerceptionTime = T; }
	double GetNextAssistPulse() const { return NextAssistPulse; }
	void SetNextAssistPulse(double T) { NextAssistPulse = T; }
	bool HasFamilyTag(const FGameplayTagContainer& Tags) const;
	void ApplyNight(const FNightModifiersRow* Rule, float ExtraMult);
	FName GetRegionId() const { return SpawnInit.RegionId; }
	bool IsInCombatWith(const AActor* Actor) const;
	/** Assist joins wait here until their delay is over. */
	void QueueAssist(AActor* Target, int32 HopsLeft, double JoinTime);
	void ProcessQueuedAssist(double Now);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	void SetAIState(EDLEnemyAIState NewState);
	void LoadProfile(FName ProfileName);
	void SelectTarget();
	void DropTarget(AActor* Actor, bool bLeash);
	void SendCue(AActor* Player, EDLEnemyCue Cue) const;
	void SendStateTreeEvent(const FGameplayTag& Tag) const;
	void ApplyMoveSpeed();
	void BindASC();
	void UnbindASC();
	void GrantAbilities();
	bool IsActorDead(const AActor* Actor) const;

	void HandleEffectAppliedToSelf(UAbilitySystemComponent* Source, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle);
	void HandleEffectAppliedToTarget(UAbilitySystemComponent* Target, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle);
	void HandleDeadTagChanged(const FGameplayTag Tag, int32 NewCount);

	UFUNCTION() void OnRep_Visuals();
	UFUNCTION() void OnRep_AIState(EDLEnemyAIState OldState);

	// Replicated
	UPROPERTY(ReplicatedUsing = OnRep_AIState) EDLEnemyAIState AIState = EDLEnemyAIState::Idle;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) EDLEnemyDisposition Disposition = EDLEnemyDisposition::Hostile;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) EDLEnemyRank Rank = EDLEnemyRank::Normal;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) uint8 Stars = 1;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) int32 Level = 1;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) FString DisplayName;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) FLinearColor NameColour = FLinearColor::White;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) bool bEnraged = false;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) bool bHiddenAmbush = false;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) TObjectPtr<AActor> CurrentTarget;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) float RingRadiusCm = 1400.f;
	UPROPERTY(ReplicatedUsing = OnRep_Visuals) float RingHalfAngle = 55.f;

	// Server only
	UPROPERTY(Transient) FDLEnemySpawnInit SpawnInit;
	UPROPERTY(Transient) FDLEnemyAggroProfileRow Profile;
	UPROPERTY(Transient) FDLEnemyArchetypeRow Archetype;
	FName BaseProfileName;
	TWeakObjectPtr<ADLEnemySpawner> Spawner;
	TWeakObjectPtr<AActor> LastDamager;
	bool bInitialized = false;
	double LastCombatUpdate = 0.0;
	TWeakObjectPtr<UDLEnemyDirectorSubsystem> Director;
	TArray<FDLThreatEntry> Threat;
	TMap<FName, FGameplayAbilitySpecHandle> AbilityHandles;
	mutable TMap<FName, double> AbilityReadyTime;
	FName CurrentAbility;
	FGameplayTagContainer FamilyTags;
	FActiveGameplayEffectHandle NightEffectHandle;
	float NightMoveMult = 1.f;
	float BaseMoveSpeed = 450.f;
	int32 AssistHopsLeft = 0;
	double NextPerceptionTime = 0.0;
	double NextAssistPulse = 0.0;
	double CombatStartTime = 0.0;
	double AlertEndTime = 0.0;
	double EvadeStartTime = 0.0;

	struct FQueuedAssist { TWeakObjectPtr<AActor> Target; int32 Hops = 0; double JoinTime = 0.0; };
	TArray<FQueuedAssist> QueuedAssists;
	mutable TMap<TPair<TWeakObjectPtr<AActor>, uint8>, double> LastCueTime;

	FDelegateHandle SelfAppliedHandle;
	FDelegateHandle TargetAppliedHandle;
	FDelegateHandle DeadTagHandle;
	EDLEnemyAIState StateBeforeDormant = EDLEnemyAIState::Idle;

	// enemy_ai_fix v2: summons
	bool bSummonedAdd = false;
	TWeakObjectPtr<AActor> SummonedBy;
	mutable TArray<TWeakObjectPtr<APawn>> SummonedAdds;
};
