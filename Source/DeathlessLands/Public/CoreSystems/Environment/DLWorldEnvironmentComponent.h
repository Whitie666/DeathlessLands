// World clock, real-calendar seasons, per-region weather, snow/wetness and extreme events.
// Add ONE to the GameState (C++ constructor or BP_GameState components list). Server decides; clients only blend visuals.
//
// Server: rolls weather per region from DT_RegionSeasonWeather, applies story overrides, runs the seeded
//         Deep Frost / Heatwave schedule, accumulates snow and wetness, advances game time while players are online.
// Client: reads the region under the camera, blends 60-120 s, writes MPC_World, height fog, sun/moon and
//         camera-local Niagara (precipitation + falling leaves).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CoreSystems/DLCoreTypes.h"
#include "CoreSystems/Environment/DLSeasonCalendar.h"
#include "CoreSystems/Environment/DLAtmosphereTypes.h"
#include "DLWorldEnvironmentComponent.generated.h"

class UDataTable;
class UMaterialParameterCollection;
class UNiagaraSystem;
class UNiagaraComponent;
class UExponentialHeightFogComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
class UPostProcessComponent;
class USoundBase;
class UParticleSystemComponent;
struct FWeatherTypesRow;
struct FSeasonsRow;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnSeasonChanged, EDLSeason, NewSeason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnExtremeEventChanged, const FDLActiveExtremeEvent&, Event);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnRegionWeatherChanged, FName, Region, FName, Weather);
/** Client: a lightning flash near the local camera (Strength 0..2). Atmosphere pass 6 Dec. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnLightningFlash, float, Strength);

/** Visual weather parameters that get blended. */
USTRUCT(BlueprintType)
struct FDLWeatherVisual
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) float CloudCoverage = 0.f;
	UPROPERTY(BlueprintReadOnly) float CloudDensity = 0.f;
	UPROPERTY(BlueprintReadOnly) float FogDensity = 0.f;
	UPROPERTY(BlueprintReadOnly) float Wind = 0.f;
	UPROPERTY(BlueprintReadOnly) float SunIntensityMult = 1.f;
	UPROPERTY(BlueprintReadOnly) float Thunder = 0.f;
	UPROPERTY(BlueprintReadOnly) FName PrecipType;
	UPROPERTY(BlueprintReadOnly) float PrecipRate = 0.f;
	UPROPERTY(BlueprintReadOnly) float Snow = 0.f;
	UPROPERTY(BlueprintReadOnly) float Wetness = 0.f;

	static FDLWeatherVisual Lerp(const FDLWeatherVisual& A, const FDLWeatherVisual& B, float Alpha);
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLWorldEnvironmentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLWorldEnvironmentComponent();

	UFUNCTION(BlueprintPure, Category = "Environment", meta = (WorldContext = "WorldContext"))
	static UDLWorldEnvironmentComponent* Get(const UObject* WorldContext);

	// ---------------- Queries (server + client) ----------------

	UFUNCTION(BlueprintPure, Category = "Environment|Season") EDLSeason GetSeason() const;
	/** 0..1 through the current real-calendar season. */
	UFUNCTION(BlueprintPure, Category = "Environment|Season") float GetSeasonProgress() const;
	UFUNCTION(BlueprintPure, Category = "Environment|Season") float GetDaysIntoSeason() const;
	/** Real UTC unix seconds as the server sees it (clients are synced). */
	int64 GetServerUnixNow() const;

	UFUNCTION(BlueprintPure, Category = "Environment|Clock") float GetTimeOfDayHours() const;
	UFUNCTION(BlueprintPure, Category = "Environment|Clock") bool IsNight() const;
	/** Unit vector from the world toward the sun (Z < 0 at night). */
	UFUNCTION(BlueprintPure, Category = "Environment|Clock") FVector GetSunDirection() const;

	UFUNCTION(BlueprintPure, Category = "Environment|Weather") FName GetRegionAt(const FVector& WorldLocation) const;
	UFUNCTION(BlueprintPure, Category = "Environment|Weather") FName GetWeatherInRegion(FName Region) const;
	UFUNCTION(BlueprintPure, Category = "Environment|Weather") FName GetWeatherAt(const FVector& WorldLocation) const { return GetWeatherInRegion(GetRegionAt(WorldLocation)); }
	UFUNCTION(BlueprintPure, Category = "Environment|Weather") float GetSnowAmount(FName Region) const;
	/** Blended visual parameters for a region right now (no border smoothing). */
	UFUNCTION(BlueprintPure, Category = "Environment|Weather") FDLWeatherVisual GetRegionVisual(FName Region) const;

	UFUNCTION(BlueprintPure, Category = "Environment|Extreme") FDLActiveExtremeEvent GetExtremeEvent() const { return ExtremeEvent; }
	/** 0 = not running here or region spared; 1 normal; 1.5 for x1.5 regions. */
	UFUNCTION(BlueprintPure, Category = "Environment|Extreme") float GetExtremeStrengthInRegion(FName Region) const;
	UFUNCTION(BlueprintPure, Category = "Environment|Extreme") EDLHazardType GetActiveHazardType() const;

	// ---------------- Server admin (console DL.Weather / DL.Time / DL.Season / DL.Extreme) ----------------

	void AdminSetWeather(FName Region, FName Weather, float HoldMinutes);
	void AdminSetTimeOfDay(float Hours);
	/** -1 = back to the real calendar. */
	void AdminSetSeasonOverride(int32 SeasonIndex);
	/** Minutes <= 0 stops an admin event and returns to the seeded schedule. */
	void AdminStartExtremeEvent(FName Event, float Minutes);

	// ---------------- Save (server) ----------------

	void ExportSave(FDLEnvironmentSaveData& Out) const;
	void ImportSave(const FDLEnvironmentSaveData& In);

	// ---------------- Events ----------------

	UPROPERTY(BlueprintAssignable, Category = "Environment") FDLOnSeasonChanged OnSeasonChanged;
	/** Warning (bRunning false), start (true) and end (invalid event). Server + clients. Drive the 15-minute warning banner from here. */
	UPROPERTY(BlueprintAssignable, Category = "Environment") FDLOnExtremeEventChanged OnExtremeEventChanged;
	/** Server + clients, any region. */
	UPROPERTY(BlueprintAssignable, Category = "Environment") FDLOnRegionWeatherChanged OnRegionWeatherChanged;
	/** Client: the weather around the local camera changed (new region or new weather). For music/ambience/thunder audio. */
	UPROPERTY(BlueprintAssignable, Category = "Environment") FDLOnRegionWeatherChanged OnLocalWeatherChanged;
	/** Client: lightning flash near the local camera (atmosphere pass). */
	UPROPERTY(BlueprintAssignable, Category = "Environment") FDLOnLightningFlash OnLightningFlash;

	/** Client: the sun direction actually shown (per-region sky may hold it at dusk, e.g. Kurayami). Gameplay uses GetSunDirection. */
	UFUNCTION(BlueprintPure, Category = "Environment|Clock") FVector GetDisplayedSunDirection() const { return DisplayedSunDir; }
	/** Client: blended per-region night darkness under the camera (0 moonlit, 1 needs a light). */
	UFUNCTION(BlueprintPure, Category = "Environment|Clock") float GetLocalNightDarkness() const { return SmoothedSky.NightDarkness; }

	// ---- Atmosphere v2 (7 Dec 2026): read by UDLAtmosphereFXSubsystem (weather layers, night sky) ----
	/** Client: blended weather visual under the camera, after the per-region sky (what the MPC gets). */
	const FDLWeatherVisual& GetLocalVisual() const { return LocalEffective; }
	FName GetLocalRegion() const { return LocalRegion; }
	FName GetLocalWeather() const { return LocalWeather; }
	/** Client: blended moon colour under the camera (red under Bloodmoon's W_BloodMoon). */
	FLinearColor GetLocalMoonTint() const { return SmoothedSky.MoonTint; }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION() void OnRep_RegionWeather(const TArray<FDLRegionWeatherState>& Old);
	UFUNCTION() void OnRep_ExtremeEvent();
	UFUNCTION() void OnRep_SeasonOverride();

