// Shared body setup for ADLTownNPC and ADLAmbientAgent: which mesh, anim class or clips and mesh yaw a body path
// gets (UDLWorldSpawnSettings::AnimRules), loaded asynchronously on the machines that render (never on a
// dedicated server).
#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"

class USkeletalMeshComponent;
class UAnimSequenceBase;

struct DEATHLESSLANDS_API FDLWorldSpawnBodyLook
{
	FSoftObjectPath Mesh;
	/** Anim Blueprint generated class (wins over the clips). */
	FSoftObjectPath AnimClass;
	FSoftObjectPath IdleAnim;
	FSoftObjectPath WalkAnim;
	float MeshYaw = -90.f;
	float WalkSpeed_cms = 0.f;
	/** >= 0: IdleAnim is held still at this time (pose sheet); Apply then reports no clips so agents never replay it. */
	float IdlePoseTime = -1.f;
	/** farm_animals: optional extra clips (see FDLWorldSpawnAnimRule). */
	TArray<FSoftObjectPath> IdleVariants;
	FSoftObjectPath SwimAnim;
	float IdleVariantEvery_s = 9.f;
	float WalkAnimSpeed_cms = 0.f;

	/** Looks up the settings rule for this mesh path (longest prefix), with the default anim class as fallback. */
	static FDLWorldSpawnBodyLook ForMesh(const FSoftObjectPath& MeshPath);

	/** Every asset to stream before Apply. */
	void GatherPaths(TArray<FSoftObjectPath>& Out) const;

	/**
	 * Call after the paths are loaded. Sets the mesh, its yaw and the anim class (or plays the idle clip).
	 * OutIdle / OutWalk are the loaded clips when no anim class is used (nullptr otherwise). False if the mesh is missing.
	 */
	bool Apply(USkeletalMeshComponent* Comp, UAnimSequenceBase*& OutIdle, UAnimSequenceBase*& OutWalk) const;

	/** After Apply (clips mode only): the loaded idle variants and swim clip whose skeleton matches the mesh. */
	void ResolveExtras(const USkeletalMeshComponent* Comp, TArray<UAnimSequenceBase*>& OutIdleVariants, UAnimSequenceBase*& OutSwim) const;
};
