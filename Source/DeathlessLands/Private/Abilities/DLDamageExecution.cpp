#include "Abilities/DLDamageExecution.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "PairedUltimate/DLPairedSettings.h"
#include "PairedUltimate/DLPairedTypes.h"
#include "AbilitySystemComponent.h"

namespace
{
	struct FDLDamageStatics
	{
		DECLARE_ATTRIBUTE_CAPTUREDEF(WeaponDamage);
		DECLARE_ATTRIBUTE_CAPTUREDEF(AttackPower);
		DECLARE_ATTRIBUTE_CAPTUREDEF(SpellPower);
		DECLARE_ATTRIBUTE_CAPTUREDEF(PhysicalDamagePct);
		DECLARE_ATTRIBUTE_CAPTUREDEF(SpellDamagePct);
		DECLARE_ATTRIBUTE_CAPTUREDEF(FireDamage);
		DECLARE_ATTRIBUTE_CAPTUREDEF(ColdDamage);
		DECLARE_ATTRIBUTE_CAPTUREDEF(LightningDamage);
		DECLARE_ATTRIBUTE_CAPTUREDEF(PoisonDamage);
		DECLARE_ATTRIBUTE_CAPTUREDEF(ShadowDamage);
		DECLARE_ATTRIBUTE_CAPTUREDEF(CritChance);
		DECLARE_ATTRIBUTE_CAPTUREDEF(CritMultiplier);
		DECLARE_ATTRIBUTE_CAPTUREDEF(ArmorPen);
		DECLARE_ATTRIBUTE_CAPTUREDEF(DamageVsEliteBoss);
		DECLARE_ATTRIBUTE_CAPTUREDEF(ExecuteDamage);
		DECLARE_ATTRIBUTE_CAPTUREDEF(Level);
		// target
		DECLARE_ATTRIBUTE_CAPTUREDEF(Defense);
		DECLARE_ATTRIBUTE_CAPTUREDEF(DamageReduction);
		DECLARE_ATTRIBUTE_CAPTUREDEF(FireResist);
		DECLARE_ATTRIBUTE_CAPTUREDEF(ColdResist);
		DECLARE_ATTRIBUTE_CAPTUREDEF(LightningResist);
		DECLARE_ATTRIBUTE_CAPTUREDEF(PoisonResist);
		DECLARE_ATTRIBUTE_CAPTUREDEF(ShadowResist);
		DECLARE_ATTRIBUTE_CAPTUREDEF(AllResist);
		DECLARE_ATTRIBUTE_CAPTUREDEF(Health);
		DECLARE_ATTRIBUTE_CAPTUREDEF(Life);

		FDLDamageStatics()
		{
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, WeaponDamage, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, AttackPower, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, SpellPower, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, PhysicalDamagePct, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, SpellDamagePct, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, FireDamage, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, ColdDamage, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, LightningDamage, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, PoisonDamage, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, ShadowDamage, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, CritChance, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, CritMultiplier, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, ArmorPen, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, DamageVsEliteBoss, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, ExecuteDamage, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, Level, Source, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, Defense, Target, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, DamageReduction, Target, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, FireResist, Target, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, ColdResist, Target, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, LightningResist, Target, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, PoisonResist, Target, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, ShadowResist, Target, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, AllResist, Target, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, Health, Target, false);
			DEFINE_ATTRIBUTE_CAPTUREDEF(UDLAttributeSet, Life, Target, false);
		}
	};
	const FDLDamageStatics& Statics() { static FDLDamageStatics S; return S; }
}

UDLDamageExecution::UDLDamageExecution()
{
	const FDLDamageStatics& S = Statics();
	for (const FGameplayEffectAttributeCaptureDefinition& Def : {
		S.WeaponDamageDef, S.AttackPowerDef, S.SpellPowerDef, S.PhysicalDamagePctDef, S.SpellDamagePctDef,
		S.FireDamageDef, S.ColdDamageDef, S.LightningDamageDef, S.PoisonDamageDef, S.ShadowDamageDef,
		S.CritChanceDef, S.CritMultiplierDef, S.ArmorPenDef, S.DamageVsEliteBossDef, S.ExecuteDamageDef, S.LevelDef,
		S.DefenseDef, S.DamageReductionDef, S.FireResistDef, S.ColdResistDef, S.LightningResistDef,
		S.PoisonResistDef, S.ShadowResistDef, S.AllResistDef, S.HealthDef, S.LifeDef })
	{
		RelevantAttributesToCapture.Add(Def);
	}
}

