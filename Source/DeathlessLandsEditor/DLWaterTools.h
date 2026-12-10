// Editor helper for Tools/place_water.py: rebuilds a water body's meshes from its current spline.
// A spline set from Python in a commandlet only queues the rebuild, so the saved meshes kept the default spline shape.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DLWaterTools.generated.h"

class AWaterBody;

UCLASS()
class UDLWaterTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Rebuilds the body's water-info, collision and render meshes now. Returns false if the actor has no water body component. */
	UFUNCTION(BlueprintCallable, Category = "Deathless|Water")
	static bool RebuildWaterBody(AWaterBody* WaterBody);

	/**
	 * Gives a lake or ocean moving Gerstner waves (rows of DT_WaterWaves), so the surface rises and falls, swimmers and
	 * floating objects ride it, and buoyancy reads the same heights on the CPU. Lengths in metres. Rivers keep their flow only.
	 */
	UFUNCTION(BlueprintCallable, Category = "Deathless|Water")
	static bool SetGerstnerWaves(AWaterBody* WaterBody, int32 NumWaves, float MinWavelengthM, float MaxWavelengthM, float MinAmplitudeM,
		float MaxAmplitudeM, float Steepness, float DirectionSpreadDeg, float WindAngleDeg, int32 Seed);
};
