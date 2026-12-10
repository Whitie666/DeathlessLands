// Hidden spot where a Breach can open. ~320 of them across the 16 km world, placed by
// code/breaches/ue_python/place_breach_world.py from datatables/breach_anchors.json (snapped to the landscape).
// Always loaded on the server (tiny, no rendering), so the director can pick any of them.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLBreachAnchor.generated.h"

UCLASS()
class DEATHLESSLANDS_API ADLBreachAnchor : public AActor
{
	GENERATED_BODY()

public:
	ADLBreachAnchor();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breach") FName RegionId;
	/** Lowest / highest tier index allowed here (0 = I .. 6 = SS). Story spots can force S+. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breach") int32 MinTierIndex = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breach") int32 MaxTierIndex = 6;
	/** Also usable as a roaming rare boss spawn point. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breach") bool bRareBossSpot = true;
	/** Turned off by a story state / data layer (e.g. a town grew over it). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Breach") bool bEnabled = true;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

#if WITH_EDITORONLY_DATA
	UPROPERTY() TObjectPtr<class UBillboardComponent> Sprite;
#endif
};
