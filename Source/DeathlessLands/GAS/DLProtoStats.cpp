#include "GAS/DLProtoStats.h"
#include "Core/DLGameData.h"   // cook_list pack: BaseAttacksPerSecond (Whitie 8 Dec: +50%)
#include "Abilities/DLAttributeSet.h"

namespace DLProtoStats
{
	FGameplayAttribute AttributeFor(EDLStat Stat)
	{
		switch (Stat)
		{
		case EDLStat::MaxHealth:           return UDLAttributeSet::GetLifeAttribute();
		case EDLStat::MaxMana:             return UDLAttributeSet::GetManaAttribute();
		case EDLStat::ManaRegen:           return UDLAttributeSet::GetManaRegenAttribute();
		case EDLStat::LifeRegen:           return UDLAttributeSet::GetLifeRegenAttribute();
		case EDLStat::AttackPower:         return UDLAttributeSet::GetAttackPowerAttribute();
		case EDLStat::SpellPower:          return UDLAttributeSet::GetSpellPowerAttribute();
		case EDLStat::Defense:             return UDLAttributeSet::GetDefenseAttribute();
		case EDLStat::WeaponDamage:        return UDLAttributeSet::GetWeaponDamageAttribute();
		case EDLStat::PhysicalDamagePct:   return UDLAttributeSet::GetPhysicalDamagePctAttribute();
		case EDLStat::SpellDamagePct:      return UDLAttributeSet::GetSpellDamagePctAttribute();
		case EDLStat::ElementalDamage:     return UDLAttributeSet::GetFireDamageAttribute();
		case EDLStat::CritChance:          return UDLAttributeSet::GetCritChanceAttribute();
		case EDLStat::CritMultiplier:      return UDLAttributeSet::GetCritMultiplierAttribute();
		case EDLStat::MoveSpeedPct:        return UDLAttributeSet::GetMoveSpeedAttribute();
		case EDLStat::CooldownRecoveryPct: return UDLAttributeSet::GetCooldownRecoveryAttribute();
		case EDLStat::ResistancePct:       return UDLAttributeSet::GetAllResistAttribute();
		case EDLStat::LifeOnHit:           return UDLAttributeSet::GetLifeOnHitAttribute();
		case EDLStat::LifestealPct:        return UDLAttributeSet::GetLifestealAttribute();
		case EDLStat::DodgeCharges:        return UDLAttributeSet::GetDodgeChargesAttribute();
		case EDLStat::MagicFindPct:        return UDLAttributeSet::GetMagicFindAttribute();
		case EDLStat::DamageReductionPct:  return UDLAttributeSet::GetDamageReductionAttribute();
		case EDLStat::AreaPct:             return UDLAttributeSet::GetAreaOfEffectAttribute();
		default: break;
		}
		return FGameplayAttribute();
	}

	float ElementalFlat(const UDLAttributeSet* Set)
	{
		return Set ? Set->GetFireDamage() + Set->GetColdDamage() + Set->GetLightningDamage() + Set->GetPoisonDamage() + Set->GetShadowDamage() : 0.f;
	}

	void InitPrototypeDefaults(UDLAttributeSet* Set)
	{
		if (!Set) { return; }
		// Same starting values the prototype's own attribute set had.
		Set->InitHealth(100.f);
		Set->InitLife(100.f);
		Set->InitManaCurrent(50.f);
		Set->InitMana(50.f);
		Set->InitAttacksPerSecond(DLGameData::BaseAttacksPerSecond);
		Set->InitWeaponDamage(0.f);
		Set->InitManaRegen(0.f);
		Set->InitLifeRegen(0.f);
		Set->InitCritChance(5.f);
		Set->InitCritMultiplier(150.f);
		Set->InitDodgeCharges(2.f);
	}
}
