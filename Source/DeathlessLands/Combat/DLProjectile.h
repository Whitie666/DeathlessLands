#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/DLTypes.h"
#include "DLProjectile.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class UPointLightComponent;
class UProjectileMovementComponent;
class ADLCharacterBase;
class UFXSystemComponent;

/** Server-spawned, replicated bolt. Colour follows its element; explodes in an area if Radius > 0. */
UCLASS()
class DEATHLESSLANDS_API ADLProjectile : public AActor
{
	GENERATED_BODY()

public:
	ADLProjectile();

	// Server only.
	static ADLProjectile* Launch(ADLCharacterBase* Source, const FVector& From, const FVector& Direction, float Damage, bool bCrit,
		float Radius, float LeechPct, EDLElement Element, FName SkillId, float Range, float Knockback, float Speed = 2400.f);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void OnStop(const FHitResult& ImpactResult);

	UFUNCTION()
	void OnRep_Element();

	void Explode(const FVector& Location, ADLCharacterBase* DirectHit);
	void ApplyLook();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProjectileMovementComponent> Movement;

	UPROPERTY(ReplicatedUsing = OnRep_Element)
	EDLElement Element = EDLElement::Physical;

	UPROPERTY(Replicated)
	FName SkillId;

	UPROPERTY(Replicated)
	float Radius = 0.f;

	TWeakObjectPtr<ADLCharacterBase> Source;
	float Damage = 0.f;
	bool bCrit = false;
	float LeechPct = 0.f;
	float Knockback = 0.f;
	bool bExploded = false;

	// Fix pack "melee_vfx": the spell's Projectile look from the VFX kit (clients only; the grey sphere hides when it exists).
	UPROPERTY(Transient)
	TObjectPtr<UFXSystemComponent> LookFX;
	EDLElement LookElement = EDLElement::Physical;
	FName KitSkill() const;
	FName KitElement() const;
};
