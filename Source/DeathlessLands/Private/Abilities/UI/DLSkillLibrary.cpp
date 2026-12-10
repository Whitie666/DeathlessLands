#include "Abilities/UI/DLSkillLibrary.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"

#define LOCTEXT_NAMESPACE "DLSkillsUI"

namespace
{
	FText Num1(float V) { FNumberFormattingOptions O; O.MaximumFractionalDigits = 1; O.MinimumFractionalDigits = 0; return FText::AsNumber(V, &O); }
	FText Pct(float V) { return FText::Format(LOCTEXT("PctW", "{0}% weapon"), Num1(V)); }
	FText Metres(float Cm) { return FText::Format(LOCTEXT("M", "{0} m"), Num1(Cm / 100.f)); }
	FText Secs(float S) { return FText::Format(LOCTEXT("S", "{0} s"), Num1(S)); }
	FText Count(int32 N) { return FText::AsNumber(N); }

	/** Compares two resolved params and emits only the rows that matter for this skill. */
	TArray<FDLSkillValueRow> Compare(const FDLSkillParams& A, const FDLSkillParams& B, bool bAlwaysCore)
	{
		TArray<FDLSkillValueRow> Rows;
		auto Add = [&Rows, bAlwaysCore](FText Label, float VA, float VB, FText TA, FText TB, bool bHigherIsBetter, bool bRelevant)
		{
			const bool bChanged = !FMath::IsNearlyEqual(VA, VB, 0.01f);
			if (!bChanged && !(bAlwaysCore && bRelevant)) { return; }
			FDLSkillValueRow& R = Rows.AddDefaulted_GetRef();
			R.Label = Label; R.Base = TA; R.Current = TB;
			R.Direction = !bChanged ? 0 : ((VB > VA) == bHigherIsBetter ? 1 : -1);
		};
		const bool bDamage = A.WeaponDamagePct > 0.f;
		Add(LOCTEXT("Dmg", "Damage"), A.WeaponDamagePct, B.WeaponDamagePct, Pct(A.WeaponDamagePct), Pct(B.WeaponDamagePct), true, bDamage);
		Add(LOCTEXT("Area", "Area"), A.RadiusCm, B.RadiusCm, Metres(A.RadiusCm), Metres(B.RadiusCm), true, A.RadiusCm > 0.f);
		Add(LOCTEXT("Range", "Range"), A.RangeCm, B.RangeCm, Metres(A.RangeCm), Metres(B.RangeCm), true, A.RangeCm > 0.f);
		Add(LOCTEXT("Proj", "Projectiles"), A.ProjectileCount, B.ProjectileCount, Count(A.ProjectileCount), Count(B.ProjectileCount), true, A.ProjectileCount > 1);
		Add(LOCTEXT("Pierce", "Pierce"), A.Pierce, B.Pierce, Count(A.Pierce), Count(B.Pierce), true, false);
		Add(LOCTEXT("Chain", "Chain"), A.Chain, B.Chain, Count(A.Chain), Count(B.Chain), true, false);
		Add(LOCTEXT("Split", "Split"), A.Split, B.Split, Count(A.Split), Count(B.Split), true, false);
		Add(LOCTEXT("Dur", "Duration"), A.DurationSec, B.DurationSec, Secs(A.DurationSec), Secs(B.DurationSec), true, A.DurationSec > 0.f);
		Add(LOCTEXT("Ticks", "Hits"), A.Ticks, B.Ticks, Count(A.Ticks), Count(B.Ticks), true, A.Ticks > 1);
		Add(LOCTEXT("Charges", "Charges"), A.MaxCharges, B.MaxCharges, Count(A.MaxCharges), Count(B.MaxCharges), true, A.MaxCharges > 1);
		Add(LOCTEXT("Cast", "Cast time"), A.CastTimeSec, B.CastTimeSec, Secs(A.CastTimeSec), Secs(B.CastTimeSec), false, A.CastTimeSec > 0.f);
		Add(LOCTEXT("Mana", "Mana cost"), A.ManaCost, B.ManaCost, Num1(A.ManaCost), Num1(B.ManaCost), false, true);
		Add(LOCTEXT("CD", "Cooldown"), A.CooldownSec, B.CooldownSec, Secs(A.CooldownSec), Secs(B.CooldownSec), false, true);

		// Statuses (burn, freeze ...) and card extras: only shown when present.
		TSet<FName> StatusKeys;
		for (const auto& It : A.Statuses) { StatusKeys.Add(It.Key); }
		for (const auto& It : B.Statuses) { StatusKeys.Add(It.Key); }
		for (const FName& S : StatusKeys)
		{
			const float CA = A.Statuses.FindRef(S), CB = B.Statuses.FindRef(S);
			Add(FText::FromName(S), CA, CB, CA > 0.f ? FText::Format(LOCTEXT("Ch", "{0}%"), Num1(CA)) : FText::FromString(TEXT("-")),
				FText::Format(LOCTEXT("Ch2", "{0}%"), Num1(CB)), true, CA > 0.f);
		}
		const UEnum* StatEnum = StaticEnum<EDLSkillStat>();
		TSet<EDLSkillStat> Extras;
		for (const auto& It : A.Extra) { Extras.Add(It.Key); }
		for (const auto& It : B.Extra) { Extras.Add(It.Key); }
		for (EDLSkillStat S : Extras)
		{
			const float VA = A.GetExtra(S), VB = B.GetExtra(S);
			const bool bLowerBetter = S == EDLSkillStat::DamageTakenWhileCasting;
			const FText Label = StatEnum->GetDisplayNameTextByValue(int64(S));
			const FText TB = UDLSkillDataSubsystem::IsCountStat(S) ? Count(FMath::FloorToInt(VB)) : FText::Format(LOCTEXT("PlusPct", "+{0}%"), Num1(VB));
			const FText TA = FMath::IsNearlyZero(VA) ? FText::FromString(TEXT("-")) :
				(UDLSkillDataSubsystem::IsCountStat(S) ? Count(FMath::FloorToInt(VA)) : FText::Format(LOCTEXT("PlusPctA", "+{0}%"), Num1(VA)));
			Add(Label, VA, VB, TA, TB, !bLowerBetter, false);
		}
		return Rows;
	}
}

