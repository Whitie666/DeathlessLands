#include "Traversal/DLPetCharacter.h"

#include "Traversal/DLMountLibrary.h"
#include "Traversal/DLTraversalSettings.h"
#include "Stable/DLMountAnimInstance.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Navigation/PathFollowingComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

ADLPetCharacter::ADLPetCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicateMovement(true);
	SetCanBeDamaged(false);                                  // pets cannot be hurt (guess in the loot doc)
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::Spawned;
	SetNetUpdateFrequency(10.f);
	SetNetCullDistanceSquared(FMath::Square(150.f * 100.f));

	UCapsuleComponent* Cap = GetCapsuleComponent();
	Cap->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);    // never blocks heroes or enemies
	Cap->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Cap->SetCanEverAffectNavigation(false);

	GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->bOrientRotationToMovement = true;
		Move->RotationRate = FRotator(0.f, 540.f, 0.f);
		Move->GetNavAgentPropertiesRef().bCanSwim = true;
		Move->GetNavAgentPropertiesRef().bCanJump = true;
		Move->bUseRVOAvoidance = false;
	}
	bUseControllerRotationYaw = false;
}

void ADLPetCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLPetCharacter, OwnerHero);
	DOREPLIFETIME(ADLPetCharacter, MountId);
	DOREPLIFETIME(ADLPetCharacter, LookSeed);
	DOREPLIFETIME(ADLPetCharacter, Rarity);
}

void ADLPetCharacter::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		GetWorldTimerManager().SetTimer(FollowTimer, this, &ADLPetCharacter::FollowTick, 0.4f, true, 0.2f);
	}
	if (!MountId.IsNone())
	{
		OnRep_Look();
	}
}

void ADLPetCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
	GetWorldTimerManager().ClearTimer(FollowTimer);
	Super::EndPlay(Reason);
}

void ADLPetCharacter::InitPet(ACharacter* InOwnerHero, FName InMountId, int32 InLookSeed, EDLRarity InRarity)
{
	OwnerHero = InOwnerHero;
	MountId = InMountId;
	LookSeed = InLookSeed;
	Rarity = InRarity;
	if (const FDLMountDefRow* Def = UDLMountLibrary::FindMount(MountId))
	{
		FollowDistanceCm = Def->PetFollowDistance_m * 100.f;
	}
	OnRep_Look(); // size (every machine) + look
}

void ADLPetCharacter::OnRep_Look()
{
	const FDLMountDefRow* Def = UDLMountLibrary::FindMount(MountId);
	if (Def)
	{
		// On every machine: scale and capsule do not replicate, and clients place the mesh from this capsule.
		SetActorScale3D(FVector(Def->PetScale));
		GetCapsuleComponent()->SetCapsuleSize(Def->CapsuleRadius_cm, Def->MountedHalfHeight_cm * 0.6f);
	}
	if (GetNetMode() != NM_DedicatedServer)
	{
		ApplyMountLook(GetMesh(), MountId, LookSeed, TintParameter);
		if (Def)
		{
			// Mesh feet on the capsule bottom; MeshYaw_deg = -90 for UE/Fab skeletons (+Y forward), 0 for +X-forward Blender exports.
			GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()), FRotator(0.f, Def->MeshYaw_deg, 0.f));
			GetMesh()->SetRelativeScale3D(FVector(Def->MeshScale > 0.f ? Def->MeshScale : 1.f));   // mounts_pets
			CacheInitialMeshOffset(GetMesh()->GetRelativeLocation(), GetMesh()->GetRelativeRotation()); // proxy smoothing keeps it
		}
	}
	OnLookApplied();
}

void ADLPetCharacter::ApplyMountLook(USkeletalMeshComponent* Mesh, FName InMountId, int32 InLookSeed, FName TintParam)
{
	const FDLMountDefRow* Def = UDLMountLibrary::FindMount(InMountId);
	if (!Mesh || !Def) return;
	if (USkeletalMesh* SK = Def->Mesh.LoadSynchronous())
	{
		Mesh->SetSkeletalMesh(SK);
	}
	if (TSubclassOf<UAnimInstance> Anim = Def->AnimClass.LoadSynchronous())
	{
		Mesh->SetAnimInstanceClass(Anim);
	}
	else
	{
		// mounts_pets: owned-pack creatures have no Animation Blueprint; the native instance plays the row's clips.
		Mesh->SetAnimInstanceClass(UDLMountAnimInstance::StaticClass());
		if (UDLMountAnimInstance* Native = Cast<UDLMountAnimInstance>(Mesh->GetAnimInstance()))
		{
			Native->SetMount(InMountId);
		}
	}
	// mounts_pets: fur / colour variant by seed, then the leader-posed extra parts (mane, tail).
	const int32 LookSlots = FMath::Max(1, Def->LookSlots);
	const int32 Variants = Def->LookMaterials.Num() / LookSlots;
	if (Variants > 0)
	{
		const int32 Variant = FMath::Abs(InLookSeed) % Variants;
		for (int32 SlotIndex = 0; SlotIndex < LookSlots; ++SlotIndex)
		{
			if (UMaterialInterface* LookMat = Def->LookMaterials[Variant * LookSlots + SlotIndex].LoadSynchronous())
			{
				Mesh->SetMaterial(SlotIndex, LookMat);
			}
		}
	}
	DLStableLook::SyncExtraMeshes(Mesh, *Def);
	// Random tint from the item seed (same mount, different look; like gear).
	FRandomStream Rng(InLookSeed);
	const FLinearColor Tint = FLinearColor::MakeFromHSV8(static_cast<uint8>(Rng.RandRange(0, 255)), static_cast<uint8>(Rng.RandRange(40, 160)), static_cast<uint8>(Rng.RandRange(170, 255)));
	for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
	{
		if (UMaterialInstanceDynamic* MID = Mesh->CreateDynamicMaterialInstance(i))
		{
			MID->SetVectorParameterValue(TintParam, Tint);
		}
	}
}

