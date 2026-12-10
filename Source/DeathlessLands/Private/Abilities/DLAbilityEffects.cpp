#include "Abilities/DLAbilityEffects.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLDamageExecution.h"
#include "UObject/UnrealType.h"

namespace
{
	FGameplayModifierInfo SBC(const FGameplayAttribute& Attr, EGameplayModOp::Type Op, const FGameplayTag& Tag)
	{
		FGameplayModifierInfo M;
		M.Attribute = Attr;
		M.ModifierOp = Op;
		FSetByCallerFloat S;
		S.DataTag = Tag;
		M.ModifierMagnitude = FGameplayEffectModifierMagnitude(S);
		return M;
	}

	FGameplayModifierInfo SBCName(const FGameplayAttribute& Attr, EGameplayModOp::Type Op, FName DataName)
	{
		FGameplayModifierInfo M;
		M.Attribute = Attr;
		M.ModifierOp = Op;
		FSetByCallerFloat S;
		S.DataName = DataName; // DataTag left empty: GAS falls back to the name lookup
		M.ModifierMagnitude = FGameplayEffectModifierMagnitude(S);
		return M;
	}

	FGameplayModifierInfo MMC(const FGameplayAttribute& Attr, EGameplayModOp::Type Op, TSubclassOf<UGameplayModMagnitudeCalculation> Calc)
	{
		FGameplayModifierInfo M;
		M.Attribute = Attr;
		M.ModifierOp = Op;
		FCustomCalculationBasedFloat C;
		C.CalculationClassMagnitude = Calc;
		M.ModifierMagnitude = FGameplayEffectModifierMagnitude(C);
		return M;
	}

	void HasDuration(UGameplayEffect* GE)
	{
		GE->DurationPolicy = EGameplayEffectDurationType::HasDuration;
		GE->DurationMagnitude = FGameplayEffectModifierMagnitude(FScalableFloat(1.f)); // C++ always calls SetDuration on the spec
	}

	/** Every FGameplayAttributeData on UDLAttributeSet except current values and meta attributes. */
	TArray<FGameplayAttribute> CardAttributes()
	{
		static const TSet<FName> Skip = { TEXT("Health"), TEXT("ManaCurrent"), TEXT("Shield"), TEXT("Level"),
			TEXT("IncomingDamage"), TEXT("IncomingHeal"), TEXT("IncomingShield"), TEXT("IncomingCrit") };
		TArray<FGameplayAttribute> Out;
		for (TFieldIterator<FStructProperty> It(UDLAttributeSet::StaticClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			if (It->Struct == FGameplayAttributeData::StaticStruct() && !Skip.Contains(It->GetFName())) { Out.Add(FGameplayAttribute(*It)); }
		}
		return Out;
	}
}

float UDLMMC_NegMagnitude::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	return -Spec.GetSetByCallerMagnitude(DLAbilityTags::Data_Magnitude, false, 0.f);
}

float UDLMMC_NegStatusFraction::CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const
{
	// MultiplyAdditive has bias 1: 15% Sunder -> 0.85 (x0.85 Defense); 3 stacks -> 1 + 3 * (0.85 - 1) = 0.55.
	return 1.f - Spec.GetSetByCallerMagnitude(DLAbilityTags::Data_Status_Magnitude, false, 0.f) / 100.f;
}

UDLGE_SkillDamage::UDLGE_SkillDamage()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	FGameplayEffectExecutionDefinition E;
	E.CalculationClass = UDLDamageExecution::StaticClass();
	Executions.Add(E);
}

UDLGE_SkillCost::UDLGE_SkillCost()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	Modifiers.Add(SBC(UDLAttributeSet::GetManaCurrentAttribute(), EGameplayModOp::Additive, DLAbilityTags::Data_Cost));
}

UDLGE_Heal::UDLGE_Heal()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	Modifiers.Add(SBC(UDLAttributeSet::GetIncomingHealAttribute(), EGameplayModOp::Additive, DLAbilityTags::Data_Heal));
}

UDLGE_Shield::UDLGE_Shield()
{
	DurationPolicy = EGameplayEffectDurationType::Instant;
	Modifiers.Add(SBC(UDLAttributeSet::GetIncomingShieldAttribute(), EGameplayModOp::Additive, DLAbilityTags::Data_Shield));
}

UDLGE_Drafting::UDLGE_Drafting()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
}

const TArray<FName>& UDLGE_CardAttributes::GetAllDataNames()
{
	static TArray<FName> Names;
	if (Names.Num() == 0)
	{
		for (const FGameplayAttribute& A : CardAttributes())
		{
			Names.Add(FName(*(TEXT("Data.Attr.") + A.GetName())));
			Names.Add(FName(*(TEXT("Data.AttrPct.") + A.GetName())));
		}
	}
	return Names;
}