TArray<FDLSkillValueRow> UDLSkillLibrary::GetSkillPreviewValues(UDLSkillComponent* Skills, FName Skill)
{
	if (!Skills) { return {}; }
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(Skills);
	if (!Data) { return {}; }
	// Base = tuning row alone (no picks, no ASC = no gems/gear).
	const FDLSkillParams Base = Data->ResolveParams(Skill, TArray<FDLCardPick>(), nullptr);
	return Compare(Base, Skills->GetResolvedParams(Skill), true);
}

TArray<FDLSkillValueRow> UDLSkillLibrary::GetCardDeltaValues(UDLSkillComponent* Skills, FName Skill, const FDLCardOffer& Offer)
{
	if (!Skills || Skill.IsNone()) { return {}; }
	return Compare(Skills->GetResolvedParams(Skill), Skills->PreviewWithCard(Skill, Offer), false);
}

FText UDLSkillLibrary::GetQualityName(EDLCardQuality Q)
{
	return StaticEnum<EDLCardQuality>()->GetDisplayNameTextByValue(int64(Q));
}

FDLCardView UDLSkillLibrary::MakeOfferView(const UObject* WorldContext, const FDLCardOffer& Offer, FName Skill)
{
	FDLCardView V;
	V.CardRow = Offer.CardRow;
	V.Table = Offer.Table;
	V.Quality = Offer.Quality;
	V.OwnedStacks = Offer.OwnedStacks;
	V.bCursed = Offer.bCursed || Offer.Table == 2 || Offer.Quality == EDLCardQuality::Cursed;
	V.Skill = V.bCursed ? NAME_None : Skill; // a curse is hero-wide
	V.QualityName = GetQualityName(Offer.Quality);
	if (const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(WorldContext))
	{
		V.Name = Data->GetCardName(Offer.CardRow, Offer.Table);
		V.Body = Data->FormatCardText(Offer.CardRow, Offer.Table, Offer.Quality);
		V.QualityColour = Data->GetQualityColour(Offer.Quality);
		V.SkillName = V.bCursed ? LOCTEXT("CursedWholeHero", "Cursed - whole hero")
			: Skill.IsNone() ? LOCTEXT("General", "General") : Data->GetSkillDisplayName(Skill);
	}
	return V;
}

