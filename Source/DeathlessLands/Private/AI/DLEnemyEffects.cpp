#include "AI/DLEnemyEffects.h"
#include "AI/DLEnemyAITags.h"
#include "Abilities/DLAttributeSet.h"

namespace DLEnemyEffectsPrivate
{
	FGameplayModifierInfo EnemyFxModifier(const FGameplayAttribute& Attr, EGameplayModOp::Type Op, TSubclassOf<UGameplayModMagnitudeCalculation> Calc)
	{
		FGameplayModifierInfo M;
		M.Attribute = Attr;
		M.ModifierOp = Op;
		FCustomCalculationBasedFloat C;
		C.CalculationClassMagnitude = Calc;
		M.ModifierMagnitude = FGameplayEffectModifierMagnitude(C);
		return M;
	}
	/** Multipliers: missing or non-positive = x1. */
	float EnemyFxMult(const FGameplayEffectSpec& Spec, const FGameplayTag& Tag)
	{
		const float V = Spec.GetSetByCallerMagnitude(Tag, false, 1.f);
		return V > 0.f ? V : 1.f;
	}
}

float UDLMMC_EnemyHPMult::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return DLEnemyEffectsPrivate::EnemyFxMult(Spec, DLEnemyTags::Data_Enemy_HPMult);
}

float UDLMMC_EnemyDamageMult::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return DLEnemyEffectsPrivate::EnemyFxMult(Spec, DLEnemyTags::Data_Enemy_DamageMult);
}

float UDLMMC_EnemyLevel::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return FMath::Max(1.f, Spec.GetSetByCallerMagnitude(DLEnemyTags::Data_Enemy_Level, false, Spec.GetLevel()));
}

float UDLMMC_NightHPMult::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return DLEnemyEffectsPrivate::EnemyFxMult(Spec, DLEnemyTags::Data_Night_HPMult);
}

float UDLMMC_NightDamageMult::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return DLEnemyEffectsPrivate::EnemyFxMult(Spec, DLEnemyTags::Data_Night_DamageMult);
}

UDLGE_EnemySpawnInit::UDLGE_EnemySpawnInit()
{
	using namespace DLEnemyEffectsPrivate;
	DurationPolicy = EGameplayEffectDurationType::Instant;
	// Instant MultiplyAdditive scales the base values (bias 1: magnitude 2.5 = x2.5).
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetLifeAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_EnemyHPMult::StaticClass()));
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetHealthAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_EnemyHPMult::StaticClass()));
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetWeaponDamageAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_EnemyDamageMult::StaticClass()));
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetAttackPowerAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_EnemyDamageMult::StaticClass()));
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetSpellPowerAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_EnemyDamageMult::StaticClass()));
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetLevelAttribute(), EGameplayModOp::Override, UDLMMC_EnemyLevel::StaticClass()));
}

UDLGE_EnemyNightEmpower::UDLGE_EnemyNightEmpower()
{
	using namespace DLEnemyEffectsPrivate;
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetLifeAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_NightHPMult::StaticClass()));
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetWeaponDamageAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_NightDamageMult::StaticClass()));
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetAttackPowerAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_NightDamageMult::StaticClass()));
	Modifiers.Add(EnemyFxModifier(UDLAttributeSet::GetSpellPowerAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_NightDamageMult::StaticClass()));
}
