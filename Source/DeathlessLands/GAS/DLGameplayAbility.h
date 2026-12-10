#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Core/DLTypes.h"
#include "DLGameplayAbility.generated.h"

class ADLCharacterBase;
class ADLHeroCharacter;

/**
 * Base for all hero abilities. Mana cost goes through a Gameplay Effect (predicted);
 * cooldowns are tracked per skill slot on the hero (each slot's skill can change when gear changes).
 */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLGameplayAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGameplayAbility();

	virtual bool CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual void ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const override;
	virtual bool CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
	virtual void ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const override;
	/** Per-slot hero cooldowns (no cooldown GE), so the pack action bar can show the sweep and the seconds left. */
	virtual void GetCooldownTimeRemainingAndDuration(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, float& TimeRemaining, float& CooldownDurationOut) const override;

protected:
	virtual float GetManaCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const { return 0.f; }
	virtual float GetCooldownDuration(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const { return 0.f; }

	int32 GetSlotIndex(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;
	static ADLCharacterBase* GetCharacterFrom(const FGameplayAbilityActorInfo* ActorInfo);
	static ADLHeroCharacter* GetHeroFrom(const FGameplayAbilityActorInfo* ActorInfo);
	ADLCharacterBase* GetDLCharacter() const;
	ADLHeroCharacter* GetHero() const;

	// Runs Callback after Seconds, using an ability task so it ends with the ability.
	void WaitThen(float Seconds, FName CallbackFunction);

	void EndSelf(bool bCancelled = false);
};
