#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "CoreSystems/DLServerWorldSaveSubsystem.h"
#include "CoreSystems/Story/DLStoryStateComponent.h"
#include "CoreSystems/Environment/DLAtmosphereSettings.h"
#include "AI/DLEnemyDirectorSubsystem.h"
#include "World/WorldTypes.h" // world/cpp/WorldTypes.h

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/SkyLight.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Sound/SoundBase.h"
#include "Engine/DataTable.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Materials/MaterialInterface.h" // atmosphere v2 sprite overrides
#include "Scalability.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace DLEnv
{
	static const FName SunTag(TEXT("DL.Sun"));
	static const FName MoonTag(TEXT("DL.Moon"));
	static const FName FogTag(TEXT("DL.Fog"));
	static const FName RateParam(TEXT("Rate"));
	static const FName Snow(TEXT("Snow"));
	static constexpr float ClockResyncSeconds = 30.f;
	static constexpr float SeasonTransitionDays = 1.f;   // season looks blend over the first real day
	static constexpr double EventHoldSeconds = 365.0 * 86400.0;
	static constexpr float NightSunDepthDeg = 30.f;
	// A point outside every DT_WorldRegions box within this distance (cm) belongs to the nearest box. Closes seams
	// between the CSV rectangles (e.g. the 200 m strip north of Hearthmere) without pulling far-off areas into a region.
	static constexpr double RegionGapSnapCm = 50000.0;
}

// ===========================================================================
// FDLWeatherVisual
// ===========================================================================

FDLWeatherVisual FDLWeatherVisual::Lerp(const FDLWeatherVisual& A, const FDLWeatherVisual& B, float T)
{
	FDLWeatherVisual R;
	R.CloudCoverage = FMath::Lerp(A.CloudCoverage, B.CloudCoverage, T);
	R.CloudDensity = FMath::Lerp(A.CloudDensity, B.CloudDensity, T);
	R.FogDensity = FMath::Lerp(A.FogDensity, B.FogDensity, T);
	R.Wind = FMath::Lerp(A.Wind, B.Wind, T);
	R.SunIntensityMult = FMath::Lerp(A.SunIntensityMult, B.SunIntensityMult, T);
	R.Thunder = FMath::Lerp(A.Thunder, B.Thunder, T);
	R.Snow = FMath::Lerp(A.Snow, B.Snow, T);
	R.Wetness = FMath::Lerp(A.Wetness, B.Wetness, T);
	// Precipitation type is discrete: the dominant side wins, the rate fades through zero.
	if (A.PrecipType == B.PrecipType)
	{
		R.PrecipType = B.PrecipType;
		R.PrecipRate = FMath::Lerp(A.PrecipRate, B.PrecipRate, T);
	}
	else if (T < 0.5f)
	{
		R.PrecipType = A.PrecipType;
		R.PrecipRate = A.PrecipRate * (1.f - 2.f * T);
	}
	else
	{
		R.PrecipType = B.PrecipType;
		R.PrecipRate = B.PrecipRate * (2.f * T - 1.f);
	}
	return R;
}

// ===========================================================================
// Setup
// ===========================================================================

UDLWorldEnvironmentComponent::UDLWorldEnvironmentComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork; // after the camera moved
	SetIsReplicatedByDefault(true);
}

UDLWorldEnvironmentComponent* UDLWorldEnvironmentComponent::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS ? GS->FindComponentByClass<UDLWorldEnvironmentComponent>() : nullptr;
}

void UDLWorldEnvironmentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLWorldEnvironmentComponent, ServerUnixAtSync);
	DOREPLIFETIME(UDLWorldEnvironmentComponent, ServerWorldTimeAtSync);
	DOREPLIFETIME(UDLWorldEnvironmentComponent, TimeOfDayAtSync);
	DOREPLIFETIME(UDLWorldEnvironmentComponent, TimeOfDayRate);
	DOREPLIFETIME(UDLWorldEnvironmentComponent, SeasonOverride);
	DOREPLIFETIME(UDLWorldEnvironmentComponent, RegionWeather);
	DOREPLIFETIME(UDLWorldEnvironmentComponent, ExtremeEvent);
}

void UDLWorldEnvironmentComponent::BeginPlay()
{
	Super::BeginPlay();
	LoadTables();

	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	FString EpochStr = S->SeasonEpochUtc;
	if (EpochStr.IsEmpty() && SeasonsTable)
	{
		if (const FSeasonsRow* Row = SeasonsTable->FindRow<FSeasonsRow>(TEXT("Spring"), TEXT("Epoch")))
		{
			EpochStr = Row->EpochUTC;
		}
	}
	if (!FDLSeasonCalendar::ParseEpoch(EpochStr, EpochUnix))
	{
		UE_LOG(LogDLCore, Error, TEXT("Environment: bad SeasonEpochUtc '%s', using 2026-11-30."), *EpochStr);
		FDLSeasonCalendar::ParseEpoch(TEXT("2026-11-30T00:00:00Z"), EpochUnix);
	}

	if (GetOwner()->HasAuthority())
	{
		ServerInitRegions();
		TimeOfDayExact = S->NewServerTimeOfDay;

		if (UDLServerWorldSaveSubsystem* Save = UDLServerWorldSaveSubsystem::Get(this))
		{
			if (const FDLEnvironmentSaveData* Data = Save->GetLoadedEnvironment())
			{
				ImportSave(*Data);
			}
		}
		if (!bLoadedFromSave)
		{
			ServerSeedFreshWorld();
		}
		ServerUpdateSeason(FDLSeasonCalendar::NowUnix());
		ServerSyncClock();
		SetComponentTickInterval(1.f); // server logic is 1 Hz
	}

	if (GetNetMode() == NM_DedicatedServer)
	{
		return; // no visuals on the dedicated server; logic ticks at 1 Hz
	}
	WorldMPC = S->WorldParameterCollection.LoadSynchronous();
	// Atmosphere pass: per-region sky table and thunder sound (both optional).
	RegionSkyTable = UDLAtmosphereSettings::Get()->RegionSkyTable.LoadSynchronous();
	ThunderSoundObj = UDLAtmosphereSettings::Get()->ThunderSound.LoadSynchronous();
	NextFlashIn = FMath::FRandRange(UDLAtmosphereSettings::Get()->LightningMinGapSeconds, UDLAtmosphereSettings::Get()->LightningMaxGapSeconds);
	SetComponentTickInterval(0.1f); // client / listen host: 10 Hz visual blending, server logic is gated to 1 Hz
}

void UDLWorldEnvironmentComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Final save on shutdown / map change (server). Story states are already saved the moment they flip.
	if (GetOwner()->HasAuthority())
	{
		if (UDLServerWorldSaveSubsystem* Save = UDLServerWorldSaveSubsystem::Get(this))
		{
			Save->SaveNow(/*bAsync*/ false);
		}
	}
	if (PrecipComponent) { PrecipComponent->DestroyComponent(); PrecipComponent = nullptr; }
	if (LeavesComponent) { LeavesComponent->DestroyComponent(); LeavesComponent = nullptr; }
	LoadedPrecipSystems.Empty();
	if (NightExposurePPC) { NightExposurePPC->DestroyComponent(); NightExposurePPC = nullptr; }
	if (PrecipCascade) { PrecipCascade->DestroyComponent(); PrecipCascade = nullptr; }
	if (LeavesCascade) { LeavesCascade->DestroyComponent(); LeavesCascade = nullptr; }
	if (PrecipCascade2) { PrecipCascade2->DestroyComponent(); PrecipCascade2 = nullptr; }
	Schedule.Empty();
	RegionRects.Empty();
	EventRegionStrength.Empty();
	Super::EndPlay(EndPlayReason);
}

