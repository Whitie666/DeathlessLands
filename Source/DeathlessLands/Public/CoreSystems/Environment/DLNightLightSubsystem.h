// Atmosphere pass (6 Dec 2026): turns town lights on at dusk and off at dawn, and keeps only the nearest N on.
// Client only (no dedicated server). Works on any actor tagged:
//   DL.NightLight         its light components fade in at dusk / out at dawn; its particle components start/stop with them
//   DL.NightLight.Always  same, but always on (Kurayami lantern town "where it is always dusk", dungeons)
// Placed by Tools/atmosphere/place_town_lights.py. Light components should be non-shadow, movable.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLNightLightSubsystem.generated.h"

class ULightComponent;
class UFXSystemComponent;

UCLASS()
class DEATHLESSLANDS_API UDLNightLightSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLNightLightSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickableInEditor() const override { return false; }

	/** 0 = day, 1 = full night (smooth around dusk/dawn). */
	UFUNCTION(BlueprintPure, Category = "Environment|Night Lights")
	float GetNightAmount() const { return NightAmount; }

	/** Forces a rescan of tagged actors (World Partition streaming also triggers one every few seconds). */
	UFUNCTION(BlueprintCallable, Category = "Environment|Night Lights")
	void Rescan() { RescanTimer = 0.f; }

private:
	struct FTrackedLight
	{
		TWeakObjectPtr<AActor> Actor;
		TArray<TWeakObjectPtr<ULightComponent>> Lights;
		TArray<float> BaseIntensity;
		TArray<TWeakObjectPtr<UFXSystemComponent>> Effects;
		bool bAlways = false;
		float Current = -1.f;  // 0..1 fade, -1 = not initialised
		bool bWanted = false;
	};

	void DoRescan();
	void ApplyFade(FTrackedLight& L, float Value);

	TArray<FTrackedLight> Tracked;
	float RescanTimer = 0.f;
	float RankTimer = 0.f;
	float NightAmount = 0.f;
};
