// DeathlessLands - map_journal pack (7 Dec 2026): bakes the map tile pyramid (DA_MapTiles) from the real world.
//
// Run in a game session on the real map (Play Solo, not -nullrhi), at midday, from the console:
//     dl.Map.Bake                 whole 16 km world, 1 m per pixel, 2048 px tiles, levels 0..3  (85 tiles, ~15-40 min)
//     dl.Map.Bake test            one level-0 tile under the hero, to check height / exposure first
//     dl.Map.Bake mpp=2 ev=1.5 z=180000 level=1 settle=90
// A top-down orthographic scene capture flies over the world tile by tile. A World Partition streaming source on the
// capture actor loads the cells under it; each tile waits until that streaming is complete plus some settle frames
// (LODs, virtual textures). Fog, clouds, characters and particles are hidden. PNGs go to Saved\MapBake\L<n>\ plus
// bake.json; Tools\map\import_map_tiles.py turns them into /Game/UI/Map/Tiles and DA_MapTiles.
// Not in Shipping builds. dl.Map.Bake stop cancels.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLMapBake.generated.h"

class ASceneCapture2D;
class UTextureRenderTarget2D;
class UWorldPartitionStreamingSourceComponent;

UCLASS()
class DEATHLESSLANDS_API UDLMapBakeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual void Deinitialize() override;

	void Start(const TArray<FString>& Args);
	void Stop(const TCHAR* Why);
	bool IsRunning() const { return bRunning; }

private:
	struct FJob { int32 Level = 0; int32 X = 0; int32 Y = 0; };
	void BeginJob();
	void CaptureJob();
	void Finish();

	UPROPERTY(Transient) TObjectPtr<ASceneCapture2D> Capture;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Target;
	UPROPERTY(Transient) TObjectPtr<UWorldPartitionStreamingSourceComponent> Streaming;

	TArray<FJob> Jobs;
	int32 JobIndex = 0;
	int32 Frames = 0;
	double JobStart = 0.0;
	double BakeStart = 0.0;
	bool bRunning = false;
	bool bStreamedIn = false;
	int32 SettledFrames = 0;

	// parameters
	FVector2D OriginCm = FVector2D(-800000.0, -800000.0);
	float WorldMeters = 16000.f;
	float MetersPerPx = 1.f;
	int32 TileTexels = 2048;
	int32 MaxLevel = 3;
	float CaptureZ = 150000.f;
	float ExposureEV = 0.f;
	bool bManualExposure = false;
	int32 SettleFrames = 60;
	float StreamTimeout = 60.f;
	FString OutDir;
};
