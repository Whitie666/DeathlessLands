// DeathlessLands - a rounded resource bar drawn by one Image with M_HUD_RoundedBar (see Materials/M_HUD_RoundedBar.hlsl).
// Material parameters: Fill (0..1), Lag (0..1, the pale "damage taken" chunk that drains after a short delay),
// Shield (0..1 extra white overlay), ColorA/ColorB (fill gradient), Pulse (0..1 low-health throb).
// Used by vitals, target frame, party frames and the cast bar. No Tick: the lag drains on a short timer only while
// it is catching up, then the timer stops.
#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"

class UImage;
class UMaterialInstanceDynamic;
class UUserWidget;

struct DEATHLESSLANDS_API FDLHUDBar
{
	/** Grab (or create) the MID on the image. Call in NativeConstruct. */
	void Init(UImage* InImage, const FLinearColor& ColorA, const FLinearColor& ColorB);
	/** Set the value. Drops show a lag chunk; gains snap (the lag follows at once). bInstant skips the lag. */
	void SetFraction(UUserWidget* Owner, float NewFill, bool bInstant = false);
	void SetShield(float ShieldFraction);
	void SetColors(const FLinearColor& ColorA, const FLinearColor& ColorB);
	void SetPulse(float Pulse);
	void Stop(UUserWidget* Owner);

	float GetFill() const { return Fill; }
	bool IsValid() const { return MID != nullptr; }

	/** Delay before the lag chunk starts draining, and drain speed (fraction per second). */
	float LagDelay = 0.45f;
	float LagSpeed = 0.7f;

private:
	void TickLag(UUserWidget* Owner);

	TWeakObjectPtr<UMaterialInstanceDynamic> MID;
	float Fill = 1.f;
	float Lag = 1.f;
	double LagStartTime = 0.0;
	FTimerHandle LagTimer;
};

/** "12.4k", "1.25M", "980" (DPS meter, big HP pools). */
DEATHLESSLANDS_API FText DLFormatCompact(double Value);
/** "1:05", "12", "4.2" (cooldowns, timers: tenths under 10 s when bTenthsUnder10). */
DEATHLESSLANDS_API FText DLFormatSeconds(float Seconds, bool bTenthsUnder10 = true);
