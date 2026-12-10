#include "Townsfolk/DLTownsfolkAppearanceComponent.h"
#include "Townsfolk/DLTownsfolkAnimInstance.h"
#include "Townsfolk/DLTownsfolkSettings.h"
#include "Townsfolk/DLTownsfolkSubsystem.h"
#include "Gear/DLGearVisualComponent.h"

#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "GroomComponent.h"

UDLTownsfolkAppearanceComponent::UDLTownsfolkAppearanceComponent()
{
	// The look travels as FDLTownsfolkKey on the owner. A replicated copy made on a listen server would show up twice.
	SetIsReplicatedByDefault(false);
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UDLTownsfolkAppearanceComponent::Setup(const FDLTownsfolkKey& InKey, const FDLTownsfolkLook& InLook, USkeletalMeshComponent* Body, bool bInCrowd)
{
	Key = InKey;
	Look = InLook;
	bCrowd = bInCrowd;
	SetTargetMesh(Body);
	SetAppearanceQuiet(Look.Appearance);   // applied by the base BeginPlay
}

void UDLTownsfolkAppearanceComponent::BeginPlay()
{
	Super::BeginPlay();   // UDLAppearanceComponent: body, head, sliders, skin, grooms, accessories
	SetComponentTickEnabled(false);   // no jiggle on townsfolk

	const UDLTownsfolkSettings* S = UDLTownsfolkSettings::Get();
	USkeletalMeshComponent* Body = GetTargetMesh();
	if (!Body)
	{
		return;
	}
	SetupAnimation();

	const int32 MinLOD = FMath::Max(0, bCrowd ? S->CrowdMinLOD : S->NPCMinLOD);
	if (MinLOD > 0)
	{
		Body->OverrideMinLOD(MinLOD);
		if (HeadComponent) { HeadComponent->OverrideMinLOD(MinLOD); }
	}
	if (HeadComponent)
	{
		HeadComponent->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		HeadComponent->SetCullDistance(Body->LDMaxDrawDistance);
	}

	if (S->bWearGear)
	{
		Gear = NewObject<UDLGearVisualComponent>(GetOwner(), NAME_None, RF_Transient);
		Gear->SetIsReplicated(false);
		Gear->SetBodyMesh(Body);
		Gear->RegisterComponent();
		Gear->SetComponentTickInterval(FMath::Max(0.f, S->GearTickInterval_s));
		Gear->SetPieces(Look.Gear);
	}

	if (UDLTownsfolkSubsystem* Sub = UDLTownsfolkSubsystem::Get(this))
	{
		Sub->RegisterDressed(this);
	}
}

void UDLTownsfolkAppearanceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UDLTownsfolkSubsystem* Sub = UDLTownsfolkSubsystem::Get(this))
	{
		Sub->UnregisterDressed(this);
	}
	if (Gear)
	{
		Gear->DestroyComponent();
		Gear = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void UDLTownsfolkAppearanceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	// The base turns the tick back on after every apply (for jiggle). Townsfolk do not jiggle.
	SetComponentTickEnabled(false);
}

void UDLTownsfolkAppearanceComponent::SetupAnimation()
{
	USkeletalMeshComponent* Body = GetTargetMesh();
	const UDLTownsfolkSettings* S = UDLTownsfolkSettings::Get();
	const bool bFemale = GetAppearance().bFemale;
	UAnimSequenceBase* Idle = (bFemale ? S->IdleFemale : S->IdleMale).LoadSynchronous();   // preloaded by the subsystem
	UAnimSequenceBase* Walk = (bFemale ? S->WalkFemale : S->WalkMale).LoadSynchronous();
	Body->SetAnimationMode(EAnimationMode::AnimationBlueprint);
	if (Body->GetAnimClass() != UDLTownsfolkAnimInstance::StaticClass())
	{
		Body->SetAnimInstanceClass(UDLTownsfolkAnimInstance::StaticClass());
	}
	if (UDLTownsfolkAnimInstance* Anim = Cast<UDLTownsfolkAnimInstance>(Body->GetAnimInstance()))
	{
		Anim->IdleClip = Idle;
		Anim->WalkClip = Walk;
		Anim->Rate = Look.AnimRate;
		Anim->Phase = Look.AnimPhase;
		Anim->WalkClipSpeed = S->WalkClipSpeed_cms;
	}
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Body->bEnableUpdateRateOptimizations = true;
}

