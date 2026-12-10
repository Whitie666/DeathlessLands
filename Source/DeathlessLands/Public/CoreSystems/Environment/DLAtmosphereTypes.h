// Atmosphere pass (6 Dec 2026): per-region sky rules so each zone looks the way the lore describes it.
// DT_RegionSky (row name = region id, e.g. R_Kurayami). A region without a row uses the defaults below (no change).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "DLAtmosphereTypes.generated.h"

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLRegionSkyRow : public FTableRowBase
{
	GENERATED_BODY()

	/** 0..1. While the real sun is up, hold the displayed sun between Min/Max elevation (Kurayami: endless dusk). Night stays night. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sky") float HoldSunWeight = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sky") float HoldSunElevationMinDeg = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sky") float HoldSunElevationMaxDeg = 5.f;
	/** Azimuth for the held sun in the world-clock convention (0 east, 90 south, 180 west). -1 = follow the clock. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sky") float HoldSunAzimuthDeg = 180.f;

	/** Multiplies the sun on top of the weather (Grey Kingdom sunless: 0.15, Scar overcast: 0.5). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sky") float SunIntensityMult = 1.f;
	/** Sun colour tint (white = none). Kept moderate so HDR does not clip. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sky") FLinearColor SunTint = FLinearColor::White;
	/** Cloud coverage never drops below this here (written to MPC CloudCoverage). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sky") float CloudCoverageMin = 0.f;
	/** Height fog inscattering tint, blended by FogTintAlpha (0 = keep the level's fog colour). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sky") FLinearColor FogTint = FLinearColor::White;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sky") float FogTintAlpha = 0.f;

	/** Whitie 6 Dec: dark where lore says so. 0 = moonlit and readable, 1 = you need a lantern or torch. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Night") float NightDarkness = 0.f;
	/** Lowest auto-exposure EV100 at full night darkness (stops the eye adapting dark nights back to grey). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Night") float NightExposureMinEV = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Night") FLinearColor MoonTint = FLinearColor(0.75f, 0.82f, 1.f);
	/** While this weather is active here the moon turns MoonWeatherTint (Bloodmoon: W_BloodMoon, red). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Night") FName MoonWeather;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Night") FLinearColor MoonWeatherTint = FLinearColor(1.f, 0.18f, 0.12f);

	/** Scales lightning flashes when the weather has Thunder (0 = none, 1 = normal, 2 = Stormcrown). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Storm") float LightningScale = 1.f;
};

/** Blended per-region sky values on the client. */
struct FDLSkyVisual
{
	float HoldSunWeight = 0.f;
	float HoldElevMinDeg = 2.f;
	float HoldElevMaxDeg = 5.f;
	float HoldAzimuthDeg = -1.f;
	float SunIntensityMult = 1.f;
	FLinearColor SunTint = FLinearColor::White;
	float CloudCoverageMin = 0.f;
	FLinearColor FogTint = FLinearColor::White;
	float FogTintAlpha = 0.f;
	float NightDarkness = 0.f;
	float NightExposureMinEV = 1.5f;
	FLinearColor MoonTint = FLinearColor(0.75f, 0.82f, 1.f);
	float LightningScale = 1.f;

	static FDLSkyVisual FromRow(const FDLRegionSkyRow& Row, FName ActiveWeather)
	{
		FDLSkyVisual V;
		V.HoldSunWeight = FMath::Clamp(Row.HoldSunWeight, 0.f, 1.f);
		V.HoldElevMinDeg = Row.HoldSunElevationMinDeg;
		V.HoldElevMaxDeg = FMath::Max(Row.HoldSunElevationMinDeg, Row.HoldSunElevationMaxDeg);
		V.HoldAzimuthDeg = Row.HoldSunAzimuthDeg;
		V.SunIntensityMult = Row.SunIntensityMult;
		V.SunTint = Row.SunTint;
		V.CloudCoverageMin = Row.CloudCoverageMin;
		V.FogTint = Row.FogTint;
		V.FogTintAlpha = FMath::Clamp(Row.FogTintAlpha, 0.f, 1.f);
		V.NightDarkness = FMath::Clamp(Row.NightDarkness, 0.f, 1.f);
		V.NightExposureMinEV = Row.NightExposureMinEV;
		V.MoonTint = (!Row.MoonWeather.IsNone() && Row.MoonWeather == ActiveWeather) ? Row.MoonWeatherTint : Row.MoonTint;
		V.LightningScale = Row.LightningScale;
		return V;
	}

	static FDLSkyVisual Lerp(const FDLSkyVisual& A, const FDLSkyVisual& B, float T)
	{
		FDLSkyVisual R;
		R.HoldSunWeight = FMath::Lerp(A.HoldSunWeight, B.HoldSunWeight, T);
		// Hold limits/azimuth follow the side that holds the sun more.
		const FDLSkyVisual& H = (B.HoldSunWeight >= A.HoldSunWeight) ? B : A;
		R.HoldElevMinDeg = H.HoldElevMinDeg;
		R.HoldElevMaxDeg = H.HoldElevMaxDeg;
		R.HoldAzimuthDeg = H.HoldAzimuthDeg;
		R.SunIntensityMult = FMath::Lerp(A.SunIntensityMult, B.SunIntensityMult, T);
		R.SunTint = FMath::Lerp(A.SunTint, B.SunTint, T);
		R.CloudCoverageMin = FMath::Lerp(A.CloudCoverageMin, B.CloudCoverageMin, T);
		R.FogTint = FMath::Lerp(A.FogTint, B.FogTint, T);
		R.FogTintAlpha = FMath::Lerp(A.FogTintAlpha, B.FogTintAlpha, T);
		R.NightDarkness = FMath::Lerp(A.NightDarkness, B.NightDarkness, T);
		R.NightExposureMinEV = FMath::Lerp(A.NightExposureMinEV, B.NightExposureMinEV, T);
		R.MoonTint = FMath::Lerp(A.MoonTint, B.MoonTint, T);
		R.LightningScale = FMath::Lerp(A.LightningScale, B.LightningScale, T);
		return R;
	}
};
