#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLWaterLife.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
class UBuoyancyComponent;
class AWaterBody;
class UNiagaraComponent;
class UNiagaraSystem;

/**
 * A barrel, crate or log floating on real water physics: it rides the lake and sea waves and drifts down rivers with the
 * current (Water plugin buoyancy). Cosmetic and local to each machine, like the wildlife, so it costs the server nothing.
 */
UCLASS(NotPlaceable, Transient)
class DEATHLESSLANDS_API ADLFloatingDebris : public AActor
{
	GENERATED_BODY()

public:
	ADLFloatingDebris();

	/** Returns false when the mesh is missing. */
	bool Init(int32 Variant);
	float GetAge() const { return Age; }
	/** Sank to the bottom (spawned over the shallows or outside the water): remove it. */
	bool IsStranded() const { return Age > 6.f && GetActorLocation().Z < SpawnZ - 150.f; }
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Body;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBuoyancyComponent> Buoyancy;
	float Age = 0.f;
	float SpawnZ = 0.f;
};

/**
 * Keeps a little floating debris on the rivers and lakes near the local player, and the interactive water surface
 * (Water Advanced shallow-water simulation: ripples and wakes from anything moving through the water) around them.
 */
UCLASS()
class DEATHLESSLANDS_API UDLWaterLifeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLWaterLifeSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override;
	virtual void Deinitialize() override;

	int32 GetDebrisCount() const { return Debris.Num(); }

private:
	/** Nearest point on any river spline (surface height) within MaxDist, and the spline key there. */
	bool FindNearbyWater(const FVector& View, float MaxDist, FVector& OutPoint, AWaterBody*& OutBody, float& OutKey, float& OutDist) const;
	void UpdateRipples(APawn* Pawn, bool bNearWater);
	/** Every frame: tells the ripple simulation where things touch the water and how fast they move. */
	void FeedRipples(APawn* Pawn);

	UPROPERTY(Transient) TArray<TObjectPtr<ADLFloatingDebris>> Debris;
	UPROPERTY(Transient) TArray<TObjectPtr<AWaterBody>> Bodies;
	UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> Ripples;
	TArray<TWeakObjectPtr<AActor>> Impactors;
	TArray<FVector> ImpactPositions;
	TArray<float> ImpactRadii;
	TArray<FVector> ImpactVelocities;
	float LastSurfaceZ = 0.f;

	float NextCheck = 0.f;
	int32 SpawnCounter = 0;
	bool bBodiesFound = false;
};
