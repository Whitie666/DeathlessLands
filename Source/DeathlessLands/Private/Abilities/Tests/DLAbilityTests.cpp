// DeathlessLands - automation tests for the skill system (Session Frontend > Automation > DeathlessLands.Abilities).
// They need the DataTables imported (ue_python/import_ability_tables.py).
#include "Misc/AutomationTest.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/DLGameplayAbility_Skill.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAbilitySettings.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UDLSkillDataSubsystem* FindData()
	{
		for (const FWorldContext& W : GEngine->GetWorldContexts())
		{
			if (W.OwningGameInstance) { if (auto* D = W.OwningGameInstance->GetSubsystem<UDLSkillDataSubsystem>()) { return D; } }
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLNoGlobalCooldownTest, "DeathlessLands.Abilities.NoGlobalCooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLNoGlobalCooldownTest::RunTest(const FString&)
{
	// Whitie 3 Dec: no GCD. The skill ability must have no cooldown tags and only lock-tags in its blocked list.
	const UDLGameplayAbility_Skill* CDO = GetDefault<UDLGameplayAbility_Skill>();
	TestNull(TEXT("GetCooldownTags must be null"), CDO->GetCooldownTags());
	TestNull(TEXT("No cooldown GE"), CDO->GetCooldownGameplayEffect());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLFiftyCardsTest, "DeathlessLands.Abilities.FiftyCardsPerSkill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLFiftyCardsTest::RunTest(const FString&)
{
	UDLSkillDataSubsystem* Data = FindData();
	if (!Data) { AddWarning(TEXT("No game instance: run with PIE open")); return true; }
	int32 Checked = 0;
	for (const FName& S : Data->GetAllSkillNames())
	{
		const FDLSkillTuningRow* T = Data->GetTuning(S);
		if (!T || !T->bCardsAllowed) { continue; }
		TestEqual(*FString::Printf(TEXT("%s cards"), *S.ToString()), Data->GetCardsForSkill(S).Num(), 50);
		++Checked;
	}
	TestTrue(TEXT("checked some skills"), Checked > 500);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLAreaRuleTest, "DeathlessLands.Abilities.AreaStacking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLAreaRuleTest::RunTest(const FString&)
{
	// Each area pick adds max(10%, v * 0.85^(n-1)); visuals scale (1+area)^0.75.
	UDLSkillDataSubsystem* Data = FindData();
	if (!Data) { AddWarning(TEXT("No game instance: run with PIE open")); return true; }
	FName Skill, AreaCard;
	for (const FName& S : Data->GetAllSkillNames())
	{
		const FDLSkillTuningRow* T = Data->GetTuning(S);
		if (!T || T->RadiusM <= 0.f) { continue; }
		for (const FName& C : Data->GetCardsForSkill(S))
		{
			const FDLSkillCardRow* R = Data->GetSkillCard(C);
			if (R && R->Mod1Stat == EDLSkillStat::Area && R->Mod2Stat == EDLSkillStat::None) { Skill = S; AreaCard = C; break; }
		}
		if (!AreaCard.IsNone()) { break; }
	}
	if (AreaCard.IsNone()) { AddWarning(TEXT("No pure area card found")); return true; }

	const float Base = Data->ResolveParams(Skill, {}, nullptr).RadiusCm;
	TArray<FDLCardPick> Picks;
	float Prev = Base;
	for (int32 n = 1; n <= 20; ++n)
	{
		FDLCardPick& P = Picks.AddDefaulted_GetRef();
		P.Skill = Skill; P.CardRow = AreaCard; P.Quality = EDLCardQuality::Magic;
		const FDLSkillParams R = Data->ResolveParams(Skill, Picks, nullptr);
		TestTrue(*FString::Printf(TEXT("pick %d grows the area"), n), R.RadiusCm > Prev);
		TestTrue(*FString::Printf(TEXT("pick %d adds >= 10%% of base"), n), R.RadiusCm - Prev >= Base * 0.0999f);
		Prev = R.RadiusCm;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLLevelScheduleTest, "DeathlessLands.Abilities.LevelSchedule",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLLevelScheduleTest::RunTest(const FString&)
{
	UDLSkillDataSubsystem* Data = FindData();
	if (!Data) { AddWarning(TEXT("No game instance: run with PIE open")); return true; }
	int32 Unlocks = 0;
	for (int32 L = 1; L <= 60; ++L)
	{
		for (const FDLLevelReward& R : Data->GetRewardsForLevel(L))
		{
			if (R.Event == EDLLevelEvent::SkillUnlock) { ++Unlocks; TestTrue(TEXT("unlocks on even levels"), L % 2 == 0); }
			if (L >= 25) { TestEqual(TEXT("endless drafts from 25"), R.Event, EDLLevelEvent::CardDraft); }
		}
	}
	TestEqual(TEXT("1 starting spell + 10 unlocks fill slots 1-11"), Unlocks, 10);
	return true;
}

#endif
