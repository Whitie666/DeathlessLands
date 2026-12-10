// DeathlessLands - ui_panels automation tests. Run:
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -ExecCmds="Automation RunTests DeathlessLands.UI.Chat;Quit" -unattended -nullrhi

#include "Panels/DLChat.h"
#include "Panels/DLPanelBase.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLChatParseTest, "DeathlessLands.UI.ChatParse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLChatParseTest::RunTest(const FString&)
{
	using K = FDLChatParsed::EKind;

	FDLChatParsed P = FDLChatParsed::Parse(TEXT("   "));
	TestTrue(TEXT("blank line is empty"), P.Kind == K::Empty);
	P = FDLChatParsed::Parse(TEXT("/"));
	TestTrue(TEXT("lone slash is empty"), P.Kind == K::Empty);

	P = FDLChatParsed::Parse(TEXT("hello world"));
	TestTrue(TEXT("plain text says to all"), P.Kind == K::Say && P.Channel == EDLChatChannel::All);
	TestEqual(TEXT("plain text kept"), P.Text, FString(TEXT("hello world")));

	P = FDLChatParsed::Parse(TEXT("/p  pull now"));
	TestTrue(TEXT("/p is party"), P.Kind == K::Say && P.Channel == EDLChatChannel::Party);
	TestEqual(TEXT("/p text trimmed"), P.Text, FString(TEXT("pull now")));

	P = FDLChatParsed::Parse(TEXT("/PARTY hi"));
	TestTrue(TEXT("verbs ignore case"), P.Kind == K::Say && P.Channel == EDLChatChannel::Party);

	P = FDLChatParsed::Parse(TEXT("/a raid at dusk"));
	TestTrue(TEXT("/a is alliance"), P.Kind == K::Say && P.Channel == EDLChatChannel::Alliance);

	P = FDLChatParsed::Parse(TEXT("/s hi all"));
	TestTrue(TEXT("/s is all"), P.Kind == K::Say && P.Channel == EDLChatChannel::All);

	P = FDLChatParsed::Parse(TEXT("/w Mira meet at the forge"));
	TestTrue(TEXT("/w is whisper"), P.Kind == K::Say && P.Channel == EDLChatChannel::Whisper);
	TestEqual(TEXT("/w target"), P.Target, FString(TEXT("Mira")));
	TestEqual(TEXT("/w text"), P.Text, FString(TEXT("meet at the forge")));

	P = FDLChatParsed::Parse(TEXT("/tell \"Ash Vale\" hi there"));
	TestEqual(TEXT("quoted target"), P.Target, FString(TEXT("Ash Vale")));
	TestEqual(TEXT("quoted target text"), P.Text, FString(TEXT("hi there")));

	P = FDLChatParsed::Parse(TEXT("/w Mira"));
	TestTrue(TEXT("whisper without text shows usage"), P.Kind == K::Usage);
	P = FDLChatParsed::Parse(TEXT("/p"));
	TestTrue(TEXT("party without text shows usage"), P.Kind == K::Usage);

	P = FDLChatParsed::Parse(TEXT("/r thanks"));
	TestTrue(TEXT("/r is reply"), P.Kind == K::Reply && P.Text == TEXT("thanks"));

	P = FDLChatParsed::Parse(TEXT("/help"));
	TestTrue(TEXT("/help"), P.Kind == K::Help);

	P = FDLChatParsed::Parse(TEXT("/duel Mira"));
	TestTrue(TEXT("other slash lines go to the command routers"), P.Kind == K::Command && P.Text == TEXT("/duel Mira"));
	P = FDLChatParsed::Parse(TEXT("/invite Mira"));
	TestTrue(TEXT("/invite is a command, not /i chat"), P.Kind == K::Command);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLChatHistoryTest, "DeathlessLands.UI.ChatHistory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLChatHistoryTest::RunTest(const FString&)
{
	UDLChatComponent* C = NewObject<UDLChatComponent>();
	const int32 Max = FMath::Max(20, UDLPanelSettings::Get()->ChatHistory);
	for (int32 i = 0; i < Max + 15; ++i) C->AddSystemLine(FString::Printf(TEXT("line %d"), i));
	TestEqual(TEXT("history is capped"), C->GetLines().Num(), Max);
	TestEqual(TEXT("newest line kept"), C->GetLines().Last().Text, FString::Printf(TEXT("line %d"), Max + 14));
	TestEqual(TEXT("serial counts every line"), C->GetSerial(), Max + 15);
	C->AddSystemLine(FString());
	TestEqual(TEXT("empty system line ignored"), C->GetSerial(), Max + 15);
	return true;
}

#endif
