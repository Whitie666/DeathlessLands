// DeathlessLands - native Gameplay Effects for the skill system, so nothing has to be hand-built in the editor.
// Every class can still be replaced by a BP child in Project Settings > DeathlessLands Abilities (or the status table).
//
// SetByCaller keys (set by C++):
//   Data.Damage.*            UDLGE_SkillDamage (execution UDLDamageExecution)
//   Data.Cost                UDLGE_SkillCost      (negative mana)
//   Data.Heal / Data.Shield  UDLGE_Heal / UDLGE_Shield (meta attributes, the attribute set applies them)
//   Data.Magnitude           after-cast buffs (+% points), skill buffs, Slow/Chill (-% points)
//   Data.Status.Magnitude    DoT per tick (already in damage), Sunder (% defence)
//   Data.Attr.<Attr> / Data.AttrPct.<Attr>  UDLGE_CardAttributes, by NAME (no ini tags needed)
// Status and buff tags are added to the spec as DynamicGrantedTags by C++, so one class serves many statuses.
#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "GameplayModMagnitudeCalculation.h"
#include "DLAbilityEffects.generated.h"

/** Returns -SetByCaller(Data.Magnitude). */
UCLASS() class DEATHLESSLANDS_API UDLMMC_NegMagnitude : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

/** Returns 1 - SetByCaller(Data.Status.Magnitude) / 100 (a MultiplyAdditive multiplier, bias 1). */
UCLASS() class DEATHLESSLANDS_API UDLMMC_NegStatusFraction : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLGE_SkillDamage : public UGameplayEffect { GENERATED_BODY() public: UDLGE_SkillDamage(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_SkillCost : public UGameplayEffect { GENERATED_BODY() public: UDLGE_SkillCost(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_Heal : public UGameplayEffect { GENERATED_BODY() public: UDLGE_Heal(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_Shield : public UGameplayEffect { GENERATED_BODY() public: UDLGE_Shield(); };
/** Infinite; State.Drafting is added to the spec by the skill component. */
UCLASS() class DEATHLESSLANDS_API UDLGE_Drafting : public UGameplayEffect { GENERATED_BODY() public: UDLGE_Drafting(); };

/** Infinite; one Additive (Data.Attr.X) and one MultiplyAdditive (Data.AttrPct.X, a fraction) modifier per attribute. */
UCLASS() class DEATHLESSLANDS_API UDLGE_CardAttributes : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UDLGE_CardAttributes();
	static const TArray<FName>& GetAllDataNames();
	/** Fills every SetByCaller name of this GE from Sum. Data.Attr.X is added as is; Data.AttrPct.X holds a
	 *  fraction (+0.08 = +8%) and is written as 1 + fraction, because MultiplyAdditive has bias 1 (0 would zero the stat). */
	static void FillSpec(FGameplayEffectSpec& Spec, const TMap<FName, float>& Sum);
};

/** Generic skill buff (GenericSkillBuffEffect): +Data.Magnitude % physical and spell damage. */
UCLASS() class DEATHLESSLANDS_API UDLGE_SkillBuff : public UGameplayEffect { GENERATED_BODY() public: UDLGE_SkillBuff(); };

// After-cast effects (AfterCastEffects map). Duration comes from the spec.
UCLASS() class DEATHLESSLANDS_API UDLGE_AfterCast_AttackSpeed : public UGameplayEffect { GENERATED_BODY() public: UDLGE_AfterCast_AttackSpeed(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_AfterCast_MoveSpeed : public UGameplayEffect { GENERATED_BODY() public: UDLGE_AfterCast_MoveSpeed(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_AfterCast_Crit : public UGameplayEffect { GENERATED_BODY() public: UDLGE_AfterCast_Crit(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_AfterCast_Tenacity : public UGameplayEffect { GENERATED_BODY() public: UDLGE_AfterCast_Tenacity(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_AfterCast_DamageReduction : public UGameplayEffect { GENERATED_BODY() public: UDLGE_AfterCast_DamageReduction(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_AfterCast_Lifesteal : public UGameplayEffect { GENERATED_BODY() public: UDLGE_AfterCast_Lifesteal(); };
/** DamageTakenWhileCasting: negative card value = less damage taken -> DamageReduction goes up. */
UCLASS() class DEATHLESSLANDS_API UDLGE_AfterCast_DamageTaken : public UGameplayEffect { GENERATED_BODY() public: UDLGE_AfterCast_DamageTaken(); };

// Status kinds (DT_StatusEffects.EffectClass). The Status.<Id> tag is added to the spec in UDLSkillCombat::ApplyStatus.
/** Stun, Root, Silence, Charm, Fear, Taunt, Knock*, Pull, Blind, Weaken, Vulnerable, Shock, Stagger, Freeze: the tag does the work. */
UCLASS() class DEATHLESSLANDS_API UDLGE_Status_Tag : public UGameplayEffect { GENERATED_BODY() public: UDLGE_Status_Tag(); };
/** Burn: 1 s period damage execution (Data.Damage.Flat = per tick). */
UCLASS() class DEATHLESSLANDS_API UDLGE_Status_DoT : public UGameplayEffect { GENERATED_BODY() public: UDLGE_Status_DoT(); protected: void SetupStacks(int32 Limit); };
UCLASS() class DEATHLESSLANDS_API UDLGE_Status_DoTStack5 : public UDLGE_Status_DoT { GENERATED_BODY() public: UDLGE_Status_DoTStack5(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_Status_DoTStack10 : public UDLGE_Status_DoT { GENERATED_BODY() public: UDLGE_Status_DoTStack10(); };
/** Slow / Chill: MoveSpeed and AttackSpeedPct + Data.Magnitude (negative % points). */
UCLASS() class DEATHLESSLANDS_API UDLGE_Status_Slow : public UGameplayEffect { GENERATED_BODY() public: UDLGE_Status_Slow(); };
/** Sunder: Defense x (1 - Magnitude/100), stacks to 3. */
UCLASS() class DEATHLESSLANDS_API UDLGE_Status_Sunder : public UGameplayEffect { GENERATED_BODY() public: UDLGE_Status_Sunder(); };
