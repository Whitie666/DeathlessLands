// far_views (8 Dec 2026): long-distance views on the client.
//  - Per graphics tier: landscape LOD distribution + static mesh LOD distance (set by code; not scalability CVars).
//  - Distance haze: height fog max opacity / start distance and sky-atmosphere aerial perspective, so distant mountains,
//    towns and giant trees read as layered silhouettes. The weather keeps owning fog DENSITY (no fight with it).
//  - Breach beacons: a light column over every open Breach from the replicated map markers (the portal itself only
//    replicates within 400 m), coloured by tier, fading out near the portal where its own flames take over.
//  - Vista points: at the top of a climb / an overlook, the names and distances of the towns in view are shown for a
//    few seconds (achievements for the climbs already exist in the quests/exploration packs; this adds no reward).
// The far geometry itself (towns, forests, landmarks beyond the 512 m streaming range) comes from World Partition HLODs
// built by Tools/far_views/Run_FarViews.ps1. Console: DL.FarView.Report, DL.FarView.ShowVista, dl.FarView.Enable.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLFarViewSubsystem.generated.h"

class AActor;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class SDLFarViewLabels;

UCLASS()
class DEATHLESSLANDS_API UDLFarViewSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLFarViewSubsystem* Get(const UWorld* World);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableInEditor() const override { return false; }

	/** Log what the player can see: tier values, fog/atmosphere, HLOD actors, beacons, nearest vista. */
	void Report() const;
	/** Show the vista names now at the camera (test / screenshot aid). */
	void ShowVistaNow();

private:
	void ApplyTier();
	void ApplyHaze();
	void UpdateBeacons();
	void UpdateVistas(float DeltaTime);
	void ShowLabels(const FString& Title, float Seconds);
	void RemoveLabels();
	int32 ViewDistanceTier() const;

	float SlowTimer = 0.f;
	float BeaconTimer = 0.f;
	int32 AppliedTier = -2;
	bool bHazeLogged = false;

	// Beacons: one transient client actor with one instanced cylinder component.
	TWeakObjectPtr<AActor> BeaconActor;
	TWeakObjectPtr<UInstancedStaticMeshComponent> BeaconISM;
	bool bBeaconAssetsTried = false;
	bool bBeaconAssetsOk = false;
	uint32 BeaconHash = 0;
	int32 BeaconCount = 0;

	// Vistas
	TMap<FName, double> VistaCooldownUntil;
	TMap<FName, float> VistaGroundZ;       // traced once per vista when near
	FName CurrentVista;
	TSharedPtr<SDLFarViewLabels> Labels;
	double LabelsUntil = 0.0;
};
