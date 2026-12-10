#include "RedUltimates/DLRedUltimateLibrary.h"
#include "RedUltimates/DLRedUltimateComponent.h"
#include "RedUltimates/DLRedUltimateRuntime.h"
#include "RedUltimates/DLRedUltimateSettings.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Data/DLDataRows.h"
#include "Engine/DataTable.h"
#include "Quests/DLQuestComponent.h"

const TArray<int32>& UDLRedUltimateLibrary::OmenLevels()
{
	static const TArray<int32> L = { 24, 29, 34, 39, 44, 49 };
	return L;
}

bool UDLRedUltimateLibrary::IsRedUltimateSkill(FName Skill)
{
	return FDLRedUltRuntime::IsRedUltimate(Skill);
}

FText UDLRedUltimateLibrary::GetEffectText(FName Row)
{
	const FDLRedUltEffectRow* R = FDLRedUltRuntime::FindEffect(Row);
	return R ? FText::FromString(R->Note) : FText::GetEmpty();
}

FLinearColor UDLRedUltimateLibrary::GetRedUltimateColor()
{
	return UDLRedUltimateSettings::Get()->RedUltimateColor;
}

FText UDLRedUltimateLibrary::GetRowDisplayName(const UObject* WorldContext, FName Row)
{
	const UDLSkillDataSubsystem* Data = WorldContext ? UDLSkillDataSubsystem::Get(WorldContext) : nullptr;
	if (Data)
	{
		if (const FDLSkillTuningRow* T = Data->GetTuning(Row); T && !T->DisplayName.IsEmpty()) { return T->DisplayName; }
		if (const FDLUltimateUpgradeRow* U = Data->GetUltimateUpgrade(Row); U && !U->DisplayName.IsEmpty()) { return U->DisplayName; }
	}
	const UDLRedUltimateSettings* S = UDLRedUltimateSettings::Get();
	if (const UDataTable* Up = S->RedUltimateUpgradesTable.LoadSynchronous())
	{
		if (const FDLRedUltimateUpgradesRow* R = Up->FindRow<FDLRedUltimateUpgradesRow>(Row, TEXT("DLRedUlt"), false)) { return FText::FromString(R->UpgradeName); }
	}
	if (const UDataTable* Ul = S->RedUltimatesTable.LoadSynchronous())
	{
		if (const FDLRedUltimatesRow* R = Ul->FindRow<FDLRedUltimatesRow>(Row, TEXT("DLRedUlt"), false)) { return FText::FromString(R->UltimateName); }
	}
	FString N = Row.ToString();
	N.RemoveFromStart(TEXT("ULT_"));
	N.RemoveFromStart(TEXT("UPG_"));
	return FText::FromString(N.Replace(TEXT("_"), TEXT(" ")));
}

FText UDLRedUltimateLibrary::GetRowDescription(const UObject* WorldContext, FName Row)
{
	const UDLSkillDataSubsystem* Data = WorldContext ? UDLSkillDataSubsystem::Get(WorldContext) : nullptr;
	if (Data)
	{
		if (const FDLUltimateUpgradeRow* U = Data->GetUltimateUpgrade(Row); U && !U->Description.IsEmpty()) { return U->Description; }
	}
	const UDLRedUltimateSettings* S = UDLRedUltimateSettings::Get();
	if (const UDataTable* Ul = S->RedUltimatesTable.LoadSynchronous())
	{
		if (const FDLRedUltimatesRow* R = Ul->FindRow<FDLRedUltimatesRow>(Row, TEXT("DLRedUlt"), false); R && !R->Description.IsEmpty()) { return FText::FromString(R->Description); }
	}
	if (const UDataTable* Up = S->RedUltimateUpgradesTable.LoadSynchronous())
	{
		if (const FDLRedUltimateUpgradesRow* R = Up->FindRow<FDLRedUltimateUpgradesRow>(Row, TEXT("DLRedUlt"), false); R && !R->Effect.IsEmpty()) { return FText::FromString(R->Effect); }
	}
	return GetEffectText(Row);
}

