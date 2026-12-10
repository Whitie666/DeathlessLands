// Ambient life: birds in the sky and on the ground, butterflies, insects, fish jumping, drifting seeds and embers,
// rain puddles. Pack ambient_life (8 Dec 2026).
//
// Local to each player's machine (never created on a dedicated server, nothing replicates): every player sees their
// own birds, which costs the server nothing and cannot desync gameplay. Nothing collides and nothing can be targeted.
//
// Sources:
//  - DT_AmbientLife rows: per region, around the camera, by time of day, season and weather;
//  - world spawn rows (DT_WorldSpawns, Kind Wildlife/Crowd) about birds and swarms ("Crows", "Gulls", "Koi in the
//    garden ponds", "Butterflies (Niagara)"): the spawner leaves them to us (TakesWorldSpawnRow) and we draw them at
//    their spawn point when the camera is near.
//
// Budgets by effects quality (Project Settings > DL Ambient Life). Assets load asynchronously once and are released
// in Deinitialize; actors are pooled (perched birds) or destroyed when far (flocks, effects, puddles).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/StreamableManager.h"
#include "AmbientLife/DLAmbientLifeTypes.h"
#include "AmbientLife/DLAmbientBird.h"
#include "DLAmbientLifeSubsystem.generated.h"

class ADLBirdFlock;
class ADLAmbientBird;
class UFXSystemComponent;
class UFXSystemAsset;
class UDecalComponent;
class UDataTable;
class USkeletalMesh;
class UMaterialInterface;
struct FDLWorldSpawnRow;

UCLASS()
class DEATHLESSLANDS_API UDLAmbientLifeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLAmbientLifeSubsystem* Get(const UObject* WorldContext);

	/** True when ambient life draws this world spawn row (birds, swarms), so the spawner must not make agents for it. */
	static bool TakesWorldSpawnRow(const FDLWorldSpawnRow& Row);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return bReady; }

	/** Scare perched birds around a point (big hits, explosions). Radius in cm. */
	UFUNCTION(BlueprintCallable, Category = "Ambient Life")
	void ScareBirds(const FVector& Location, float Radius_cm = 2500.f);

	/** Console: dl.Ambient.Stats */
	FString GetStatsLine() const;

private:
	struct FActiveRule
	{
		FName Key;                  // DT row name or SP:<Id>
		EDLAmbientKind Kind = EDLAmbientKind::Flock;
		FName Species;
		EDLAmbientHabitat Habitat = EDLAmbientHabitat::Any;
		int32 Target = 0;
		int32 GroupMin = 3;
		int32 GroupMax = 8;
		float HeightMin_cm = 2500.f;
		float HeightMax_cm = 6000.f;
		float RingMin_cm = 3000.f;
		float RingMax_cm = 12000.f;
		bool bAnchored = false;     // world spawn row: placed around Anchor within AnchorRadius
		FVector Anchor = FVector::ZeroVector;
		float AnchorRadius_cm = 0.f;
	};

	/** A world spawn row handed to us by the spawner. */
	struct FSpawnAnchor
	{
		FName Key;
		FVector Location = FVector::ZeroVector;
		float Radius_cm = 2000.f;
		EDLAmbientKind Kind = EDLAmbientKind::Perched;
		FName Species;
		EDLAmbientTime Time = EDLAmbientTime::Always;
		bool bInWater = false;
		double CooldownUntil = 0.0;
	};

	struct FPerchedGroup
	{
		FName Key;
		TArray<TWeakObjectPtr<ADLAmbientBird>> Birds;
		FVector Center = FVector::ZeroVector;
		bool bFled = false;
	};

	struct FSwarm
	{
		FName Key;
		TWeakObjectPtr<UFXSystemComponent> Comp;
		double Expires = 0.0;
		double DestroyAt = 0.0;     // set when retiring (let particles die)
	};

	struct FPuddle
	{
		FName Key;
		TWeakObjectPtr<UDecalComponent> Decal;
		double DestroyAt = 0.0;
	};

	struct FEnvNow
	{
		FName Region;
		FName Weather;
		int32 Season = 0;
		float Hour = 12.f;
		bool bNight = false;
		bool bDusk = false;
	};

	void StartLoading();
	void OnCoreAssetsLoaded();
	void GatherSpawnAnchors();
	void Think();
	FEnvNow SampleEnv(const FVector& View) const;
	bool IsTimeOk(EDLAmbientTime Time, const FEnvNow& Env) const;
	bool IsRowActive(const FDLAmbientLifeRow& Row, const FEnvNow& Env) const;
	void BuildRules(const FVector& View, const FEnvNow& Env, TArray<FActiveRule>& Out) const;
	bool FindSpot(const FActiveRule& Rule, const FVector& View, FVector& OutLocation, bool& bOutWater, int32& InOutTraces) const;
	bool HabitatOk(EDLAmbientHabitat Habitat, const FVector& Ground, bool bWater, int32& InOutTraces) const;
	bool TraceDown(const FVector& At, FVector& OutHit, bool& bOutWater, FVector* OutNormal = nullptr, bool* bOutLandscape = nullptr) const;

	void SpawnFlock(const FActiveRule& Rule, const FVector& View, const FEnvNow& Env, int32& InOutTraces);
	void SpawnPerched(const FActiveRule& Rule, const FVector& View, int32& InOutTraces);
	void SpawnSwarm(const FActiveRule& Rule, const FVector& View, int32& InOutTraces);
	void SpawnPuddle(const FActiveRule& Rule, const FVector& View, int32& InOutTraces);
	void RetireSwarm(FSwarm& S, double Now);
	void RetirePuddle(FPuddle& P, double Now);

	USkeletalMesh* MeshFor(const FDLBirdSpecies& Species) const;
	UMaterialInterface* MaterialFor(const FDLBirdSpecies& Species) const;
	UFXSystemAsset* EffectFor(FName Swarm);
	ADLAmbientBird* TakePooledBird();
	TArray<FVector> HeroLocations() const;
	int32 Quality() const;
	double Now() const;

	UPROPERTY(Transient) TObjectPtr<UDataTable> Table;
	UPROPERTY(Transient) TObjectPtr<USkeletalMesh> DefaultBirdMesh;
	UPROPERTY(Transient) FDLBirdClips Clips;
	UPROPERTY(Transient) TMap<FName, TObjectPtr<USkeletalMesh>> SpeciesMeshes;
	UPROPERTY(Transient) TMap<FName, TObjectPtr<UMaterialInterface>> SpeciesMaterials;
	UPROPERTY(Transient) TMap<FName, TObjectPtr<UFXSystemAsset>> SwarmAssets;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInterface>> PuddleMaterials;
	UPROPERTY(Transient) TArray<TObjectPtr<ADLAmbientBird>> BirdPool;
	UPROPERTY(Transient) TArray<TObjectPtr<ADLBirdFlock>> Flocks;
	/** Owns the swarm and puddle components. */
	UPROPERTY(Transient) TObjectPtr<AActor> Holder;

	TArray<FSpawnAnchor> Anchors;
	TArray<FPerchedGroup> Perched;
	TArray<FSwarm> SwarmList;
	TArray<FPuddle> Puddles;
	TSet<FName> SwarmLoading;

	TSharedPtr<FStreamableHandle> CoreHandle;
	TArray<TSharedPtr<FStreamableHandle>> SwarmHandles;
	FRandomStream Rng;
	double NextThink = 0.0;
	double NextAnchorGather = 0.0;
	int32 AnchorGathers = 0;
	bool bReady = false;
	bool bAssetsReady = false;
};
