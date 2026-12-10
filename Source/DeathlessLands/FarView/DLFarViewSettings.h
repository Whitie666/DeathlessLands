// far_views (8 Dec 2026): long-distance views. Settings for UDLFarViewSubsystem (client only).
// Project Settings > DeathlessLands > Far Views. Values live in DefaultGame.ini [/Script/DeathlessLands.DLFarViewSettings];
// the vista and landmark lists there are written by apply_far_views.py (pack root) from the world tables.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLFarViewSettings.generated.h"

/** Per graphics tier (sg.ViewDistanceQuality 0 Low .. 4 Cinematic). Set at runtime by code, never by Scalability.ini,
 *  so the settings menu and the scalability groups keep working (these CVars are not in any scalability section). */
USTRUCT(BlueprintType)
struct FDLFarViewTier
{
	GENERATED_BODY()

	/** r.LandscapeLODDistributionScale: >1 keeps far hills in finer landscape LODs (silhouettes). Engine default 1. */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") float LandscapeLODDistribution = 1.f;
	/** r.LandscapeLOD0DistributionScale: radius of full-detail landscape around the camera. Engine default 1. */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") float LandscapeLOD0Distribution = 1.f;
	/** r.StaticMeshLODDistanceScale: <1 keeps classic (non-Nanite) LODs finer further out. Engine default 1. */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") float StaticMeshLODDistanceScale = 1.f;
	/** Breach beacons (light columns over every open Breach on the map) are drawn up to this far. 0 = off. */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") float BeaconMaxDistanceM = 6000.f;
	/** Vista labels (town names + distance seen from a vista point) up to this far. */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") float LabelMaxDistanceM = 8000.f;
};

/** One vista point: the top of a climb (tower, spire, giant tree) or an overlook. */
USTRUCT(BlueprintType)
struct FDLVistaPoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config, Category = "Far Views") FName Id;
	/** English name (names stay English in every language, Whitie 6 Dec). */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") FString Name;
	/** Ground point of the vista in UE cm (data metres: x*100, -y*100, z*100). Z is the design ground; the client traces
	 *  the real ground once when it comes near (town relief moved some towns by up to ~20 m). */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") FVector Location = FVector::ZeroVector;
	/** Climb height in metres (0 = overlook: being there is enough). The view opens at 70 % of it. */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") float HeightM = 0.f;
	/** Horizontal radius around the point that counts as "at the vista". */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") float RadiusM = 25.f;
};

/** A place whose name is shown when it is in view from a vista. */
USTRUCT(BlueprintType)
struct FDLFarLandmark
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config, Category = "Far Views") FString Name;
	/** Label anchor in UE cm (design ground + a few tens of metres). */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") FVector Location = FVector::ZeroVector;
	/** Town, Landmark, Megaform. Megaforms are only labelled when bLabelMegaforms is on (not all are built yet). */
	UPROPERTY(EditAnywhere, Config, Category = "Far Views") FName Kind;
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Far Views"))
class DEATHLESSLANDS_API UDLFarViewSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLFarViewSettings();
	static const UDLFarViewSettings* Get() { return GetDefault<UDLFarViewSettings>(); }

	virtual FName GetContainerName() const override { return TEXT("Project"); }
	virtual FName GetCategoryName() const override { return TEXT("DeathlessLands"); }

	/** Index = sg.ViewDistanceQuality (0..4). Missing entries use the last one. */
	UPROPERTY(EditAnywhere, Config, Category = "Tiers") TArray<FDLFarViewTier> Tiers;

	// ---- Distance haze (applied to the map's height fog / sky atmosphere; the weather keeps owning fog DENSITY) ----
	UPROPERTY(EditAnywhere, Config, Category = "Haze") bool bApplyHaze = true;
	/** Height fog never fully hides the far world: mountains and towns stay a faint silhouette even in fog. 1 = engine. */
	UPROPERTY(EditAnywhere, Config, Category = "Haze") bool bOverrideFogMaxOpacity = true;
	UPROPERTY(EditAnywhere, Config, Category = "Haze", meta = (ClampMin = "0.5", ClampMax = "1")) float FogMaxOpacity = 0.92f;
	/** Fog starts this far from the camera (metres): the near town stays crisp, haze builds with distance. */
	UPROPERTY(EditAnywhere, Config, Category = "Haze") bool bOverrideFogStartDistance = true;
	UPROPERTY(EditAnywhere, Config, Category = "Haze") float FogStartDistanceM = 20.f;
	/** Fog thins with height: valleys hazy, peaks clear. Off by default (keeps the map's own value). */
	UPROPERTY(EditAnywhere, Config, Category = "Haze") bool bOverrideFogHeightFalloff = false;
	UPROPERTY(EditAnywhere, Config, Category = "Haze") float FogHeightFalloff = 0.2f;
	/** Sky atmosphere aerial perspective: <1 = less blue haze over distance (far mountains keep contrast). Engine 1. */
	UPROPERTY(EditAnywhere, Config, Category = "Haze") bool bOverrideAerialPerspective = true;
	UPROPERTY(EditAnywhere, Config, Category = "Haze", meta = (ClampMin = "0.1", ClampMax = "3")) float AerialPerspectiveViewDistanceScale = 0.8f;

	// ---- Breach beacons ----
	/** Unlit additive light column, made by Tools/far_views/make_far_view_assets.py. Missing = no beacons (one log line). */
	UPROPERTY(EditAnywhere, Config, Category = "Beacons") FSoftObjectPath BeaconMaterial;
	UPROPERTY(EditAnywhere, Config, Category = "Beacons") FSoftObjectPath BeaconMesh;
	/** Beacons fade out inside this range: the portal's own flames take over (portals replicate within 400 m). */
	UPROPERTY(EditAnywhere, Config, Category = "Beacons") float BeaconNearFadeM = 300.f;
	/** Column height (m) per tier I, II, III, IV, V, S, SS. */
	UPROPERTY(EditAnywhere, Config, Category = "Beacons") TArray<float> BeaconHeightM;
	/** Column colour per tier (HDR-safe: kept under 1, brightness from BeaconIntensity). */
	UPROPERTY(EditAnywhere, Config, Category = "Beacons") TArray<FLinearColor> BeaconColour;
	UPROPERTY(EditAnywhere, Config, Category = "Beacons") float BeaconWidthM = 10.f;
	UPROPERTY(EditAnywhere, Config, Category = "Beacons") float BeaconIntensity = 4.f;

	// ---- Vistas ----
	UPROPERTY(EditAnywhere, Config, Category = "Vistas") TArray<FDLVistaPoint> Vistas;
	UPROPERTY(EditAnywhere, Config, Category = "Vistas") TArray<FDLFarLandmark> Landmarks;
	UPROPERTY(EditAnywhere, Config, Category = "Vistas") bool bLabelMegaforms = false;
	/** Seconds the names stay up after reaching a vista; then the same vista waits VistaCooldownSeconds. */
	UPROPERTY(EditAnywhere, Config, Category = "Vistas") float VistaLabelSeconds = 12.f;
	UPROPERTY(EditAnywhere, Config, Category = "Vistas") float VistaCooldownSeconds = 180.f;

	const FDLFarViewTier& TierFor(int32 ViewDistanceQuality) const;
};
