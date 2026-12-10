// DeathlessLands - world spawn parser tests. Run: Session Frontend > Automation > "DeathlessLands.WorldSpawn", or
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -ExecCmds="Automation RunTests DeathlessLands.WorldSpawn;Quit" -unattended -nullrhi

#include "WorldSpawn/DLWorldSpawnTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLWorldSpawnRangeTest, "DeathlessLands.WorldSpawn.Ranges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLWorldSpawnRangeTest::RunTest(const FString&)
{
	int32 A = 0, B = 0;
	TestTrue(TEXT("3-5 parses"), FDLWorldSpawnParse::ParseRange(TEXT("3-5"), A, B));
	TestEqual(TEXT("3-5 min"), A, 3);
	TestEqual(TEXT("3-5 max"), B, 5);
	TestTrue(TEXT("single"), FDLWorldSpawnParse::ParseRange(TEXT("41"), A, B));
	TestEqual(TEXT("single min=max"), A, 41);
	TestEqual(TEXT("single max"), B, 41);
	TestTrue(TEXT("reversed"), FDLWorldSpawnParse::ParseRange(TEXT("9-4"), A, B));
	TestEqual(TEXT("reversed sorted"), A, 4);
	TestFalse(TEXT("empty"), FDLWorldSpawnParse::ParseRange(TEXT(""), A, B));
	TestFalse(TEXT("day/night is not a range"), FDLWorldSpawnParse::ParseRange(TEXT("14/2"), A, B));

	float S0 = 0.f, S1 = 0.f;
	TestTrue(TEXT("20-45 min"), FDLWorldSpawnParse::ParseDurationRange(TEXT("20-45 min"), S0, S1));
	TestEqual(TEXT("20 min"), S0, 1200.f);
	TestEqual(TEXT("45 min"), S1, 2700.f);
	TestTrue(TEXT("60 s"), FDLWorldSpawnParse::ParseDurationRange(TEXT("60"), S0, S1));
	TestEqual(TEXT("60"), S1, 60.f);
	TestTrue(TEXT("0 s"), FDLWorldSpawnParse::ParseDurationRange(TEXT("0"), S0, S1));
	TestEqual(TEXT("0"), S1, 0.f);

	int32 Day = 0, Night = 0;
	TestTrue(TEXT("14/2"), FDLWorldSpawnParse::ParseDayNightCount(TEXT("14/2"), Day, Night));
	TestEqual(TEXT("day"), Day, 14);
	TestEqual(TEXT("night"), Night, 2);
	TestTrue(TEXT("0/40"), FDLWorldSpawnParse::ParseDayNightCount(TEXT("0/40"), Day, Night));
	TestEqual(TEXT("night 40"), Night, 40);
	TestTrue(TEXT("plain 5"), FDLWorldSpawnParse::ParseDayNightCount(TEXT("5"), Day, Night));
	TestEqual(TEXT("plain both"), Night, 5);
	TestFalse(TEXT("junk"), FDLWorldSpawnParse::ParseDayNightCount(TEXT("a/b"), Day, Night));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLWorldSpawnScheduleTest, "DeathlessLands.WorldSpawn.Schedules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLWorldSpawnScheduleTest::RunTest(const FString&)
{
	const FDLWorldSpawnSchedule Always = FDLWorldSpawnParse::ParseSchedule(TEXT("Always"));
	TestTrue(TEXT("Always is always"), Always.IsAlways() && Always.IsActive(3.f, true, false));
	TestTrue(TEXT("empty = Always"), FDLWorldSpawnParse::ParseSchedule(TEXT("")).IsAlways());

	const FDLWorldSpawnSchedule Day = FDLWorldSpawnParse::ParseSchedule(TEXT("Day"));
	TestTrue(TEXT("Day by day"), Day.IsActive(12.f, false, false));
	TestFalse(TEXT("Day not at night"), Day.IsActive(12.f, true, false));

	const FDLWorldSpawnSchedule Span = FDLWorldSpawnParse::ParseSchedule(TEXT("06-19"));
	TestTrue(TEXT("06-19 at 06:00"), Span.IsActive(6.f, false, false));
	TestTrue(TEXT("06-19 at 18:59"), Span.IsActive(18.98f, false, false));
	TestFalse(TEXT("06-19 at 19:00"), Span.IsActive(19.f, false, false));

	const FDLWorldSpawnSchedule Wrap = FDLWorldSpawnParse::ParseSchedule(TEXT("16-03"));
	TestTrue(TEXT("16-03 at 23"), Wrap.IsActive(23.f, true, false));
	TestTrue(TEXT("16-03 at 02"), Wrap.IsActive(2.f, true, false));
	TestFalse(TEXT("16-03 at 03"), Wrap.IsActive(3.f, true, false));
	TestFalse(TEXT("16-03 at noon"), Wrap.IsActive(12.f, false, false));
	TestTrue(TEXT("20-06 at 05"), FDLWorldSpawnParse::ParseSchedule(TEXT("20-06")).IsActive(5.f, true, false));

	const FDLWorldSpawnSchedule DawnDusk = FDLWorldSpawnParse::ParseSchedule(TEXT("Dusk+Dawn"));
	TestTrue(TEXT("Dusk+Dawn at 6"), DawnDusk.IsActive(6.f, false, false));
	TestTrue(TEXT("Dusk+Dawn at 18"), DawnDusk.IsActive(18.f, false, false));
	TestFalse(TEXT("Dusk+Dawn at noon"), DawnDusk.IsActive(12.f, false, false));
	TestTrue(TEXT("Dusk alone at 19"), FDLWorldSpawnParse::ParseSchedule(TEXT("Dusk")).IsActive(19.f, false, false));
	TestFalse(TEXT("Dusk alone at 6"), FDLWorldSpawnParse::ParseSchedule(TEXT("Dusk")).IsActive(6.f, false, false));
	const FDLWorldSpawnSchedule DuskNight = FDLWorldSpawnParse::ParseSchedule(TEXT("Dusk+Night"));
	TestTrue(TEXT("Dusk+Night at 2 (night)"), DuskNight.IsActive(2.f, true, false));

	const FDLWorldSpawnSchedule Event = FDLWorldSpawnParse::ParseSchedule(TEXT("Event"));
	TestTrue(TEXT("Event is event"), Event.IsEvent());
	TestFalse(TEXT("Event never auto"), Event.IsActive(12.f, false, true));

	const FDLWorldSpawnSchedule Storm = FDLWorldSpawnParse::ParseSchedule(TEXT("Storm"));
	TestTrue(TEXT("Storm is weather"), Storm.IsWeather() && Storm.WeatherKeyword == FName(TEXT("Storm")));
	TestTrue(TEXT("Storm on"), Storm.IsActive(12.f, false, true));
	TestFalse(TEXT("Storm off"), Storm.IsActive(12.f, false, false));
	const FDLWorldSpawnSchedule Snow = FDLWorldSpawnParse::ParseSchedule(TEXT("Snow weather"));
	TestTrue(TEXT("Snow weather keyword"), Snow.IsWeather() && Snow.WeatherKeyword == FName(TEXT("Snow")));
	TestTrue(TEXT("Sandstorm keyword"), FDLWorldSpawnParse::ParseSchedule(TEXT("Sandstorm")).WeatherKeyword == FName(TEXT("Sandstorm")));

	const FDLWorldSpawnSchedule Summer = FDLWorldSpawnParse::ParseSchedule(TEXT("Day (summer)"));
	TestTrue(TEXT("Day (summer) in summer"), Summer.IsActive(12.f, false, false, 1));
	TestFalse(TEXT("Day (summer) in winter"), Summer.IsActive(12.f, false, false, 3));
	TestTrue(TEXT("Day (summer) season unknown"), Summer.IsActive(12.f, false, false, INDEX_NONE));
	const FDLWorldSpawnSchedule NotWinter = FDLWorldSpawnParse::ParseSchedule(TEXT("Night (not winter)"));
	TestTrue(TEXT("Night (not winter) in fall"), NotWinter.IsActive(1.f, true, false, 2));
	TestFalse(TEXT("Night (not winter) in winter"), NotWinter.IsActive(1.f, true, false, 3));
	const FDLWorldSpawnSchedule Winter = FDLWorldSpawnParse::ParseSchedule(TEXT("Winter"));
	TestTrue(TEXT("Winter alone in winter"), Winter.IsActive(12.f, false, false, 3));
	TestFalse(TEXT("Winter alone in spring"), Winter.IsActive(12.f, false, false, 0));

	TestFalse(TEXT("junk flagged"), FDLWorldSpawnParse::ParseSchedule(TEXT("When the moon sings")).bRecognised);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLWorldSpawnCompositionTest, "DeathlessLands.WorldSpawn.Composition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLWorldSpawnCompositionTest::RunTest(const FString&)
{
	TArray<FDLWorldSpawnCompositionEntry> C;
	FDLWorldSpawnParse::ParseComposition(TEXT("Mob_Deserter x8, Elite_DeserterCaptain x1"), 9, 9, C);
	TestEqual(TEXT("two parts"), C.Num(), 2);
	if (C.Num() == 2)
	{
		TestEqual(TEXT("deserter id"), C[0].EnemyId, FName(TEXT("Mob_Deserter")));
		TestEqual(TEXT("deserter x8"), C[0].CountMax, 8);
		TestEqual(TEXT("captain x1"), C[1].CountMin, 1);
	}

	C.Reset();
	FDLWorldSpawnParse::ParseComposition(TEXT("NM_SC_Widowmaker + Mob_BreachRaider x2"), 3, 3, C);
	TestEqual(TEXT("named + mob"), C.Num(), 2);
	if (C.Num() == 2)
	{
		TestTrue(TEXT("NM_ is named"), C[0].bNamed);
		TestEqual(TEXT("named alone counts 1"), C[0].CountMax, 1);
		TestEqual(TEXT("raider x2"), C[1].CountMin, 2);
	}

	C.Reset();
	FDLWorldSpawnParse::ParseComposition(TEXT("Mob_SewerRat"), 3, 5, C);
	TestEqual(TEXT("single uses Count"), C.Num(), 1);
	if (C.Num() == 1)
	{
		TestEqual(TEXT("single min"), C[0].CountMin, 3);
		TestEqual(TEXT("single max"), C[0].CountMax, 5);
	}

	C.Reset();
	FDLWorldSpawnParse::ParseComposition(TEXT("Mob_RestlessDead (3 waves of 4/6/8)"), 4, 8, C);
	TestEqual(TEXT("brackets dropped"), C.Num(), 1);

	C.Reset();
	FDLWorldSpawnParse::ParseComposition(TEXT("Mob_StormCultist x8, Mob_StormAcolyte x2 (waves) + Boss_StormHerald"), 11, 11, C);
	TestEqual(TEXT("three parts"), C.Num(), 3);
	if (C.Num() == 3)
	{
		TestEqual(TEXT("boss counts 1"), C[2].CountMax, 1);
	}

	C.Reset();
	TArray<FString> Skipped;
	FDLWorldSpawnParse::ParseComposition(TEXT("Mob_Drowner + elite"), 1, 1, C, &Skipped);
	TestEqual(TEXT("elite keyword skipped"), Skipped.Num(), 1);
	TestEqual(TEXT("drowner kept"), C.Num(), 1);

	TestTrue(TEXT("Pack role"), FDLWorldSpawnParse::RoleToIdleMode(TEXT("Pack")) == EDLIdleMode::Pack);
	TestTrue(TEXT("Camp role"), FDLWorldSpawnParse::RoleToIdleMode(TEXT("Camp")) == EDLIdleMode::Guard);
	TestTrue(TEXT("Roam role"), FDLWorldSpawnParse::RoleToIdleMode(TEXT("Roam")) == EDLIdleMode::Wander);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLWorldSpawnTagsTest, "DeathlessLands.WorldSpawn.TagsAndPaths",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLWorldSpawnTagsTest::RunTest(const FString&)
{
	const TArray<FName> Tags = { TEXT("DLSpawn"), TEXT("Kind:Crowd"), TEXT("Id:AMB_Labourer@D_NorthWard"), TEXT("Region:SA") };
	EDLWorldSpawnKind Kind;
	FName Id, Region;
	TestTrue(TEXT("tags parse"), FDLWorldSpawnParse::ParsePointTags(Tags, TEXT("DLSpawn"), Kind, Id, Region));
	TestTrue(TEXT("kind"), Kind == EDLWorldSpawnKind::Crowd);
	TestEqual(TEXT("id keeps @"), Id, FName(TEXT("AMB_Labourer@D_NorthWard")));
	TestEqual(TEXT("region"), Region, FName(TEXT("SA")));
	TestFalse(TEXT("no DLSpawn tag"), FDLWorldSpawnParse::ParsePointTags({ TEXT("Id:X") }, TEXT("DLSpawn"), Kind, Id, Region));

	TestEqual(TEXT("dup key"), FDLWorldSpawnParse::MakeRowKey(TEXT("NPC_Fenn"), TEXT("SH"), true), FName(TEXT("NPC_Fenn__SH")));
	TestEqual(TEXT("apostrophe stripped"), FDLWorldSpawnParse::SanitizeRowKey(TEXT("AMB_GV_Millers'boys@D_Millrace")), FString(TEXT("AMB_GV_Millersboys@D_Millrace")));

	FString Pkg, Wild;
	TestTrue(TEXT("pattern"), FDLWorldSpawnParse::SplitBodyPattern(TEXT("@AssetsvilleTown/Meshes/Characters/SK_citizen_female_*"), Pkg, Wild));
	TestEqual(TEXT("pattern folder"), Pkg, FString(TEXT("/Game/AssetsvilleTown/Meshes/Characters")));
	TestEqual(TEXT("pattern name"), Wild, FString(TEXT("SK_citizen_female_*")));
	TestEqual(TEXT("object path"), FDLWorldSpawnParse::ToObjectPath(TEXT("/Game/Warrior/Mesh/SK_Warrior")), FString(TEXT("/Game/Warrior/Mesh/SK_Warrior.SK_Warrior")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