void UDLWorldEnvironmentComponent::LoadTables()
{
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	RegionsTable = S->WorldRegionsTable.LoadSynchronous();
	SeasonsTable = S->SeasonsTable.LoadSynchronous();
	WeatherTypesTable = S->WeatherTypesTable.LoadSynchronous();
	RegionSeasonWeatherTable = S->RegionSeasonWeatherTable.LoadSynchronous();
	ExtremeEventsTable = S->ExtremeEventsTable.LoadSynchronous();
	ExtremeEventRegionsTable = S->ExtremeEventRegionsTable.LoadSynchronous();
	StoryWeatherOverridesTable = S->StoryWeatherOverridesTable.LoadSynchronous();

	if (!RegionsTable || !SeasonsTable || !WeatherTypesTable || !RegionSeasonWeatherTable)
	{
		UE_LOG(LogDLCore, Error, TEXT("Environment: set the data tables in Project Settings > Game > DeathlessLands Core Systems."));
	}

	RegionRects.Reset();
	if (RegionsTable)
	{
		RegionsTable->ForeachRow<FWorldRegionsRow>(TEXT("Regions"), [this](const FName& Key, const FWorldRegionsRow& Row)
		{
			// CSV is metres with Y north; UE cm = (X*100, -Y*100).
			FRegionRect R;
			R.Name = Key;
			R.BoxCm = FBox2D(FVector2D(Row.XMin * 100.0, -Row.YMax * 100.0), FVector2D(Row.XMax * 100.0, -Row.YMin * 100.0));
			R.Area = R.BoxCm.GetArea();
			RegionRects.Add(R);
		});
		// Smallest first so a town region inside a bigger one wins.
		RegionRects.Sort([](const FRegionRect& A, const FRegionRect& B) { return A.Area < B.Area; });
	}

	EventRegionStrength.Reset();
	if (ExtremeEventRegionsTable)
	{
		ExtremeEventRegionsTable->ForeachRow<FDLExtremeEventRegionRow>(TEXT("EventRegions"), [this](const FName&, const FDLExtremeEventRegionRow& Row)
		{
			EventRegionStrength.FindOrAdd(Row.Event).Add(Row.Region, Row.Strength);
		});
	}
}

// ===========================================================================
// Shared queries
// ===========================================================================

float UDLWorldEnvironmentComponent::GetServerWorldTime() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS ? GS->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.f);
}

int64 UDLWorldEnvironmentComponent::GetServerUnixNow() const
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		return FDLSeasonCalendar::NowUnix();
	}
	if (ServerUnixAtSync == 0)
	{
		return FDLSeasonCalendar::NowUnix(); // not synced yet
	}
	return ServerUnixAtSync + int64(GetServerWorldTime() - ServerWorldTimeAtSync);
}

EDLSeason UDLWorldEnvironmentComponent::GetSeason() const
{
	if (SeasonOverride >= 0 && SeasonOverride <= 3) return static_cast<EDLSeason>(SeasonOverride);
	return FDLSeasonCalendar::Compute(GetServerUnixNow(), EpochUnix, UDLCoreSystemsSettings::Get()->RealDaysPerSeason).Season;
}

float UDLWorldEnvironmentComponent::GetSeasonProgress() const
{
	const int64 Now = GetServerUnixNow();
	return float(FDLSeasonCalendar::Compute(Now, EpochUnix, UDLCoreSystemsSettings::Get()->RealDaysPerSeason).Progress01(Now));
}

float UDLWorldEnvironmentComponent::GetDaysIntoSeason() const
{
	if (SeasonOverride >= 0) return 3.5f; // admin override: pretend mid-season so leaf piles / snow show
	const int64 Now = GetServerUnixNow();
	return float(FDLSeasonCalendar::Compute(Now, EpochUnix, UDLCoreSystemsSettings::Get()->RealDaysPerSeason).DaysIntoSeason(Now));
}

float UDLWorldEnvironmentComponent::GetTimeOfDayHours() const
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		return float(TimeOfDayExact);
	}
	const float Elapsed = GetServerWorldTime() - ServerWorldTimeAtSync;
	return FMath::Fmod(TimeOfDayAtSync + Elapsed * TimeOfDayRate + 24.f, 24.f);
}

const FSeasonsRow* UDLWorldEnvironmentComponent::FindSeasonRow(EDLSeason Season) const
{
	return SeasonsTable ? SeasonsTable->FindRow<FSeasonsRow>(FDLSeasonCalendar::SeasonToName(Season), TEXT("Season"), false) : nullptr;
}

float UDLWorldEnvironmentComponent::DayLengthFrac() const
{
	// Without DT_Seasons: a 12 h day, so IsNight/GetSunDirection stay sane for music, quests and traversal.
	return SeasonBlendedValue([](const FSeasonsRow& R) { return R.DayLengthFrac; }, 0.5f);
}

float UDLWorldEnvironmentComponent::SeasonBlendedValue(TFunctionRef<float(const FSeasonsRow&)> Getter, float Fallback) const
{
	const EDLSeason Cur = GetSeason();
	const EDLSeason Prev = static_cast<EDLSeason>((uint8(Cur) + 3) % 4);
	const FSeasonsRow* CurRow = FindSeasonRow(Cur);
	const FSeasonsRow* PrevRow = FindSeasonRow(Prev);
	if (!CurRow) return Fallback;
	if (!PrevRow || SeasonOverride >= 0) return Getter(*CurRow);
	const float T = FMath::Clamp(GetDaysIntoSeason() / DLEnv::SeasonTransitionDays, 0.f, 1.f);
	return FMath::Lerp(Getter(*PrevRow), Getter(*CurRow), T);
}

bool UDLWorldEnvironmentComponent::IsNight() const
{
	const float Half = 12.f * FMath::Clamp(DayLengthFrac(), 0.1f, 0.9f);
	const float H = GetTimeOfDayHours();
	return H < (12.f - Half) || H > (12.f + Half);
}

FVector UDLWorldEnvironmentComponent::GetSunDirection() const
{
	const float Frac = FMath::Clamp(DayLengthFrac(), 0.1f, 0.9f);
	const float DayLen = 24.f * Frac;
	const float Sunrise = 12.f - DayLen * 0.5f;
	const float H = GetTimeOfDayHours();
	const float MaxElev = FMath::DegreesToRadians(SeasonBlendedValue([](const FSeasonsRow& R) { return float(R.SunMaxElevation_deg); }, 55.f));

	float Theta; // 0 sunrise (east), PI/2 noon (south), PI sunset (west), then under the world back to east
	float Elev;
	const float SinceSunrise = FMath::Fmod(H - Sunrise + 24.f, 24.f);
	if (SinceSunrise <= DayLen)
	{
		Theta = PI * SinceSunrise / DayLen;
		Elev = MaxElev * FMath::Sin(Theta);
	}
	else
	{
		const float NightT = (SinceSunrise - DayLen) / (24.f - DayLen);
		Theta = PI + PI * NightT;
		Elev = -FMath::DegreesToRadians(DLEnv::NightSunDepthDeg) * FMath::Sin(PI * NightT);
	}
	// World: +X east, +Y south (CSV Y north is flipped), +Z up.
	return FVector(FMath::Cos(Elev) * FMath::Cos(Theta), FMath::Cos(Elev) * FMath::Sin(Theta), FMath::Sin(Elev)).GetSafeNormal();
}

FName UDLWorldEnvironmentComponent::GetRegionAt(const FVector& L) const
{
	const FVector2D P(L.X, L.Y);
	FName Nearest = NAME_None;
	double NearestDistSq = FMath::Square(DLEnv::RegionGapSnapCm);
	for (const FRegionRect& R : RegionRects)
	{
		if (R.BoxCm.IsInsideOrOn(P)) return R.Name;
		const double DistSq = R.BoxCm.ComputeSquaredDistanceToPoint(P);
		if (DistSq < NearestDistSq)
		{
			NearestDistSq = DistSq;
			Nearest = R.Name;
		}
	}
	return Nearest;
}

const FDLRegionWeatherState* UDLWorldEnvironmentComponent::FindRegionState(FName Region) const
{
	return RegionWeather.FindByPredicate([Region](const FDLRegionWeatherState& S) { return S.Region == Region; });
}

FName UDLWorldEnvironmentComponent::GetWeatherInRegion(FName Region) const
{
	const FDLRegionWeatherState* S = FindRegionState(Region);
	return S ? S->Weather : NAME_None;
}

