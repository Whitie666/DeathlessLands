// DeathlessLands - Breach level gate tests (Whitie 7 Dec: Breaches only once a hero online is level 10).
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -ExecCmds="Automation RunTests DeathlessLands.Breach;Quit" -unattended -nullrhi

#include "Breach/DLBreachSettings.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLBreachLevelGateTest, "DeathlessLands.Breach.LevelGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLBreachLevelGateTest::RunTest(const FString&)
{
	// Rule
	TestFalse(TEXT("Nobody / level 1 hero: closed"), UDLWorldDirectorSubsystem::PassesBreachLevelGate(1, 10));
	TestFalse(TEXT("Level 9 hero: closed"), UDLWorldDirectorSubsystem::PassesBreachLevelGate(9, 10));
	TestTrue(TEXT("Level 10 hero: open"), UDLWorldDirectorSubsystem::PassesBreachLevelGate(10, 10));
	TestTrue(TEXT("Level 57 hero: open"), UDLWorldDirectorSubsystem::PassesBreachLevelGate(57, 10));
	TestTrue(TEXT("Threshold 0 = gate off"), UDLWorldDirectorSubsystem::PassesBreachLevelGate(1, 0));
	TestTrue(TEXT("Threshold 1 = gate off"), UDLWorldDirectorSubsystem::PassesBreachLevelGate(1, 1));

	// Config: the shipped ini keeps the gate at 10 and quest Breaches ungated
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	TestEqual(TEXT("MinHeroLevelForBreaches from DefaultGame.ini"), S->MinHeroLevelForBreaches, 10);
	TestFalse(TEXT("Quest Breaches ignore the gate"), S->bGateScriptedBreaches);
	return true;
}

#endif
