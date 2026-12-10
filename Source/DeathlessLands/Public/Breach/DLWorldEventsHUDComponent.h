// DeathlessLands (g7 R5) - world events on the canvas HUD and the minimap (breaches README: "clients bind
// OnMarkersChanged / OnAnnouncement in the HUD and map").
// On the PlayerController (DLHosts), local player only:
//   - announcements (Breach opened, raid horn, march begun, victory...) as a banner under the top of the screen, with
//     a UI.Notify sound; several in a row queue up
//   - world-event markers (UDLWorldEventsComponent::GetMarkers) as diamonds over the world with label, distance and
//     time left; raids, marches and world bosses also get an arrow at the screen edge when off screen
//   - GetMinimapMarkers: the same markers for UDLMinimapWidget (it appends them to its quest markers)
// ADLHUD::DrawHUD calls DrawHUD.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Breach/DLBreachTypes.h"
#include "HUD/DLHUDTypes.h"
#include "DLWorldEventsHUDComponent.generated.h"

class AHUD;
class UDLWorldEventsComponent;

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLWorldEventsHUDComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLWorldEventsHUDComponent();

	void DrawHUD(AHUD* HUD, float UIScale);

	/** World-event markers for the minimap / world map (Breach, WorldEvent and Boss kinds). Any machine. */
	static TArray<FDLHUDMapMarker> GetMinimapMarkers(const UObject* WorldContext);
	/** Marker colour by kind / tier (also used by the minimap). */
	static FLinearColor GetMarkerColor(const FDLWorldEventMarker& Marker);
	/** "Breach III", "Town raid", "World boss"... when the marker has no Label. */
	static FText GetMarkerTitle(const FDLWorldEventMarker& Marker);

	/** Markers farther than this are not drawn on screen (edge arrows for raids / world bosses ignore it). */
	UPROPERTY(EditAnywhere, Category = "World Events", meta = (Units = "m")) float ScreenMarkerRange_m = 1500.f;
	UPROPERTY(EditAnywhere, Category = "World Events") float BannerSeconds = 6.f;

protected:
	UFUNCTION() void HandleAnnouncement(EDLWorldAnnouncement Kind, const FText& Text, FVector Location);

private:
	void TryBind();
	void DrawBanner(AHUD* HUD, float UIScale);
	void DrawMarkers(AHUD* HUD, float UIScale);

	struct FBanner
	{
		EDLWorldAnnouncement Kind = EDLWorldAnnouncement::BreachOpened;
		FText Text;
		double ShownAt = -1.0;
	};
	TArray<FBanner> Banners;
	TWeakObjectPtr<UDLWorldEventsComponent> Bound;
};
