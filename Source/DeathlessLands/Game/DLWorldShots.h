#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLWorldShots.generated.h"

class ACameraActor;

/**
 * Test scaffolding (-DLWorldShots): moves a camera to a list of places in the open world, waits for the terrain
 * and shaders, saves one screenshot per place to Saved/Screenshots/World_*.png and quits.
 * -DLWorldShotsMax=N limits how many places are visited.
 */
UCLASS()
class DEATHLESSLANDS_API ADLWorldShots : public AActor
{
	GENERATED_BODY()

public:
	ADLWorldShots();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FView
	{
		FString Name;
		FVector2D XY = FVector2D::ZeroVector;
		float HeightAboveGround = 300.f;
		FRotator Rotation = FRotator::ZeroRotator;
	};

	void PlaceCamera(const FVector& Location, const FRotator& Rotation);

	UPROPERTY() TObjectPtr<ACameraActor> Camera;
	TArray<FView> Views;
	int32 ViewIndex = 0;
	float StateTime = 0.f;
	bool bOnGround = false;
	bool bShotTaken = false;
};
