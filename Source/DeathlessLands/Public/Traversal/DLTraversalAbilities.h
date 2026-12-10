// DeathlessLands - traversal abilities: Dive Strike (gliding only) and the mount toggle skill (H).
#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "DLTraversalAbilities.generated.h"

class UAnimMontage;

/**
 * Dive Strike: from >= 8 m above a target within 25 m, dive and slam. Damage = weapon damage x (1 + height/10), max x4
 * at 30 m, 4 m area; a hit cancels your fall damage. Make GA_DiveStrike as a BP child (icon, montage, cooldown) and
 * bind it to the attack input while gliding (basic attack while gliding = dive strike, guess).
 */
UCLASS()
class DEATHLESSLANDS_API UDLGameplayAbility_DiveStrike : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGameplayAbility_DiveStrike();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** Default: the actor your mount component's combat target points at if valid, else the nearest hostile pawn below you
	 *  in a 70 degree forward cone within range. Override in BP to use your tab target. */
	UFUNCTION(BlueprintNativeEvent, Category = "Dive Strike") AActor* FindDiveTarget(float MaxRange_m, float MinHeight_m) const;

	/** Safety: end the ability if no impact after this many seconds. */
	UPROPERTY(EditDefaultsOnly, Category = "Dive Strike") float MaxDiveSeconds = 4.f;
	UPROPERTY(EditDefaultsOnly, Category = "Dive Strike") TObjectPtr<UAnimMontage> DiveMontage;

protected:
	UFUNCTION() void OnImpact(FVector ImpactLocation, float DropHeight_m);
	void DoImpactDamage(const FVector& ImpactLocation, float DropHeight_m);
	bool IsHostile(const AActor* Other) const;

	FTimerHandle SafetyTimer;
};

/**
 * Mount toggle (Summon mount / pet, H). Cast time = DT_Mounts.SummonCastSeconds (applies State.Channeling, so other skills
 * are locked meanwhile, per the combat rule); dismounting is instant. Server-only execution. Make GA_MountToggle as a BP child.
 */
UCLASS()
class DEATHLESSLANDS_API UDLGameplayAbility_MountToggle : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGameplayAbility_MountToggle();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	/** Cancel the summon cast if the hero moves more than this (cm). */
	UPROPERTY(EditDefaultsOnly, Category = "Mount") float MaxMoveDuringCastCm = 50.f;
	UPROPERTY(EditDefaultsOnly, Category = "Mount") TObjectPtr<UAnimMontage> SummonMontage;

	/** Shown when mounting fails (bag message / toast). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Mount") void OnMountFailed(const FText& Reason);

protected:
	void FinishCast();
	void CastTick();
	FTimerHandle CastTimer;
	FTimerHandle MoveCheckTimer;
	FVector CastStartLocation = FVector::ZeroVector;
	bool bAddedChanneling = false;
};
