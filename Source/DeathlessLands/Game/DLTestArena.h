#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLTestArena.generated.h"

class UStaticMeshComponent;

/**
 * Grey-box test arena built from cubes in code, so the prototype needs no map assets:
 * open combat ground, a slide ramp, vault walls, stepping pillars and a block of tall
 * climbable buildings. It is a stand-in until the level design thread delivers real maps.
 * All blocks are default subobjects, so they exist with the same names on server and clients.
 */
UCLASS()
class DEATHLESSLANDS_API ADLTestArena : public AActor
{
	GENERATED_BODY()

public:
	ADLTestArena();

	static constexpr float GroundZ = 100.f; // world height of the arena floor

protected:
	virtual void BeginPlay() override;

	void AddBlock(const FVector& Center, const FVector& Size, const FLinearColor& Color, const FRotator& Rotation = FRotator::ZeroRotator);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere)
	TArray<TObjectPtr<UStaticMeshComponent>> Blocks;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMesh;

	TArray<FLinearColor> BlockColors;
};
