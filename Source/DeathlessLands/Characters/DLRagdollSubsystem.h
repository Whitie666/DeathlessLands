// Death ragdolls for every character (heroes, enemies, bosses), 5 Dec 2026.
//  - runs on every machine that renders (listen host, clients, single player); a dedicated server only stops the body
//  - impulse from the killing blow (ADLCharacterBase::DeathImpulse, replicated with bDead)
//  - budget: at most dl.Ragdoll.Max bodies simulate; older ones sleep (pose kept), far deaths collapse without physics
//  - bodies without a physics asset (some creature meshes): topple over, unless they play their own death animation
//  - cleanup: corpses sink into the ground after CorpseSinkDelay_s; the actor is still destroyed by its life span
// Console: dl.Ragdoll.Max <n>, dl.Ragdoll.Stats.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLRagdollSubsystem.generated.h"

class ACharacter;
class USkeletalMeshComponent;

UCLASS()
class DEATHLESSLANDS_API UDLRagdollSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLRagdollSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableWhenPaused() const override { return false; }

	/**
	 * Death visuals for Character on this machine (call from OnDeathVisuals: server and OnRep_Dead on clients).
	 * Ragdoll when the body has a physics asset and is near the camera; otherwise a collapse, unless
	 * bOwnDeathAnimation (the caller plays a death clip instead). Returns true when physics took over the body.
	 */
	bool StartDeath(ACharacter* Character, const FVector& Impulse, bool bOwnDeathAnimation, bool bHero);

	/** True while Character's body is a ragdoll here. */
	bool IsRagdoll(const ACharacter* Character) const;

	int32 NumSimulating() const;
	FString BuildStatsString() const;

	/** Velocity change for a death caused by Killer (cm/s), already scaled for the victim's size. Server. */
	static FVector ComputeDeathImpulse(const ACharacter* Victim, const AActor* Killer);

private:
	struct FEntry
	{
		TWeakObjectPtr<ACharacter> Character;
		TWeakObjectPtr<USkeletalMeshComponent> Mesh;
		double StartTime = 0.0;
		float SinkDelay = 4.5f;
		bool bPhysics = false;
		bool bAsleep = false;
		bool bSinking = false;
		bool bDone = false;
		double SinkStart = 0.0;
		// Collapse (no physics)
		FQuat CollapseFrom = FQuat::Identity;
		FQuat CollapseTo = FQuat::Identity;
		FVector RelLocStart = FVector::ZeroVector;
		float CollapseDrop = 0.f;
	};

	bool StartPhysics(FEntry& E, ACharacter* Character, USkeletalMeshComponent* Mesh, const FVector& Impulse);
	void StartCollapse(FEntry& E, ACharacter* Character, USkeletalMeshComponent* Mesh, const FVector& Impulse);
	void Sleep(FEntry& E);
	void EnforceBudget();
	float DistanceToViewSq(const FVector& Location) const;
	int32 MaxSimulating() const;

	TArray<FEntry> Entries;
};
