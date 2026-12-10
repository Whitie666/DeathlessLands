// Project Settings > Game > DeathlessLands Core Systems. Saved to Config/DefaultGame.ini.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "CoreSystems/DLCoreTypes.h"
#include "DLCoreSystemsSettings.generated.h"

class UDataTable;
class UGameplayEffect;
class UMaterialParameterCollection;
class UNiagaraSystem;
class ADLGraveActor;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Core Systems"))
class DEATHLESSLANDS_API UDLCoreSystemsSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLCoreSystemsSettings();

	static const UDLCoreSystemsSettings* Get() { return GetDefault<UDLCoreSystemsSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---------------- Death and revive ----------------

	/** Free revives a new character gets per life (Whitie 3 Dec: 1). The lvl 50 black quest adds +1 via UDLDeathComponent::AddFreeRevives. */
	UPROPERTY(Config, EditAnywhere, Category = "Death", meta = (ClampMin = "0"))
	int32 FreeRevivesPerLife = 1;

	/** Seconds a downed hero can be revived (Revive skill or own free revive). Whitie: within 1 minute. */
	UPROPERTY(Config, EditAnywhere, Category = "Death", meta = (ClampMin = "5"))
	float ReviveWindowSeconds = 60.f;

	/** Fraction of max HP restored on revive (guess). Passed to ReviveHealEffect as SetByCaller Data.ReviveHealthFraction. */
	UPROPERTY(Config, EditAnywhere, Category = "Death", meta = (ClampMin = "0.01", ClampMax = "1"))
	float ReviveHealthFraction = 0.3f;

	/** If true, the free revive fires by itself 2 s after going down. Default false: the player presses "Revive" so they can wait for an ally's Revive skill and keep their free one (guess). */
	UPROPERTY(Config, EditAnywhere, Category = "Death")
	bool bAutoUseFreeRevive = false;

	/** A hero who disconnects while downed dies for good (stops logout-to-dodge-death). Server shutdowns never kill. */
	UPROPERTY(Config, EditAnywhere, Category = "Death")
	bool bLogoutWhileDownedIsPermadeath = true;

	/** Chance per item to break when it goes to the grave (Whitie: 20%). */
	UPROPERTY(Config, EditAnywhere, Category = "Death", meta = (ClampMin = "0", ClampMax = "1"))
	float GraveItemBreakChance = 0.2f;

	/** Seconds the grave stays lootable before it crumbles with whatever is left (loot doc: 2 minutes). */
	UPROPERTY(Config, EditAnywhere, Category = "Death", meta = (ClampMin = "10"))
	float GraveLootWindowSeconds = 120.f;

	/** Max distance (cm) to loot a grave. */
	UPROPERTY(Config, EditAnywhere, Category = "Death")
	float GraveLootRange = 350.f;

	/** BP grave (mesh, VFX, interaction prompt). Falls back to ADLGraveActor. */
	UPROPERTY(Config, EditAnywhere, Category = "Death")
	TSoftClassPtr<ADLGraveActor> GraveClass;

	/** Instant GE that restores HP. Read SetByCaller Data.ReviveHealthFraction (e.g. MMC: MaxHealth * fraction). */
	UPROPERTY(Config, EditAnywhere, Category = "Death")
	TSoftClassPtr<UGameplayEffect> ReviveHealEffect;

	/**
	 * Seconds of damage immunity after ANY revive (free revive, an ally's Revive skill, test commands), so a crowd
	 * cannot down the hero again at once. Server-side: UDLDeathComponent adds State.ReviveProtection for this long and
	 * UDLAttributeSet zeroes hits / skips Health loss while it is present (same guard as the God cheat). 0 = off.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Death", meta = (ClampMin = "0", ClampMax = "30"))
	float ReviveProtectionSeconds = 3.f;

	/** Optional short GE after a revive (e.g. 3 s invulnerability). */
	UPROPERTY(Config, EditAnywhere, Category = "Death")
	TSoftClassPtr<UGameplayEffect> PostReviveEffect;

	// ---------------- Data tables ----------------

	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> WorldRegionsTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> SeasonsTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> WeatherTypesTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> RegionSeasonWeatherTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> ExtremeEventsTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> ExtremeEventRegionsTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> ServerStoryStatesTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> StoryWeatherOverridesTable;

	// ---------------- Calendar and clock ----------------

	/** Real UTC start of Spring (Whitie 3 Dec: week of 30 Nov 2026). Empty = use DT_Seasons.EpochUTC. ISO 8601. */
	UPROPERTY(Config, EditAnywhere, Category = "Clock")
	FString SeasonEpochUtc = TEXT("2026-11-30T00:00:00Z");

	/** Real days per season (Whitie: one week). */
	UPROPERTY(Config, EditAnywhere, Category = "Clock", meta = (ClampMin = "1"))
	int32 RealDaysPerSeason = 7;

	/** One in-game day = 4 real hours. */
	UPROPERTY(Config, EditAnywhere, Category = "Clock", meta = (ClampMin = "60"))
	float RealSecondsPerGameDay = 14400.f;

	/** Time of day for a brand new server save. */
	UPROPERTY(Config, EditAnywhere, Category = "Clock", meta = (ClampMin = "0", ClampMax = "24"))
	float NewServerTimeOfDay = 8.f;

	/** Days into Fall for leaf piles to grow 0 -> 1. */
	UPROPERTY(Config, EditAnywhere, Category = "Clock")
	float LeafPileGrowDays = 3.f;

	// ---------------- Weather ----------------

	/** MPC_World: every world material reads it (snow, wetness, autumn, wind, clouds...). See README for parameter names. */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	TSoftObjectPtr<UMaterialParameterCollection> WorldParameterCollection;

	/** Weathers that may only be rolled at night. */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	TArray<FName> NightOnlyWeathers = { TEXT("W_BloodMoon"), TEXT("W_Aurora") };

	/** Regions where ground snow never accumulates (Winter row: Brass Wastes, Thornreach; Emberfall lava is masked in the material). */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	TArray<FName> NoGroundSnowRegions = { TEXT("R_BrassWastes"), TEXT("R_Thornreach") };

	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	float WeatherBlendMinSeconds = 60.f;

	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	float WeatherBlendMaxSeconds = 120.f;

	/** Client smoothing time constant when walking across a region border (about 3x this to fully settle). */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	float RegionBorderBlendTau = 20.f;

	/** Wetness rises/dries per real minute toward the weather's WetnessTarget. */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	float WetPerMinute = 0.25f;

	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	float DryPerMinute = 0.08f;

	/** Multiplies DT_WeatherTypes.FogDensity before it is written to the height fog. */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	float FogDensityScale = 1.f;

	/** Niagara per DT_WeatherTypes.Precipitation value (Rain, Snow, Ash, Petals, Embers, Sand). Needs a float user param "Rate" (0..1). Keep them camera-local and GPU (perf rules). */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	TMap<FName, TSoftObjectPtr<UNiagaraSystem>> PrecipitationSystems;

	/** Falling leaves around the local player in Fall. User param "Rate" = DT_Seasons.LeafFall. Cap 300 particles in the asset. */
	UPROPERTY(Config, EditAnywhere, Category = "Weather")
	TSoftObjectPtr<UNiagaraSystem> FallingLeavesSystem;

	// ---------------- Extreme events / hazards ----------------

	/** Which hazard each DT_ExtremeEvents row applies. */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	TMap<FName, EDLHazardType> EventHazards = { { TEXT("EX_DeepFrost"), EDLHazardType::Freezing }, { TEXT("EX_Heatwave"), EDLHazardType::Overheating } };

	/** +1 stack per this many seconds while exposed (divided by region strength, so x1.5 regions stack faster). */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	float HazardStackSeconds = 10.f;

	/** -1 stack per this many seconds while protected or after the event (guess). */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	float HazardDecaySeconds = 5.f;

	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	int32 HazardMaxStacks = 10;

	/** Stacking GE (AggregateByTarget, limit 10): -3% move/attack speed per stack. */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	TSoftClassPtr<UGameplayEffect> FreezingStackEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_CoreFreezingStack"))); // R5: native default (DLCoreSystemsEffects.h)

	/** Stacking GE (AggregateByTarget, limit 10): -3% mana/stamina regen per stack. */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	TSoftClassPtr<UGameplayEffect> OverheatingStackEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_CoreOverheatingStack"))); // R5: native default (DLCoreSystemsEffects.h)

	/** Infinite periodic GE applied at max stacks: 2% max HP every 5 s. */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	TSoftClassPtr<UGameplayEffect> ExposureDamageEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_CoreWeatherExposure"))); // R5: native default (DLCoreSystemsEffects.h)

	/** Default heat source radius (cm) when a UDLHeatSourceComponent leaves Radius at 0. */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	float DefaultHeatRadius = 800.f;

	/** Trace channel for the roof check (indoors / under a roof). Make foliage ignore it if trees should not count as a roof for Deep Frost. */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	TEnumAsByte<ECollisionChannel> RoofTraceChannel = ECC_Visibility;

	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	float RoofTraceLength = 2500.f;

	/** Trace channel toward the sun for Heatwave shade (trees count). */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	TEnumAsByte<ECollisionChannel> SunTraceChannel = ECC_Visibility;

	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	float SunTraceLength = 20000.f;

	/** Fraction of an event a hero must spend protected outdoors to fire OnExtremeEventSurvived (achievements Torchbearer / Shirtless in the Sun). Guess. */
	UPROPERTY(Config, EditAnywhere, Category = "Hazards")
	float AchievementProtectedFraction = 0.5f;

	// ---------------- Save ----------------

	UPROPERTY(Config, EditAnywhere, Category = "Save")
	FString ServerWorldSaveSlot = TEXT("DL_ServerWorld");

	UPROPERTY(Config, EditAnywhere, Category = "Save", meta = (ClampMin = "30"))
	float AutoSaveIntervalSeconds = 300.f;

	// ---------------- Hero save (server only, UDLHeroSaveSubsystem; Whitie 4 Dec decision 2) ----------------

	/** Server-side hero saves keyed by Epic account + hero slot. Off = every join is a new hero (old behaviour). */
	UPROPERTY(Config, EditAnywhere, Category = "Save")
	bool bHeroSaveEnabled = true;

	/** Hero save file name prefix: <Prefix>[PIE|Solo]_<MD5 of the account key>_<hero slot>.sav in Saved/SaveGames on the server. */
	UPROPERTY(Config, EditAnywhere, Category = "Save")
	FString HeroSaveSlotPrefix = TEXT("DLHero");

	/** Seconds between hero autosaves (also saved ~2 s after a level-up or quest completion, on logout and on shutdown). */
	UPROPERTY(Config, EditAnywhere, Category = "Save", meta = (ClampMin = "15"))
	float HeroAutoSaveIntervalSeconds = 60.f;

	/** Heroes one Epic account can keep on the server (join URL option ?DLHeroSlot=N picks one). 1 = one hero per account (guess: the creator makes one living hero). */
	UPROPERTY(Config, EditAnywhere, Category = "Save", meta = (ClampMin = "1", ClampMax = "8"))
	int32 HeroSlotsPerAccount = 1;
};
