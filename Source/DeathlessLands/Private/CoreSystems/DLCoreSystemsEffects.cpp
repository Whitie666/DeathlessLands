// DeathlessLands - see header.
#include "CoreSystems/DLCoreSystemsEffects.h"

#include "Abilities/DLAttributeSet.h"

// File-local helpers: unique names (unity build).
namespace DLCoreSystemsEffectsPrivate
{
	FGameplayModifierInfo CoreSystemsEffectsConstMod(const FGameplayAttribute& Attr, EGameplayModOp::Type Op, float Value)
	{
		FGameplayModifierInfo M;
		M.Attribute = Attr;
		M.ModifierOp = Op;
		M.ModifierMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(Value));
		return M;
	}

	void CoreSystemsEffectsStacking(UGameplayEffect* GE, int32 Limit)
	{
		GE->DurationPolicy = EGameplayEffectDurationType::Infinite;
		// Same pattern as UDLGE_Status_DoT::SetupStacks (DLAbilityEffects.cpp), which builds on this engine.
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		GE->StackingType = EGameplayEffectStackingType::AggregateByTarget;
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		GE->StackLimitCount = Limit;
		GE->StackDurationRefreshPolicy = EGameplayEffectStackingDurationPolicy::RefreshOnSuccessfulApplication;
		GE->StackPeriodResetPolicy = EGameplayEffectStackingPeriodPolicy::NeverReset;
		// The hazard component removes one stack at a time (RemoveActiveGameplayEffectBySourceEffect(GE, nullptr, 1)).
		GE->StackExpirationPolicy = EGameplayEffectStackingExpirationPolicy::RemoveSingleStackAndRefreshDuration;
	}
}

UDLMMC_CoreExposureTick::UDLMMC_CoreExposureTick()
{
	Scale = -0.02f;          // no DataTag: constant
	bTimesTargetLife = true;
}

UDLGE_CoreFreezingStack::UDLGE_CoreFreezingStack()
{
	DLCoreSystemsEffectsPrivate::CoreSystemsEffectsStacking(this, 10);
	Modifiers.Add(DLCoreSystemsEffectsPrivate::CoreSystemsEffectsConstMod(UDLAttributeSet::GetMoveSpeedAttribute(), EGameplayModOp::Additive, -3.f));
	Modifiers.Add(DLCoreSystemsEffectsPrivate::CoreSystemsEffectsConstMod(UDLAttributeSet::GetAttackSpeedPctAttribute(), EGameplayModOp::Additive, -3.f));
}

UDLGE_CoreOverheatingStack::UDLGE_CoreOverheatingStack()
{
	DLCoreSystemsEffectsPrivate::CoreSystemsEffectsStacking(this, 10);
	// MultiplyAdditive stacks as (0.97 - 1) x stacks + 1: 10 stacks = x0.7 mana regen.
	Modifiers.Add(DLCoreSystemsEffectsPrivate::CoreSystemsEffectsConstMod(UDLAttributeSet::GetManaRegenAttribute(), EGameplayModOp::MultiplyAdditive, 0.97f));
}

UDLGE_CoreWeatherExposure::UDLGE_CoreWeatherExposure()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	Period = FScalableFloat(5.f);
	bExecutePeriodicEffectOnApplication = false;
	FGameplayModifierInfo M;
	M.Attribute = UDLAttributeSet::GetHealthAttribute();
	M.ModifierOp = EGameplayModOp::Additive;
	FCustomCalculationBasedFloat C;
	C.CalculationClassMagnitude = UDLMMC_CoreExposureTick::StaticClass();
	M.ModifierMagnitude = FGameplayEffectModifierMagnitude(C);
	Modifiers.Add(M);
}
