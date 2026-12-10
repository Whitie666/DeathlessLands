// Test-only actor: builds navmesh and streams World Partition cells around itself, like a hero would, so the nav self
// test can visit places with no player there (headless -game runs). Not replicated, never placed in the map.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLNavProbe.generated.h"

class UNavigationInvokerComponent;
class UWorldPartitionStreamingSourceComponent;

UCLASS(NotPlaceable, Transient)
class DEATHLESSLANDS_API ADLNavProbe : public AActor
{
	GENERATED_BODY()

public:
	ADLNavProbe();

	void SetRadius(float GenerationRadius_cm, float RemovalRadius_cm);
	/** True once the World Partition cells around the probe are streamed in (true on non-partitioned maps). */
	bool IsStreamingDone() const;

	UPROPERTY(VisibleAnywhere, Category = "Nav") TObjectPtr<UNavigationInvokerComponent> Invoker;
	UPROPERTY(VisibleAnywhere, Category = "Nav") TObjectPtr<UWorldPartitionStreamingSourceComponent> StreamingSource;
};