FDLCardView UDLSkillLibrary::MakePickView(const UObject* WorldContext, const FDLCardPick& Pick)
{
	// Which table: try them in the same order ResolveParams / RebuildCardAttributes do.
	FDLCardOffer O;
	O.CardRow = Pick.CardRow;
	O.Quality = Pick.Quality;
	if (const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(WorldContext))
	{
		O.Table = Data->GetSkillCard(Pick.CardRow) ? 0 : Data->GetUltimateUpgrade(Pick.CardRow) ? 3 : Data->GetGeneralCard(Pick.CardRow) ? 1 : 2;
	}
	FDLCardView V = MakeOfferView(WorldContext, O, Pick.Skill);
	V.PickedLevel = Pick.Level;
	V.bRerolled = Pick.bRerolled;
	V.OwnedStacks = Pick.StackIndex;
	return V;
}

TArray<FDLCardView> UDLSkillLibrary::GetCardHistory(UDLSkillComponent* Skills)
{
	TArray<FDLCardView> Out;
	if (!Skills) { return Out; }
	for (const FDLCardPick& P : Skills->GetPicks()) { Out.Add(MakePickView(Skills, P)); }
	return Out;
}

FText UDLSkillLibrary::GetElementBadge(UDLSkillComponent* Skills, FName Skill)
{
	const UDLSkillDataSubsystem* Data = Skills ? UDLSkillDataSubsystem::Get(Skills) : nullptr;
	const FDLSkillTuningRow* T = Data ? Data->GetTuning(Skill) : nullptr;
	if (!T) { return FText::GetEmpty(); }
	const FName Now = Skills->GetResolvedParams(Skill).Element;
	if (Now == T->Element) { return FText::GetEmpty(); }
	return FText::Format(LOCTEXT("ElemBadge", "ELEMENT: {0} (was {1})"), FText::FromString(Now.ToString().ToUpper()), FText::FromName(T->Element));
}

int32 UDLSkillLibrary::GetNextDraftLevel(UDLSkillComponent* Skills, int32 CurrentLevel)
{
	if (!Skills) { return 0; }
	const TArray<FDLLevelReward> Pending = Skills->GetPendingRewards();
	if (Pending.Num() > 0) { return Pending[0].Level; } // stored, ready to open now
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(Skills);
	for (int32 L = CurrentLevel + 1; Data && L <= CurrentLevel + 10; ++L)
	{
		for (const FDLLevelReward& R : Data->GetRewardsForLevel(L))
		{
			if (R.Event == EDLLevelEvent::CardDraft || R.Event == EDLLevelEvent::SkillUnlock) { return L; }
		}
	}
	return 0;
}

void UDLSkillLibrary::GetHoloPreset(EDLCardQuality Q, float& Foil, float& Sparkle, float& Rainbow)
{
	switch (Q)
	{
	case EDLCardQuality::Magic:     Foil = 0.25f; Sparkle = 0.0f; Rainbow = 0.0f; break;
	case EDLCardQuality::Rare:      Foil = 0.40f; Sparkle = 0.2f; Rainbow = 0.0f; break;
	case EDLCardQuality::Epic:      Foil = 0.60f; Sparkle = 0.4f; Rainbow = 0.3f; break;
	case EDLCardQuality::Heroic:    Foil = 0.75f; Sparkle = 0.6f; Rainbow = 0.5f; break;
	case EDLCardQuality::Legendary: Foil = 1.00f; Sparkle = 1.0f; Rainbow = 1.0f; break;
	case EDLCardQuality::Cursed:    Foil = 0.70f; Sparkle = 0.3f; Rainbow = -1.f; break; // negative = sickly teal shift
	default:                        Foil = Sparkle = Rainbow = 0.f; break;
	}
}

#undef LOCTEXT_NAMESPACE
