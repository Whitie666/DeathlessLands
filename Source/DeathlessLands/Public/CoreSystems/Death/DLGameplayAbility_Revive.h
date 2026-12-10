// The "Revive" skill (in every weapon's random pool + core icon T_Icon_Skill_Revive).
// Channel on a downed hero within range; on completion they stand up with ReviveHealthFraction HP.
// Make a BP child (GA_Revive) for the montage, cost, cooldown, icon and card upgrades.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "DLGameplayAbility_Revive.generated.h"

class UDLDeathComponent;
class UAnimMontage;

UCLASS()
class DEATHLESSLANDS_API UDLGameplayAbility_Revive : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGameplayAbility_Revive();

	/** cm. Upgrade cards can raise it through a BP override of GetReviveRange. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Revive")
	float ReviveRange = 400.f;

	/** Channel time. Locks casting (combat rule) but the reviver can still be hit. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Revive")
	float ChannelSeconds = 3.f;

	/** Channel breaks if the reviver moves further than this from where it started (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Revive")
	float MaxMoveWhileChanneling = 150.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Revive")
	TObjectPtr<UAnimMontage> ChannelMontage;

	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category = "Revive")
	float GetReviveRange() const;

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** Nearest downed hero in range. Prefers the current tab target if it is downed (pass it via TriggerEventData->Target). */
	UDLDeathComponent* FindReviveTarget(const AActor* Avatar, const AActor* PreferredTarget) const;

	UFUNCTION() void OnChannelFinished();

	TWeakObjectPtr<UDLDeathComponent> Target;
	FVector ChannelStartLocation = FVector::ZeroVector;
};
