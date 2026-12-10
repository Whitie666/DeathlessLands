// One perched bird (crow, pigeon, gull on the water, owl...) for ambient life. Local to this machine: not replicated,
// no collision, no combat. It idles, pecks and hops; when a hero comes close it takes off and flies away, then hides
// and goes back to the subsystem's pool. Pack ambient_life (8 Dec 2026).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLAmbientBird.generated.h"

class USkeletalMeshComponent;
class USkeletalMesh;
class UMaterialInterface;
class UAnimSequenceBase;
struct FDLBirdSpecies;

/** Clips shared by every bird (crow skeleton). Loaded once by the subsystem. */
USTRUCT()
struct FDLBirdClips
{
	GENERATED_BODY()

	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> Fly;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> Glide;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> TakeOff;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> Landing;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> Hop;
	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequenceBase>> Idles;

	bool IsUsable() const { return Fly != nullptr && Idles.Num() > 0; }
};

UCLASS(NotPlaceable, Transient)
class DEATHLESSLANDS_API ADLAmbientBird : public AActor
{
	GENERATED_BODY()

public:
	ADLAmbientBird();

	/** Wake a pooled bird at Location. */
	void Wake(const FDLBirdSpecies& Species, USkeletalMesh* Mesh, UMaterialInterface* Material, const FDLBirdClips& InClips,
		float MeshYaw, const FVector& Location, float Yaw, bool bOnWater, bool bShadows, int32 Seed);
	/** Scare it now (a hero came close, a fight started next to it). */
	void Scare(const FVector& From);
	/** Hide and stop; the subsystem may wake it again. */
	void Sleep();

	bool IsAwake() const { return State != EState::Asleep; }
	bool HasFlownOff() const { return State == EState::TakeOff || State == EState::Fly; }
	float GetFleeDistance_cm() const { return FleeDistance_cm; }

	virtual void Tick(float DeltaSeconds) override;

private:
	enum class EState : uint8 { Asleep, Idle, Hop, TakeOff, Fly };

	void PlayOnce(UAnimSequenceBase* Clip, float Rate = 1.f);
	void PlayLoop(UAnimSequenceBase* Clip, float Rate = 1.f);
	void EnterIdle();

	UPROPERTY(VisibleAnywhere, Category = "Bird") TObjectPtr<USkeletalMeshComponent> Mesh;
	UPROPERTY(Transient) FDLBirdClips Clips;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> CurrentClip;

	FRandomStream Rng;
	EState State = EState::Asleep;
	float StateTime = 0.f;
	float StateDuration = 0.f;
	float FleeDistance_cm = 900.f;
	float FlapRate = 1.f;
	float FlySpeed = 900.f;
	float MeshYawOffset = -90.f;
	float BaseZ = 0.f;
	float BobPhase = 0.f;
	FVector HopFrom = FVector::ZeroVector;
	FVector HopTo = FVector::ZeroVector;
	FVector FlyDir = FVector::ForwardVector;
	bool bFloats = false;
};
