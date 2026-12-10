// A flock of birds in the sky (crows, gulls, vultures circling, songbirds crossing, bats at dusk). Local to this
// machine, no collision, never attackable. One actor per flock; two "leader" skeletal meshes run the flap/glide clips
// and every other bird copies a leader's pose (leader pose), so a flock of 20 costs two animation updates.
// Pack ambient_life (8 Dec 2026).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AmbientLife/DLAmbientBird.h"
#include "DLBirdFlock.generated.h"

class USceneComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
class UMaterialInterface;
struct FDLBirdSpecies;

UCLASS(NotPlaceable, Transient)
class DEATHLESSLANDS_API ADLBirdFlock : public AActor
{
	GENERATED_BODY()

public:
	ADLBirdFlock();

	/**
	 * Center: the circle centre or the crossing start, at flight height. CrossDir: crossing direction (ignored when the
	 * species circles this time). Ground under the flock is re-traced now and then so it never sinks into a hill.
	 */
	void Start(const FDLBirdSpecies& Species, USkeletalMesh* Mesh, UMaterialInterface* Material, const FDLBirdClips& Clips,
		float MeshYaw, int32 Count, const FVector& Center, float HeightAboveGround_cm, const FVector& CrossDir, int32 Seed);
	/** Stop circling and fly off in a straight line (row switched off, budget shrank). */
	void Leave(const FVector& AwayFrom);

	int32 GetBirdCount() const { return Birds.Num(); }
	bool IsLeaving() const { return bLeaving || !bCircling; }
	FName RowKey;

	virtual void Tick(float DeltaSeconds) override;

private:
	void SetGlide(bool bGlide);
	float GroundBelow(const FVector& At) const;

	UPROPERTY(VisibleAnywhere, Category = "Flock") TObjectPtr<USceneComponent> Root;
	UPROPERTY(Transient) TArray<TObjectPtr<USkeletalMeshComponent>> Birds;
	UPROPERTY(Transient) FDLBirdClips FlockClips;

	TArray<FVector> Offsets;     // formation offset in flock space (X forward, Y right, Z up), cm
	TArray<float> Phases;
	FRandomStream Rng;
	FVector Center = FVector::ZeroVector;
	FVector Dir = FVector::ForwardVector;
	float Radius = 3000.f;
	float Angle = 0.f;
	float AngularSign = 1.f;
	float Speed = 900.f;
	float Height = 3000.f;
	float GroundZ = 0.f;
	float TargetGroundZ = 0.f;
	float GroundCheck = 0.f;
	float FlapRate = 1.f;
	float GlideShare = 0.3f;
	float Flutter = 0.f;
	float PhaseTime = 0.f;
	float PhaseLength = 3.f;
	float MeshYawOffset = -90.f;
	float Age = 0.f;
	bool bCircling = true;
	bool bLeaving = false;
	bool bGliding = false;
};
