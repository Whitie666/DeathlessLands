// DeathlessLands - generic skill projectile. Server moves and hits; clients only see it (replicated movement)
// with the VFX from DT_VFXSlots ("Projectile.<element>", filled from the project's projectile VFX packs).
// Pierce, chain (ricochet), split (fork), return (boomerang), homing and explode-on-hit come from the cards.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Abilities/DLSkillCombat.h"
#include "DLSkillProjectile.generated.h"

class USphereComponent;
class UProjectileMovementComponent;
class UFXSystemComponent;

UCLASS(Blueprintable)
class DEATHLESSLANDS_API ADLSkillProjectile : public AActor
{
	GENERATED_BODY()

public:
	ADLSkillProjectile();

	/** Call between SpawnActorDeferred and FinishSpawning (server). */
	void InitProjectile(const FDLSkillHitContext& InCtx, const FVector& Direction, AActor* HomingTarget);

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USphereComponent> Collision;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UProjectileMovementComponent> Movement;
	UPROPERTY(Transient) TObjectPtr<UFXSystemComponent> TrailFX;

	/** Replicated so clients can pick the matching VFX (element can change with cards). */
	UPROPERTY(ReplicatedUsing = OnRep_Visual) FName VisualSkill;
	UPROPERTY(ReplicatedUsing = OnRep_Visual) FName VisualElement;
	UPROPERTY(Replicated) float VisualScale = 1.f;
	UFUNCTION() void OnRep_Visual();

	/** Set when the projectile has done its job: it stops, stops colliding, its effect stops spawning and the
	 *  particles already in the air play out (FadeSeconds) before the actor goes. Replicated so clients fade too. */
	UPROPERTY(ReplicatedUsing = OnRep_Fading) bool bFading = false;
	UFUNCTION() void OnRep_Fading();
	void BeginFade();
	void StopVisual();
	static constexpr float FadeSeconds = 1.2f;
	void SpawnVisual();

	UFUNCTION() void OnOverlap(UPrimitiveComponent* Comp, AActor* Other, UPrimitiveComponent* OtherComp, int32 BodyIndex, bool bFromSweep, const FHitResult& Sweep);
	UFUNCTION() void OnBlocked(UPrimitiveComponent* Comp, AActor* Other, UPrimitiveComponent* OtherComp, FVector Impulse, const FHitResult& Hit);

	void HandleHit(AActor* Target, const FVector& Location);
	void Bounce(AActor* From);
	void SplitAt(const FVector& Location, AActor* Ignore);
	void Expire(const FVector& Location);
	/** Boomerang: turn back toward the caster and home on him (range end, enemy hit, or the tick after a wall hit). */
	void StartReturn();

	FDLSkillHitContext Ctx;
	TWeakObjectPtr<AActor> Homing;
	TSet<TWeakObjectPtr<AActor>> AlreadyHit;
	int32 PierceLeft = 0;
	int32 ChainLeft = 0;
	bool bReturns = false;
	bool bReturning = false;
	bool bIsSplit = false;
	float MaxDistance = 2500.f;
	FVector StartLocation = FVector::ZeroVector;
};
