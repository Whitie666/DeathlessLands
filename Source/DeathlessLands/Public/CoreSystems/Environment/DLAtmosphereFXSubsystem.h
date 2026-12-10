// Atmosphere v2 (7 Dec 2026): client-side weather layers, night sky and ambient effect culling.
//  - Weather layers: up to 3 camera-centred cylinders with a scrolling precipitation material per type (rain, snow, ash,
//    embers, sand, petals). Opacity follows the blended weather rate, so drizzle and downpour finally look different;
//    the owned Cascade emitters keep the 3D flakes near the camera. Effects quality Low = 1 layer, Medium = 2, High+ = 3.
//  - Night sky: one sky sphere (unlit additive, behind the world) with stars, a moon disc (tinted red under W_BloodMoon)
//    and aurora (Everfrost, Frostpeak faintly, any region under W_Aurora). Stars fade with clouds and dusk.
//  - Rotating set-pieces: actors tagged DL.RotateYaw turn around Z (lighthouse beam), client only, RotateYawDegPerSec.
//  - Ambient: actors tagged DL.Ambient (chimney smoke, mist emitters, banners' particle bits) run their particle
//    components only when near the camera (nearest N, distance cap), day and night.
// Settings: Project Settings > Game > DeathlessLands Atmosphere (UDLAtmosphereSettings). No server work.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLAtmosphereFXSubsystem.generated.h"

class AActor;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UFXSystemComponent;

UCLASS()
class DEATHLESSLANDS_API UDLAtmosphereFXSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLAtmosphereFXSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickableInEditor() const override { return false; }

	/** Current star visibility 0..1 (for UI/debug). */
	UFUNCTION(BlueprintPure, Category = "Environment|Atmosphere") float GetStarVisibility() const { return StarVisibility; }
	UFUNCTION(BlueprintPure, Category = "Environment|Atmosphere") float GetAuroraAmount() const { return AuroraAmount; }

private:
	void EnsureHost();
	void UpdatePrecipLayers(const FVector& ViewLoc, FName Type, float Rate, float Wind);
	void UpdateNightSky(const FVector& ViewLoc, float DeltaTime);
	void UpdateAmbient(const FVector& ViewLoc, float DeltaTime);

	UPROPERTY(Transient) TObjectPtr<AActor> Host;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Layers;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> LayerMIDs;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> SkySphere;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SkyMID;
	FName LayerType;
	float StarVisibility = 0.f;
	float AuroraAmount = 0.f;
	bool bHostFailed = false;

	struct FAmbient
	{
		TWeakObjectPtr<AActor> Actor;
		TArray<TWeakObjectPtr<UFXSystemComponent>> Effects;
		bool bOn = true; // placed effects start active
	};
	TArray<FAmbient> Ambient;
	TArray<TWeakObjectPtr<AActor>> Rotators;
	float AmbientRescan = 0.f;
	float AmbientRank = 0.f;
};