void UDLDamageExecution::Execute_Implementation(const FGameplayEffectCustomExecutionParameters& Params,
	FGameplayEffectCustomExecutionOutput& Out) const
{
	const UDLAbilitySettings* Cfg = UDLAbilitySettings::Get();
	const FDLDamageStatics& S = Statics();
	const FGameplayEffectSpec& Spec = Params.GetOwningSpec();

	FAggregatorEvaluateParameters Eval;
	Eval.SourceTags = Spec.CapturedSourceTags.GetAggregatedTags();
	Eval.TargetTags = Spec.CapturedTargetTags.GetAggregatedTags();

	auto Cap = [&](const FGameplayEffectAttributeCaptureDefinition& Def) -> float
	{
		float V = 0.f;
		Params.AttemptCalculateCapturedAttributeMagnitude(Def, Eval, V);
		return V;
	};

	const FGameplayTagContainer& SpecTags = Spec.GetDynamicAssetTags();
	const bool bDoT = SpecTags.HasTag(DLAbilityTags::Damage_DoT);

	// Element (default physical)
	FName Element = TEXT("phys");
	static const FName Elements[] = { TEXT("fire"), TEXT("frost"), TEXT("storm"), TEXT("poison"), TEXT("blood"), TEXT("shadow"),
		TEXT("holy"), TEXT("nature"), TEXT("earth"), TEXT("water"), TEXT("sand"), TEXT("arcane"), TEXT("love"), TEXT("guard") };
	for (const FName& E : Elements)
	{
		if (SpecTags.HasTag(DLAbilityTags::ElementTag(E))) { Element = E; break; }
	}
	const bool bPhysical = (Element == TEXT("phys") || Element == TEXT("guard") || Element == TEXT("blood"));

	const float WeaponPct = Spec.GetSetByCallerMagnitude(DLAbilityTags::Data_Damage_WeaponPct, false, 0.f);
	const float Flat = Spec.GetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Flat, false, 0.f);
	float Raw = Cap(S.WeaponDamageDef) * WeaponPct / 100.f + Flat;
	if (Raw <= 0.f) { return; }

	if (!bDoT) // DoTs were scaled when applied
	{
		float Scale = 1.f;
		if (bPhysical)
		{
			Scale += (Cap(S.AttackPowerDef) * Cfg->RatingToPct + Cap(S.PhysicalDamagePctDef)) / 100.f;
		}
		else
		{
			float ElemBonus = 0.f;
			if (Element == TEXT("fire")) ElemBonus = Cap(S.FireDamageDef);
			else if (Element == TEXT("frost")) ElemBonus = Cap(S.ColdDamageDef);
			else if (Element == TEXT("storm")) ElemBonus = Cap(S.LightningDamageDef);
			else if (Element == TEXT("poison") || Element == TEXT("nature")) ElemBonus = Cap(S.PoisonDamageDef);
			else if (Element == TEXT("shadow")) ElemBonus = Cap(S.ShadowDamageDef);
			Scale += (Cap(S.SpellPowerDef) * Cfg->RatingToPct + Cap(S.SpellDamagePctDef) + ElemBonus) / 100.f;
		}
		Raw *= FMath::Max(0.f, Scale);
	}

	// Situational bonus
	float BonusPct = Spec.GetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Bonus, false, 0.f);
	if (Eval.TargetTags && Eval.TargetTags->HasAny(Cfg->EliteOrBossTags)) { BonusPct += Cap(S.DamageVsEliteBossDef); }
	const float TLife = FMath::Max(1.f, Cap(S.LifeDef));
	if (Cap(S.HealthDef) / TLife < Cfg->ExecuteHealthFraction) { BonusPct += Cap(S.ExecuteDamageDef); }
	// Status debuffs (DT_StatusEffects BaseMagnitude): Vulnerable / Shock on the target, Weaken on the attacker.
	if (const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(Params.GetTargetAbilitySystemComponent()))
	{
		auto StatusPct = [Data](FName Id) { const FDLStatusEffectRow* R = Data->GetStatus(Id); return R ? R->BaseMagnitude : 0.f; };
		if (Eval.TargetTags && Eval.TargetTags->HasTagExact(DLAbilityTags::StatusTag(TEXT("Vulnerable")))) { BonusPct += StatusPct(TEXT("Vulnerable")); }
		if (Eval.TargetTags && Eval.TargetTags->HasTagExact(DLAbilityTags::StatusTag(TEXT("Shock")))) { BonusPct += StatusPct(TEXT("Shock")); }
		if (Eval.SourceTags && Eval.SourceTags->HasTagExact(DLAbilityTags::StatusTag(TEXT("Weaken")))) { BonusPct -= StatusPct(TEXT("Weaken")); }
	}
	Raw *= FMath::Max(0.f, 1.f + BonusPct / 100.f);

	// Crit
	if (!bDoT && !SpecTags.HasTag(DLAbilityTags::Damage_CannotCrit))
	{
		const float Chance = Cap(S.CritChanceDef) + Spec.GetSetByCallerMagnitude(DLAbilityTags::Data_Damage_CritChance, false, 0.f);
		if (FMath::FRand() * 100.f < Chance)
		{
			// Flag first so the attribute set knows this damage was a crit (DPS meter, floating numbers).
			Out.AddOutputModifier(FGameplayModifierEvaluatedData(UDLAttributeSet::GetIncomingCritAttribute(), EGameplayModOp::Additive, 1.f));
			const float Mult = Cap(S.CritMultiplierDef) + Spec.GetSetByCallerMagnitude(DLAbilityTags::Data_Damage_CritDamage, false, 0.f);
			Raw *= FMath::Max(1.f, Mult / 100.f);
		}
	}

	// Mitigation
	if (bPhysical)
	{
		const float Def = FMath::Max(0.f, Cap(S.DefenseDef)) * (1.f - FMath::Clamp(Cap(S.ArmorPenDef) + Spec.GetSetByCallerMagnitude(FName(TEXT("RedUlt.ArmorPen")), false, 0.f), 0.f, 100.f) / 100.f); // never negative mitigation; boss_ultimates: + red armor pen
		const float Lvl = FMath::Max(1.f, Cap(S.LevelDef));
		const float Mit = Def / FMath::Max(1.f, Def + Cfg->DefenseK * Lvl + Cfg->DefenseBase);
		Raw *= 1.f - FMath::Min(Mit, Cfg->MaxDefenseMitigation);
	}
	else
	{
		float Res = Cap(S.AllResistDef);
		if (Element == TEXT("fire")) Res += Cap(S.FireResistDef);
		else if (Element == TEXT("frost")) Res += Cap(S.ColdResistDef);
		else if (Element == TEXT("storm")) Res += Cap(S.LightningResistDef);
		else if (Element == TEXT("poison") || Element == TEXT("nature")) Res += Cap(S.PoisonResistDef);
		else if (Element == TEXT("shadow")) Res += Cap(S.ShadowResistDef);
		Raw *= 1.f - FMath::Clamp(Res, -100.f, Cfg->ResistCap) / 100.f;
	}
	// Negative DamageReduction = takes more damage (Glass cards' 'take X% more damage while casting').
	Raw *= 1.f - FMath::Clamp(Cap(S.DamageReductionDef), -100.f, Cfg->DamageReductionCap) / 100.f;
	// Paired ultimate Entwined: its own multiplier after the capped DR (80% would be lost to the 60% cap).
	if (Eval.TargetTags && Eval.TargetTags->HasTag(DLPairedTags::Buff_Paired_Entwined))
	{
		Raw *= 1.f - FMath::Clamp(UDLPairedSettings::Get()->EntwinedDamageReductionPct, 0.f, 100.f) / 100.f;
	}

	if (Raw > 0.f)
	{
		Out.AddOutputModifier(FGameplayModifierEvaluatedData(UDLAttributeSet::GetIncomingDamageAttribute(), EGameplayModOp::Additive, Raw));
	}
}
