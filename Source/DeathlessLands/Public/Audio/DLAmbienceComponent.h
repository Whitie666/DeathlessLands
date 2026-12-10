// Ambience for the local player: region/zone beds (day/night), weather loops (rain, wind, sand, ash),
// thunder with distance delay, rain-on-roof when under cover, random spot one-shots around the listener
// (birds, bells, howls; filtered by day/night/season), underwater and mute-all mixes.
// Add to the PlayerController BP. Does nothing on the server or for remote controllers.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Audio/DLAudioTypes.h"
#include "DLAmbienceComponent.generated.h"

class UAudioComponent;
class ADLAmbienceZone;

UCLASS(ClassGroup = (Audio), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLAmbienceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLAmbienceComponent();

	/** Current zone row (or the region row). Used by the music component for Town/Dungeon. */
	const FDLAmbienceZoneRow* GetCurrentRow() const { return CurrentRow; }
	UFUNCTION(BlueprintPure, Category = "Ambience") FName GetCurrentRowName() const { return CurrentRowName; }
	UFUNCTION(BlueprintPure, Category = "Ambience") FName GetCurrentRegion() const { return CurrentRegion; }
	UFUNCTION(BlueprintPure, Category = "Ambience") bool IsUnderRoof() const { return bUnderRoof; }
	UFUNCTION(BlueprintPure, Category = "Ambience") bool IsUnderwater() const { return bUnderwater; }

	/** Debug: DL.Audio.Ambience shows these. */
	FString GetDebugString() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	struct FLoop
	{
		FName Slot;
		TWeakObjectPtr<UAudioComponent> Comp;
		float Volume = -1.f;
	};

	void BuildRegionIndex();
	void UpdateLoop(FLoop& Loop, FName WantedSlot, float WantedVolume, float Fade);
	void UpdateSpots(float Dt, const FVector& Listener, bool bNight, int32 Season, const FName& Weather);
	void UpdateThunder(float Dt, float ThunderAmount, const FName& Slot);
	bool SpotConditionPasses(const FString& Cond, bool bNight, int32 Season, const FName& Weather) const;
	void OnRegionChanged(FName NewRegion);

	FLoop Bed, Layer, Precip, Wind, Extra;
	const FDLAmbienceZoneRow* CurrentRow = nullptr;
	FName CurrentRowName;
	FName CurrentRegion;
	TMap<FName, FName> RegionDefaultRow;   // R_Greenvale -> AMB_GV_Region
	float SpotTimer = 5.f;
	float ThunderTimer = 10.f;
	float RoofTimer = 0.f;
	bool bUnderRoof = false;
	bool bUnderwater = false;
	bool bMuted = false;
	bool bLocal = false;
};