void UDLGE_CardAttributes::FillSpec(FGameplayEffectSpec& Spec, const TMap<FName, float>& Sum)
{
	static const FString PctPrefix = TEXT("Data.AttrPct.");
	// Defaults: +0 for Additive, x1 for MultiplyAdditive (GAS sums (magnitude - 1) for that op).
	for (const FName& N : GetAllDataNames()) { Spec.SetSetByCallerMagnitude(N, N.ToString().StartsWith(PctPrefix) ? 1.f : 0.f); }
	for (const TPair<FName, float>& It : Sum)
	{
		const bool bPct = It.Key.ToString().StartsWith(PctPrefix);
		Spec.SetSetByCallerMagnitude(It.Key, bPct ? 1.f + It.Value : It.Value);
	}
}

UDLGE_CardAttributes::UDLGE_CardAttributes()
{
	DurationPolicy = EGameplayEffectDurationType::Infinite;
	for (const FGameplayAttribute& A : CardAttributes())
	{
		Modifiers.Add(SBCName(A, EGameplayModOp::Additive, FName(*(TEXT("Data.Attr.") + A.GetName()))));
		Modifiers.Add(SBCName(A, EGameplayModOp::MultiplyAdditive, FName(*(TEXT("Data.AttrPct.") + A.GetName()))));
	}
}

UDLGE_SkillBuff::UDLGE_SkillBuff()
{
	HasDuration(this);
	Modifiers.Add(SBC(UDLAttributeSet::GetPhysicalDamagePctAttribute(), EGameplayModOp::Additive, DLAbilityTags::Data_Magnitude));
	Modifiers.Add(SBC(UDLAttributeSet::GetSpellDamagePctAttribute(), EGameplayModOp::Additive, DLAbilityTags::Data_Magnitude));
}

#define DL_AFTERCAST(Class, Attr) Class::Class() { HasDuration(this); Modifiers.Add(SBC(UDLAttributeSet::Get##Attr##Attribute(), EGameplayModOp::Additive, DLAbilityTags::Data_Magnitude)); }
DL_AFTERCAST(UDLGE_AfterCast_AttackSpeed, AttackSpeedPct)
DL_AFTERCAST(UDLGE_AfterCast_MoveSpeed, MoveSpeed)
DL_AFTERCAST(UDLGE_AfterCast_Crit, CritChance)
DL_AFTERCAST(UDLGE_AfterCast_Tenacity, Tenacity)
DL_AFTERCAST(UDLGE_AfterCast_DamageReduction, DamageReduction)
DL_AFTERCAST(UDLGE_AfterCast_Lifesteal, Lifesteal)
#undef DL_AFTERCAST

UDLGE_AfterCast_DamageTaken::UDLGE_AfterCast_DamageTaken()
{
	HasDuration(this);
	Modifiers.Add(MMC(UDLAttributeSet::GetDamageReductionAttribute(), EGameplayModOp::Additive, UDLMMC_NegMagnitude::StaticClass()));
}

UDLGE_Status_Tag::UDLGE_Status_Tag() { HasDuration(this); }

UDLGE_Status_DoT::UDLGE_Status_DoT()
{
	HasDuration(this);
	Period = FScalableFloat(1.f);
	bExecutePeriodicEffectOnApplication = false;
	FGameplayEffectExecutionDefinition E;
	E.CalculationClass = UDLDamageExecution::StaticClass();
	Executions.Add(E);
}

void UDLGE_Status_DoT::SetupStacks(int32 Limit)
{
	// UE 5.5+ marks these as deprecated-direct-access; if the compiler complains use SetStackingType / the setters
	// your engine version offers (README "Likely compile fixes").
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	StackingType = EGameplayEffectStackingType::AggregateByTarget;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	StackLimitCount = Limit;
	StackDurationRefreshPolicy = EGameplayEffectStackingDurationPolicy::RefreshOnSuccessfulApplication;
	StackPeriodResetPolicy = EGameplayEffectStackingPeriodPolicy::NeverReset;
	StackExpirationPolicy = EGameplayEffectStackingExpirationPolicy::ClearEntireStack;
}

UDLGE_Status_DoTStack5::UDLGE_Status_DoTStack5() { SetupStacks(5); }
UDLGE_Status_DoTStack10::UDLGE_Status_DoTStack10() { SetupStacks(10); }

UDLGE_Status_Slow::UDLGE_Status_Slow()
{
	HasDuration(this);
	Modifiers.Add(SBC(UDLAttributeSet::GetMoveSpeedAttribute(), EGameplayModOp::Additive, DLAbilityTags::Data_Magnitude));
	Modifiers.Add(SBC(UDLAttributeSet::GetAttackSpeedPctAttribute(), EGameplayModOp::Additive, DLAbilityTags::Data_Magnitude));
}

UDLGE_Status_Sunder::UDLGE_Status_Sunder()
{
	HasDuration(this);
	Modifiers.Add(MMC(UDLAttributeSet::GetDefenseAttribute(), EGameplayModOp::MultiplyAdditive, UDLMMC_NegStatusFraction::StaticClass()));
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	StackingType = EGameplayEffectStackingType::AggregateByTarget;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	StackLimitCount = 3;
}
