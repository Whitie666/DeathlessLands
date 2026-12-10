#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLWildlife.generated.h"

class USkeletalMeshComponent;
class UAnimSequenceBase;

/** Kinds of ambient animal. Each has its own mesh, clips, speeds and fear distance. */
UENUM()
enum class EDLAnimalKind : uint8
{
	Doe,
	Stag,
	Fox,
	Crow,
	Pig
};

/**
 * Ambient wildlife: deer and foxes grazing in the fields and woods, crows hopping on the ground, pigs in the town.
 * Purely cosmetic and local to each machine (not replicated, no collision), so it costs the server nothing.
 * Animals idle, wander a little, and bolt away from heroes; crows take off and fly away.
 */
UCLASS(NotPlaceable, Transient)
class DEATHLESSLANDS_API ADLAmbientAnimal : public AActor
{
	GENERATED_BODY()

public:
	ADLAmbientAnimal();

	/** Returns false when this kind's pack is missing. */
	bool Init(EDLAnimalKind InKind, const FVector& InHome, float InWanderRadius, int32 Seed);
	virtual void Tick(float DeltaSeconds) override;

	EDLAnimalKind GetKind() const { return Kind; }
	bool IsGone() const { return bGone; }

private:
	enum class EState : uint8 { Idle, Walk, Flee, TakeOff, Fly };

	void SetState(EState NewState);
	void PlayLoop(UAnimSequenceBase* Anim, float Rate = 1.f);
	void PlayOnce(UAnimSequenceBase* Anim);
	bool StepTowards(const FVector2D& Target, float Speed, float DeltaSeconds);
	const AActor* FindNearestHero(float& OutDistance) const;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkeletalMeshComponent> Mesh;

	UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequenceBase>> Idles;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> WalkAnim;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> RunAnim;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> TakeOffAnim;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> FlyAnim;
	UPROPERTY(Transient) TObjectPtr<UAnimSequenceBase> CurrentLoop;

	EDLAnimalKind Kind = EDLAnimalKind::Doe;
	EState State = EState::Idle;
	FRandomStream Rng;
	FVector Home = FVector::ZeroVector;
	FVector2D Target = FVector2D::ZeroVector;
	float WanderRadius = 1500.f;
	float StateTime = 0.f;
	float StateDuration = 3.f;
	float WalkSpeed = 120.f;
	float RunSpeed = 700.f;
	float FearDistance = 1800.f;
	float YawOffset = 0.f;
	float GroundCheckTime = 0.f;
	float HeroCheckTime = 0.f;
	bool bGone = false;
};

/**
 * Keeps a few herds of ambient animals around the local player in the start region (Hearthmere and its fields),
 * and pigs inside the town. Spawns out of sight range, removes what drifts too far, caps the count.
 * Owner decision 6: on a map where world spawns place the animals (UDLWorldSpawnSettings::bWorldSpawnOwnsAnimals,
 * UDLWorldSpawnSubsystem::DoesWorldSpawnOwnAnimals) this spawns nothing and removes what it already made.
 */
UCLASS()
class DEATHLESSLANDS_API UDLWildlifeSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLWildlifeSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override;
	virtual void Deinitialize() override;

private:
	void SpawnGroup(const FVector& ViewLocation);
	void SpawnTownPigs();

	UPROPERTY(Transient)
	TArray<TObjectPtr<ADLAmbientAnimal>> Animals;

	float NextCheck = 0.f;
	int32 SpawnCounter = 0;
	bool bTownPigsDone = false;
	/** Latched once world spawns own the animals on this map (logged once). */
	bool bYieldedToWorldSpawn = false;
};
