// DeathlessLands - see header.
#include "Traversal/DLTraversalEffects.h"

#include "Traversal/DLTraversalTypes.h"
#include "Traversal/DLTraversalSettings.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLDamageExecution.h"
#include "Engine/DataTable.h"

namespace DLTraversalEffectTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Damage_Source_Pet, "Damage.Source.Pet", "Damage dealt by a pet or mount trait (DPS meter)");
}

// File-local helpers: unique names (unity build).
namespace DLTraversalEffectsPrivate
{
	FGameplayModifierInfo TraversalEffectsMMCMod(const FGameplayAttribute& Attr, EGameplayModOp::Type Op, TSubclassOf<UGameplayModMagnitudeCalculation> Calc)
	{
		FGameplayModifierInfo M;
		M.Attribute = Attr;
		M.ModifierOp = Op;
		FCustomCalculationBasedFloat C;
		C.CalculationClassMagnitude = Calc;
		M.ModifierMagnitude = FGameplayEffectModifierMagnitude(C);
		return M;
	}

	/** Duration read from SetByCaller DataTag (the C++ call sites also call SetDuration on the spec). */
	void TraversalEffectsSetByCallerDuration(UGameplayEffect* GE, const FGameplayTag& DataTag)
	{
		GE->DurationPolicy = EGameplayEffectDurationType::HasDuration;
		FSetByCallerFloat S;
		S.DataTag = DataTag;
		GE->DurationMagnitude = FGameplayEffectModifierMagnitude(S);
	}
}

// ============================================================================ MMCs

UDLMMC_TraversalBase::UDLMMC_TraversalBase()
{
	LifeDef = FGameplayEffectAttributeCaptureDefinition(UDLAttributeSet::GetLifeAttribute(), EGameplayEffectAttributeCaptureSource::Target, false);
	RelevantAttributesToCapture.Add(LifeDef);
}

float UDLMMC_TraversalBase::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	// No DataTag: a constant (Scale), e.g. the core-systems exposure tick.
	float Value = DataTag.IsValid() ? Spec.GetSetByCallerMagnitude(DataTag, false, 0.f) * Scale : Scale;
	if (bTimesTargetLife)
	{
		FAggregatorEvaluateParameters Eval;
		Eval.SourceTags = Spec.CapturedSourceTags.GetAggregatedTags();
		Eval.TargetTags = Spec.CapturedTargetTags.GetAggregatedTags();
		float Life = 0.f;
		GetCapturedAttributeMagnitude(LifeDef, Spec, Eval, Life);
		Value *= FMath::Max(0.f, Life);
	}
	return Value;
}

UDLMMC_TraversalFallDamage::UDLMMC_TraversalFallDamage()
{
	DataTag = DLTraversalTags::Data_FallDamagePct;
	Scale = -1.f;
	bTimesTargetLife = true;
}

UDLMMC_TraversalLightning::UDLMMC_TraversalLightning()
{
	DataTag = DLTraversalTags::Data_LightningPct;
	Scale = -1.f;
	bTimesTargetLife = true;
}

UDLMMC_TraversalPetHeal::UDLMMC_TraversalPetHeal()
{
	DataTag = DLTraversalTags::Data_PetHealPct;
	Scale = 1.f;
	bTimesTargetLife = true;
}

UDLMMC_TraversalPetMark::UDLMMC_TraversalPetMark()
{
	DataTag = DLTraversalTags::Data_PetMarkPct;
	Scale = -100.f;   // 0.08 -> DamageReduction -8 (takes 8% more damage)
}

UDLMMC_TraversalPetTrait::UDLMMC_TraversalPetTrait()
{
	DataTag = DLTraversalTags::Data_PetTraitMagnitude;
	Scale = 100.f;    // 0.1 -> +10 points
}

float UDLMMC_TraversalGlidingAttackSpeed::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	float Mult = 0.5f;
	const UDLTraversalSettings* S = UDLTraversalSettings::Get();
	if (const UDataTable* T = S->GliderFlightTable.LoadSynchronous())
	{
		if (const FDLGliderFlightRow* R = T->FindRow<FDLGliderFlightRow>(S->GliderFlightRow, TEXT("GlidingAttackSpeed"), false))
		{
			Mult = R->RangedAttackSpeedMult;
		}
	}
	return (FMath::Clamp(Mult, 0.05f, 2.f) - 1.f) * 100.f;
}

