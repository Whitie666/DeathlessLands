// The Return Spell (key B): 10 s channel to any attuned Waystone town, broken by damage or moving, 15 min cooldown.
// Make GA_ReturnSpell as a BP child, set its icon/montage, and give it Ability Tags = Ability.ReturnSpell and the
// cooldown GE (GE_ReturnSpellCooldown: Duration SetByCaller Data.Cooldown, grants Cooldown.ReturnSpell).
// Granted by the prologue quest "The Flame That Remembers" (Learn Ability_ReturnSpell -> IDLQuestHeroInterface::GrantUnlock).
// Started by UDLExplorationComponent::RequestReturn(WaystoneId) from the world map side panel.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "DLGameplayAbility_ReturnSpell.generated.h"

class UAnimMontage;
class UAbilityTask_WaitGameplayEvent;

UCLASS()
class DEATHLESSLANDS_API UDLGameplayAbility_ReturnSpell : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGameplayAbility_ReturnSpell();

	UPROPERTY(EditDefaultsOnly, Category = "Return Spell") TObjectPtr<UAnimMontage> ChannelMontage;

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
	virtual void ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) const override;

	/** Cooldown.ReturnSpell, so CanActivate sees the cooldown even when the GE comes from Project Settings. */
	virtual const FGameplayTagContainer* GetCooldownTags() const override;

	UFUNCTION(BlueprintPure, Category = "Return Spell") float GetChannelProgress() const;

protected:
	UFUNCTION() void OnChannelFinished();
	UFUNCTION() void OnInterrupted(FGameplayEventData Payload);
	void CheckMovement();

private:
	FName Destination;
	FVector StartLocation = FVector::ZeroVector;
	double StartTime = 0.0;
	FTimerHandle MoveCheck;
	FGameplayTagContainer CooldownTagsCache;
};
