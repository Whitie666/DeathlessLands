// DeathlessLands (g7 R5) - native versions of the enemy-ai pack's GE_EnemySpawnInit and GE_EnemyNightEmpower
// (README step 6), so the PC step "make the two GE assets" is not needed. DLEnemyAISettings points at these classes.
//   UDLGE_EnemySpawnInit     Instant:  Life and Health x Data.Enemy.HPMult, AttackPower and SpellPower x Data.Enemy.DamageMult,
//                            Level = Data.Enemy.Level.
//   UDLGE_EnemyNightEmpower  Infinite: Life x Data.Night.HPMult, AttackPower and SpellPower x Data.Night.DamageMult
//                            (move speed is set by the brain). Removed by the brain at dawn.
#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "GameplayModMagnitudeCalculation.h"
#include "DLEnemyEffects.generated.h"

UCLASS() class DEATHLESSLANDS_API UDLMMC_EnemyHPMult : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLMMC_EnemyDamageMult : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLMMC_EnemyLevel : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLMMC_NightHPMult : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLMMC_NightDamageMult : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLGE_EnemySpawnInit : public UGameplayEffect { GENERATED_BODY() public: UDLGE_EnemySpawnInit(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_EnemyNightEmpower : public UGameplayEffect { GENERATED_BODY() public: UDLGE_EnemyNightEmpower(); };