bool UDLTownsfolkAppearanceComponent::SetAwake(bool bAwake, float DrawDistance_cm)
{
	AActor* Owner = GetOwner();
	if (!Owner || LastAwake == (int8)bAwake)
	{
		return false;
	}
	LastAwake = (int8)bAwake;
	USkeletalMeshComponent* Body = GetTargetMesh();
	if (DrawDistance_cm > 0.f)   // on every change, so gear pieces made after the first pass get it too
	{
		TInlineComponentArray<UPrimitiveComponent*> Prims(Owner);
		for (UPrimitiveComponent* Prim : Prims)
		{
			if (Prim && (Prim == Body || (Body && Prim->IsAttachedTo(Body))))
			{
				// keep a nearer cull distance someone else set; never draw a townsfolk part past the sleep distance
				const float Cur = Prim->LDMaxDrawDistance;
				Prim->SetCullDistance(Cur > 0.f ? FMath::Min(Cur, DrawDistance_cm) : DrawDistance_cm);
			}
		}
	}
	TInlineComponentArray<USkeletalMeshComponent*> Meshes(Owner);
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (Mesh)
		{
			Mesh->SetComponentTickEnabled(bAwake);
		}
	}
	if (HairGroom) { HairGroom->SetComponentTickEnabled(bAwake && LastGroom != 0); }
	if (BrowsGroom) { BrowsGroom->SetComponentTickEnabled(bAwake && LastBrows != 0); }
	if (Gear) { Gear->SetComponentTickEnabled(bAwake); }
	return true;
}

void UDLTownsfolkAppearanceComponent::ApplyDetail(bool bGroom, int32 GroomLOD, bool bBrows, bool bShadows, bool bMorphs)
{
	if (HairGroom && (LastGroom != (int8)bGroom || LastGroomLOD != GroomLOD))
	{
		// SetVisibility, not SetHiddenInGame: the gear component hides hair under hoods and helmets with the latter.
		HairGroom->SetVisibility(bGroom);
		HairGroom->SetComponentTickEnabled(bGroom && LastAwake != 0);   // perf_p3: a hidden groom does not need its tick
		if (bGroom)
		{
			const int32 NumLODs = HairGroom->GetNumLODs();
			HairGroom->SetForcedLOD(GroomLOD < 0 || NumLODs <= 1 ? -1 : FMath::Min(GroomLOD, NumLODs - 1));
		}
		LastGroom = (int8)bGroom;
		LastGroomLOD = GroomLOD;
	}
	if (BrowsGroom && LastBrows != (int8)bBrows)
	{
		BrowsGroom->SetVisibility(bBrows);
		BrowsGroom->SetComponentTickEnabled(bBrows && LastAwake != 0);   // perf_p3
		LastBrows = (int8)bBrows;
	}
	USkeletalMeshComponent* Body = GetTargetMesh();
	if (Body && LastShadows != (int8)bShadows)
	{
		LastShadows = (int8)bShadows;
		TInlineComponentArray<UPrimitiveComponent*> Prims(GetOwner());
		for (UPrimitiveComponent* Prim : Prims)
		{
			if (Prim == Body || Prim->IsAttachedTo(Body))
			{
				Prim->SetCastShadow(bShadows);
			}
		}
	}
	if (Body && LastMorphs != (int8)bMorphs)
	{
		LastMorphs = (int8)bMorphs;
		for (USkeletalMeshComponent* Mesh : { Body, HeadComponent.Get() })
		{
			if (Mesh && Mesh->bDisableMorphTarget == bMorphs)
			{
				Mesh->bDisableMorphTarget = !bMorphs;
				Mesh->MarkRenderStateDirty();
			}
		}
	}
}
