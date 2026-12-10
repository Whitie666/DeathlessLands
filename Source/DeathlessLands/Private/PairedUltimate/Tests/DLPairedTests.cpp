// DeathlessLands - paired ultimate automation tests (Session Frontend > Automation > DeathlessLands.Paired).
// Data tests run without a map. The two-player flow is in README §7 (manual PIE checklist, 2 clients + dedicated server).
#include "Misc/AutomationTest.h"
#include "PairedUltimate/DLPairedLibrary.h"
#include "PairedUltimate/DLPairedSettings.h"
#include "Engine/DataTable.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLPairedComboSymmetryTest, "DeathlessLands.Paired.ComboSymmetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLPairedComboSymmetryTest::RunTest(const FString&)
{
	static const FName Themes[] = { TEXT("Ember"), TEXT("Tide"), TEXT("Iron"), TEXT("Mirror") };
	for (const FName A : Themes)
	{
		for (const FName B : Themes)
		{
			FName R1, R2;
			const FDLPairedComboRow* X = UDLPairedLibrary::FindCombo(nullptr, A, B, &R1);
			const FDLPairedComboRow* Y = UDLPairedLibrary::FindCombo(nullptr, B, A, &R2);
			TestNotNull(*FString::Printf(TEXT("combo %s+%s"), *A.ToString(), *B.ToString()), X);
			TestEqual(TEXT("order does not matter"), R1, R2);
			TestTrue(TEXT("not the fallback"), R1 != UDLPairedSettings::Get()->FallbackCombo);
			(void)Y;
		}
	}
	FName Fallback;
	TestNotNull(TEXT("no ultimate -> Heartbound"), UDLPairedLibrary::FindCombo(nullptr, TEXT("Ember"), NAME_None, &Fallback));
	TestEqual(TEXT("fallback row"), Fallback, UDLPairedSettings::Get()->FallbackCombo);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLPairedSceneTableTest, "DeathlessLands.Paired.SceneTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLPairedSceneTableTest::RunTest(const FString&)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	const FDLPairedSceneRow* Fallback = UDLPairedLibrary::FindScene(S->FallbackScene);
	if (!TestNotNull(TEXT("fallback scene row"), Fallback)) { return false; }
	TestTrue(TEXT("fallback is Any/Any"), Fallback->LeadFrame == EDLBodyFrame::Any && Fallback->FollowFrame == EDLBodyFrame::Any);
	TestTrue(TEXT("fallback is Sweet"), Fallback->TouchLevel == EDLTouchLevel::Sweet);
	TestTrue(TEXT("fallback is Compact"), Fallback->Footprint == EDLSceneFootprint::Compact);
	TestFalse(TEXT("fallback has no lift"), Fallback->bLift);

	UDataTable* T = S->SceneTable.LoadSynchronous();
	if (!TestNotNull(TEXT("scene table"), T)) { return false; }
	int32 Sweet = 0;
	for (const TPair<FName, uint8*>& It : T->GetRowMap())
	{
		const FDLPairedSceneRow* R = reinterpret_cast<const FDLPairedSceneRow*>(It.Value);
		TestTrue(*FString::Printf(TEXT("%s impact before end"), *It.Key.ToString()), R->ImpactTimeSec < R->DurationSec);
		TestTrue(*FString::Printf(TEXT("%s duration 2.5..5 s"), *It.Key.ToString()), R->DurationSec >= 2.5f && R->DurationSec <= 5.f);
		TestNotNull(*FString::Printf(TEXT("%s camera shot"), *It.Key.ToString()), UDLPairedLibrary::FindCameraShot(R->CameraShot));
		if (R->bLift) { TestTrue(*FString::Printf(TEXT("%s lift needs a height ratio"), *It.Key.ToString()), R->MinHeightRatio >= 0.9f); }
		Sweet += R->TouchLevel == EDLTouchLevel::Sweet ? 1 : 0;
	}
	TestTrue(TEXT("at least 4 Sweet scenes (Sweet-only players get variety)"), Sweet >= 4);
	return true;
}

#endif
