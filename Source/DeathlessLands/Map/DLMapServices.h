// DeathlessLands - map_icons_8dec pack (8 Dec 2026): town service icons for the minimap and the world map.
//
// Whitie 8 Dec: "in towns make sure to add minimap icons to shops and crafters and enchanter".
// Every town NPC row in DT_WorldSpawns has a Services column ("Vendor;BuyBack", "Craft", "Enchant", "Stable", "Rest",
// "Ferry" ...). This client-side world subsystem turns those into map markers:
//   * the hidden, always-loaded spawn points (TargetPoints tagged DLSpawn / Kind:NPC / Id:<Name>) + the table row give
//     every service NPC in the world, also towns that are not streamed in;
//   * live ADLTownNPC actors (replicated Services) fill in anything the points miss.
// One icon per NPC, picked by priority: Enchanter > Blacksmith > Crafter > Stable > Inn > Merchant > Travel.
// Markers are only returned where the fog of war is uncovered (the map is uncovered by travelling).
// Refreshed at most once per second; spawn points are re-scanned every 20 s until found, then every 2 min.
// Not created on a dedicated server.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "HUD/DLHUDTypes.h"
#include "DLMapServices.generated.h"

class UDataTable;

struct FDLMapService
{
	FName Id;
	FVector Location = FVector::ZeroVector;
	EDLMinimapMarkerKind Kind = EDLMinimapMarkerKind::Vendor;
	FText Label;            // "Grim Tallow · Merchant"
};

UCLASS()
class DEATHLESSLANDS_API UDLMapServicesSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLMapServicesSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	/** All known service NPCs (revealed or not). Cheap: refreshes at most once per second. */
	const TArray<FDLMapService>& GetServices();

	/** Appends service markers that are uncovered by the fog (Color white = use the icon's own colours). */
	static void AppendServiceMarkers(const UObject* WorldContext, TArray<FDLHUDMapMarker>& Out);

	/** "Vendor;BuyBack" -> Vendor. False when the NPC offers nothing that gets a map icon (quests, board, duel...). */
	static bool ClassifyServices(const FString& Services, EDLMinimapMarkerKind& OutKind);
	/** "Merchant", "Blacksmith", "Enchanter" ... */
	static FText ServiceName(EDLMinimapMarkerKind Kind);
	static bool IsServiceKind(EDLMinimapMarkerKind Kind);

private:
	void Refresh();
	void ScanSpawnPoints();
	void Add(FName Id, const FVector& Location, const FString& Services, const FString& FallbackLabel);

	UPROPERTY(Transient) TObjectPtr<UDataTable> SpawnTable;
	TMap<FName, FDLMapService> ById;
	TArray<FDLMapService> Cached;
	double NextRefresh = 0.0;
	double NextPointScan = 0.0;
	bool bPointsFound = false;
	bool bTableTried = false;
};
