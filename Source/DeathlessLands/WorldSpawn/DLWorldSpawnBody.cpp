#include "WorldSpawn/DLWorldSpawnBody.h"
#include "WorldSpawn/DLWorldSpawnSettings.h"
#include "WorldSpawn/DLWorldSpawnTypes.h"

#include "Animation/AnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

FDLWorldSpawnBodyLook FDLWorldSpawnBodyLook::ForMesh(const FSoftObjectPath& MeshPath)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	FDLWorldSpawnBodyLook Look;
	Look.Mesh = MeshPath;
	Look.MeshYaw = S->DefaultMeshYaw;
	if (const FDLWorldSpawnAnimRule* Rule = S->FindAnimRule(MeshPath.ToString()))
	{
		Look.MeshYaw = Rule->MeshYaw;
		Look.WalkSpeed_cms = Rule->WalkSpeed_cms;
		Look.AnimClass = Rule->AnimClass.ToSoftObjectPath();
		Look.IdleAnim = Rule->IdleAnim.ToSoftObjectPath();
		Look.WalkAnim = Rule->WalkAnim.ToSoftObjectPath();
		Look.IdlePoseTime = Rule->IdlePoseTime;
		for (const TSoftObjectPtr<UAnimSequenceBase>& V : Rule->IdleVariants)
		{
			if (!V.IsNull()) { Look.IdleVariants.Add(V.ToSoftObjectPath()); }
		}
		Look.SwimAnim = Rule->SwimAnim.ToSoftObjectPath();
		Look.IdleVariantEvery_s = Rule->IdleVariantEvery_s;
		Look.WalkAnimSpeed_cms = Rule->WalkAnimSpeed_cms;
	}
	if (Look.AnimClass.IsNull() && Look.IdleAnim.IsNull())
	{
		Look.AnimClass = S->DefaultAnimClass.ToSoftObjectPath();
	}
	return Look;
}

void FDLWorldSpawnBodyLook::GatherPaths(TArray<FSoftObjectPath>& Out) const
{
	for (const FSoftObjectPath* P : { &Mesh, &AnimClass, &IdleAnim, &WalkAnim })
	{
		if (!P->IsNull()) { Out.AddUnique(*P); }
	}
	for (const FSoftObjectPath& P : IdleVariants) { Out.AddUnique(P); }
	if (!SwimAnim.IsNull()) { Out.AddUnique(SwimAnim); }
}

namespace DLWorldSpawnBodyPrivate
{
	/** A clip on another skeleton would play as a T-pose (and log): skip it instead. */
	static UAnimSequenceBase* LoadedClipFor(const USkeletalMeshComponent* Comp, const FSoftObjectPath& Path)
	{
		UAnimSequenceBase* Clip = Path.IsNull() ? nullptr : Cast<UAnimSequenceBase>(Path.ResolveObject());
		const USkeletalMesh* SkMesh = Comp ? Comp->GetSkeletalMeshAsset() : nullptr;
		if (!Clip || !SkMesh)
		{
			return nullptr;
		}
		if (Clip->GetSkeleton() && SkMesh->GetSkeleton() && Clip->GetSkeleton() != SkMesh->GetSkeleton())
		{
			UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawn clip '%s' is for another skeleton than '%s': skipped."), *Path.ToString(), *SkMesh->GetPathName());
			return nullptr;
		}
		return Clip;
	}
}

void FDLWorldSpawnBodyLook::ResolveExtras(const USkeletalMeshComponent* Comp, TArray<UAnimSequenceBase*>& OutIdleVariants, UAnimSequenceBase*& OutSwim) const
{
	OutIdleVariants.Reset();
	OutSwim = nullptr;
	for (const FSoftObjectPath& P : IdleVariants)
	{
		if (UAnimSequenceBase* Clip = DLWorldSpawnBodyPrivate::LoadedClipFor(Comp, P)) { OutIdleVariants.Add(Clip); }
	}
	OutSwim = DLWorldSpawnBodyPrivate::LoadedClipFor(Comp, SwimAnim);
}

bool FDLWorldSpawnBodyLook::Apply(USkeletalMeshComponent* Comp, UAnimSequenceBase*& OutIdle, UAnimSequenceBase*& OutWalk) const
{
	OutIdle = nullptr;
	OutWalk = nullptr;
	USkeletalMesh* SkMesh = Comp ? Cast<USkeletalMesh>(Mesh.ResolveObject()) : nullptr;
	if (!SkMesh)
	{
		UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawn body '%s' did not load (missing asset or not cooked)."), *Mesh.ToString());
		return false;
	}
	Comp->SetSkeletalMeshAsset(SkMesh);
	Comp->SetRelativeRotation(FRotator(0.f, MeshYaw, 0.f));

	UClass* AnimCls = Cast<UClass>(AnimClass.ResolveObject());
	if (AnimCls && AnimCls->IsChildOf(UAnimInstance::StaticClass()))
	{
		Comp->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		Comp->SetAnimInstanceClass(AnimCls);
		return true;
	}
	OutIdle = Cast<UAnimSequenceBase>(IdleAnim.ResolveObject());
	OutWalk = Cast<UAnimSequenceBase>(WalkAnim.ResolveObject());
	if (OutIdle)
	{
		Comp->PlayAnimation(OutIdle, IdlePoseTime < 0.f);
		if (IdlePoseTime >= 0.f)
		{
			// Pose sheet: hold one frame. No clips reported back, so ADLAmbientAgent never restarts it.
			Comp->SetPosition(FMath::Min(IdlePoseTime, OutIdle->GetPlayLength()), false);
			Comp->SetPlayRate(0.f);
			OutIdle = nullptr;
			OutWalk = nullptr;
		}
	}
	else if (AnimCls == nullptr)
	{
		UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawn body '%s' has no animation (no AnimRule clip/class): it will stand in its reference pose."), *Mesh.ToString());
	}
	return true;
}
