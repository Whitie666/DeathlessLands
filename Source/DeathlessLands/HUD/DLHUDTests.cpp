// DeathlessLands - HUD automation tests. Run: Session Frontend > Automation > "DeathlessLands.HUD", or
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -ExecCmds="Automation RunTests DeathlessLands.HUD;Quit" -unattended -nullrhi

#include "HUD/DLHUDLayoutSettings.h"
#include "HUD/DLHUDBar.h"
#include "HUD/DLCombatMeter.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLHUDLayoutSanitizeTest, "DeathlessLands.HUD.LayoutSanitize",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLHUDLayoutSanitizeTest::RunTest(const FString&)
{
	FDLHUDElementLayout L;
	L.Scale = 9.f;
	L.Opacity = -1.f;
	L.Position = FVector2D(99999.0, -99999.0);
	L.Zoom = 0.f;
	L.Columns = 99;
	L.Sanitize();
	TestEqual(TEXT("Scale clamps to 250 %"), L.Scale, 2.5f);   // hud_menus_help
	TestEqual(TEXT("Opacity clamps to 0.2"), L.Opacity, 0.2f);
	TestTrue(TEXT("Position stays within one reference screen"), FMath::Abs(L.Position.X) <= 1920.0 && FMath::Abs(L.Position.Y) <= 1080.0);
	TestEqual(TEXT("Zoom min"), L.Zoom, 0.5f);
	TestEqual(TEXT("Columns max"), L.Columns, 16);

	L.Scale = NAN;
	L.Sanitize();
	TestEqual(TEXT("NaN scale falls back to 1"), L.Scale, 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLHUDShareRoundTripTest, "DeathlessLands.HUD.ShareStringRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLHUDShareRoundTripTest::RunTest(const FString&)
{
	UDLHUDLayoutSettings* A = NewObject<UDLHUDLayoutSettings>();
	A->ResetAll();
	FDLHUDElementLayout Relic = A->GetLayout(EDLHUDElement::RelicBar);
	Relic.Columns = 4;
	Relic.Scale = 1.2f;
	Relic.Opacity = 0.9f;
	Relic.Position = FVector2D(300, -370);
	Relic.Anchor = EDLHUDAnchor::BottomCenter;
	Relic.bShowFrame = false;
	A->SetLayout(EDLHUDElement::RelicBar, Relic);
	FDLHUDElementLayout Meter = A->GetLayout(EDLHUDElement::DPSMeter);
	Meter.MeterMode = EDLDPSMeterMode::Healing;
	A->SetLayout(EDLHUDElement::DPSMeter, Meter);

	const FString Share = A->ExportShareString();
	TestTrue(TEXT("Share string has the magic prefix"), Share.StartsWith(TEXT("DLHUD1:")));

	UDLHUDLayoutSettings* B = NewObject<UDLHUDLayoutSettings>();
	B->ResetAll();
	TestTrue(TEXT("Import succeeds"), B->ImportShareString(Share));
	const FDLHUDElementLayout R = B->GetLayout(EDLHUDElement::RelicBar);
	TestEqual(TEXT("Columns survive"), R.Columns, 4);
	TestEqual(TEXT("Scale survives"), R.Scale, 1.2f);
	TestEqual(TEXT("Anchor survives"), R.Anchor, EDLHUDAnchor::BottomCenter);
	TestTrue(TEXT("Position survives"), R.Position.Equals(FVector2D(300, -370), 0.01));
	TestFalse(TEXT("Bool survives"), R.bShowFrame);
	TestEqual(TEXT("Enum survives"), B->GetLayout(EDLHUDElement::DPSMeter).MeterMode, EDLDPSMeterMode::Healing);

	TestFalse(TEXT("Garbage is refused"), B->ImportShareString(TEXT("hello")));
	TestFalse(TEXT("Bad base64 is refused"), B->ImportShareString(TEXT("DLHUD1:!!!")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLHUDProfilesTest, "DeathlessLands.HUD.Profiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLHUDProfilesTest::RunTest(const FString&)
{
	UDLHUDLayoutSettings* S = NewObject<UDLHUDLayoutSettings>();
	S->ResetAll();
	FDLHUDElementLayout Skill = S->GetLayout(EDLHUDElement::SkillBar);
	Skill.Columns = 6;
	S->SetLayout(EDLHUDElement::SkillBar, Skill);
	S->SwitchProfile(TEXT("Raid"));                 // new profile = copy of current
	TestEqual(TEXT("New profile copies"), S->GetLayout(EDLHUDElement::SkillBar).Columns, 6);
	Skill.Columns = 12;
	S->SetLayout(EDLHUDElement::SkillBar, Skill);
	S->SwitchProfile(TEXT("Default"));
	TestEqual(TEXT("Default kept its own layout"), S->GetLayout(EDLHUDElement::SkillBar).Columns, 6);
	S->SwitchProfile(TEXT("Raid"));
	TestEqual(TEXT("Raid kept its own layout"), S->GetLayout(EDLHUDElement::SkillBar).Columns, 12);
	TestFalse(TEXT("Cannot delete the active profile"), S->DeleteProfile(TEXT("Raid")));
	S->SwitchProfile(TEXT("Bad name!*/"));          // sanitised to "Badname"
	TestEqual(TEXT("Profile names are sanitised"), S->GetActiveProfile(), FString(TEXT("Badname")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLHUDFormatTest, "DeathlessLands.HUD.NumberFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLHUDFormatTest::RunTest(const FString&)
{
	TestEqual(TEXT("980"), DLFormatCompact(980.0).ToString(), FString(TEXT("980")));
	TestEqual(TEXT("12.4k"), DLFormatCompact(12400.0).ToString(), FString(TEXT("12.4k")));
	TestEqual(TEXT("1.25M"), DLFormatCompact(1250000.0).ToString(), FString(TEXT("1.25M")));
	TestEqual(TEXT("1:05"), DLFormatSeconds(65.f).ToString(), FString(TEXT("1:05")));
	TestEqual(TEXT("4.2"), DLFormatSeconds(4.2f).ToString(), FString(TEXT("4.2")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLMeterDurationTest, "DeathlessLands.HUD.MeterSegmentDuration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLMeterDurationTest::RunTest(const FString&)
{
	FDLMeterSegment Seg;
	TestEqual(TEXT("No fight = 0 s"), Seg.GetDuration(100.f), 0.f);
	Seg.FightId = 1;
	Seg.StartServerTime = 10.f;
	TestEqual(TEXT("Running fight uses now"), Seg.GetDuration(40.f), 30.f);
	Seg.EndServerTime = 25.f;
	TestEqual(TEXT("Ended fight uses its end"), Seg.GetDuration(40.f), 15.f);
	Seg.EndServerTime = 10.2f;
	TestEqual(TEXT("Never under 1 s (no divide blow-up)"), Seg.GetDuration(40.f), 1.f);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
