#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLScatterCell.generated.h"

class UHierarchicalInstancedStaticMeshComponent;
class UStaticMesh;

/**
 * One square of baked world dressing (trees, bushes, rocks): one instanced component per mesh, so a whole square is a
 * handful of draw batches. Written by the editor's DLWorldScatter commandlet, streamed in and out with the world grid.
 * Static, not replicated: server and clients load the same squares from the map.
 */
UCLASS()
class DEATHLESSLANDS_API ADLScatterCell : public AActor
{
	GENERATED_BODY()

public:
	ADLScatterCell();

#if WITH_EDITOR
	/**
	 * Adds one instanced mesh to this square. Transforms are in world space.
	 * @param CullEndCm instances are not drawn beyond this distance (0 = never culled)
	 * Also used from editor Python (Tools/place_town.py) as add_mesh_instances.
	 */
	UFUNCTION(BlueprintCallable, Category = "World")
	UHierarchicalInstancedStaticMeshComponent* AddMeshInstances(UStaticMesh* Mesh, const TArray<FTransform>& WorldTransforms,
		bool bCollide, bool bCastShadow, float CullEndCm, FName ComponentName);
#endif

	UPROPERTY(VisibleAnywhere, Category = "World") TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "World") TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> MeshComponents;
};