float UDLWorldEnvironmentComponent::GetSnowAmount(FName Region) const
{
	const FDLRegionWeatherState* S = FindRegionState(Region);
	return S ? S->SnowAmount / 255.f : 0.f;
}

const FWeatherTypesRow* UDLWorldEnvironmentComponent::FindWeatherRow(FName Weather) const
{
	return (WeatherTypesTable && !Weather.IsNone()) ? WeatherTypesTable->FindRow<FWeatherTypesRow>(Weather, TEXT("Weather"), false) : nullptr;
}

FDLWeatherVisual UDLWorldEnvironmentComponent::VisualForWeather(FName Weather) const
{
	FDLWeatherVisual V;
	if (const FWeatherTypesRow* Row = FindWeatherRow(Weather))
	{
		V.CloudCoverage = Row->CloudCoverage;
		V.CloudDensity = Row->CloudDensity;
		V.FogDensity = Row->FogDensity;
		V.Wind = Row->Wind;
		V.SunIntensityMult = Row->SunIntensityMult;
		V.Thunder = Row->Thunder ? 1.f : 0.f;
		V.PrecipType = (Row->Precipitation == TEXT("None")) ? NAME_None : Row->Precipitation;
		V.PrecipRate = Row->PrecipRate;
	}
	return V;
}

FDLWeatherVisual UDLWorldEnvironmentComponent::GetRegionVisual(FName Region) const
{
	const FDLRegionWeatherState* S = FindRegionState(Region);
	if (!S) return FDLWeatherVisual();
	const float Alpha = S->BlendSeconds > 0.f
		? FMath::Clamp((GetServerWorldTime() - S->BlendStartServerTime) / S->BlendSeconds, 0.f, 1.f) : 1.f;
	FDLWeatherVisual V = FDLWeatherVisual::Lerp(VisualForWeather(S->PreviousWeather.IsNone() ? S->Weather : S->PreviousWeather),
		VisualForWeather(S->Weather), Alpha);
	V.Snow = S->SnowAmount / 255.f;
	V.Wetness = S->Wetness / 255.f;
	return V;
}

float UDLWorldEnvironmentComponent::GetExtremeStrengthInRegion(FName Region) const
{
	if (!ExtremeEvent.IsValid() || !ExtremeEvent.bRunning) return 0.f;
	if (const TMap<FName, float>* M = EventRegionStrength.Find(ExtremeEvent.Event))
	{
		if (const float* Str = M->Find(Region)) return *Str;
		return 0.f; // region not listed = spared
	}
	return 1.f; // no region table for this event = everywhere
}

EDLHazardType UDLWorldEnvironmentComponent::GetActiveHazardType() const
{
	if (!ExtremeEvent.IsValid() || !ExtremeEvent.bRunning) return EDLHazardType::None;
	const EDLHazardType* H = UDLCoreSystemsSettings::Get()->EventHazards.Find(ExtremeEvent.Event);
	return H ? *H : EDLHazardType::None;
}

// ===========================================================================
// Tick
// ===========================================================================

void UDLWorldEnvironmentComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (GetOwner()->HasAuthority())
	{
		ServerTick(DeltaTime);
	}

	if (GetNetMode() != NM_DedicatedServer)
	{
		ClientTick(DeltaTime);

		// Season change event on clients (and listen host) without an RPC: it is derived from the synced clock.
		const EDLSeason Now = GetSeason();
		if (!bSeasonBroadcastOnce || Now != LastBroadcastSeason)
		{
			const bool bFirst = !bSeasonBroadcastOnce;
			bSeasonBroadcastOnce = true;
			LastBroadcastSeason = Now;
			if (!bFirst && !GetOwner()->HasAuthority()) OnSeasonChanged.Broadcast(Now);
		}
	}
}

// ===========================================================================
// Server
// ===========================================================================

void UDLWorldEnvironmentComponent::ServerInitRegions()
{
	RegionWeather.Reset();
	for (const FRegionRect& R : RegionRects)
	{
		FDLRegionWeatherState S;
		S.Region = R.Name;
		RegionWeather.Add(S);
	}
	RegionWeather.Sort([](const FDLRegionWeatherState& A, const FDLRegionWeatherState& B) { return A.Region.LexicalLess(B.Region); });
}

void UDLWorldEnvironmentComponent::ServerSeedFreshWorld()
{
	// A brand new server mid-winter should already have snow on the ground (plan: "sets accumulated state at once").
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	if (GetSeason() == EDLSeason::Winter)
	{
		const float Days = GetDaysIntoSeason();
		for (FDLRegionWeatherState& R : RegionWeather)
		{
			if (S->NoGroundSnowRegions.Contains(R.Region)) continue;
			R.SnowExact = FMath::Clamp(0.25 + Days * 0.15, 0.0, 1.0);
			R.SnowAmount = uint8(FMath::RoundToInt(R.SnowExact * 255.0));
		}
	}
}

void UDLWorldEnvironmentComponent::ServerSyncClock()
{
	ServerUnixAtSync = FDLSeasonCalendar::NowUnix();
	ServerWorldTimeAtSync = GetServerWorldTime();
	TimeOfDayAtSync = float(TimeOfDayExact);
	TimeOfDayRate = bClockWasRunning ? 24.f / UDLCoreSystemsSettings::Get()->RealSecondsPerGameDay : 0.f;
	ClockResyncTimer = 0.f;
}

void UDLWorldEnvironmentComponent::ServerTick(float DeltaTime)
{
	ClockResyncTimer += DeltaTime;

	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World->GetGameState();
	const bool bPlayersOnline = GS && GS->PlayerArray.Num() > 0;

	// Game clock: runs only while someone is online (everything pauses offline, except seasons).
	if (bPlayersOnline)
	{
		TimeOfDayExact = FMath::Fmod(TimeOfDayExact + DeltaTime * 24.0 / UDLCoreSystemsSettings::Get()->RealSecondsPerGameDay, 24.0);
	}
	if (bPlayersOnline != bClockWasRunning)
	{
		bClockWasRunning = bPlayersOnline;
		ServerSyncClock();
	}
	else if (ClockResyncTimer >= DLEnv::ClockResyncSeconds)
	{
		ServerSyncClock();
	}

	// Weather, events, snow: 1 Hz (the component ticks at 10 Hz on a listen host).
	LogicAccumulator += DeltaTime;
	if (LogicAccumulator < 1.f) return;
	const float Dt = LogicAccumulator;
	LogicAccumulator = 0.f;

	const int64 NowUnix = FDLSeasonCalendar::NowUnix();
	ServerUpdateSeason(NowUnix);
	ServerUpdateExtremeEvent(NowUnix);

	const bool bNight = IsNight();
	for (FDLRegionWeatherState& R : RegionWeather)
	{
		ServerUpdateRegion(R, Dt, bPlayersOnline, bNight);
	}
	ServerSyncEnemyDirector(bNight);
}

void UDLWorldEnvironmentComponent::ServerSyncEnemyDirector(bool bNight)
{
	UDLEnemyDirectorSubsystem* EnemyDirector = UDLEnemyDirectorSubsystem::Get(this);
	if (!EnemyDirector)
	{
		return;
	}

	// Weather: the union of every region's current weather. Switch off only keys no region has any more.
	TSet<FName> NowActive;
	for (const FDLRegionWeatherState& R : RegionWeather)
	{
		if (!R.Weather.IsNone())
		{
			NowActive.Add(R.Weather);
		}
	}
	for (const FName& Old : EnemyDirectorWeathers)
	{
		if (!NowActive.Contains(Old))
		{
			EnemyDirector->SetWeatherActive(Old, false);
		}
	}
	for (const FName& New : NowActive)
	{
		if (!EnemyDirectorWeathers.Contains(New))
		{
			EnemyDirector->SetWeatherActive(New, true);
		}
	}
	EnemyDirectorWeathers = MoveTemp(NowActive);

	// Night: enemies in night-rule regions get stronger (spirits enrage). A Blood Moon anywhere makes it 1.5x.
	// Pushed only on change, so the dl.EnemyAI.Night console override holds until the next dusk/dawn.
	const float NightMult = (bNight && EnemyDirectorWeathers.Contains(FName(TEXT("W_BloodMoon")))) ? 1.5f : 1.f;
	const int8 NightNow = bNight ? 1 : 0;
	if (NightNow != EnemyDirectorNight || !FMath::IsNearlyEqual(NightMult, EnemyDirectorNightMult))
	{
		EnemyDirectorNight = NightNow;
		EnemyDirectorNightMult = NightMult;
		EnemyDirector->SetNight(bNight, NightMult);
	}
}

