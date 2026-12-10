// DeathlessLands - one damage formula for every skill, relic, ultimate, DoT and enemy hit that uses it.
//
//   Raw     = WeaponDamage * WeaponPct/100 + Flat            (DoTs pass a precomputed Flat, WeaponPct 0)
//   Scale   = 1 + (AttackPower*RatingToPct + PhysicalDamagePct)/100                       [phys]
//           = 1 + (SpellPower*RatingToPct + SpellDamagePct + <Element>Damage)/100          [elements]
//   Bonus   = 1 + (Data.Damage.Bonus + DamageVsEliteBoss[if elite/boss] + ExecuteDamage[if <30%])/100
//   Crit    = CritChance + Data.Damage.CritChance  ->  x (CritMultiplier + Data.Damage.CritDamage)/100
//   Defense = Defense*(1-ArmorPen) / (Defense*(1-ArmorPen) + DefenseK*AttackerLevel + DefenseBase)  (phys only)
//   Resist  = min(ResistCap, <Element>Resist + AllResist)                                  (elements only)
//   Final   = Raw * Scale * Bonus * Crit * (1-Defense) * (1-Resist/100) * (1-DamageReduction/100)
//
// Writes IncomingDamage on the target; UDLAttributeSet does shield, health, death, lifesteal and thorns.
#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectExecutionCalculation.h"
#include "DLDamageExecution.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLDamageExecution : public UGameplayEffectExecutionCalculation
{
	GENERATED_BODY()
public:
	UDLDamageExecution();
	virtual void Execute_Implementation(const FGameplayEffectCustomExecutionParameters& Params,
		FGameplayEffectCustomExecutionOutput& Out) const override;
};
