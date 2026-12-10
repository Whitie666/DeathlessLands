// DeathlessLands - native timed attribute buff for the red ultimates (party attack speed, move speed, max HP, defence ...).
// SetByCaller by NAME ("RedUlt.<Attribute>", "RedUlt.Pct.<Attribute>", "RedUlt.Duration"), so no ini tags are needed.
#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "DLRedUltimateEffect.generated.h"

class UAbilitySystemComponent;

UCLASS()
class DEATHLESSLANDS_API UDLGE_RedUltAttr : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UDLGE_RedUltAttr();

	/** Attribute names this GE can change (Additive): AttackSpeedPct, MoveSpeed, MagicFind, Defense, DamageReduction,
	 *  CooldownRecovery, Stealth, PhysicalDamagePct, SpellDamagePct, Tenacity. Percent (x(1+V/100)): Life. */
	static bool IsSupported(FName Attribute, bool bPct);

	/** Server. Applies +Value to Attribute on Target for Seconds (bPct: +Value %). Stacks with itself. */
	static void Apply(UAbilitySystemComponent* Source, UAbilitySystemComponent* Target, FName Attribute, float Value, float Seconds, bool bPct = false);
};
