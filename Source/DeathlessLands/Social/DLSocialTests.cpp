// Social pack automation tests. Run: Session Frontend > Automation > "DeathlessLands.Social", or
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -ExecCmds="Automation RunTests DeathlessLands.Social;Quit" -unattended -nullrhi
#include "Social/DLSocialTypes.h"
#include "Social/DLSocialUILibrary.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLSocialFormatTest, "DeathlessLands.Social.Format",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLSocialFormatTest::RunTest(const FString&)
{
	TestEqual(TEXT("Duration under an hour"), DLSocial::FormatValue(EDLStatFormat::Duration, 125).ToString(), FString(TEXT("2:05")));
	TestEqual(TEXT("Duration in hours"), DLSocial::FormatValue(EDLStatFormat::Duration, 3 * 3600 + 4 * 60).ToString(), FString(TEXT("3h 04m")));
	TestEqual(TEXT("Duration in days"), DLSocial::FormatValue(EDLStatFormat::Duration, 50 * 3600).ToString(), FString(TEXT("2d 2h")));
	TestEqual(TEXT("Percent stored x100"), DLSocial::FormatValue(EDLStatFormat::Percent, 5234).ToString(), FString(TEXT("52.3%")));
	TestEqual(TEXT("Meters"), DLSocial::FormatValue(EDLStatFormat::Meters, 51).ToString(), FString(TEXT("51 m")));
	TestEqual(TEXT("Account name trimmed"), DLSocial::CleanAccountName(TEXT("  Whitie\t ")), FString(TEXT("Whitie")));
	TestEqual(TEXT("Account name capped"), DLSocial::CleanAccountName(FString::ChrN(40, TEXT('a'))).Len(), 32);
	TestEqual(TEXT("Account with platform"), UDLSocialUILibrary::FormatAccount(TEXT("Whitie"), FName(TEXT("EOS"))).ToString(), FString(TEXT("Whitie (Epic Games)")));
	TestEqual(TEXT("Account without platform"), UDLSocialUILibrary::FormatAccount(TEXT("Whitie"), NAME_None).ToString(), FString(TEXT("Whitie")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLSocialRecordTest, "DeathlessLands.Social.HeroRecord",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLSocialRecordTest::RunTest(const FString&)
{
	FDLHeroRecord R;
	R.Stats.Emplace(TEXT("Kills"), 42);
	bool bFound = false;
	TestEqual(TEXT("Stat read"), R.Get(TEXT("Kills"), bFound), int64(42));
	TestTrue(TEXT("Found"), bFound);
	R.Get(TEXT("BossKills"), bFound);
	TestFalse(TEXT("Missing stat is not found (Min boards skip it)"), bFound);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLSocialDuelTextTest, "DeathlessLands.Social.DuelText",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLSocialDuelTextTest::RunTest(const FString&)
{
	FDLDuelResult Res;
	Res.WinnerName = TEXT("Isolde");
	Res.LoserName = TEXT("Brannoc");
	Res.Reason = EDLDuelEndReason::Yield;
	TestEqual(TEXT("Yield line"), UDLSocialUILibrary::DescribeDuelResult(Res).ToString(), FString(TEXT("Isolde defeats Brannoc!")));
	Res.Reason = EDLDuelEndReason::LeftArena;
	TestTrue(TEXT("Fled line names the loser"), UDLSocialUILibrary::DescribeDuelResult(Res).ToString().StartsWith(TEXT("Brannoc fled")));
	return true;
}

#endif
