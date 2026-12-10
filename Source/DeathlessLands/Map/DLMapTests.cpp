// DeathlessLands - map_journal pack: quick checks that need no world (run with the other DeathlessLands.* tests).
#include "Misc/AutomationTest.h"
#include "HUD/DLMinimapWidget.h"
#include "Map/DLMapData.h"
#include "Map/DLWorldMap.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLMapTileConventionTest, "DeathlessLands.Map.TileConvention",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FDLMapTileConventionTest::RunTest(const FString& Parameters)
{
	// Same frame as the quest pack's fog grid: 16 km, top-left at (-800000, -800000) cm, right = +X, down = +Y.
	const UDLMapTileSet* T = GetDefault<UDLMapTileSet>();
	TestEqual(TEXT("world size"), T->WorldSizeMeters, 16000.f);
	const FVector2D TopLeft = T->WorldToMap(FVector(-800000.0, -800000.0, 0.0));
	const FVector2D Centre = T->WorldToMap(FVector::ZeroVector);
	const FVector2D East = T->WorldToMap(FVector(100000.0, 0.0, 0.0));
	TestTrue(TEXT("top-left is 0,0"), TopLeft.Equals(FVector2D::ZeroVector, 0.01));
	TestTrue(TEXT("origin is the map centre"), Centre.Equals(FVector2D(8000.0, 8000.0), 0.01));
	TestTrue(TEXT("+X is map right"), East.X > Centre.X && FMath::IsNearlyEqual(East.Y, Centre.Y));
	// Pyramid: level 0 at the HUD default (0.5 m/px, 2048 px) needs 16 tiles per side, top level fits one tile
	TestEqual(TEXT("L0 tiles"), T->TilesPerSide(0), 16);
	TestEqual(TEXT("L4 tiles"), T->TilesPerSide(4), 1);
	// Marker colours exist for every kind (no white fallbacks for quests)
	TestFalse(TEXT("campaign colour"), UDLMapDataSubsystem::KindColor((uint8)EDLMinimapMarkerKind::QuestCampaign).Equals(FLinearColor::White));
	TestFalse(TEXT("waystone colour"), UDLMapDataSubsystem::KindColor((uint8)EDLMinimapMarkerKind::Waystone).Equals(FLinearColor::White));
	// Window settings default to M
	TestEqual(TEXT("map key"), UDLMapSettings::Get()->WorldMapKey, EKeys::M);
	return true;
}

#endif
