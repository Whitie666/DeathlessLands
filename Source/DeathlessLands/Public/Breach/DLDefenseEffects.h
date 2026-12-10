// DeathlessLands (g7 R5) - native gameplay effects for the town defences, so no GE_Defense_* assets are needed.
// DLBreachSettings points at these classes (DefaultGame.ini). ADLTownDefense fills the SetByCaller values:
//   UDLGE_DefenseDamage  instant, Data.Defense.Damage  -> IncomingDamage (the normal damage path, kill credit to the owner)
//   UDLGE_DefenseSlow    duration Data.Defense.Duration, MoveSpeed += -100 x Data.Defense.Slow (percent points)
//   UDLGE_DefenseHeal    instant, Data.Defense.Heal    -> IncomingHeal
// The magnitudes are read at runtime by small MMCs, so the ini-registered Data.Defense.* tags are never looked up
// while the class default objects are built.
#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "GameplayModMagnitudeCalculation.h"
#include "DLDefenseEffects.generated.h"

UCLASS() class DEATHLESSLANDS_API UDLMMC_DefenseDamage : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLMMC_DefenseHeal : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

/** -100 x Data.Defense.Slow, Additive on the MoveSpeed percent bonus (a 40% slow adds -40). */
UCLASS() class DEATHLESSLANDS_API UDLMMC_DefenseSlowMult : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLMMC_DefenseSlowDuration : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLGE_DefenseDamage : public UGameplayEffect { GENERATED_BODY() public: UDLGE_DefenseDamage(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_DefenseSlow : public UGameplayEffect { GENERATED_BODY() public: UDLGE_DefenseSlow(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_DefenseHeal : public UGameplayEffect { GENERATED_BODY() public: UDLGE_DefenseHeal(); };
