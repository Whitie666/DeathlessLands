// DeathlessLands - red ultimate tests. Run (lowest settings, no rendering):
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -ExecCmds="Automation RunTests DeathlessLands.RedUlt;Quit" -unattended -nullrhi
#include "RedUltimates/DLRedUltimateRuntime.h"
#include "RedUltimates/DLRedUltimateTypes.h"
#include "RedUltimates/DLRedUltimateEffect.h"
#include "Abilities/DLAbilityTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLRedUltRowsTest, "DeathlessLands.RedUlt.RowsCover120",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLRedUltRowsTest::RunTest(const FString&)
{
	TArray<FName> Rows;
	FDLRedUltRuntime::GetBuiltInRowNames(Rows);
	int32 Ult = 0, Upg = 0;
	const UEnum* Enum = StaticEnum<EDLRedUltEffect>();
	for (const FName& N : Rows)
	{
		const FString S = N.ToString();
		Ult += S.StartsWith(TEXT("ULT_")) ? 1 : 0;
		Upg += S.StartsWith(TEXT("UPG_")) ? 1 : 0;
		const FDLRedUltEffectRow* R = FDLRedUltRuntime::FindEffect(N);
		if (!TestNotNull(*FString::Printf(TEXT("%s has a row"), *S), R)) { continue; }
		TestTrue(*FString::Printf(TEXT("%s has an effect"), *S), R->Effect != EDLRedUltEffect::None && R->Effect != EDLRedUltEffect::MAX);
		TestTrue(*FString::Printf(TEXT("%s effect is a named enum value"), *S), !Enum->GetNameStringByValue(int64(R->Effect)).IsEmpty());
		if (R->Effect == EDLRedUltEffect::Cast_PartyAttr || R->Effect == EDLRedUltEffect::Cast_SelfAttr)
		{
			TestTrue(*FString::Printf(TEXT("%s attribute %s is supported"), *S, *R->Status), UDLGE_RedUltAttr::IsSupported(FName(*R->Status), false));
		}
		if (R->Effect == EDLRedUltEffect::Cast_SelfAttrPct)
		{
			TestTrue(*FString::Printf(TEXT("%s pct attribute %s is supported"), *S, *R->Status), UDLGE_RedUltAttr::IsSupported(FName(*R->Status), true));
		}
	}
	TestEqual(TEXT("20 red ultimates"), Ult, 20);
	TestEqual(TEXT("100 red upgrades"), Upg, 100);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLRedUltThemeTest, "DeathlessLands.RedUlt.ThemesAndBosses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLRedUltThemeTest::RunTest(const FString&)
{
	TestTrue(TEXT("ULT theme"), FDLRedUltRuntime::ThemeKeyOf(TEXT("ULT_Ember_Supernova")) == FName(TEXT("Ember")));
	TestTrue(TEXT("UPG theme"), FDLRedUltRuntime::ThemeKeyOf(TEXT("UPG_Wolf_3")) == FName(TEXT("Wolf")));
	TestTrue(TEXT("ULT_ is red"), FDLRedUltRuntime::IsRedUltimate(TEXT("ULT_Tide_Typhoon")));
	TestFalse(TEXT("PairedUltimate is not red"), FDLRedUltRuntime::IsRedUltimate(TEXT("PairedUltimate")));
	FName Theme; int32 Tier = 0;
	TestTrue(TEXT("Ember Heretic is a red boss"), FDLRedUltRuntime::IsRedBoss(TEXT("Boss_EmberHeretic"), &Theme, &Tier));
	TestTrue(TEXT("Ember Heretic theme"), Theme == FName(TEXT("Ember")));
	TestEqual(TEXT("Ember Heretic tier"), Tier, 24);
	TestTrue(TEXT("Bloodmoon Countess is a red boss"), FDLRedUltRuntime::IsRedBoss(TEXT("Boss_Countess"), &Theme, &Tier));
	TestTrue(TEXT("Countess uses the Mirror ultimates"), Theme == FName(TEXT("Mirror")));
	TestTrue(TEXT("Mirror omen still points at the Mirror Witch"), FDLRedUltRuntime::GetBossForTheme(TEXT("Mirror")) == FName(TEXT("Boss_MirrorWitch")));
	TestFalse(TEXT("random enemy is not a red boss"), FDLRedUltRuntime::IsRedBoss(TEXT("Wolf_Grey")));
	for (const TCHAR* T : { TEXT("Ember"), TEXT("Tide"), TEXT("Iron"), TEXT("Mirror"), TEXT("Wolf"), TEXT("Wall") })
	{
		TestFalse(*FString::Printf(TEXT("boss for %s"), T), FDLRedUltRuntime::GetBossForTheme(FName(T)).IsNone());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLRedUltParamsTest, "DeathlessLands.RedUlt.AdjustParams",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLRedUltParamsTest::RunTest(const FString&)
{
	const FName Skill(TEXT("ULT_Iron_Quake"));
	auto Pick = [Skill](const TCHAR* Row) { FDLCardPick P; P.Skill = Skill; P.CardRow = FName(Row); return P; };

	FDLSkillParams P;
	P.Skill = Skill;
	P.Kind = EDLSkillKind::Nova; // not melee: Area x does not touch range
	P.CastTimeSec = 1.f;
	P.RangeCm = 1000.f;
	P.RadiusCm = 600.f;
	P.Statuses.Add(TEXT("Bleed"), 35.f);
	TArray<FDLCardPick> Picks = { Pick(TEXT("UPG_Clock_3")), Pick(TEXT("UPG_Blade_1")), Pick(TEXT("UPG_Chain_5")), Pick(TEXT("UPG_Wolf_1")), Pick(TEXT("UPG_Pit_1")) };
	FDLRedUltRuntime::AdjustParams(Skill, Picks, nullptr, P);
	TestEqual(TEXT("Clock_3: instant cast"), P.CastTimeSec, 0.f);
	TestTrue(TEXT("Blade_1: always crit"), P.GetExtra(EDLSkillStat::CritChance) >= 1000.f);
	TestEqual(TEXT("Chain_5: range x1.35"), P.RangeCm, 1350.f, 0.5f);
	TestEqual(TEXT("Pit_1: radius x1.3"), P.RadiusCm, 780.f, 0.5f);
	TestFalse(TEXT("Wolf_1: generic 35% Bleed removed (applied exactly per hit instead)"), P.Statuses.Contains(TEXT("Bleed")));

	FDLSkillParams Q;
	Q.Skill = TEXT("Sword_Slash");
	Q.CastTimeSec = 1.f;
	FDLRedUltRuntime::AdjustParams(Q.Skill, Picks, nullptr, Q);
	TestEqual(TEXT("normal skills untouched"), Q.CastTimeSec, 1.f);
	return true;
}

#endif
