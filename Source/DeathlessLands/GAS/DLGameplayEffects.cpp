#include "GAS/DLGameplayEffects.h"
#include "Abilities/DLAttributeSet.h"
#include "Core/DLGameplayTags.h"

namespace
{
	FGameplayModifierInfo MakeSetByCallerMod(const FGameplayAttribute& Attribute, FName DataName)
	{
		FSetByCallerFloat SetByCaller;
		SetByCaller.DataName = DataName;

		FGameplayModifierInfo Mod;
		Mod.Attribute = Attribute;
		Mod.ModifierOp = EGameplayModOp::Additive;
		Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(SetByCaller);
		return Mod;
	}
}

UDLGE_Damage::UDLGE_Damage()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	// Pack attribute set: crit flag first (IncomingCrit), then the already-mitigated damage (IncomingDamage).
	Modifiers.Add(MakeSetByCallerMod(UDLAttributeSet::GetIncomingCritAttribute(), DLNames::Crit()));
	Modifiers.Add(MakeSetByCallerMod(UDLAttributeSet::GetIncomingDamageAttribute(), DLNames::Damage()));
}

UDLGE_ManaCost::UDLGE_ManaCost()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	Modifiers.Add(MakeSetByCallerMod(UDLAttributeSet::GetManaCurrentAttribute(), DLNames::ManaCost()));
}
