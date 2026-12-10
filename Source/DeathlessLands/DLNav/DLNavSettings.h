// Settings for the runtime navmesh around heroes (navmesh pack, 6 Dec 2026). Project Settings > Game > DeathlessLands Navigation.
// The navmesh itself (tile size, agent, invokers-only mode) is configured in DefaultEngine.ini, see the navmesh README.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLNavSettings.generated.h"

class UNavArea;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Navigation"))
class DEATHLESSLANDS_API UDLNavSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLNavSettings();
	static const UDLNavSettings* Get() { return GetDefault<UDLNavSettings>(); }

	// ---- Invokers (navmesh is only built around these) ----

	/** Give every player-controlled pawn a navigation invoker (server / single player). */
	UPROPERTY(Config, EditAnywhere, Category = "Invokers") bool bHeroInvokers = true;
	/**
	 * Navmesh radius around each hero. 0 = automatic: the largest of the enemy wake radius, the enemy spawner activate
	 * radius, the raid "real march" radius and the townsfolk despawn distance, plus AutoMargin_m (about 200 m today).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Invokers", meta = (Units = "m", ClampMin = "0")) float HeroGenerationRadius_m = 0.f;
	UPROPERTY(Config, EditAnywhere, Category = "Invokers", meta = (Units = "m", ClampMin = "0")) float AutoMargin_m = 20.f;
	/** Tiles are dropped once the hero is this much farther away than the generation radius (no rebuild flicker at the edge). */
	UPROPERTY(Config, EditAnywhere, Category = "Invokers", meta = (Units = "m", ClampMin = "0")) float RemovalExtra_m = 60.f;
	/** Seconds between checks for new hero pawns (respawn, hero switch, mount). */
	UPROPERTY(Config, EditAnywhere, Category = "Invokers", meta = (Units = "s", ClampMin = "0.1")) float PawnScanInterval_s = 1.f;

	// ---- Areas ----

	/** Set the nav area of every WaterBody at begin play (rivers walkable but dear, lakes/ocean no navmesh). */
	UPROPERTY(Config, EditAnywhere, Category = "Areas") bool bConfigureWaterBodies = true;
	UPROPERTY(Config, EditAnywhere, Category = "Areas") TSoftClassPtr<UNavArea> RiverArea;
	UPROPERTY(Config, EditAnywhere, Category = "Areas") TSoftClassPtr<UNavArea> LakeArea;
	UPROPERTY(Config, EditAnywhere, Category = "Areas") TSoftClassPtr<UNavArea> OceanArea;
	/** Actors tagged DLNav:<Name> get a nav modifier with that area (Water, Hazard, Steep, Block). */
	UPROPERTY(Config, EditAnywhere, Category = "Areas") bool bTaggedModifiers = true;

	// ---- Self test (DL.Nav.SelfTest / -DLNavSelfTest[=Sites]) ----

	/** Spawn points within this distance of a test site are checked at that site. */
	UPROPERTY(Config, EditAnywhere, Category = "SelfTest", meta = (Units = "m")) float SelfTestSiteRadius_m = 150.f;
	/** Give up waiting for a site's terrain + navmesh after this long (the site is reported as TIMEOUT). */
	UPROPERTY(Config, EditAnywhere, Category = "SelfTest", meta = (Units = "s")) float SelfTestSiteTimeout_s = 90.f;
	/** A spawn point counts as on the navmesh when the navmesh is within this height of it. */
	UPROPERTY(Config, EditAnywhere, Category = "SelfTest", meta = (Units = "cm")) float SelfTestMaxHeightError_cm = 150.f;
	/** RESULT: OK needs at least these shares (0..1). */
	UPROPERTY(Config, EditAnywhere, Category = "SelfTest") float SelfTestMinOnNav = 0.95f;
	UPROPERTY(Config, EditAnywhere, Category = "SelfTest") float SelfTestMinPathOK = 0.90f;

	/** The hero invoker radius in cm after the automatic rule. */
	float GetHeroGenerationRadiusCm() const;
};