private:
	// ----- shared -----
	void LoadTables();
	const FWeatherTypesRow* FindWeatherRow(FName Weather) const;
	const FSeasonsRow* FindSeasonRow(EDLSeason Season) const;
	const FDLRegionWeatherState* FindRegionState(FName Region) const;
	FDLWeatherVisual VisualForWeather(FName Weather) const;
	float GetServerWorldTime() const;
	float DayLengthFrac() const;
	/** Fallback: value used when DT_Seasons is missing (first start before the table import). */
	float SeasonBlendedValue(TFunctionRef<float(const FSeasonsRow&)> Getter, float Fallback = 0.f) const;

	// ----- server -----
	void ServerTick(float DeltaTime);
	void ServerInitRegions();
	void ServerSeedFreshWorld();
	void ServerUpdateSeason(int64 NowUnix);
	void ServerUpdateExtremeEvent(int64 NowUnix);
	void ServerUpdateRegion(FDLRegionWeatherState& State, float DeltaTime, bool bPlayersOnline, bool bNight);
	void ServerSetRegionWeather(FDLRegionWeatherState& State, FName NewWeather, double HoldSeconds);
	FName ServerRollWeather(FName Region, bool bNight, FName& OutForced) const;
	FName GetForcedWeather(FName Region) const;
	bool IsOverrideActive(const struct FDLStoryWeatherOverrideRow& O) const;
	double RollHoldSeconds(FName Weather) const;
	void ServerSyncClock();
	/** Pushes night (x1.5 under a Blood Moon) and the active weathers to UDLEnemyDirectorSubsystem, only on change. */
	void ServerSyncEnemyDirector(bool bNight);

	// ----- client -----
	void ClientTick(float DeltaTime);
	void ClientApplyMPC(const FDLWeatherVisual& V, FName Region);
	void ClientApplyLights(const FDLWeatherVisual& V);
	void ClientApplyNiagara(const FDLWeatherVisual& V, const FVector& ViewLoc);
	void ClientFindSceneActors();
	// ----- atmosphere pass (per-region sky, lightning, dark nights) -----
	FDLSkyVisual GetRegionSky(FName Region, FName Weather) const;
	FVector ComputeDisplayedSun(const FVector& RealSun, const FDLSkyVisual& Sky) const;
	void ClientUpdateLightning(float DeltaTime, const FDLWeatherVisual& V);
	void ClientApplyNightExposure(float NightAmt);

	// ----- replicated -----
	UPROPERTY(Replicated) int64 ServerUnixAtSync = 0;
	UPROPERTY(Replicated) float ServerWorldTimeAtSync = 0.f;
	UPROPERTY(Replicated) float TimeOfDayAtSync = 8.f;
	/** Game hours per real second, 0 while no player is online (clock paused). */
	UPROPERTY(Replicated) float TimeOfDayRate = 0.f;
	UPROPERTY(ReplicatedUsing = OnRep_SeasonOverride) int8 SeasonOverride = -1;
	UPROPERTY(ReplicatedUsing = OnRep_RegionWeather) TArray<FDLRegionWeatherState> RegionWeather;
	UPROPERTY(ReplicatedUsing = OnRep_ExtremeEvent) FDLActiveExtremeEvent ExtremeEvent;

	// ----- tables (both sides) -----
	UPROPERTY(Transient) TObjectPtr<UDataTable> RegionsTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> SeasonsTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> WeatherTypesTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> RegionSeasonWeatherTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ExtremeEventsTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> ExtremeEventRegionsTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> StoryWeatherOverridesTable;

	struct FRegionRect { FName Name; FBox2D BoxCm; double Area = 0.0; };
	TArray<FRegionRect> RegionRects;
	TMap<FName, TMap<FName, float>> EventRegionStrength; // Event -> Region -> Strength
	int64 EpochUnix = 0;

	// ----- server state -----
	double TimeOfDayExact = 8.0;
	bool bClockWasRunning = false;
	float ClockResyncTimer = 0.f;
	float LogicAccumulator = 1.f; // run logic on the first tick
	/** Last night state / multiplier pushed to the enemy director (-1 = never pushed). */
	int8 EnemyDirectorNight = -1;
	float EnemyDirectorNightMult = 1.f;
	/** Weathers currently reported active to the enemy director (union over all regions). */
	TSet<FName> EnemyDirectorWeathers;
	int64 CurrentSeasonIndex = TNumericLimits<int64>::Min();
	TArray<FDLScheduledExtremeEvent> Schedule;
	FDLScheduledExtremeEvent AdminEvent;
	bool bLoadedFromSave = false;
	FName LastRunningEvent;

	// ----- client state -----
	FName LocalRegion;
	FName LocalWeather;
	FDLWeatherVisual SmoothedVisual;
	bool bHasSmoothed = false;
	float SceneSearchTimer = 0.f;
	EDLSeason LastBroadcastSeason = EDLSeason::Spring;
	bool bSeasonBroadcastOnce = false;

	UPROPERTY(Transient) TObjectPtr<UMaterialParameterCollection> WorldMPC;
	UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> PrecipComponent;
	UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> LeavesComponent;
	UPROPERTY(Transient) TMap<FName, TObjectPtr<UNiagaraSystem>> LoadedPrecipSystems;
	FName PrecipComponentType;
	TWeakObjectPtr<UExponentialHeightFogComponent> Fog;
	TWeakObjectPtr<UDirectionalLightComponent> Sun;
	TWeakObjectPtr<UDirectionalLightComponent> Moon;
	float SunBaseIntensity = -1.f;
	float MoonBaseIntensity = -1.f;

	// ----- atmosphere pass (client) -----
	UPROPERTY(Transient) TObjectPtr<UDataTable> RegionSkyTable;
	UPROPERTY(Transient) TObjectPtr<UPostProcessComponent> NightExposurePPC;
	UPROPERTY(Transient) TObjectPtr<USoundBase> ThunderSoundObj;
	/** Cascade fallbacks for weather particles (owned packs) when no Niagara system is set. */
	UPROPERTY(Transient) TObjectPtr<UParticleSystemComponent> PrecipCascade;
	UPROPERTY(Transient) TObjectPtr<UParticleSystemComponent> LeavesCascade;
	FName PrecipCascadeType;
	/** Atmosphere v2: second emitter for heavy precipitation (rate above CascadeSecondLayerRate). */
	UPROPERTY(Transient) TObjectPtr<UParticleSystemComponent> PrecipCascade2;
	FDLWeatherVisual LocalEffective;
	TWeakObjectPtr<USkyLightComponent> SkyLight;
	float SkyLightBaseIntensity = -1.f;
	FLinearColor SunBaseColor = FLinearColor::White;
	FLinearColor MoonBaseColor = FLinearColor::White;
	FLinearColor FogBaseInscatter = FLinearColor::White;
	bool bFogBaseKnown = false;
	FDLSkyVisual SmoothedSky;
	bool bHasSky = false;
	FVector DisplayedSunDir = FVector::UpVector;
	float NextFlashIn = 8.f;
	float FlashTimeLeft = 0.f;
	float FlashStrength = 0.f;
	float SecondFlashIn = -1.f;
	float PendingThunderIn = -1.f;
};
