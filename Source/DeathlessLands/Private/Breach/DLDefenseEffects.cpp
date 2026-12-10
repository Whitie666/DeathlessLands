#include "Breach/DLDefenseEffects.h"
#include "Abilities/DLAttributeSet.h"

namespace DLDefenseEffectsPrivate
{
	float DefenseFxSetByCaller(const FGameplayEffectSpec& Spec, const TCHAR* TagName, float Default)
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(TagName), false);
		return Tag.IsValid() ? Spec.GetSetByCallerMagnitude(Tag, false, Default) : Default;
	}

	FGameplayModifierInfo DefenseFxModifier(const FGameplayAttribute& Attr, EGameplayModOp::Type Op, TSubclassOf<UGameplayModMagnitudeCalculation> Calc)
	{
		FGameplayModifierInfo M;
		M.Attribute = Attr;
		M.ModifierOp = Op;
		FCustomCalculationBasedFloat C;
		C.CalculationClassMagnitude = Calc;
		M.ModifierMagnitude = FGameplayEffectModifierMagnitude(C);
		return M;
	}
}

float UDLMMC_DefenseDamage::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return FMath::Max(0.f, DLDefenseEffectsPrivate::DefenseFxSetByCaller(Spec, TEXT("Data.Defense.Damage"), 0.f));
}

float UDLMMC_DefenseHeal::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return FMath::Max(0.f, DLDefenseEffectsPrivate::DefenseFxSetByCaller(Spec, TEXT("Data.Defense.Heal"), 0.f));
}

float UDLMMC_DefenseSlowMult::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	// MoveSpeed is a percent-points bonus (1 + Pct/100): a slow of 0.4 adds -40.
	return -100.f * FMath::Clamp(DLDefenseEffectsPrivate::DefenseFxSetByCaller(Spec, TEXT("Data.Defense.Slow"), 0.f), 0.f, 0.95f);
}

float UDLMMC_DefenseSlowDuration::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return FMath::Max(0.1f, DLDefenseEffectsPrivate::DefenseFxSetByCaller(Spec, TEXT("Data.Defense.Duration"), 1.f));
}

UDLGE_DefenseDamage::UDLGE_DefenseDamage()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	Modifiers.Add(DLDefenseEffectsPrivate::DefenseFxModifier(UDLAttributeSet::GetIncomingDamageAttribute(), EGameplayModOp::Additive, UDLMMC_DefenseDamage::StaticClass()));
}

UDLGE_DefenseSlow::UDLGE_DefenseSlow()
{
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	FCustomCalculationBasedFloat Dur;
	Dur.CalculationClassMagnitude = UDLMMC_DefenseSlowDuration::StaticClass();
	DurationMagnitude = FGameplayEffectModifierMagnitude(Dur);
	Modifiers.Add(DLDefenseEffectsPrivate::DefenseFxModifier(UDLAttributeSet::GetMoveSpeedAttribute(), EGameplayModOp::Additive, UDLMMC_DefenseSlowMult::StaticClass()));
}

UDLGE_DefenseHeal::UDLGE_DefenseHeal()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	Modifiers.Add(DLDefenseEffectsPrivate::DefenseFxModifier(UDLAttributeSet::GetIncomingHealAttribute(), EGameplayModOp::Additive, UDLMMC_DefenseHeal::StaticClass()));
}