FDLRedUltimateView UDLRedUltimateLibrary::GetRedUltimateView(const AActor* Hero)
{
	FDLRedUltimateView V;
	const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(Hero);
	const UDLRedUltimateComponent* Comp = UDLRedUltimateComponent::FindFor(Hero);
	const UDLQuestComponent* Quests = UDLQuestComponent::FindFor(Hero);
	const UObject* Ctx = Skills ? static_cast<const UObject*>(Skills) : Hero;
	const FName Ult = Skills ? Skills->GetSkillInSlot(UDLSkillComponent::UltimateInput) : NAME_None;

	if (FDLRedUltRuntime::IsRedUltimate(Ult))
	{
		V.bHasUltimate = true;
		V.Skill = Ult;
		V.DisplayName = GetRowDisplayName(Ctx, Ult);
		V.Description = GetRowDescription(Ctx, Ult);
		V.SignatureText = GetEffectText(Ult);
		V.ThemeKey = FDLRedUltRuntime::ThemeKeyOf(Ult);
		const FName Boss = FDLRedUltRuntime::GetBossForTheme(V.ThemeKey);
		V.BossName = Boss.IsNone() ? FText::GetEmpty() : FDLRedUltRuntime::GetBossName(Boss);
		V.Meter = Skills->GetUltimateCharge();
		for (const FDLCardPick& P : Skills->GetPicks())
		{
			if (P.Skill != Ult || !P.CardRow.ToString().StartsWith(TEXT("UPG_")) || V.Upgrades.Contains(P.CardRow)) { continue; }
			V.Upgrades.Add(P.CardRow);
			V.UpgradeNames.Add(GetRowDisplayName(Ctx, P.CardRow));
			FText Desc = GetRowDescription(Ctx, P.CardRow);
			const FText Note = GetEffectText(P.CardRow);
			if (!Note.IsEmpty() && !Note.EqualTo(Desc)) { Desc = FText::Format(NSLOCTEXT("DLRedUlt", "DescAndNote", "{0}\n{1}"), Desc, Note); }
			V.UpgradeTexts.Add(Desc);
		}
	}
	if (Comp) { V.Windows = Comp->GetWindows(); }

	for (const int32 Level : OmenLevels())
	{
		FDLRedOmenTier& T = V.Tiers.AddDefaulted_GetRef();
		T.Level = Level;
		T.QuestId = Quests ? Quests->GetPoolPick(FName(*FString::Printf(TEXT("RedPool_Ultimate%d"), Level))) : NAME_None;
		if (!T.QuestId.IsNone())
		{
			FString Theme;
			if (T.QuestId.ToString().Split(FString::Printf(TEXT("Q_R%d_"), Level), nullptr, &Theme)) { T.ThemeKey = FName(*Theme); }
			T.bQuestActive = Quests->IsQuestActive(T.QuestId);
			T.bQuestDone = Quests->IsQuestCompleted(T.QuestId);
		}
		if (!T.ThemeKey.IsNone())
		{
			T.BossId = FDLRedUltRuntime::GetBossForTheme(T.ThemeKey);
			if (!T.BossId.IsNone()) { T.BossName = FDLRedUltRuntime::GetBossName(T.BossId); }
		}
		if (Level == 24)
		{
			if (V.bHasUltimate && (T.ThemeKey.IsNone() || V.ThemeKey == T.ThemeKey))
			{
				T.Chosen = Ult;
				T.ChosenName = V.DisplayName;
				T.ChosenText = V.SignatureText;
				if (T.ThemeKey.IsNone()) { T.ThemeKey = V.ThemeKey; }
			}
		}
		else if (!T.ThemeKey.IsNone())
		{
			const FString Prefix = FString::Printf(TEXT("UPG_%s_"), *T.ThemeKey.ToString());
			for (int32 i = 0; i < V.Upgrades.Num(); ++i)
			{
				if (V.Upgrades[i].ToString().StartsWith(Prefix))
				{
					T.Chosen = V.Upgrades[i];
					T.ChosenName = V.UpgradeNames[i];
					T.ChosenText = V.UpgradeTexts[i];
					break;
				}
			}
			if (const UDataTable* Up = UDLRedUltimateSettings::Get()->RedUltimateUpgradesTable.LoadSynchronous())
			{
				if (const FDLRedUltimateUpgradesRow* R = Up->FindRow<FDLRedUltimateUpgradesRow>(FName(*(Prefix + TEXT("1"))), TEXT("DLRedUlt"), false))
				{
					T.ThemeText = FText::FromString(R->Theme);
				}
			}
		}
	}
	return V;
}

FText UDLRedUltimateLibrary::BuildSlotTooltip(const AActor* Hero)
{
	const FDLRedUltimateView V = GetRedUltimateView(Hero);
	if (!V.bHasUltimate) { return FText::GetEmpty(); }
	FString S = FString::Printf(TEXT("%s  (Red Omen%s%s)\n"), *V.DisplayName.ToString(), V.BossName.IsEmpty() ? TEXT("") : TEXT(": "), *V.BossName.ToString());
	if (!V.Description.IsEmpty()) { S += V.Description.ToString() + TEXT("\n"); }
	if (!V.SignatureText.IsEmpty()) { S += TEXT("Signature: ") + V.SignatureText.ToString() + TEXT("\n"); }
	for (int32 i = 0; i < V.Upgrades.Num(); ++i)
	{
		S += FString::Printf(TEXT("\x2022 %s: %s\n"), *V.UpgradeNames[i].ToString(), *V.UpgradeTexts[i].ToString().Replace(TEXT("\n"), TEXT(" ")));
	}
	S += FString::Printf(TEXT("Upgrades %d / 5   Meter %d%%\nRight-click: Red Omen panel"), V.Upgrades.Num(), FMath::RoundToInt(V.Meter * 100.f));
	return FText::FromString(S);
}
