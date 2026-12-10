// A town's Waystone. Place one per Waystone town (16, ids in DT_Waystones). Return Spell arrivals land on ReturnPoint.
// Using it (interact) attunes it for that hero, in case the town wasn't discovered the normal way.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLWaystone.generated.h"

class UStaticMeshComponent;
class UArrowComponent;
class UDLQuestNPCComponent;
class APlayerState;

UCLASS(Blueprintable)
class DEATHLESSLANDS_API ADLWaystone : public AActor
{
	GENERATED_BODY()

public:
	ADLWaystone();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Waystone") FName WaystoneId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Waystone") TObjectPtr<UStaticMeshComponent> Mesh;
	/** Where Return Spell arrivals stand and face. Keep it on open ground, 3 m from the stone. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Waystone") TObjectPtr<UArrowComponent> ReturnPoint;

	UFUNCTION(BlueprintPure, Category = "Waystone") FTransform GetReturnTransform() const;

	/** Server: hero used the stone. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Waystone") void Use(APlayerState* Hero);

	/** Client: is it attuned for the local hero (glow on / off)? */
	UFUNCTION(BlueprintPure, Category = "Waystone") bool IsAttunedForLocalHero() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
};
