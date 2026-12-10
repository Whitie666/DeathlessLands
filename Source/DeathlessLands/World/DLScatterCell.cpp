#include "World/DLScatterCell.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"

ADLScatterCell::ADLScatterCell()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	// Thousands of trees must not go through the far-terrain mesh simplifier.
	bEnableAutoLODGeneration = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Static);
	RootComponent = Root;
}

#if WITH_EDITOR
UHierarchicalInstancedStaticMeshComponent* ADLScatterCell::AddMeshInstances(UStaticMesh* Mesh, const TArray<FTransform>& WorldTransforms,
	bool bCollide, bool bCastShadow, float CullEndCm, FName ComponentName)
{
	if (!Mesh || WorldTransforms.Num() == 0)
	{
		return nullptr;
	}
	UHierarchicalInstancedStaticMeshComponent* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(this, ComponentName, RF_Transactional);
	Component->CreationMethod = EComponentCreationMethod::Instance;
	Component->SetMobility(EComponentMobility::Static);
	Component->SetStaticMesh(Mesh);
	Component->SetupAttachment(Root);

	Component->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	Component->SetCanEverAffectNavigation(bCollide);
	Component->SetGenerateOverlapEvents(false);
	Component->bReceivesDecals = false;
	Component->bEnableAutoLODGeneration = false;

	Component->SetCastShadow(bCastShadow);
	Component->bCastDynamicShadow = bCastShadow;
	Component->bCastStaticShadow = false;
	Component->bAffectDistanceFieldLighting = bCastShadow;
	Component->bCastContactShadow = false;
	// Wind sway is the expensive part of foliage; stop it where nobody can see it move.
	Component->SetWorldPositionOffsetDisableDistance(6000);
	if (CullEndCm > 0.f)
	{
		Component->SetCullDistances(FMath::RoundToInt(CullEndCm * 0.85f), FMath::RoundToInt(CullEndCm));
	}

	AddInstanceComponent(Component);
	Component->RegisterComponent();
	Component->AddInstances(WorldTransforms, false, true, false);
	Component->BuildTreeIfOutdated(false, true);
	MeshComponents.Add(Component);
	return Component;
}
#endif