void UDLWorldEnvironmentComponent::ServerUpdateSeason(int64 NowUnix)
{
	const FDLSeasonInfo Info = FDLSeasonCalendar::Compute(NowUnix, EpochUnix, UDLCoreSystemsSettings::Get()->RealDaysPerSeason);
	if (Info.SeasonIndex == CurrentSeasonIndex) return;

	const bool bFirst = CurrentSeasonIndex == TNumericLimits<int64>::Min();
	CurrentSeasonIndex = Info.SeasonIndex;

	// Rebuild this season's seeded extreme-event schedule.
	Schedule.Reset();
	if (ExtremeEventsTable)
	{
		ExtremeEventsTable->ForeachRow<FExtremeEventsRow>(TEXT("Schedule"), [this, &Info](const FName& Key, const FExtremeEventsRow& Row)
		{
			FDLSeasonCalendar::BuildSchedule(Key, Row, Info, Schedule);
		});
		Schedule.Sort([](const FDLScheduledExtremeEvent& A, const FDLScheduledExtremeEvent& B) { return A.StartUnix < B.StartUnix; });
	}
	for (const FDLScheduledExtremeEvent& E : Schedule)
	{
		UE_LOG(LogDLCore, Log, TEXT("Extreme event %s scheduled %s -> %s UTC"), *E.Event.ToString(),
			*FDateTime::FromUnixTimestamp(E.StartUnix).ToIso8601(), *FDateTime::FromUnixTimestamp(E.EndUnix).ToIso8601());
	}

	if (!bFirst)
	{
		// New season: every region re-rolls so e.g. snow weather can start right away.
		for (FDLRegionWeatherState& R : RegionWeather) R.SecondsRemaining = 0.0;
		OnSeasonChanged.Broadcast(Info.Season);
	}
	LastBroadcastSeason = Info.Season;
	bSeasonBroadcastOnce = true;
}

void UDLWorldEnvironmentComponent::ServerUpdateExtremeEvent(int64 NowUnix)
{
	FDLActiveExtremeEvent New;

	if (!AdminEvent.Event.IsNone())
	{
		if (NowUnix >= AdminEvent.EndUnix)
		{
			AdminEvent = FDLScheduledExtremeEvent();
		}
		else
		{
			New.Event = AdminEvent.Event;
			New.StartUnixSeconds = AdminEvent.StartUnix;
			New.EndUnixSeconds = AdminEvent.EndUnix;
			New.bRunning = NowUnix >= AdminEvent.StartUnix;
		}
	}

	if (!New.IsValid())
	{
		for (const FDLScheduledExtremeEvent& E : Schedule)
		{
			if (NowUnix < E.EndUnix && NowUnix >= E.StartUnix - int64(E.WarningMinutes) * 60)
			{
				New.Event = E.Event;
				New.StartUnixSeconds = E.StartUnix;
				New.EndUnixSeconds = E.EndUnix;
				New.bRunning = NowUnix >= E.StartUnix;
				break;
			}
		}
	}

	if (New == ExtremeEvent) return;

	const bool bWasRunning = ExtremeEvent.IsValid() && ExtremeEvent.bRunning;
	ExtremeEvent = New;
	if (bWasRunning && !(New.IsValid() && New.bRunning))
	{
		// Event over: regions that were forced re-roll now.
		for (FDLRegionWeatherState& R : RegionWeather) R.SecondsRemaining = 0.0;
	}
	OnRep_ExtremeEvent(); // server-side broadcast
}

double UDLWorldEnvironmentComponent::RollHoldSeconds(FName Weather) const
{
	if (const FWeatherTypesRow* Row = FindWeatherRow(Weather))
	{
		const int32 MinM = FMath::Max(1, Row->MinMinutes);
		const int32 MaxM = FMath::Max(MinM, Row->MaxMinutes);
		return FMath::FRandRange(double(MinM), double(MaxM)) * 60.0;
	}
	return 30.0 * 60.0;
}

bool UDLWorldEnvironmentComponent::IsOverrideActive(const FDLStoryWeatherOverrideRow& O) const
{
	if (O.StoryState.IsNone()) return true;
	const UDLStoryStateComponent* Story = UDLStoryStateComponent::Get(this);
	const bool bSet = Story && Story->IsStateSet(O.StoryState);
	return bSet == O.ApplyWhenSet;
}

FName UDLWorldEnvironmentComponent::GetForcedWeather(FName Region) const
{
	FName Forced;
	if (StoryWeatherOverridesTable)
	{
		StoryWeatherOverridesTable->ForeachRow<FDLStoryWeatherOverrideRow>(TEXT("StoryWeather"), [&](const FName&, const FDLStoryWeatherOverrideRow& O)
		{
			if (O.Force && O.Region == Region && IsOverrideActive(O)) Forced = O.Weather;
		});
	}
	return Forced;
}

FName UDLWorldEnvironmentComponent::ServerRollWeather(FName Region, bool bNight, FName& OutForced) const
{
	OutForced = GetForcedWeather(Region);
	if (!OutForced.IsNone()) return OutForced; // e.g. Stormcrown's storm until SS_SI_StormBroken
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	if (!RegionSeasonWeatherTable) return TEXT("W_Clear");

	const FName RowName(*FString::Printf(TEXT("%s_%s"), *Region.ToString(), *FDLSeasonCalendar::SeasonToName(GetSeason()).ToString()));
	const FRegionSeasonWeatherRow* Row = RegionSeasonWeatherTable->FindRow<FRegionSeasonWeatherRow>(RowName, TEXT("Roll"), false);
	if (!Row) return TEXT("W_Clear");

	// Weights: every int32 column named W_* in FRegionSeasonWeatherRow (new weathers only need a column + a DT_WeatherTypes row).
	TArray<TPair<FName, float>> Weights;
	for (TFieldIterator<FIntProperty> It(FRegionSeasonWeatherRow::StaticStruct()); It; ++It)
	{
		const FString PropName = It->GetName();
		if (!PropName.StartsWith(TEXT("W_"))) continue;
		const int32 W = It->GetPropertyValue_InContainer(Row);
		if (W <= 0) continue;
		const FName Weather(*PropName);
		if (!bNight && S->NightOnlyWeathers.Contains(Weather)) continue;
		if (const FWeatherTypesRow* WRow = FindWeatherRow(Weather))
		{
			if (WRow->MinMinutes <= 0 && WRow->MaxMinutes <= 0) continue; // event-only weather (Blizzard, HeatHaze)
		}
		Weights.Emplace(Weather, float(W));
	}

	// Story weight overrides (DT_StoryWeatherOverrides).
	if (StoryWeatherOverridesTable)
	{
		StoryWeatherOverridesTable->ForeachRow<FDLStoryWeatherOverrideRow>(TEXT("StoryWeather"), [&](const FName&, const FDLStoryWeatherOverrideRow& O)
		{
			if (O.Region != Region || O.Force || !IsOverrideActive(O)) return;
			for (TPair<FName, float>& W : Weights)
			{
				if (W.Key == O.Weather)
				{
					W.Value *= O.WeightMult * (bNight ? O.NightWeightMult : 1.f);
				}
			}
		});
	}

	float Total = 0.f;
	for (const TPair<FName, float>& W : Weights) Total += FMath::Max(0.f, W.Value);
	if (Total <= 0.f) return TEXT("W_Clear");
	float Pick = FMath::FRand() * Total;
	for (const TPair<FName, float>& W : Weights)
	{
		Pick -= FMath::Max(0.f, W.Value);
		if (Pick <= 0.f) return W.Key;
	}
	return Weights.Last().Key;
}

