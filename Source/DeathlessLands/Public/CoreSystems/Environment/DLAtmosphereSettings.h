// Project Settings > Game > DeathlessLands Atmosphere. Saved to Config/DefaultGame.ini.
// Atmosphere pass (6 Dec 2026): per-region sky, lightning, night lights. Kept out of UDLCoreSystemsSettings so it
// merges cleanly with R6.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLAtmosphereSettings.generated.h"

class UDataTable;
class USoundBase;
class UParticleSystem;
class UMaterialInterface;
class UStaticMesh;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Atmosphere"))
class DEATHLESSLANDS_API UDLAtmosphereSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLAtmosphereSettings();

	static const UDLAtmosphereSettings* Get() { return GetDefault<UDLAtmosphereSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** DT_RegionSky (row struct FDLRegionSkyRow). Missing table = no per-region sky (old behaviour). */
	UPROPERTY(Config, EditAnywhere, Category = "Sky")
	TSoftObjectPtr<UDataTable> RegionSkyTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/World/DT_RegionSky.DT_RegionSky")));

	/** Sky light multiplier at full night darkness (NightDarkness 1). */
	UPROPERTY(Config, EditAnywhere, Category = "Night", meta = (ClampMin = "0", ClampMax = "1"))
	float DarkNightSkyLightScale = 0.2f;

	/** Moon multiplier at full night darkness. */
	UPROPERTY(Config, EditAnywhere, Category = "Night", meta = (ClampMin = "0", ClampMax = "1"))
	float DarkNightMoonScale = 0.25f;

	// ---------------- Weather particles: Cascade fallback ----------------

	/** Used for a precipitation type only when DeathlessLands Core Systems has no Niagara system for it. Owned pack
	 *  effects (6 Dec audit). Cascade has no Rate input: the effect is on while the rate is above 0.01. */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	TMap<FName, TSoftObjectPtr<UParticleSystem>> PrecipitationCascade = {
		{ TEXT("Rain"),   TSoftObjectPtr<UParticleSystem>(FSoftObjectPath(TEXT("/Game/ProceduralBuildingGenerator/Effects/Particles/Water/P_RainStorm.P_RainStorm"))) },
		{ TEXT("Snow"),   TSoftObjectPtr<UParticleSystem>(FSoftObjectPath(TEXT("/Game/GothicTemple/Effects/SnowFall/P_SnowFall.P_SnowFall"))) },
		{ TEXT("Ash"),    TSoftObjectPtr<UParticleSystem>(FSoftObjectPath(TEXT("/Game/GothicTemple/Effects/SnowFall/P_SnowFall.P_SnowFall"))) },
		{ TEXT("Sand"),   TSoftObjectPtr<UParticleSystem>(FSoftObjectPath(TEXT("/Game/AdvancedVillagePack/Effects/Pfx_DustParticles.Pfx_DustParticles"))) },
		{ TEXT("Petals"), TSoftObjectPtr<UParticleSystem>(FSoftObjectPath(TEXT("/Game/ProceduralBuildingGenerator/Effects/Leaves/Particle/P_LeavesFallingGently_opt.P_LeavesFallingGently_opt"))) },
		{ TEXT("Embers"), TSoftObjectPtr<UParticleSystem>(FSoftObjectPath(TEXT("/Game/AdvancedVillagePack/Effects/Pfx_DustParticles.Pfx_DustParticles"))) },
	};

	/** Falling leaves in Fall when Core Systems has no Niagara leaves system. */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	TSoftObjectPtr<UParticleSystem> FallingLeavesCascade = TSoftObjectPtr<UParticleSystem>(FSoftObjectPath(TEXT("/Game/ProceduralBuildingGenerator/Effects/Leaves/Particle/P_LeavesFallingGently_opt.P_LeavesFallingGently_opt")));

	// ---------------- Lightning (weathers with Thunder) ----------------

	UPROPERTY(Config, EditAnywhere, Category = "Lightning")
	float LightningMinGapSeconds = 6.f;

	UPROPERTY(Config, EditAnywhere, Category = "Lightning")
	float LightningMaxGapSeconds = 22.f;

	/** Extra sky light intensity during a flash (x base). HDR budget: a flash stays short (0.1-0.2 s). */
	UPROPERTY(Config, EditAnywhere, Category = "Lightning")
	float LightningSkyBoost = 4.f;

	/** Played 0.4-3 s after a flash (distance feel). Empty = no sound from here (the weather audio may play its own). */
	UPROPERTY(Config, EditAnywhere, Category = "Lightning")
	TSoftObjectPtr<USoundBase> ThunderSound;

	// ---------------- Night lights (UDLNightLightSubsystem) ----------------

	/** Lights tagged DL.NightLight switch on when the sun is this many degrees above the horizon or lower. */
	UPROPERTY(Config, EditAnywhere, Category = "Night Lights")
	float LightsOnSunElevationDeg = 6.f;

	/** Seconds to fade a light in or out. */
	UPROPERTY(Config, EditAnywhere, Category = "Night Lights")
	float NightLightFadeSeconds = 3.f;

	/** At most this many night lights are on at once (nearest to the camera). Low tier uses LowTierMaxActive. */
	UPROPERTY(Config, EditAnywhere, Category = "Night Lights")
	int32 MaxActiveNightLights = 48;

	UPROPERTY(Config, EditAnywhere, Category = "Night Lights")
	int32 LowTierMaxActiveNightLights = 12;

	/** Lights further than this (cm) are off. */
	UPROPERTY(Config, EditAnywhere, Category = "Night Lights")
	float NightLightCullDistance = 9000.f;

	// ================= Atmosphere v2 (7 Dec 2026): UDLAtmosphereFXSubsystem =================

	// ---------------- Weather layers (camera-centred cylinders, intensity follows the weather) ----------------

	/** Mesh for the precipitation layers: a capped cylinder 100 cm wide/high with UVs around it (engine shape). */
	UPROPERTY(Config, EditAnywhere, Category = "Weather Layers")
	TSoftObjectPtr<UStaticMesh> PrecipLayerMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder")));

	/** One material per precipitation type (made by Tools/atmosphere_v2/setup_atmosphere_v2.py). Missing type = no layer. */
	UPROPERTY(Config, EditAnywhere, Category = "Weather Layers")
	TMap<FName, TSoftObjectPtr<UMaterialInterface>> PrecipLayerMaterials = {
		{ TEXT("Rain"),   TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Weather/MI_DL_PrecipLayer_Rain.MI_DL_PrecipLayer_Rain"))) },
		{ TEXT("Snow"),   TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Weather/MI_DL_PrecipLayer_Snow.MI_DL_PrecipLayer_Snow"))) },
		{ TEXT("Ash"),    TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Weather/MI_DL_PrecipLayer_Ash.MI_DL_PrecipLayer_Ash"))) },
		{ TEXT("Embers"), TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Weather/MI_DL_PrecipLayer_Embers.MI_DL_PrecipLayer_Embers"))) },
		{ TEXT("Sand"),   TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Weather/MI_DL_PrecipLayer_Sand.MI_DL_PrecipLayer_Sand"))) },
		{ TEXT("Petals"), TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Weather/MI_DL_PrecipLayer_Petals.MI_DL_PrecipLayer_Petals"))) },
	};

	/** Layer radii in cm, near to far. Low effects quality uses the first only, Medium the first two. */
	UPROPERTY(Config, EditAnywhere, Category = "Weather Layers")
	TArray<float> PrecipLayerRadii = { 500.f, 1300.f, 2800.f };

	/** Layer height in cm (centred a little above the camera). */
	UPROPERTY(Config, EditAnywhere, Category = "Weather Layers")
	float PrecipLayerHeight = 4000.f;

	/** Cascade sprites for these types get this material instead of their own (ash must not fall as white snow). */
	UPROPERTY(Config, EditAnywhere, Category = "Weather Layers")
	TMap<FName, TSoftObjectPtr<UMaterialInterface>> PrecipCascadeMaterialOverride = {
		{ TEXT("Ash"),    TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Weather/MI_DL_PrecipSprite_Ash.MI_DL_PrecipSprite_Ash"))) },
		{ TEXT("Embers"), TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Weather/MI_DL_PrecipSprite_Embers.MI_DL_PrecipSprite_Embers"))) },
		{ TEXT("Sand"),   TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Weather/MI_DL_PrecipSprite_Sand.MI_DL_PrecipSprite_Sand"))) },
	};

	/** Above this rate a second Cascade emitter runs ahead of the camera (heavier rain/snow; Cascade has no rate input). */
	UPROPERTY(Config, EditAnywhere, Category = "Weather Layers", meta = (ClampMin = "0", ClampMax = "1"))
	float CascadeSecondLayerRate = 0.65f;

	// ---------------- Night sky (star dome, moon disc, aurora) ----------------

	/** Big sphere around the camera, drawn behind everything (unlit, additive, "is sky"). Empty = off. */
	UPROPERTY(Config, EditAnywhere, Category = "Night Sky")
	TSoftObjectPtr<UStaticMesh> NightSkyMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/EngineSky/SM_SkySphere.SM_SkySphere")));

	UPROPERTY(Config, EditAnywhere, Category = "Night Sky")
	TSoftObjectPtr<UMaterialInterface> NightSkyMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/DeathlessLands/World/Sky/M_DL_NightSky.M_DL_NightSky")));

	/** Sky sphere radius in cm (the mesh is scaled to it from its bounds). Inside the far clip, outside the world. */
	UPROPERTY(Config, EditAnywhere, Category = "Night Sky")
	float NightSkyRadius = 1500000.f;

	/** Aurora strength per region at night (W_Aurora weather raises it to 1). */
	UPROPERTY(Config, EditAnywhere, Category = "Night Sky")
	TMap<FName, float> AuroraRegions = { { TEXT("R_Everfrost"), 0.8f }, { TEXT("R_Frostpeak"), 0.25f } };

	// ---------------- Ambient effects (tag DL.Ambient: chimney smoke, fireflies by day, mist emitters) ----------------

	/** Actors tagged DL.Ambient keep their particle components running only within this distance (cm). */
	UPROPERTY(Config, EditAnywhere, Category = "Ambient")
	float AmbientEffectCullDistance = 25000.f;

	/** At most this many DL.Ambient actors run at once (nearest first). Low effects quality: LowTierMaxAmbient. */
	UPROPERTY(Config, EditAnywhere, Category = "Ambient")
	int32 MaxActiveAmbient = 60;

	UPROPERTY(Config, EditAnywhere, Category = "Ambient")
	int32 LowTierMaxActiveAmbient = 16;

	/** Actors tagged DL.RotateYaw (lighthouse beam) turn this fast, client only. */
	UPROPERTY(Config, EditAnywhere, Category = "Ambient")
	float RotateYawDegPerSec = 24.f;
};
