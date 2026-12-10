// Fix pack "bows": a real arrow / crossbow bolt. Server-spawned and replicated like ADLProjectile, but it drops
// with gravity, can pass through enemies (pierce), and stays stuck in walls and ground for a few seconds.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/DLTypes.h"
#include "DLArrowProjectile.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class UProjectileMovementComponent;
class UNiagaraComponent;
class ADLCharacterBase;

/** Everything one arrow needs to fly. */
struct FDLArrowShot
{
	FVector From = FVector::ZeroVector;
	FVector Direction = FVector::ForwardVector;
	float Speed = 5000.f;          // cm/s
	float GravityScale = 0.5f;     // share of world gravity
	float Range = 2500.f;          // cm of flight before the arrow vanishes
	float Damage = 0.f;
	bool bCrit = false;
	int32 Pierce = 0;              // enemies passed through after the first hit
	float Radius = 0.f;            // > 0: bursts in this radius on the first hit
	float LeechPct = 0.f;
	float Knockback = 0.f;
	EDLElement Element = EDLElement::Physical;
	FName SkillId;                 // for the burst cue
	float Scale = 1.f;             // arrow model size (bolts are shorter)
	FName Status;                  // fix pack "bows_effects": DT_StatusEffects row put on each enemy hit
	float StatusChance = 100.f;
};

UCLASS()
class DEATHLESSLANDS_API ADLArrowProjectile : public AActor
{
	GENERATED_BODY()

public:
	ADLArrowProjectile();

	/** Server only. Source may be a hero or an enemy (enemy archers can use the same arrow). */
	static ADLArrowProjectile* Launch(ADLCharacterBase* Source, const FDLArrowShot& Shot);

	/**
	 * Puts the arrow model on Comp: scaled to UDLRangedSettings::ArrowLength x Scale, tip along the component's +X,
	 * centred on its origin. Falls back to a thin cylinder when the model is not in the project. Also used for the
	 * arrow on the string.
	 */
	static void SetupArrowMesh(UStaticMeshComponent* Comp, float Scale);

protected:
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Server: the shot's status on one enemy it hit (no-op without a status or a target ASC). */
	void ApplyArrowStatus(ADLCharacterBase* Target, const FVector& Where);
	// Rebuild 10 Dec: UFUNCTION was on ApplyArrowStatus by mistake, so this overlap never bound and arrows never hit.
	UFUNCTION()
	void OnArrowOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void OnArrowStop(const FHitResult& ImpactResult);

	UFUNCTION()
	void OnRep_Look();

	UFUNCTION()
	void OnRep_Stuck();

	void ApplyLook();
	void Burst(const FVector& Location, ADLCharacterBase* DirectHit);
	void DamageHearts(const FVector& Location);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProjectileMovementComponent> Movement;

	UPROPERTY(Transient)
	TObjectPtr<UNiagaraComponent> Trail;

	UPROPERTY(ReplicatedUsing = OnRep_Look)
	EDLElement Element = EDLElement::Physical;

	UPROPERTY(ReplicatedUsing = OnRep_Look)
	float ArrowScale = 1.f;

	UPROPERTY(ReplicatedUsing = OnRep_Stuck)
	bool bStuck = false;

	TWeakObjectPtr<ADLCharacterBase> Source;
	TArray<TWeakObjectPtr<AActor>> AlreadyHit;
	FName SkillId;
	FName Status;
	float StatusChance = 100.f;
	float Damage = 0.f;
	float Radius = 0.f;
	float LeechPct = 0.f;
	float Knockback = 0.f;
	int32 PierceLeft = 0;
	bool bCrit = false;
	bool bDone = false;
	EDLElement TrailElement = EDLElement::Physical;
};