// ============================================================================ Effects

UDLGE_TraversalFallDamage::UDLGE_TraversalFallDamage()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	// Direct Health modifier: no damage exec, so armor, resistances and Shield are ignored (README). The attribute set
	// downs / kills on Health <= 0 from a negative Health modifier (UDLAttributeSet::PostGameplayEffectExecute).
	Modifiers.Add(DLTraversalEffectsPrivate::TraversalEffectsMMCMod(UDLAttributeSet::GetHealthAttribute(), EGameplayModOp::Additive, UDLMMC_TraversalFallDamage::StaticClass()));
}

UDLGE_TraversalFallStagger::UDLGE_TraversalFallStagger()
{
	DLTraversalEffectsPrivate::TraversalEffectsSetByCallerDuration(this, DLTraversalTags::Data_Seconds);
}

UDLGE_TraversalFallCripple::UDLGE_TraversalFallCripple()
{
	DLTraversalEffectsPrivate::TraversalEffectsSetByCallerDuration(this, DLTraversalTags::Data_Seconds);
}

UDLGE_TraversalGliding::UDLGE_TraversalGliding()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	Modifiers.Add(DLTraversalEffectsPrivate::TraversalEffectsMMCMod(UDLAttributeSet::GetAttackSpeedPctAttribute(), EGameplayModOp::Additive, UDLMMC_TraversalGlidingAttackSpeed::StaticClass()));
}

UDLGE_TraversalLightning::UDLGE_TraversalLightning()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	Modifiers.Add(DLTraversalEffectsPrivate::TraversalEffectsMMCMod(UDLAttributeSet::GetHealthAttribute(), EGameplayModOp::Additive, UDLMMC_TraversalLightning::StaticClass()));
}

UDLGE_TraversalPetDamage::UDLGE_TraversalPetDamage()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayEffectExecutionDefinition E;
	E.CalculationClass = UDLDamageExecution::StaticClass();
	Executions.Add(E);
}

UDLGE_TraversalPetHeal::UDLGE_TraversalPetHeal()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	Modifiers.Add(DLTraversalEffectsPrivate::TraversalEffectsMMCMod(UDLAttributeSet::GetIncomingHealAttribute(), EGameplayModOp::Additive, UDLMMC_TraversalPetHeal::StaticClass()));
}

UDLGE_TraversalPetMark::UDLGE_TraversalPetMark()
{
	DLTraversalEffectsPrivate::TraversalEffectsSetByCallerDuration(this, DLTraversalTags::Data_Duration);
	Modifiers.Add(DLTraversalEffectsPrivate::TraversalEffectsMMCMod(UDLAttributeSet::GetDamageReductionAttribute(), EGameplayModOp::Additive, UDLMMC_TraversalPetMark::StaticClass()));
}

UDLGE_TraversalPetGuardian::UDLGE_TraversalPetGuardian()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	Modifiers.Add(DLTraversalEffectsPrivate::TraversalEffectsMMCMod(UDLAttributeSet::GetDamageReductionAttribute(), EGameplayModOp::Additive, UDLMMC_TraversalPetTrait::StaticClass()));
}

UDLGE_TraversalPetScavenger::UDLGE_TraversalPetScavenger()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	Modifiers.Add(DLTraversalEffectsPrivate::TraversalEffectsMMCMod(UDLAttributeSet::GetGoldFindAttribute(), EGameplayModOp::Additive, UDLMMC_TraversalPetTrait::StaticClass()));
	Modifiers.Add(DLTraversalEffectsPrivate::TraversalEffectsMMCMod(UDLAttributeSet::GetMaterialFindAttribute(), EGameplayModOp::Additive, UDLMMC_TraversalPetTrait::StaticClass()));
}

TSubclassOf<UGameplayEffect> FDLTraversalEffects::NativePassiveForTrait(FName TraitId)
{
	static const FName GuardianId(TEXT("PT_Guardian"));
	static const FName ScavengerId(TEXT("PT_Scavenger"));
	if (TraitId == GuardianId) { return UDLGE_TraversalPetGuardian::StaticClass(); }
	if (TraitId == ScavengerId) { return UDLGE_TraversalPetScavenger::StaticClass(); }
	return nullptr;
}
