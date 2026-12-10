// DeathlessLands - quest_markers_autostart pack: quick checks that need no world (run with the other DeathlessLands.* tests).
#include "Misc/AutomationTest.h"
#include "Quests/DLQuestMarkerDraw.h"
#include "Quests/DLQuestSettings.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLQuestMarkerShapesTest, "DeathlessLands.Quests.MarkersAndStarter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDLQuestMarkerShapesTest::RunTest(const FString& Parameters)
{
	using namespace DLQuestMarkerDraw;
	// One shape per quest type (colour-blind rule of UMG spec §7a): all five differ.
	TSet<uint8> Shapes;
	for (EQuestMarker T : { EQuestMarker::Yellow, EQuestMarker::Green, EQuestMarker::Blue, EQuestMarker::Red, EQuestMarker::Black })
	{
		Shapes.Add((uint8)ShapeFor(T));
	}
	TestEqual(TEXT("five different shapes"), Shapes.Num(), 5);
	TestEqual(TEXT("campaign is a diamond"), (uint8)ShapeFor(EQuestMarker::Yellow), (uint8)EShape::Diamond);
	TestEqual(TEXT("world event is a hexagon"), (uint8)ShapeFor(EQuestMarker::Green, true), (uint8)EShape::Hexagon);

	// Every outline is finite, has enough points for a fan, and stays inside its box (radius ~1, small overshoot ok).
	for (uint8 S = 0; S <= (uint8)EShape::Hexagon; ++S)
	{
		const TArray<FVector2D> P = ShapePoints((EShape)S, FVector2D(100.f, 100.f), 20.f);
		TestTrue(FString::Printf(TEXT("shape %d has points"), S), P.Num() >= 4);
		for (const FVector2D& V : P)
		{
			TestTrue(FString::Printf(TEXT("shape %d inside box"), S), FMath::Abs(V.X - 100.f) <= 22.f && FMath::Abs(V.Y - 100.f) <= 22.f);
		}
	}

	// The first campaign quest is given on spawn by default.
	const UDLQuestSettings* Set = UDLQuestSettings::Get();
	TestTrue(TEXT("auto start on"), Set->bAutoStartStarterQuests);
	TestTrue(TEXT("Q_Y00_01 is a starter quest"), Set->StarterQuests.Contains(FName(TEXT("Q_Y00_01"))));
	TestTrue(TEXT("campaign markers reach at least as far as the rest"), Set->CampaignMarkerRange_m >= Set->NPCMarkerRange_m);
	return true;
}

#endif
