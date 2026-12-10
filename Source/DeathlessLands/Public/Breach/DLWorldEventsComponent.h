// Replicated world-event state for every client: map markers (Breaches, SS march, raids, bosses) and
// one-shot announcements (horn, banners). Lives on the GameState (add it to BP_GameState; the director
// adds one at runtime if it is missing). Clients bind OnMarkersChanged / OnAnnouncement in the HUD and map.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Breach/DLBreachTypes.h"
#include "DLWorldEventsComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLMarkersChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FDLAnnouncementEvent, EDLWorldAnnouncement, Kind, const FText&, Text, FVector, Location);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLWorldEventsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLWorldEventsComponent();

	UFUNCTION(BlueprintPure, Category = "World Events", meta = (WorldContext = "WorldContext"))
	static UDLWorldEventsComponent* GetWorldEvents(const UObject* WorldContext);

	// ---- Server ----------------------------------------------------------------------------------

	void UpsertMarker(const FDLWorldEventMarker& Marker);
	void RemoveMarker(int32 Id);
	void Announce(EDLWorldAnnouncement Kind, const FText& Text, const FVector& Location);

	// ---- Clients and server -----------------------------------------------------------------------

	UFUNCTION(BlueprintPure, Category = "World Events") const TArray<FDLWorldEventMarker>& GetMarkers() const { return Markers.Items; }
	UFUNCTION(BlueprintPure, Category = "World Events") bool FindMarker(int32 Id, FDLWorldEventMarker& Out) const;
	/** Remaining seconds of a marker, counted down locally since the last update. */
	UFUNCTION(BlueprintPure, Category = "World Events") float GetLiveRemaining(const FDLWorldEventMarker& Marker) const;

	UPROPERTY(BlueprintAssignable) FDLMarkersChanged OnMarkersChanged;
	UPROPERTY(BlueprintAssignable) FDLAnnouncementEvent OnAnnouncement;

	void NotifyMarkersChanged();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

	UFUNCTION(NetMulticast, Reliable) void MulticastAnnounce(EDLWorldAnnouncement Kind, const FText& Text, FVector_NetQuantize Location);

	UPROPERTY(Replicated) FDLWorldEventMarkerArray Markers;

	/** Client-local time each marker was last received (for the local countdown). */
	TMap<int32, double> ReceivedAt;
	friend struct FDLWorldEventMarkerArray;
};