void UDLWorldEnvironmentComponent::ServerSetRegionWeather(FDLRegionWeatherState& State, FName NewWeather, double HoldSeconds)
{
	State.SecondsRemaining = HoldSeconds;
	if (State.Weather == NewWeather) return;

	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	State.PreviousWeather = State.Weather.IsNone() ? NewWeather : State.Weather;
	State.Weather = NewWeather;
	State.BlendStartServerTime = GetServerWorldTime();
	State.BlendSeconds = FMath::FRandRange(S->WeatherBlendMinSeconds, S->WeatherBlendMaxSeconds);
	OnRegionWeatherChanged.Broadcast(State.Region, NewWeather);
}

void UDLWorldEnvironmentComponent::ServerUpdateRegion(FDLRegionWeatherState& R, float Dt, bool bPlayersOnline, bool bNight)
{
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();

	// 1) Extreme event forces its weather in affected regions.
	const float EventStrength = GetExtremeStrengthInRegion(R.Region);
	if (EventStrength > 0.f && ExtremeEventsTable)
	{
		if (const FExtremeEventsRow* E = ExtremeEventsTable->FindRow<FExtremeEventsRow>(ExtremeEvent.Event, TEXT("Event"), false))
		{
			if (!E->Weather.IsNone() && R.Weather != E->Weather)
			{
				ServerSetRegionWeather(R, E->Weather, DLEnv::EventHoldSeconds);
			}
		}
	}
	else if (R.Weather.IsNone())
	{
		FName Forced;
		const FName W = ServerRollWeather(R.Region, bNight, Forced);
		ServerSetRegionWeather(R, W, Forced.IsNone() ? RollHoldSeconds(W) : DLEnv::EventHoldSeconds);
	}
	else if (bPlayersOnline)
	{
		// 2) Timers only run while someone is online.
		R.SecondsRemaining -= Dt;

		// Night-only weather ends at dawn. Story-forced weather (Stormcrown) starts/stops as soon as the state flips.
		const bool bNightOnlyEnded = !bNight && S->NightOnlyWeathers.Contains(R.Weather);
		const FName ForcedNow = GetForcedWeather(R.Region);
		const bool bWasForced = R.SecondsRemaining > DLEnv::EventHoldSeconds * 0.5; // story/event holds are "forever"
		FName Forced;
		FName Rolled = NAME_None;
		if (!ForcedNow.IsNone())
		{
			if (R.Weather != ForcedNow) { Rolled = ForcedNow; Forced = ForcedNow; }
		}
		else if (R.SecondsRemaining <= 0.0 || bNightOnlyEnded || bWasForced)
		{
			Rolled = ServerRollWeather(R.Region, bNight, Forced);
		}
		if (!Rolled.IsNone())
		{
			ServerSetRegionWeather(R, Rolled, Forced.IsNone() ? RollHoldSeconds(Rolled) : DLEnv::EventHoldSeconds);
		}
	}

	if (!bPlayersOnline) return; // snow and puddles are frozen in time with everything else

	// 3) Snow and wetness.
	const FWeatherTypesRow* W = FindWeatherRow(R.Weather);
	const FSeasonsRow* Season = FindSeasonRow(GetSeason());
	const double Minutes = Dt / 60.0;
	const bool bSnowAllowed = !S->NoGroundSnowRegions.Contains(R.Region);

	if (W && W->Precipitation == DLEnv::Snow && bSnowAllowed)
	{
		R.SnowExact += W->SnowAccumPerMin * Minutes * FMath::Max(1.f, EventStrength);
	}
	else if (Season)
	{
		R.SnowExact -= Season->SnowMeltPerMin * Minutes;
	}
	R.SnowExact = FMath::Clamp(R.SnowExact, 0.0, 1.0);

	const double WetTarget = W ? W->WetnessTarget : 0.0;
	const double Rate = (WetTarget > R.WetnessExact ? S->WetPerMinute : S->DryPerMinute) * Minutes;
	R.WetnessExact = FMath::Clamp(R.WetnessExact + FMath::Clamp(WetTarget - R.WetnessExact, -Rate, Rate), 0.0, 1.0);

	// Quantize: only dirties replication when the visible value moves.
	const uint8 Snow8 = uint8(FMath::RoundToInt(R.SnowExact * 255.0));
	const uint8 Wet8 = uint8(FMath::RoundToInt(R.WetnessExact * 255.0));
	if (Snow8 != R.SnowAmount) R.SnowAmount = Snow8;
	if (Wet8 != R.Wetness) R.Wetness = Wet8;
}

// ===========================================================================
// Admin
// ===========================================================================

void UDLWorldEnvironmentComponent::AdminSetWeather(FName Region, FName Weather, float HoldMinutes)
{
	if (!GetOwner()->HasAuthority()) return;
	const double Hold = HoldMinutes > 0.f ? HoldMinutes * 60.0 : RollHoldSeconds(Weather);
	for (FDLRegionWeatherState& R : RegionWeather)
	{
		if (Region.IsNone() || R.Region == Region)
		{
			ServerSetRegionWeather(R, Weather, Hold);
			R.BlendSeconds = 5.f; // admin: fast blend so you can see it
		}
	}
}

void UDLWorldEnvironmentComponent::AdminSetTimeOfDay(float Hours)
{
	if (!GetOwner()->HasAuthority()) return;
	TimeOfDayExact = FMath::Fmod(FMath::Max(0.f, Hours), 24.f);
	ServerSyncClock();
}

void UDLWorldEnvironmentComponent::AdminSetSeasonOverride(int32 Index)
{
	if (!GetOwner()->HasAuthority()) return;
	SeasonOverride = int8(FMath::Clamp(Index, -1, 3));
	for (FDLRegionWeatherState& R : RegionWeather) R.SecondsRemaining = 0.0;
	OnSeasonChanged.Broadcast(GetSeason());
}

void UDLWorldEnvironmentComponent::AdminStartExtremeEvent(FName Event, float Minutes)
{
	if (!GetOwner()->HasAuthority()) return;
	if (Minutes <= 0.f || Event.IsNone())
	{
		AdminEvent = FDLScheduledExtremeEvent();
	}
	else
	{
		const int64 Now = FDLSeasonCalendar::NowUnix();
		AdminEvent.Event = Event;
		AdminEvent.StartUnix = Now;
		AdminEvent.EndUnix = Now + int64(Minutes * 60.f);
	}
	ServerUpdateExtremeEvent(FDLSeasonCalendar::NowUnix());
}

// ===========================================================================
// Save
// ===========================================================================

void UDLWorldEnvironmentComponent::ExportSave(FDLEnvironmentSaveData& Out) const
{
	Out = FDLEnvironmentSaveData();
	Out.TimeOfDayHours = TimeOfDayExact;
	Out.SavedUnixSeconds = FDLSeasonCalendar::NowUnix();
	for (const FDLRegionWeatherState& R : RegionWeather)
	{
		Out.Regions.Add(R.Region);
		Out.Weathers.Add(R.Weather);
		Out.WeatherSecondsRemaining.Add(R.SecondsRemaining);
		Out.Snow.Add(float(R.SnowExact));
		Out.Wetness.Add(float(R.WetnessExact));
	}
}

void UDLWorldEnvironmentComponent::ImportSave(const FDLEnvironmentSaveData& In)
{
	TimeOfDayExact = FMath::Fmod(FMath::Max(0.0, In.TimeOfDayHours), 24.0);

	// Seasons keep moving while the server is off: melt what the current season would have melted meanwhile.
	const double OfflineMinutes = FMath::Max<int64>(0, FDLSeasonCalendar::NowUnix() - In.SavedUnixSeconds) / 60.0;
	const FSeasonsRow* Season = FindSeasonRow(GetSeason());
	const double Melt = Season ? Season->SnowMeltPerMin * OfflineMinutes : 0.0;

	for (int32 i = 0; i < In.Regions.Num(); ++i)
	{
		FDLRegionWeatherState* R = RegionWeather.FindByPredicate([&](const FDLRegionWeatherState& S) { return S.Region == In.Regions[i]; });
		if (!R) continue; // region removed from the table
		R->Weather = In.Weathers.IsValidIndex(i) ? In.Weathers[i] : NAME_None;
		R->PreviousWeather = R->Weather;
		R->SecondsRemaining = In.WeatherSecondsRemaining.IsValidIndex(i) ? In.WeatherSecondsRemaining[i] : 0.0;
		R->SnowExact = FMath::Clamp((In.Snow.IsValidIndex(i) ? In.Snow[i] : 0.0) - Melt, 0.0, 1.0);
		R->WetnessExact = In.Wetness.IsValidIndex(i) ? In.Wetness[i] : 0.0;
		R->SnowAmount = uint8(FMath::RoundToInt(R->SnowExact * 255.0));
		R->Wetness = uint8(FMath::RoundToInt(R->WetnessExact * 255.0));
	}
	bLoadedFromSave = true;
}

