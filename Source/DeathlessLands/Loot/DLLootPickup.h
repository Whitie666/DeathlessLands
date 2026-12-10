#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/DLTypes.h"
#include "DLLootPickup.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class UPointLightComponent;

/** An item lying on the ground. Glows in its rarity colour; walk over it to pick it up. */
UCLASS()
class DEATHLESSLANDS_API ADLLootPickup : public AActor
{
	GENERATED_BODY()

public:
	ADLLootPickup();

	// Server only.
	static ADLLootPickup* SpawnLoot(UWorld* World, const FDLItem& Item, const FVector& NearLocation);

	const FDLItem& GetItem() const { return Item; }

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void OnRep_Item();

	void ApplyLook();
	void EnablePickup();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USphereComponent> Trigger;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY(ReplicatedUsing = OnRep_Item)
	FDLItem Item;

	FTimerHandle EnableTimer;
	float BobTime = 0.f;
	bool bShowsModel = false;
};
