#include "RedUltimates/DLRedUltimateEffect.h"
#include "Abilities/DLAttributeSet.h"
#include "AbilitySystemComponent.h"

namespace DLRedUltEffectPrivate
{
	const TArray<FName>& AdditiveNames()
	{
		static const TArray<FName> N = { TEXT("AttackSpeedPct"), TEXT("MoveSpeed"), TEXT("MagicFind"), TEXT("Defense"), TEXT("DamageReduction"),
			TEXT("CooldownRecovery"), TEXT("Stealth"), TEXT("PhysicalDamagePct"), TEXT("SpellDamagePct"), TEXT("Tenacity") };
		return N;
	}
	const TArray<FName>& PctNames()
	{
		static const TArray<FName> N = { TEXT("Life") };
		return N;
	}
	FGameplayAttribute FindAttr(FName Name)
	{
		for (TFieldIterator<FProperty> It(UDLAttributeSet::StaticClass()); It; ++It)
		{
			if (It->GetFName() == Name) { return FGameplayAttribute(*It); }
		}
		return FGameplayAttribute();
	}
	FName AddName(FName Attr) { return FName(*(TEXT("RedUlt.") + Attr.ToString())); }
	FName PctName(FName Attr) { return FName(*(TEXT("RedUlt.Pct.") + Attr.ToString())); }
	const FName DurationName(TEXT("RedUlt.Duration"));

	FGameplayModifierInfo MakeMod(const FGameplayAttribute& A, EGameplayModOp::Type Op, FName DataName)
	{
		FGameplayModifierInfo M;
		M.Attribute = A;
		M.ModifierOp = Op;
		FSetByCallerFloat SBC;
		SBC.DataName = DataName;
		M.ModifierMagnitude = FGameplayEffectModifierMagnitude(SBC);
		return M;
	}
}

UDLGE_RedUltAttr::UDLGE_RedUltAttr()
{
	using namespace DLRedUltEffectPrivate;
	DurationPolicy = EGameplayEffectDurationType::HasDuration;
	FSetByCallerFloat Dur;
	Dur.DataName = DurationName;
	DurationMagnitude = FGameplayEffectModifierMagnitude(Dur);
	for (const FName& N : AdditiveNames())
	{
		const FGameplayAttribute A = FindAttr(N);
		if (A.IsValid()) { Modifiers.Add(MakeMod(A, EGameplayModOp::Additive, AddName(N))); }
	}
	for (const FName& N : PctNames())
	{
		const FGameplayAttribute A = FindAttr(N);
		if (A.IsValid()) { Modifiers.Add(MakeMod(A, EGameplayModOp::MultiplyAdditive, PctName(N))); }
	}
}

bool UDLGE_RedUltAttr::IsSupported(FName Attribute, bool bPct)
{
	using namespace DLRedUltEffectPrivate;
	return bPct ? PctNames().Contains(Attribute) : AdditiveNames().Contains(Attribute);
}

void UDLGE_RedUltAttr::Apply(UAbilitySystemComponent* Source, UAbilitySystemComponent* Target, FName Attribute, float Value, float Seconds, bool bPct)
{
	using namespace DLRedUltEffectPrivate;
	if (!Source || !Target || Seconds <= 0.f || Value == 0.f || !IsSupported(Attribute, bPct)) { return; }
	FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(UDLGE_RedUltAttr::StaticClass(), 1.f, Source->MakeEffectContext());
	if (!Spec.IsValid()) { return; }
	// Every SetByCaller name must be set (a missing one logs and reads 0, which would zero a MultiplyAdditive stat).
	for (const FName& N : AdditiveNames()) { Spec.Data->SetSetByCallerMagnitude(AddName(N), (!bPct && N == Attribute) ? Value : 0.f); }
	// MultiplyAdditive has bias 1 (same rule as UDLGE_CardAttributes::FillSpec): 1 = unchanged, 1.1 = +10%.
	for (const FName& N : PctNames()) { Spec.Data->SetSetByCallerMagnitude(PctName(N), (bPct && N == Attribute) ? 1.f + Value / 100.f : 1.f); }
	Spec.Data->SetSetByCallerMagnitude(DurationName, Seconds);
	Spec.Data->SetDuration(Seconds, true);
	Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), Target);
}