// ===========================================================================
// Replication callbacks
// ===========================================================================

void UDLWorldEnvironmentComponent::OnRep_RegionWeather(const TArray<FDLRegionWeatherState>& Old)
{
	for (const FDLRegionWeatherState& R : RegionWeather)
	{
		const FDLRegionWeatherState* Prev = Old.FindByPredicate([&](const FDLRegionWeatherState& O) { return O.Region == R.Region; });
		if (!Prev || Prev->Weather != R.Weather)
		{
			OnRegionWeatherChanged.Broadcast(R.Region, R.Weather);
		}
	}
}

void UDLWorldEnvironmentComponent::OnRep_ExtremeEvent()
{
	OnExtremeEventChanged.Broadcast(ExtremeEvent);
}

void UDLWorldEnvironmentComponent::OnRep_SeasonOverride()
{
	OnSeasonChanged.Broadcast(GetSeason());
}

// ===========================================================================
// Client visuals
// ===========================================================================

void UDLWorldEnvironmentComponent::ClientFindSceneActors()
{
	UWorld* World = GetWorld();
	if (!Fog.IsValid())
	{
		for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
		{
			Fog = It->GetComponent();
			if (It->ActorHasTag(DLEnv::FogTag)) break;
		}
		if (UExponentialHeightFogComponent* F = Fog.Get())
		{
			FogBaseInscatter = F->FogInscatteringLuminance;
			bFogBaseKnown = true;
		}
	}
	if (!SkyLight.IsValid())
	{
		for (TActorIterator<ASkyLight> It(World); It; ++It)
		{
			if (USkyLightComponent* C = It->GetLightComponent())
			{
				SkyLight = C;
				if (SkyLightBaseIntensity < 0.f) SkyLightBaseIntensity = C->Intensity;
				break;
			}
		}
	}
	if (!Sun.IsValid() || !Moon.IsValid())
	{
		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(It->GetLightComponent());
			if (!L) continue;
			if (It->ActorHasTag(DLEnv::MoonTag))
			{
				Moon = L;
				if (MoonBaseIntensity < 0.f) { MoonBaseIntensity = L->Intensity; MoonBaseColor = FLinearColor::FromSRGBColor(L->LightColor); }
			}
			else if (It->ActorHasTag(DLEnv::SunTag) || (!Sun.IsValid() && L->IsUsedAsAtmosphereSunLight()))
			{
				Sun = L;
				if (SunBaseIntensity < 0.f) { SunBaseIntensity = L->Intensity; SunBaseColor = FLinearColor::FromSRGBColor(L->LightColor); }
			}
		}
	}
}

void UDLWorldEnvironmentComponent::ClientTick(float DeltaTime)
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController()) return;

	SceneSearchTimer -= DeltaTime;
	if (SceneSearchTimer <= 0.f && (!Fog.IsValid() || !Sun.IsValid()))
	{
		SceneSearchTimer = 5.f; // World Partition may stream them in later
		ClientFindSceneActors();
	}

	FVector ViewLoc; FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	const FName Region = GetRegionAt(ViewLoc);
	const FName Weather = GetWeatherInRegion(Region);
	if (Region != LocalRegion || Weather != LocalWeather)
	{
		LocalRegion = Region;
		LocalWeather = Weather;
		OnLocalWeatherChanged.Broadcast(Region, Weather);
	}

	const FDLWeatherVisual Target = GetRegionVisual(Region);
	if (!bHasSmoothed)
	{
		SmoothedVisual = Target;
		bHasSmoothed = true;
	}
	else
	{
		const float Tau = FMath::Max(0.1f, UDLCoreSystemsSettings::Get()->RegionBorderBlendTau);
		SmoothedVisual = FDLWeatherVisual::Lerp(SmoothedVisual, Target, 1.f - FMath::Exp(-DeltaTime / Tau));
		// A new precipitation type should not wait for the slow region blend once the old one has faded.
		if (SmoothedVisual.PrecipType != Target.PrecipType && SmoothedVisual.PrecipRate < 0.02f)
		{
			SmoothedVisual.PrecipType = Target.PrecipType;
		}
	}

	// Without the environment tables there is no real visual: leave the level's own sun, fog and sky alone.
	if (!RegionsTable || !SeasonsTable || !WeatherTypesTable || !RegionSeasonWeatherTable)
	{
		return;
	}

	// Atmosphere pass: per-region sky (DT_RegionSky), blended with the same border smoothing as the weather.
	const FDLSkyVisual SkyTarget = GetRegionSky(Region, Weather);
	if (!bHasSky)
	{
		SmoothedSky = SkyTarget;
		bHasSky = true;
	}
	else
	{
		const float Tau = FMath::Max(0.1f, UDLCoreSystemsSettings::Get()->RegionBorderBlendTau);
		SmoothedSky = FDLSkyVisual::Lerp(SmoothedSky, SkyTarget, 1.f - FMath::Exp(-DeltaTime / Tau));
	}
	FDLWeatherVisual Effective = SmoothedVisual;
	Effective.CloudCoverage = FMath::Max(Effective.CloudCoverage, SmoothedSky.CloudCoverageMin);
	Effective.SunIntensityMult *= SmoothedSky.SunIntensityMult;

	LocalEffective = Effective; // atmosphere v2 layers
	ClientUpdateLightning(DeltaTime, Effective);
	ClientApplyMPC(Effective, Region);
	ClientApplyLights(Effective);
	ClientApplyNiagara(Effective, ViewLoc);
}

FDLSkyVisual UDLWorldEnvironmentComponent::GetRegionSky(FName Region, FName Weather) const
{
	if (RegionSkyTable && !Region.IsNone())
	{
		if (const FDLRegionSkyRow* Row = RegionSkyTable->FindRow<FDLRegionSkyRow>(Region, TEXT("RegionSky"), false))
		{
			return FDLSkyVisual::FromRow(*Row, Weather);
		}
	}
	return FDLSkyVisual();
}

FVector UDLWorldEnvironmentComponent::ComputeDisplayedSun(const FVector& RealSun, const FDLSkyVisual& Sky) const
{
	// Only while the real sun is up: night stays night (lore: "Night: real darkness; lanterns and the moon only").
	// The hold fades in over the first 5 degrees after sunrise so dawn does not jump.
	if (Sky.HoldSunWeight <= 0.001f || RealSun.Z <= 0.f) return RealSun;
	const float RealElevDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(RealSun.Z, -1.f, 1.f)));
	const float W = Sky.HoldSunWeight * FMath::Clamp(RealElevDeg / 5.f, 0.f, 1.f);
	if (W <= 0.001f) return RealSun;
	const float ElevRad = FMath::DegreesToRadians(FMath::Clamp(RealElevDeg, Sky.HoldElevMinDeg, Sky.HoldElevMaxDeg));
	const float Theta = Sky.HoldAzimuthDeg >= 0.f ? FMath::DegreesToRadians(Sky.HoldAzimuthDeg) : FMath::Atan2(RealSun.Y, RealSun.X);
	const FVector Held(FMath::Cos(ElevRad) * FMath::Cos(Theta), FMath::Cos(ElevRad) * FMath::Sin(Theta), FMath::Sin(ElevRad));
	return FMath::Lerp(RealSun, Held.GetSafeNormal(), W).GetSafeNormal();
}

