#include "Audio/DLFootstepComponent.h"
#include "Audio/DLAudioSubsystem.h"
#include "Audio/DLAudioSettings.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Gear/DLGearVisualComponent.h"	// g3: chest armour class for the foley layer

UDLFootstepComponent::UDLFootstepComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UDLFootstepComponent::BeginPlay()
{
	Super::BeginPlay();
	bServerOnly = GetNetMode() == NM_DedicatedServer;
}

bool UDLFootstepComponent::IsLocallyRelevant(const FVector& Loc) const
{
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->PlayerCameraManager) { return true; }
	const float Cull = UDLAudioSettings::Get()->RemoteFootstepCull * FMath::Max(1.f, Loudness);
	return FVector::DistSquared(PC->PlayerCameraManager->GetCameraLocation(), Loc) < Cull * Cull;
}

FName UDLFootstepComponent::ResolveSurface(const FVector& FootLoc, bool& bOutTakesSnow, bool& bOutTakesWet) const
{
	bOutTakesSnow = bOutTakesWet = false;
	const UDLAudioSettings* S = UDLAudioSettings::Get();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLFootstep), /*bTraceComplex*/ false, GetOwner());
	Params.bReturnPhysicalMaterial = true;
	FHitResult Hit;
	const FVector Start = FootLoc + FVector(0, 0, 20.f);
	const FVector End = FootLoc - FVector(0, 0, S->FootTraceDown);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params)) { return TEXT("Dirt"); }

	const EPhysicalSurface Surf = Hit.PhysMaterial.IsValid() ? Hit.PhysMaterial->SurfaceType.GetValue() : SurfaceType_Default;
	const FName SurfName = UDLAudioSubsystem::GetSurfaceName(Surf);

	const UDLAudioSubsystem* Audio = UDLAudioSubsystem::Get(this);
	const UDataTable* T = Audio ? Audio->GetFootstepSurfaces() : nullptr;
	if (const FDLFootstepSurfaceRow* Row = T ? T->FindRow<FDLFootstepSurfaceRow>(SurfName, TEXT(""), false) : nullptr)
	{
		bOutTakesSnow = Row->bTakesSnow;
		bOutTakesWet = Row->bTakesWet;
		return Row->SlotSurface;
	}
	return SurfName == TEXT("Default") ? FName(TEXT("Dirt")) : SurfName;
}

void UDLFootstepComponent::OnFootContact(FName FootBone, EDLFootstepKind Kind, float VolumeMult)
{
	if (bServerOnly) { return; }
	UDLAudioSubsystem* Audio = UDLAudioSubsystem::Get(this);
	AActor* Owner = GetOwner();
	if (!Audio || !Owner) { return; }

	const ACharacter* Char = Cast<ACharacter>(Owner);
	const USkeletalMeshComponent* Mesh = Char ? Char->GetMesh() : Owner->FindComponentByClass<USkeletalMeshComponent>();
	const FVector FootLoc = (Mesh && Mesh->DoesSocketExist(FootBone)) ? Mesh->GetSocketLocation(FootBone) : Owner->GetActorLocation();
	if (!IsLocallyRelevant(FootLoc)) { return; }

	const FString KindName = StaticEnum<EDLFootstepKind>()->GetNameStringByValue(static_cast<int64>(Kind));
	const float Vol = VolumeMult * Loudness;

	// Water: swimming / diving strokes, or wading (shallow water physical surface).
	const UCharacterMovementComponent* CMC = Char ? Char->GetCharacterMovement() : nullptr;
	// Heroes swim in the custom EDLMoveMode::Swim mode (IsSwimming() is false there); pets/enemies use MOVE_Swimming.
	const UDLCharacterMovementComponent* StepDLMove = Cast<UDLCharacterMovementComponent>(CMC);
	const bool bDLSwim = StepDLMove && StepDLMove->IsSwimmingDL();
	if (bDLSwim || (CMC && CMC->IsSwimming()))
	{
		const bool bUnder = bDLSwim ? StepDLMove->IsUnderwater() : CMC->ImmersionDepth() > 0.9f;
		Audio->PlaySlotAtLocation(this, bUnder ? FName(TEXT("Foot.Water.Dive")) : FName(TEXT("Foot.Water.Swim")), FootLoc, Vol, Owner);
		return;
	}

	bool bSnow = false, bWet = false;
	FName Surface = ResolveSurface(FootLoc, bSnow, bWet);

	// Weather overlays from the region the foot is in.
	if (const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this))
	{
		const FName Region = Env->GetRegionAt(FootLoc);
		const UDLAudioSettings* S = UDLAudioSettings::Get();
		if (bSnow && Env->GetSnowAmount(Region) >= S->SnowThreshold) { Surface = TEXT("Snow"); bWet = false; }
		else if (bWet && Env->GetRegionVisual(Region).Wetness >= S->WetThreshold)
		{
			Audio->PlaySlotAtLocation(this, FName(*FString::Printf(TEXT("Foot.WetLayer.%s"), *KindName)), FootLoc, Vol * 0.7f, Owner);
		}
	}

	// Main step: <Prefix>.<Surface>.<Kind>; the table falls back Foot.Beast.Grass.Run -> Foot.Grass.Run -> Foot.Dirt.Run.
	FName Step(*FString::Printf(TEXT("%s.%s.%s"), *SlotPrefix.ToString(), *Surface.ToString(), *KindName));
	if (!Audio->HasSlot(Step)) { Step = FName(*FString::Printf(TEXT("Foot.%s.%s"), *Surface.ToString(), *KindName)); }
	if (!Audio->HasSlot(Step)) { Step = FName(*FString::Printf(TEXT("Foot.Dirt.%s"), *KindName)); }
	Audio->PlaySlotAtLocation(this, Step, FootLoc, Vol, Owner);

	// g3 (R5): the armour layer follows the worn chest piece. Gear visuals exist on every machine (built from replicated
	// inventory data), so this needs no RPC. Actors without gear visuals keep the ArmorFoley set on them (BP / enemies).
	if (const UDLGearVisualComponent* FootstepGear = Owner->FindComponentByClass<UDLGearVisualComponent>())
	{
		FDLGearPieceDesc FootstepChest;
		SetArmorFoley(FootstepGear->GetWorn(EDLGearSlot::Chest, FootstepChest)
			? FName(*StaticEnum<EDLArmorClass>()->GetNameStringByValue(static_cast<int64>(FootstepChest.ArmorClass)))
			: FName(TEXT("None")));
	}

	// Armour layer on the moves that shake the kit.
	if (!ArmorFoley.IsNone() && ArmorFoley != TEXT("None") &&
		(Kind == EDLFootstepKind::Run || Kind == EDLFootstepKind::Sprint || Kind == EDLFootstepKind::Land ||
		 Kind == EDLFootstepKind::LandHeavy || Kind == EDLFootstepKind::Jump || Kind == EDLFootstepKind::Slide))
	{
		Audio->PlaySlotAtLocation(this, FName(*FString::Printf(TEXT("Foley.%s.Move"), *ArmorFoley.ToString())), Owner->GetActorLocation(), Vol * 0.8f, Owner);
	}
}
