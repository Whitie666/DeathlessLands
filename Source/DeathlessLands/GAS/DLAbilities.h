#pragma once

#include "CoreMinimal.h"
#include "GAS/DLGameplayAbility.h"
#include "Characters/DLHeroCharacter.h"
#include "DLAbilities.generated.h"

/**
 * Left/right click weapon attack. How often it can fire comes from the Attack Speed stat
 * (attacks per second: 0.5 x weapon type x bonuses). Dual wielding alternates hands.
 * Ranged weapons (wand, chakram, war scepter) fire a bolt instead of swinging.
 */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLGA_WeaponAttack : public UDLGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGA_WeaponAttack();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

protected:
	UFUNCTION()
	void OnSwingHit();

	UFUNCTION()
	void OnSwingDone();

	UPROPERTY(EditDefaultsOnly, Category = "Attack")
	bool bHeavy = false;

	UPROPERTY(EditDefaultsOnly, Category = "Attack")
	float DamageMult = 1.f;

	// A heavy attack takes this many normal attack intervals.
	UPROPERTY(EditDefaultsOnly, Category = "Attack")
	float IntervalMult = 1.f;

	FDLAttackHand Hand;
	float SwingWindup = 0.2f;
	/** heavy_charge: reach of this swing (charged heavy reaches a bit further). */
	float ReachMult = 1.f;
};

UCLASS()
class DEATHLESSLANDS_API UDLGA_LightAttack : public UDLGA_WeaponAttack
{
	GENERATED_BODY()
public:
	UDLGA_LightAttack();
};

/**
 * Right click. heavy_charge (Whitie 8 Dec): with a melee weapon, holding right click charges (wind-up pose of the
 * weapon family, hero rooted) and letting go strikes with the family's strong attack; damage and reach grow with the
 * charge (UDLHeroAnimSettings Heavy*). A quick tap is the old instant heavy. Ranged weapons keep the old behaviour.
 */
UCLASS()
class DEATHLESSLANDS_API UDLGA_HeavyAttack : public UDLGA_WeaponAttack
{
	GENERATED_BODY()
public:
	UDLGA_HeavyAttack();

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	bool IsCharging() const { return bCharging; }
	/** Let go of right click. Frac < 0: work it out from the time held here. Returns the charge used (0..1). */
	float ReleaseCharge(float Frac);

protected:
	UFUNCTION()
	void OnChargeTimeout();

	bool bCharging = false;
	bool bAddedRoot = false;
	double ChargeStartTime = 0.0;
};

/**
 * One ability class serves all 12 skill slots. It reads the skill currently in its slot
 * (personal skill, weapon spell, ultimate or legendary spell) from the hero, so swapping gear
 * or skills never needs new abilities granted.
 */
UCLASS()
class DEATHLESSLANDS_API UDLGA_Skill : public UDLGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGA_Skill();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	virtual float GetManaCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const override;
	virtual float GetCooldownDuration(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const override;

	UFUNCTION()
	void OnSkillFire();

	UFUNCTION()
	void OnSkillDone();

	const FDLSkillDef* GetDefFor(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;

	FDLSkillDef Def;
	int32 SkillLevel = 1;
	EDLElement Element = EDLElement::Physical;
	float FinalRadius = 0.f;
	float FinalMult = 1.f;
	FVector CastStart = FVector::ZeroVector;
	FVector AimDir = FVector::ForwardVector;
	FVector TargetPoint = FVector::ZeroVector;
	// True while this cast holds State.AnimLocked (committed cast); released in EndAbility.
	bool bHoldsAnimLock = false;
};