void ADLPetCharacter::SetPetHidden(bool bNewHidden)
{
	bPetHidden = bNewHidden;
	SetActorHiddenInGame(bNewHidden);
	SetActorEnableCollision(!bNewHidden);
	if (AAIController* AI = Cast<AAIController>(GetController()))
	{
		AI->StopMovement();
	}
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->SetMovementMode(bNewHidden ? MOVE_None : MOVE_Walking);
	}
}

void ADLPetCharacter::TeleportToOwner()
{
	if (!OwnerHero) return;
	const FVector Behind = OwnerHero->GetActorLocation() - OwnerHero->GetActorForwardVector() * 200.f + OwnerHero->GetActorRightVector() * 150.f;
	TeleportTo(Behind, OwnerHero->GetActorRotation(), false, false);
}

void ADLPetCharacter::SetAttackTarget(AActor* Target, float AttackRange_m)
{
	AttackTarget = Target;
	AttackRangeCm = AttackRange_m * 100.f;
}

bool ADLPetCharacter::IsInRange(const AActor* Target, float Range_m) const
{
	return Target && FVector::Dist2D(Target->GetActorLocation(), GetActorLocation()) <= Range_m * 100.f + GetCapsuleComponent()->GetScaledCapsuleRadius();
}

void ADLPetCharacter::MulticastPlayAttack_Implementation()
{
	if (AttackMontage && GetMesh() && GetMesh()->GetAnimInstance())
	{
		GetMesh()->GetAnimInstance()->Montage_Play(AttackMontage);
	}
	else if (UDLMountAnimInstance* Native = GetMesh() ? Cast<UDLMountAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr)
	{
		Native->PlayAttack();   // mounts_pets: the row's AttackAnim, no montage asset needed
	}
}

void ADLPetCharacter::FollowTick()
{
	if (bPetHidden) return;
	if (!OwnerHero || !IsValid(OwnerHero))
	{
		Destroy();
		return;
	}
	AAIController* AI = Cast<AAIController>(GetController());
	if (!AI) return;

	// Keep up with the hero
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		const UCharacterMovementComponent* OwnerMove = OwnerHero->GetCharacterMovement();
		Move->MaxWalkSpeed = (OwnerMove ? FMath::Clamp(FMath::Max(OwnerMove->MaxWalkSpeed, (float)OwnerMove->Velocity.Size2D()), 300.f, 1500.f) : 600.f) * FollowSpeedMult;   // S4 #34: keep up with sprint
		Move->MaxSwimSpeed = (OwnerMove ? OwnerMove->MaxSwimSpeed : 300.f) * FollowSpeedMult;
	}

	const float Dist = FVector::Dist(OwnerHero->GetActorLocation(), GetActorLocation());
	const float TeleportCm = UDLTraversalSettings::Get()->PetTeleportDistance_m * 100.f;
	const UCharacterMovementComponent* OwnerMove = OwnerHero->GetCharacterMovement();
	const bool bOwnerInAir = OwnerMove && (OwnerMove->IsFalling() || OwnerMove->MovementMode == MOVE_Custom);

	if (Dist > TeleportCm && !bOwnerInAir)
	{
		TeleportToOwner();
		return;
	}

	if (AActor* Target = AttackTarget.Get())
	{
		if (FVector::Dist(Target->GetActorLocation(), OwnerHero->GetActorLocation()) < 2500.f)
		{
			AI->MoveToActor(Target, FMath::Max(50.f, AttackRangeCm * 0.8f), true, true, false);
			return;
		}
		AttackTarget.Reset();
	}

	if (Dist > FollowDistanceCm + 100.f)
	{
		const FVector Goal = OwnerHero->GetActorLocation() - OwnerHero->GetActorForwardVector() * FollowDistanceCm * 0.7f + OwnerHero->GetActorRightVector() * 120.f;
		AI->MoveToLocation(Goal, 60.f, false, true, false, true);
	}
}
