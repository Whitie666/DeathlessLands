// Project Settings > Game > DeathlessLands Clouds. Saved to Config/DefaultGame.ini [/Script/DeathlessLands.DLCloudSettings].
// weather_clouds pack (8 Dec 2026): the volumetric cloud layer follows the weather (UDLCloudDriverSubsystem).
// Kept in its own class so it merges without touching UDLAtmosphereSettings / UDLCoreSystemsSettings.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLCloudSettings.generated.h"

class UMaterialInterface;

/** One cloud look on the coverage ramp: at this coverage the clouds look exactly like this material instance. */
USTRUCT(BlueprintType)
struct FDLCloudKey
{
	GENERATED_BODY()

	/** 0 = clearest look, 1 = full storm. Keys must be sorted by coverage (they are sorted at load anyway). */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds", meta = (ClampMin = "0", ClampMax = "1"))
	float Coverage = 0.f;

	/** A material instance of the cloud master (StylizedVolClouds presets). All keys should share one parent. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds")
	TSoftObjectPtr<UMaterialInterface> Material;

	FDLCloudKey() = default;
	FDLCloudKey(float InCoverage, const TCHAR* InPath) : Coverage(InCoverage), Material(FSoftObjectPath(InPath)) {}
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Clouds"))
class DEATHLESSLANDS_API UDLCloudSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLCloudSettings();

	static const UDLCloudSettings* Get() { return GetDefault<UDLCloudSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** Master switch (also console dl.Clouds.Enable 0/1). Off = the level's own cloud material stays as placed. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds")
	bool bEnabled = true;

	/** Coverage ramp. Parameters are blended between neighbouring keys (scalars + vectors); textures switch at the midpoint.
	 *  Default = the owned StylizedVolClouds presets that share one noise texture, so the blend has no visible pop. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds")
	TArray<FDLCloudKey> CoverageKeys = {
		FDLCloudKey(0.0f, TEXT("/Game/StylizedVolClouds/Materials/MI/MI_VolumetricCloud_LittleCloudy.MI_VolumetricCloud_LittleCloudy")),
		FDLCloudKey(0.5f, TEXT("/Game/StylizedVolClouds/Materials/MI/MI_VolumetricCloud_Cloudy.MI_VolumetricCloud_Cloudy")),
		FDLCloudKey(1.0f, TEXT("/Game/StylizedVolClouds/Materials/MI/MI_VolumetricCloud_Storm.MI_VolumetricCloud_Storm")),
	};

	/** Blended in on top of the ramp when the weather fog is thick (W_Fog, sandstorm, blizzard). Empty = no fog look. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Fog")
	TSoftObjectPtr<UMaterialInterface> FogMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/StylizedVolClouds/Materials/MI/MI_VolumetricCloud_Foggy.MI_VolumetricCloud_Foggy")));

	/** Weather fog density (DT_WeatherTypes FogDensity, before FogDensityScale) where the fog look starts / is full. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Fog") float FogLookStart = 0.02f;
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Fog") float FogLookFull = 0.06f;
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Fog", meta = (ClampMin = "0", ClampMax = "1")) float FogLookMaxWeight = 0.8f;

	/** Even W_Clear keeps some fair-weather clouds (Whitie 8 Dec: "too sunny, almost no clouds"). Visual only: the sun
	 *  intensity still follows the weather table. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Variety", meta = (ClampMin = "0", ClampMax = "1"))
	float FairWeatherMinCoverage = 0.22f;

	/** Slow drift up and down around the weather's coverage, so two clear hours never look the same. Same on every
	 *  client (seeded by region + server time), no replication. 0 = off. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Variety", meta = (ClampMin = "0", ClampMax = "0.5"))
	float VariationAmplitude = 0.14f;

	/** Seconds for one slow swing of the drift. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Variety", meta = (ClampMin = "60"))
	float VariationPeriodSeconds = 900.f;

	/** Used when the weather system has no data (tables missing in a build): clouds still look like a normal day. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Variety", meta = (ClampMin = "0", ClampMax = "1"))
	float NoWeatherCoverage = 0.38f;

	/** Seconds to ease toward a new coverage (region border and weather blends are already smooth; this hides drift steps). */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Variety", meta = (ClampMin = "0.1"))
	float SmoothSeconds = 6.f;

	/** Parameters whose name contains one of these are NOT blended (kept from the first key). Wind speeds in the cloud
	 *  material are multiplied by time, so blending them makes the clouds jump across the sky. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Parameters")
	TArray<FString> FrozenParameterSubstrings = { TEXT("Wind") };

	/** Fallback parameter names if the material cannot list its parameters in this build (tried as scalar and vector). */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Parameters")
	TArray<FName> FallbackParameterNames = {
		TEXT("Cloud Color"), TEXT("Cloud Detail Control"), TEXT("Folloff Control"), TEXT("Mask Control"),
		TEXT("Offset Clouds"), TEXT("Offset Mask"), TEXT("Tiling"), TEXT("Density") };

	// ---------------- Cost (scalable) ----------------

	/** Ray-march sample scale per Effects quality 0 Low, 1 Medium, 2 High, 3 Epic (4 Cinematic uses Epic). */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Scalability")
	TArray<float> ViewSampleScaleByQuality = { 0.35f, 0.55f, 0.8f, 1.0f };

	/** Cloud shadow ray samples per quality (ground shadows of clouds). */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Scalability")
	TArray<float> ShadowSampleScaleByQuality = { 0.25f, 0.5f, 0.75f, 1.0f };

	/** Reflection captures (sky light real-time capture) per quality. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Scalability")
	TArray<float> ReflectionSampleScaleByQuality = { 0.25f, 0.4f, 0.6f, 0.8f };

	/** Clouds cast moving shadows on the ground from this Effects quality up (0 = always). Low skips them. */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Scalability", meta = (ClampMin = "0", ClampMax = "3"))
	int32 CloudShadowsMinQuality = 1;

	/** Sun cloud-shadow strength at coverage 0 and 1 (darker ground under a full storm). */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Sun") float CloudShadowStrengthClear = 0.45f;
	UPROPERTY(Config, EditAnywhere, Category = "Clouds|Sun") float CloudShadowStrengthOvercast = 1.0f;

	/** Spawn a cloud layer at runtime when the map has none (uses the first key). */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds")
	bool bSpawnCloudsIfMissing = true;

	/** Material updates per second (cheap: a dynamic instance parameter push only when values move). */
	UPROPERTY(Config, EditAnywhere, Category = "Clouds", meta = (ClampMin = "1", ClampMax = "30"))
	float UpdateHz = 5.f;
};
