// DeathlessLands - ONE data-driven ability class for all 552 skills, 50 relic spells, 20 ultimates and the
// weapon legendary spells. The skill is identified by the Skill.<Name> tag on the ability spec; numbers come from
// UDLSkillDataSubsystem::ResolveParams (tuning row + level-up cards + support gems + gear).
//
// Combat rules (Whitie, 3 Dec 2026):
//  - NO global cooldown. Each skill has only its own cooldown/charges (kept on UDLSkillComponent, not as a shared tag).
//  - Only the action in progress locks other skills: State.Charging / State.Channeling / State.AnimLocked while
//    charging, channeling or in a rooted cast. Every skill lists those in ActivationBlockedTags.
//  - A key pressed during a lock is IGNORED. Nothing here queues or buffers input.
//
// Bespoke spells: make a BP child, set it in DT_SkillTuning.AbilityClassOverride, and override K2_Deliver
// (return true to replace the C++ delivery for that skill). Everything else (cost, cooldown, locks, cards) still works.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Abilities/DLAbilityTypes.h"
#include "Abilities/DLSkillCombat.h"
#include "DLGameplayAbility_Skill.generated.h"

class UDLSkillComponent;
class UAnimMontage;
class UAbilityTask_PlayMontageAndWait;

UCLASS(Blueprintable)
class DEATHLESSLANDS_API UDLGameplayAbility_Skill : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGameplayAbility_Skill();

	/** Skill row name of the spec this instance runs for (from the Skill.<Name> source tag). */
	UFUNCTION(BlueprintPure, Category = "Skill") FName GetSkillName() const;
	UFUNCTION(BlueprintPure, Category = "Skill") const FDLSkillParams& GetParams() const { return Params; }
	UFUNCTION(BlueprintPure, Category = "Skill") UDLSkillComponent* GetSkillComponent() const;
	/** Support-gem value for keys C++ doesn't fold into the params (TriggerOnCritChancePct, TwinSoulCount...). */
	UFUNCTION(BlueprintPure, Category = "Skill") float GetSupportValue(FName Key) const;

	// UGameplayAbility
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual bool CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual void ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const override;
	virtual bool CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual void ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const override;
	virtual void GetCooldownTimeRemainingAndDuration(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, float& TimeRemaining, float& CooldownDuration) const override;
	virtual const FGameplayTagContainer* GetCooldownTags() const override { return nullptr; } // no shared cooldown tags, ever
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void InputReleased(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** BP hook: return true if you delivered the skill yourself (bespoke spells). Called on server and owning client. */
	UFUNCTION(BlueprintNativeEvent, Category = "Skill") bool K2_Deliver(float DamageMult, int32 TickIndex);
	virtual bool K2_Deliver_Implementation(float DamageMult, int32 TickIndex) { return false; }

	/** BP hook for card flags C++ only signals (Decoy, Stealth, ShieldRegen...). Server. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Skill") void OnCardFlagAction(FGameplayTag Flag, FVector Location);
	/** BP hook after a summon pawn is spawned (set its damage from GetParams, AI, look). Server. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Skill") void OnSummonSpawned(APawn* Summon);

	// ---- flow
	void BeginCast();
	void FinishCast();
	void StartChannel();
	UFUNCTION() void OnChannelTick();
	UFUNCTION() void OnMontageHitEvent(FGameplayEventData Payload);
	UFUNCTION() void OnMontageDone();
	UFUNCTION() void OnRootedCastDone();
	UFUNCTION() void OnMovementDone();
	void ReleaseCharge();

	// ---- delivery
	void Deliver(float DamageMult, int32 TickIndex, bool bEcho = false);
	void DeliverHitsAt(const FVector& Center, float Radius, float ConeDeg, float DamageMult, int32 TickIndex, int32 MaxTargets = 0);
	void DeliverProjectiles(float DamageMult);
	void DeliverBuff(bool bParty);
	void DeliverHeal(float DamageMult);
	void DeliverShield();
	void DeliverGuard();
	void DeliverSummon();
	void SpawnArea(const FVector& Location, float Radius, float Duration, int32 Ticks, float DamagePct, bool bTrap, AActor* Follow, FRotator Rotation = FRotator::ZeroRotator);
	void StartMovement();
	// dash_direction (8 Dec): push direction / point for Dash, Leap (camera look, tab target only as a gap-closer assist),
	// facing, and the dash clip timed to the push.
	FVector GetMoveDirection(const AActor** OutAssistTarget = nullptr) const;
	FVector GetMovePoint(float MaxRange) const;
	bool IsMoveKind() const;
	float GetMoveDuration() const;
	void FaceMoveDirection(const FVector& Dir) const;
	/** Plays the movement clip fitted to wind-up + push + recovery. Returns the wind-up (seconds until the push). */
	float PlayMoveMontage(UAnimMontage* Montage, bool bFromMoveStart);
	UFUNCTION() void OnMoveRecoverDone();
	void OnCastProcs();
	void ScheduleEndBurst(float Delay);
	void ApplyTimedLooseTag(const FGameplayTag& Tag, float Seconds);
	void ApplyAfterCastEffect(EDLSkillStat Stat, float Magnitude, float Duration, AActor* Target = nullptr);

	FDLSkillHitContext MakeHitContext(float DamageMult, int32 TickIndex) const;
	AActor* GetCurrentTarget() const;
	FVector GetAimDirection() const;
	FVector GetAimPoint(float MaxRange) const;
	UAnimMontage* FindMontage(float& OutHitTime) const;
	bool IsAuthority() const;

	/** HUD pack cast bar: Event.HUD.ChargeStart / ChannelStart (Magnitude = seconds) and Event.HUD.CastEnd (1 done, 0 interrupted). */
	void SendHUDEvent(const TCHAR* EventTag, float Magnitude);
	bool bCastBarOpen = false;

	void AddCastTag(const FGameplayTag& Tag);
	void RemoveCastTags();

	FDLSkillParams Params;
	float ChargeStartTime = 0.f;
	float ActivateTime = 0.f;
	int32 ChannelTick = 0;
	int32 ChannelTicksTotal = 0;
	bool bDelivered = false;
	bool bReleasedEarlyTap = false;
	FVector MoveStart = FVector::ZeroVector;
	TArray<FGameplayTag> AddedCastTags;
	FTimerHandle ChannelTimer;
	FTimerHandle CastTimer;
	FTimerHandle FallbackHitTimer;

	/** Blink "Return Path" card: recast inside the window to go back. */
	FVector RecastReturnLocation = FVector::ZeroVector;
	float RecastUntil = 0.f;
	bool IsInRecastWindow(const FGameplayAbilityActorInfo* ActorInfo) const;

	UPROPERTY() TObjectPtr<UAbilityTask_PlayMontageAndWait> MontageTask;
	mutable FName CachedSkill;
};