void UDLWorldEnvironmentComponent::ClientUpdateLightning(float DeltaTime, const FDLWeatherVisual& V)
{
	const UDLAtmosphereSettings* A = UDLAtmosphereSettings::Get();
	FlashTimeLeft = FMath::Max(0.f, FlashTimeLeft - DeltaTime);

	if (SecondFlashIn > 0.f)
	{
		SecondFlashIn -= DeltaTime;
		if (SecondFlashIn <= 0.f) { FlashTimeLeft = 0.12f; OnLightningFlash.Broadcast(FlashStrength); }
	}
	if (PendingThunderIn > 0.f)
	{
		PendingThunderIn -= DeltaTime;
		if (PendingThunderIn <= 0.f && ThunderSoundObj)
		{
			UGameplayStatics::PlaySound2D(this, ThunderSoundObj, FMath::Clamp(FlashStrength, 0.4f, 1.f));
		}
	}

	const float Storm = V.Thunder * SmoothedSky.LightningScale;
	if (Storm < 0.05f) return;
	NextFlashIn -= DeltaTime;
	if (NextFlashIn > 0.f) return;

	FlashStrength = FMath::Clamp(FMath::FRandRange(0.6f, 1.f) * SmoothedSky.LightningScale, 0.f, 2.f);
	FlashTimeLeft = 0.15f;
	SecondFlashIn = FMath::FRand() < 0.5f ? 0.25f : -1.f;
	PendingThunderIn = FMath::FRandRange(0.4f, 3.f);
	NextFlashIn = FMath::FRandRange(A->LightningMinGapSeconds, A->LightningMaxGapSeconds) / FMath::Max(0.3f, Storm);
	OnLightningFlash.Broadcast(FlashStrength);
}

void UDLWorldEnvironmentComponent::ClientApplyNightExposure(float NightAmt)
{
	// Dark nights where the lore asks for them (Whitie 6 Dec): a high-priority unbound post-process component that only
	// raises the auto-exposure floor, so the eye cannot adapt a dark moor back to grey. HDR-safe (exposure only).
	const float Weight = FMath::Clamp(SmoothedSky.NightDarkness * NightAmt, 0.f, 1.f);
	if (!NightExposurePPC)
	{
		if (Weight <= 0.001f || !GetOwner()) return;
		NightExposurePPC = NewObject<UPostProcessComponent>(GetOwner(), TEXT("DLNightExposure"));
		NightExposurePPC->bUnbound = true;
		NightExposurePPC->Priority = 100.f;
		NightExposurePPC->Settings.bOverride_AutoExposureMinBrightness = true;
		NightExposurePPC->RegisterComponent();
	}
	NightExposurePPC->Settings.AutoExposureMinBrightness = SmoothedSky.NightExposureMinEV;
	NightExposurePPC->BlendWeight = Weight;
}

void UDLWorldEnvironmentComponent::ClientApplyMPC(const FDLWeatherVisual& V, FName Region)
{
	if (!WorldMPC) return;
	UMaterialParameterCollectionInstance* MPC = GetWorld()->GetParameterCollectionInstance(WorldMPC);
	if (!MPC) return;

	const EDLSeason Season = GetSeason();
	const float Days = GetDaysIntoSeason();
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();

	float LeafPile = 0.f;
	if (Season == EDLSeason::Fall) LeafPile = FMath::Clamp(Days / FMath::Max(0.1f, S->LeafPileGrowDays), 0.f, 1.f);
	else if (Season == EDLSeason::Winter) LeafPile = FMath::Clamp(1.f - Days, 0.f, 1.f); // fades under the first winter day

	float HeatHaze = 0.f, Freeze = 0.f;
	const float Strength = GetExtremeStrengthInRegion(Region);
	switch (GetActiveHazardType())
	{
	case EDLHazardType::Overheating: HeatHaze = Strength; break;
	case EDLHazardType::Freezing:    Freeze = Strength; break;
	default: break;
	}

	auto Set = [MPC](const TCHAR* Name, float Value) { MPC->SetScalarParameterValue(FName(Name), Value); };
	Set(TEXT("TimeOfDay"), GetTimeOfDayHours());
	Set(TEXT("IsNight"), IsNight() ? 1.f : 0.f);
	Set(TEXT("SeasonIndex"), float(uint8(Season)));
	Set(TEXT("SeasonProgress"), GetSeasonProgress());
	Set(TEXT("SnowAmount"), V.Snow);
	Set(TEXT("Wetness"), V.Wetness);
	Set(TEXT("CloudCoverage"), V.CloudCoverage);
	Set(TEXT("CloudDensity"), V.CloudDensity);
	Set(TEXT("Wind"), V.Wind);
	Set(TEXT("PrecipRate"), V.PrecipRate);
	Set(TEXT("Thunder"), V.Thunder);
	Set(TEXT("FoliageHue"), SeasonBlendedValue([](const FSeasonsRow& R) { return R.FoliageHue; }));
	Set(TEXT("AutumnAmount"), SeasonBlendedValue([](const FSeasonsRow& R) { return R.AutumnAmount; }));
	Set(TEXT("LeafFall"), SeasonBlendedValue([](const FSeasonsRow& R) { return R.LeafFall; }));
	Set(TEXT("Blossom"), SeasonBlendedValue([](const FSeasonsRow& R) { return R.Blossom; }));
	Set(TEXT("BareTrees"), SeasonBlendedValue([](const FSeasonsRow& R) { return R.BareTrees; }));
	Set(TEXT("LeafPile"), LeafPile);
	Set(TEXT("HeatHaze"), HeatHaze);
	Set(TEXT("FreezeFrost"), Freeze);
	const FVector SunDir = GetSunDirection();
	MPC->SetVectorParameterValue(TEXT("SunDirection"), FLinearColor(SunDir.X, SunDir.Y, SunDir.Z, 0.f));
}

void UDLWorldEnvironmentComponent::ClientApplyLights(const FDLWeatherVisual& V)
{
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	if (UExponentialHeightFogComponent* F = Fog.Get())
	{
		const float Target = V.FogDensity * S->FogDensityScale;
		if (!FMath::IsNearlyEqual(F->FogDensity, Target, 0.0001f)) F->SetFogDensity(Target);
	}

	const UDLAtmosphereSettings* A = UDLAtmosphereSettings::Get();
	const FVector RealSun = GetSunDirection();
	const FVector SunDir = ComputeDisplayedSun(RealSun, SmoothedSky); // per-region hold (Kurayami dusk)
	DisplayedSunDir = SunDir;
	const float NightAmt = FMath::Clamp(-RealSun.Z * 4.f, 0.f, 1.f);
	const float Dark = SmoothedSky.NightDarkness;
	const float Flash = FlashTimeLeft > 0.f ? FlashStrength : 0.f;
	if (UDirectionalLightComponent* L = Sun.Get())
	{
		// The light shines along its forward vector, i.e. away from the sun.
		L->SetWorldRotation((-SunDir).Rotation());
		const float Above = FMath::Clamp(SunDir.Z * 4.f, 0.f, 1.f); // fades over the last ~15 deg
		const float Intensity = FMath::Max(0.f, SunBaseIntensity) * V.SunIntensityMult * Above;
		if (!FMath::IsNearlyEqual(L->Intensity, Intensity, 0.01f)) L->SetIntensity(Intensity);
		// One shadow-casting directional light at a time (perf guide 3.4): the sun by day, the moon by night.
		const bool bSunShadows = Above > 0.01f;
		if (bool(L->CastShadows) != bSunShadows && Moon.IsValid()) L->SetCastShadows(bSunShadows);
		const FLinearColor C = SunBaseColor * SmoothedSky.SunTint;
		if (!FLinearColor::FromSRGBColor(L->LightColor).Equals(C, 0.01f)) L->SetLightColor(C);
	}
	if (UDirectionalLightComponent* M = Moon.Get())
	{
		M->SetWorldRotation(RealSun.Rotation()); // opposite the real sun
		const float Below = FMath::Clamp(-RealSun.Z * 4.f, 0.f, 1.f);
		const float DarkScale = FMath::Lerp(1.f, A->DarkNightMoonScale, Dark);
		const float Intensity = FMath::Max(0.f, MoonBaseIntensity) * Below * (1.f - 0.7f * V.CloudCoverage) * DarkScale;
		if (!FMath::IsNearlyEqual(M->Intensity, Intensity, 0.001f)) M->SetIntensity(Intensity);
		const bool bMoonShadows = Below > 0.01f;
		if (bool(M->CastShadows) != bMoonShadows) M->SetCastShadows(bMoonShadows);
		const FLinearColor C = SmoothedSky.MoonTint;
		if (!FLinearColor::FromSRGBColor(M->LightColor).Equals(C, 0.01f)) M->SetLightColor(C);
	}
	if (USkyLightComponent* K = SkyLight.Get())
	{
		const float NightScale = FMath::Lerp(1.f, FMath::Lerp(1.f, A->DarkNightSkyLightScale, Dark), NightAmt);
		const float Intensity = FMath::Max(0.f, SkyLightBaseIntensity) * (NightScale + Flash * A->LightningSkyBoost);
		if (!FMath::IsNearlyEqual(K->Intensity, Intensity, 0.005f)) K->SetIntensity(Intensity);
	}
	if (bFogBaseKnown)
	{
		if (UExponentialHeightFogComponent* F = Fog.Get())
		{
			const FLinearColor Target = FMath::Lerp(FogBaseInscatter, SmoothedSky.FogTint, SmoothedSky.FogTintAlpha);
			if (!F->FogInscatteringLuminance.Equals(Target, 0.002f)) F->SetFogInscatteringColor(Target);
		}
	}
	ClientApplyNightExposure(NightAmt);
}

