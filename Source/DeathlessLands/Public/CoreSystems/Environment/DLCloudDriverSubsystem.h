// weather_clouds pack (8 Dec 2026): the volumetric cloud layer follows the weather.
// Before this, the map's DL_Clouds actor kept one fixed look (MI_VolumetricCloud_LittleCloudy = few clouds) forever:
// the weather only wrote MPC_World CloudCoverage, which no cloud material reads.
//
// Client only (skips dedicated servers). Each update:
//   coverage = max(weather CloudCoverage under the camera, FairWeatherMinCoverage) + slow drift (same on all clients)
//   -> blends the parameters of the cloud presets on the coverage ramp (LittleCloudy -> Cloudy -> Storm) into one
//      dynamic material on the cloud component, plus the Foggy look when the weather fog is thick.
//   -> sun cloud-shadow strength follows the coverage; ray-march sample counts follow Effects quality.
// Console: dl.Clouds.Enable 0/1, dl.Clouds.Override <0..1> (-1 = weather), dl.Clouds.Debug 1.
// Settings: Project Settings > Game > DeathlessLands Clouds (UDLCloudSettings).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLCloudDriverSubsystem.generated.h"

class AActor;
class UVolumetricCloudComponent;
class UDirectionalLightComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UTexture;

UCLASS()
class DEATHLESSLANDS_API UDLCloudDriverSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLCloudDriverSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickableInEditor() const override { return false; }

	/** Coverage the clouds show right now (0 clear .. 1 storm), after drift and smoothing. */
	UFUNCTION(BlueprintPure, Category = "Environment|Clouds") float GetShownCoverage() const { return Shown; }

private:
	struct FLook
	{
		float Coverage = 0.f;
		TMap<FName, float> Scalars;
		TMap<FName, FLinearColor> Vectors;
		TMap<FName, TObjectPtr<UTexture>> Textures;
	};

	bool Setup();
	bool ReadLook(UMaterialInterface* M, float Coverage, FLook& Out) const;
	void CollectParameterNames(UMaterialInterface* M);
	float ComputeTargetCoverage(float& OutFogWeight) const;
	void Apply(float Coverage, float FogWeight);
	void ApplyQuality(bool bForce);
	void ApplySunShadows(float Coverage);
	bool IsFrozen(const FName& Param) const;

	TWeakObjectPtr<UVolumetricCloudComponent> Cloud;
	TWeakObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> MID;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> OriginalMaterial;
	UPROPERTY(Transient) TObjectPtr<AActor> SpawnedCloud;
	/** Key materials and their textures stay loaded while we blend from them. */
	UPROPERTY(Transient) TArray<TObjectPtr<UObject>> KeepAlive;

	TArray<FLook> Ramp;
	FLook FogLook;
	bool bHasFogLook = false;
	TArray<FName> ScalarNames;
	TArray<FName> VectorNames;
	TArray<FName> TextureNames;

	TMap<FName, float> LastScalars;
	TMap<FName, FLinearColor> LastVectors;
	TMap<FName, TObjectPtr<UTexture>> LastTextures;

	bool bSetupDone = false;
	bool bSetupFailed = false;
	bool bDisabledApplied = false;
	float SetupRetry = 0.f;
	int32 SetupTries = 0;
	float UpdateAccum = 0.f;
	float QualityTimer = 0.f;
	float SunTimer = 0.f;
	int32 LastQuality = -1;
	float LastSunStrength = -1.f;
	float Shown = -1.f;
};
