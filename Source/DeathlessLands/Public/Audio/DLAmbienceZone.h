// A sound zone placed in the level (Market Green, Millrace, Swamp, Silent Abbey ...). Points at a DT_AmbienceZones row.
// ue_python/place_ambience_zones.py places one per district/town from the region packs; add more by hand.
// The highest Priority zone that contains the listener wins; outside every zone the region-wide row plays.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLAmbienceZone.generated.h"

class USphereComponent;
class UBoxComponent;

UCLASS(meta = (DisplayName = "DL Ambience Zone"))
class DEATHLESSLANDS_API ADLAmbienceZone : public AActor
{
	GENERATED_BODY()

public:
	ADLAmbienceZone();

	/** Row in DT_AmbienceZones (AMB_GV_MarketGreen). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambience") FName ZoneRow;
	/** Higher wins when zones overlap (town 10, district 20, building interior 30). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambience") int32 Priority = 20;
	/** Use the box instead of the sphere (long streets, interiors). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambience") bool bUseBox = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ambience") TObjectPtr<USphereComponent> Sphere;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ambience") TObjectPtr<UBoxComponent> Box;

	bool ContainsPoint(const FVector& P) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
};

/** Keeps the zones that are loaded right now (client only). */
UCLASS()
class DEATHLESSLANDS_API UDLAmbienceZoneSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer); }
	void Register(ADLAmbienceZone* Z) { Zones.AddUnique(Z); }
	void Unregister(ADLAmbienceZone* Z) { Zones.Remove(Z); }
	/** Best zone containing the point, or null. */
	ADLAmbienceZone* FindZoneAt(const FVector& P) const;
private:
	TArray<TWeakObjectPtr<ADLAmbienceZone>> Zones;
};