void UDLWorldEnvironmentComponent::ClientApplyNiagara(const FDLWeatherVisual& V, const FVector& ViewLoc)
{
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	UWorld* World = GetWorld();

	// ---- Precipitation (one component, swapped on type change) ----
	if (PrecipComponentType != V.PrecipType)
	{
		if (PrecipComponent) { PrecipComponent->DestroyComponent(); PrecipComponent = nullptr; }
		PrecipComponentType = V.PrecipType;
		if (!V.PrecipType.IsNone())
		{
			UNiagaraSystem* Sys = nullptr;
			if (TObjectPtr<UNiagaraSystem>* Cached = LoadedPrecipSystems.Find(V.PrecipType)) Sys = *Cached;
			else if (const TSoftObjectPtr<UNiagaraSystem>* Soft = S->PrecipitationSystems.Find(V.PrecipType))
			{
				Sys = Soft->LoadSynchronous();
				LoadedPrecipSystems.Add(V.PrecipType, Sys);
			}
			if (Sys)
			{
				PrecipComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Sys, ViewLoc, FRotator::ZeroRotator,
					FVector::OneVector, /*bAutoDestroy*/ false, /*bAutoActivate*/ true, ENCPoolMethod::None);
			}
		}
	}
	if (PrecipComponent)
	{
		PrecipComponent->SetWorldLocation(ViewLoc);
		PrecipComponent->SetVariableFloat(DLEnv::RateParam, V.PrecipRate);
		const bool bWant = V.PrecipRate > 0.01f;
		if (bWant && !PrecipComponent->IsActive()) PrecipComponent->Activate();
		else if (!bWant && PrecipComponent->IsActive()) PrecipComponent->Deactivate();
	}

	// ---- Cascade fallback (atmosphere pass): owned pack effects when no Niagara system is set for this type ----
	{
		const UDLAtmosphereSettings* A = UDLAtmosphereSettings::Get();
		const bool bHasNiagara = !V.PrecipType.IsNone() && S->PrecipitationSystems.Contains(V.PrecipType);
		const FName WantType = bHasNiagara ? NAME_None : V.PrecipType;
		if (PrecipCascadeType != WantType)
		{
			if (PrecipCascade) { PrecipCascade->DestroyComponent(); PrecipCascade = nullptr; }
			if (PrecipCascade2) { PrecipCascade2->DestroyComponent(); PrecipCascade2 = nullptr; }
			PrecipCascadeType = WantType;
			if (const TSoftObjectPtr<UParticleSystem>* Soft = WantType.IsNone() ? nullptr : A->PrecipitationCascade.Find(WantType))
			{
				if (UParticleSystem* PS = Soft->LoadSynchronous())
				{
					// Atmosphere v2: ash/embers/sand reuse owned snow/dust emitters with their own sprite material, and a
					// second emitter 6 m higher thickens heavy weather (Cascade has no rate input).
					UMaterialInterface* Override = nullptr;
					if (const TSoftObjectPtr<UMaterialInterface>* Ov = A->PrecipCascadeMaterialOverride.Find(WantType))
					{
						Override = Ov->LoadSynchronous();
					}
					auto SpawnOne = [&](const FVector& At) -> UParticleSystemComponent*
					{
						UParticleSystemComponent* C = UGameplayStatics::SpawnEmitterAtLocation(World, PS, At, FRotator::ZeroRotator, FVector::OneVector, /*bAutoDestroy*/ false);
						if (C && Override)
						{
							const int32 N = FMath::Max(1, C->GetNumMaterials());
							for (int32 i = 0; i < N; ++i) C->SetMaterial(i, Override);
						}
						return C;
					};
					PrecipCascade = SpawnOne(ViewLoc);
					PrecipCascade2 = SpawnOne(ViewLoc + FVector(0.f, 0.f, 600.f));
					if (PrecipCascade2) PrecipCascade2->Deactivate();
				}
			}
		}
		if (PrecipCascade)
		{
			PrecipCascade->SetWorldLocation(ViewLoc);
			PrecipCascade->SetFloatParameter(DLEnv::RateParam, V.PrecipRate);
			const bool bWant = V.PrecipRate > 0.01f;
			if (bWant && !PrecipCascade->IsActive()) PrecipCascade->Activate(true);
			else if (!bWant && PrecipCascade->IsActive()) PrecipCascade->Deactivate();
		}
		if (PrecipCascade2)
		{
			PrecipCascade2->SetWorldLocation(ViewLoc + FVector(0.f, 0.f, 600.f));
			const bool bLowFx = Scalability::GetQualityLevels().EffectsQuality <= 0;
			const bool bWant2 = !bLowFx && V.PrecipRate > A->CascadeSecondLayerRate;
			if (bWant2 && !PrecipCascade2->IsActive()) PrecipCascade2->Activate(true);
			else if (!bWant2 && PrecipCascade2->IsActive()) PrecipCascade2->Deactivate();
		}
	}

	// ---- Falling leaves (Fall) ----
	const float LeafRate = SeasonBlendedValue([](const FSeasonsRow& R) { return R.LeafFall; }) * (1.f - 0.5f * V.PrecipRate);
	if (LeafRate > 0.01f && !LeavesComponent)
	{
		if (UNiagaraSystem* Sys = S->FallingLeavesSystem.LoadSynchronous())
		{
			LeavesComponent = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Sys, ViewLoc, FRotator::ZeroRotator,
				FVector::OneVector, false, true, ENCPoolMethod::None);
		}
	}
	if (LeafRate > 0.01f && !LeavesComponent && !LeavesCascade && S->FallingLeavesSystem.IsNull())
	{
		if (UParticleSystem* PS = UDLAtmosphereSettings::Get()->FallingLeavesCascade.LoadSynchronous())
		{
			LeavesCascade = UGameplayStatics::SpawnEmitterAtLocation(World, PS, ViewLoc, FRotator::ZeroRotator, FVector::OneVector, false);
		}
	}
	if (LeavesCascade)
	{
		if (LeafRate <= 0.01f) { LeavesCascade->DestroyComponent(); LeavesCascade = nullptr; }
		else LeavesCascade->SetWorldLocation(ViewLoc);
	}
	if (LeavesComponent)
	{
		if (LeafRate <= 0.01f)
		{
			LeavesComponent->DestroyComponent();
			LeavesComponent = nullptr;
		}
		else
		{
			LeavesComponent->SetWorldLocation(ViewLoc);
			LeavesComponent->SetVariableFloat(DLEnv::RateParam, LeafRate * (0.5f + 0.5f * V.Wind));
		}
	}
}
