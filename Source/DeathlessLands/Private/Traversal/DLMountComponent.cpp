#include "Traversal/DLMountComponent.h"
#include "Traversal/DLTraversalEffects.h"

#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "Traversal/DLTraversalWorld.h"
#include "Traversal/DLPetCharacter.h"
#include "Traversal/DLPetTraits.h"
#include "Traversal/DLMountLibrary.h"
#include "Traversal/DLTraversalAbilities.h"
#include "Characters/DLHeroCharacter.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "CoreSystems/DLCoreTypes.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayEffect.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "DLMount"

namespace
{
	float ServerNow(const UWorld* World)
	{
		if (!World) return 0.f;
		const AGameStateBase* GS = World->GetGameState();
		return GS ? static_cast<float>(GS->GetServerWorldTimeSeconds()) : World->GetTimeSeconds();
	}
}

UDLMountComponent::UDLMountComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLMountComponent* UDLMountComponent::FindFor(const AActor* Actor)
{
	return Actor ? Actor->FindComponentByClass<UDLMountComponent>() : nullptr;
}

void UDLMountComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLMountComponent, Equipped, COND_OwnerOnly);
	DOREPLIFETIME(UDLMountComponent, Visual);
	DOREPLIFETIME(UDLMountComponent, Pet);
	DOREPLIFETIME_CONDITION(UDLMountComponent, ResummonReadyServerTime, COND_OwnerOnly);
}

UAbilitySystemComponent* UDLMountComponent::GetASC() const
{
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
}

AActor* UDLMountComponent::GetCombatTarget() const
{
	if (AActor* Explicit = CombatTarget.Get())
	{
		return Explicit;
	}
	// The prototype keeps the hero's target in ADLHeroCharacter::CurrentTarget (set on the server by Tab and auto-target).
	const ADLHeroCharacter* MountHero = Cast<ADLHeroCharacter>(GetOwner());
	return MountHero ? MountHero->GetCurrentTarget() : nullptr;
}

const FDLMountDefRow* UDLMountComponent::GetMountDef() const
{
	return UDLMountLibrary::FindMount(Visual.MountId);
}

EDLRiderPose UDLMountComponent::GetRiderPose() const
{
	const FDLMountDefRow* Def = GetMountDef();
	return Def ? Def->RiderPose : EDLRiderPose::Saddle;
}

float UDLMountComponent::GetSwimSpeedMult() const
{
	const FDLMountDefRow* Def = GetMountDef();
	return Def ? Def->SwimSpeedMult : 1.f;
}

bool UDLMountComponent::MountCanSwim() const
{
	const FDLMountDefRow* Def = GetMountDef();
	return Def && Def->CanSwim;
}

float UDLMountComponent::GetResummonCooldownLeft() const
{
	return FMath::Max(0.f, ResummonReadyServerTime - ServerNow(GetWorld()));
}

void UDLMountComponent::BeginPlay()
{
	Super::BeginPlay();

	if (ACharacter* C = Cast<ACharacter>(GetOwner()))
	{
		DefaultCapsuleRadius = C->GetCapsuleComponent()->GetUnscaledCapsuleRadius();
		DefaultCapsuleHalfHeight = C->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
		DefaultMeshRelLoc = C->GetMesh() ? C->GetMesh()->GetRelativeLocation() : FVector::ZeroVector;
		DefaultJumpZ = C->GetCharacterMovement() ? C->GetCharacterMovement()->JumpZVelocity : 420.f;
		bDefaultsCaptured = true;
	}

	if (GetOwner()->HasAuthority())
	{
		if (UAbilitySystemComponent* ASC = GetASC())
		{
			AbilityActivatedHandle = ASC->AbilityActivatedCallbacks.AddUObject(this, &UDLMountComponent::OnAbilityActivated);
		}
		GetWorld()->GetTimerManager().SetTimer(RulesTimer, this, &UDLMountComponent::ServerRulesTick, 0.5f, true, 0.5f);
		GetWorld()->GetTimerManager().SetTimer(TraitTimer, this, &UDLMountComponent::TickTraits, 0.25f, true, 0.25f);
	}
	// Late joiners: draw what is already replicated.
	ApplyStateLocal(FDLMountVisualState());
}

void UDLMountComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RulesTimer);
		World->GetTimerManager().ClearTimer(TraitTimer);
		World->GetTimerManager().ClearTimer(SpookTimer);
	}
	if (AbilityActivatedHandle.IsValid())
	{
		if (UAbilitySystemComponent* ASC = GetASC()) ASC->AbilityActivatedCallbacks.Remove(AbilityActivatedHandle);
		AbilityActivatedHandle.Reset();
	}
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ClearTraits();
		DespawnPet();
	}
	if (MountMesh)
	{
		MountMesh->DestroyComponent();
		MountMesh = nullptr;
	}
	Super::EndPlay(Reason);
}

// ============================================================================ Equip

void UDLMountComponent::ServerEquipMount(const FDLMountInstance& Mount)
{
	if (!GetOwner()->HasAuthority()) return;
	if (!Mount.IsValid() || !UDLMountLibrary::FindMount(Mount.MountId))
	{
		UE_LOG(LogDLTraversal, Warning, TEXT("ServerEquipMount: unknown mount %s"), *Mount.MountId.ToString());
		return;
	}
	if (Equipped.IsValid())
	{
		ServerUnequipMount();
	}
	Equipped = Mount;
	const FDLMountVisualState Old = Visual;
	Visual.MountId = Mount.MountId;
	Visual.Rarity = Mount.Rarity;
	Visual.LookSeed = Mount.LookSeed;
	Visual.SpeedMult = 1.f + Mount.SpeedBonus;
	Visual.bCanFight = Mount.CanFightFromSaddle();
	Visual.State = EDLMountState::Stowed;
	ApplyStateLocal(Old);
	ServerSummonPet(); // equipped mounts follow you as a pet by default
}

void UDLMountComponent::ServerUnequipMount()
{
	if (!GetOwner()->HasAuthority()) return;
	SetState(EDLMountState::None);
	Equipped = FDLMountInstance();
	const FDLMountVisualState Old = Visual;
	Visual = FDLMountVisualState();
	ApplyStateLocal(Old);
}

// ============================================================================ Toggle

bool UDLMountComponent::CanMountNow(FText& OutFailReason) const
{
	const ACharacter* C = Cast<ACharacter>(GetOwner());
	const FDLMountDefRow* Def = GetMountDef();
	if (!C || !Equipped.IsValid() || !Def)
	{
		OutFailReason = LOCTEXT("NoMount", "No mount equipped.");
		return false;
	}
	if (IsMounted())
	{
		OutFailReason = LOCTEXT("Already", "Already mounted.");
		return false;
	}
	if (Def->PetOnly)
	{
		OutFailReason = LOCTEXT("PetOnly", "This companion is too small to ride.");
		return false;
	}
	if (GetResummonCooldownLeft() > 0.f)
	{
		OutFailReason = FText::Format(LOCTEXT("Spooked", "Your mount is spooked ({0} s)."), FText::AsNumber(FMath::CeilToInt(GetResummonCooldownLeft())));
		return false;
	}
	const UCharacterMovementComponent* Move = C->GetCharacterMovement();
	// Prototype swim is MOVE_Custom too: it goes to the swim rule below (as engine MOVE_Swimming always did).
	if (Move && (Move->IsFalling() || (Move->MovementMode == MOVE_Custom && !DLMoveIsSwimming(Move))))
	{
		OutFailReason = LOCTEXT("Air", "You can't mount right now.");
		return false;
	}
	if (DLMoveIsSwimming(Move) && !Def->CanSwim)
	{
		OutFailReason = LOCTEXT("Swim", "This mount can't swim.");
		return false;
	}
	if (const UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this))
	{
		if (Sub->GetRulesAt(C->GetActorLocation()).bNoMount)
		{
			OutFailReason = LOCTEXT("Zone", "Mounts can't be used here.");
			return false;
		}
	}
	if (const UAbilitySystemComponent* ASC = GetASC())
	{
		if (ASC->HasMatchingGameplayTag(DLTags::State_Downed) || ASC->HasMatchingGameplayTag(DLTags::State_Dead)
			|| ASC->HasAnyMatchingGameplayTags(UDLTraversalSettings::Get()->MountBlockedTags))
		{
			OutFailReason = LOCTEXT("Blocked", "You can't mount right now.");
			return false;
		}
	}
	return true;
}

bool UDLMountComponent::ServerMount(FText& OutFailReason)
{
	if (!GetOwner()->HasAuthority() || !CanMountNow(OutFailReason)) return false;
	bAutoResummon = true;
	SetState(EDLMountState::Mounted);
	return true;
}

void UDLMountComponent::ServerDismount(bool bStow)
{
	if (!GetOwner()->HasAuthority()) return;
	if (IsMounted() || bStow)
	{
		SetState(bStow ? EDLMountState::Stowed : EDLMountState::Pet);
	}
}

bool UDLMountComponent::ServerToggleMount(FText& OutFailReason)
{
	if (IsMounted())
	{
		ServerDismount(false);
		return true;
	}
	return ServerMount(OutFailReason);
}

void UDLMountComponent::ServerRequestToggle_Implementation()
{
	if (IsMounted())
	{
		ServerDismount(false); // dismounting is instant
		return;
	}
	// Mounting goes through the toggle ability so the 1 s summon cast (and its move cancel) cannot be skipped.
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		if (ASC->FindAbilitySpecFromClass(UDLGameplayAbility_MountToggle::StaticClass()))
		{
			ASC->TryActivateAbilityByClass(UDLGameplayAbility_MountToggle::StaticClass());
			return;
		}
	}
	FText Reason;
	if (!ServerToggleMount(Reason)) // no toggle ability granted on this pawn
	{
		ClientMountFailed(Reason);
	}
}

void UDLMountComponent::ClientMountFailed_Implementation(const FText& Reason)
{
	OnMountFailedClient.Broadcast(Reason);
	if (ADLHeroCharacter* FailHero = Cast<ADLHeroCharacter>(GetOwner()))
	{
		FailHero->AddLocalLog(Reason.ToString(), FLinearColor(1.f, 0.4f, 0.3f));
	}
}

void UDLMountComponent::ServerRequestStow_Implementation()
{
	if (IsMounted()) ServerDismount(true);
	else ServerStow();
}

void UDLMountComponent::ServerRequestSummonPet_Implementation()
{
	if (Visual.State != EDLMountState::Stowed) return;
	if (!ServerSummonPet())
	{
		const float Left = GetResummonCooldownLeft();
		ClientMountFailed(Left > 0.f
			? FText::Format(NSLOCTEXT("DLMount", "PetCooldown", "Your companion is still shaken ({0} s)."), FText::AsNumber(FMath::CeilToInt(Left)))
			: NSLOCTEXT("DLMount", "PetNotHere", "Companions cannot follow you here."));
	}
}

void UDLMountComponent::ServerStow()
{
	if (!GetOwner()->HasAuthority() || !Equipped.IsValid()) return;
	bAutoResummon = false; // the player dismissed it: stays away until summoned with H
	SetState(EDLMountState::Stowed);
}

bool UDLMountComponent::ServerSummonPet()
{
	if (!GetOwner()->HasAuthority() || !Equipped.IsValid() || GetResummonCooldownLeft() > 0.f) return false;
	if (const UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this))
	{
		if (Sub->GetRulesAt(GetOwner()->GetActorLocation()).bStowPets) return false;
	}
	bAutoResummon = true;
	SetState(EDLMountState::Pet);
	return true;
}

void UDLMountComponent::ServerSpook(float Seconds)
{
	if (!GetOwner()->HasAuthority() || !Equipped.IsValid()) return;
	bAutoResummon = true;
	SetState(EDLMountState::Stowed);
	ResummonReadyServerTime = ServerNow(GetWorld()) + Seconds;
	TWeakObjectPtr<UDLMountComponent> WeakThis = this;
	GetWorld()->GetTimerManager().SetTimer(SpookTimer, FTimerDelegate::CreateLambda([WeakThis]()
	{
		if (WeakThis.IsValid() && WeakThis->Visual.State == EDLMountState::Stowed) WeakThis->ServerSummonPet();
	}), FMath::Max(0.1f, Seconds), false);
}

void UDLMountComponent::HandleGlideDeployWhileMounted()
{
	if (GetOwner()->HasAuthority() && IsMounted())
	{
		SetState(EDLMountState::Pet); // the pet catches up (teleports) after you land
	}
}

// ============================================================================ State

void UDLMountComponent::SetState(EDLMountState NewState)
{
	if (Visual.State == NewState) return;
	const FDLMountVisualState Old = Visual;
	Visual.State = NewState;

	switch (NewState)
	{
	case EDLMountState::Pet:
		if (!Pet) SpawnPet();
		if (Pet) { Pet->SetPetHidden(false); Pet->TeleportToOwner(); }
		break;
	case EDLMountState::Mounted:
		if (Pet) Pet->SetPetHidden(true);
		break;
	default:
		DespawnPet();
		break;
	}
	RefreshTraits();
	ApplyStateLocal(Old);
}

void UDLMountComponent::OnRep_Visual(const FDLMountVisualState& Old)
{
	ApplyStateLocal(Old);
}

void UDLMountComponent::ApplyStateLocal(const FDLMountVisualState& Old)
{
	ACharacter* C = Cast<ACharacter>(GetOwner());
	if (!C || !bDefaultsCaptured) return;
	UCapsuleComponent* Capsule = C->GetCapsuleComponent();
	USkeletalMeshComponent* RiderMesh = C->GetMesh();
	UCharacterMovementComponent* Move = C->GetCharacterMovement();
	const bool bWas = Old.State == EDLMountState::Mounted;
	const bool bNow = Visual.State == EDLMountState::Mounted;
	const FDLMountDefRow* Def = GetMountDef();
	const bool bCanMoveActor = C->HasAuthority() || C->IsLocallyControlled();

	if (bNow && Def && (!bWas || Old.MountId != Visual.MountId))
	{
		// Stand up first: UnCrouch later would restore the unmounted capsule. Crouch / slide stay off while mounted
		// (UDLCharacterMovementComponent::IsMountedDL).
		if (Move)
		{
			Move->bWantsToCrouch = false;
			if (C->bIsCrouched && bCanMoveActor) Move->UnCrouch(false);
		}
		// Grow the capsule around the mount; push the actor up so the new capsule does not start in the ground.
		const float DeltaUp = Def->MountedHalfHeight_cm - Capsule->GetUnscaledCapsuleHalfHeight();
		Capsule->SetCapsuleSize(Def->CapsuleRadius_cm, Def->MountedHalfHeight_cm, true);
		if (bCanMoveActor && DeltaUp > 0.f) C->AddActorWorldOffset(FVector(0, 0, DeltaUp), false, nullptr, ETeleportType::TeleportPhysics);

		// Rider sits at saddle height; the mount mesh hangs under the rider mesh so network smoothing moves both.
		if (RiderMesh)
		{
			const FVector RiderLoc(DefaultMeshRelLoc.X, DefaultMeshRelLoc.Y, -Def->MountedHalfHeight_cm + Def->RiderMeshOffsetZ_cm);
			RiderMesh->SetRelativeLocation(RiderLoc);
			C->CacheInitialMeshOffset(RiderLoc, RiderMesh->GetRelativeRotation());
		}
		if (GetNetMode() != NM_DedicatedServer && RiderMesh)
		{
			if (!MountMesh)
			{
				MountMesh = NewObject<USkeletalMeshComponent>(C, TEXT("MountMesh"));
				MountMesh->SetupAttachment(RiderMesh);
				MountMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				MountMesh->SetGenerateOverlapEvents(false);
				MountMesh->RegisterComponent();
			}
			// Child of the rider mesh: cancel the rider's yaw, then apply the mount's own import yaw (MeshYaw_deg).
			MountMesh->SetRelativeLocationAndRotation(FVector(0, 0, -Def->RiderMeshOffsetZ_cm), FRotator(0.f, Def->MeshYaw_deg - RiderMesh->GetRelativeRotation().Yaw, 0.f));
			ADLPetCharacter::ApplyMountLook(MountMesh, Visual.MountId, Visual.LookSeed, TEXT("DL_Tint"));
			// mounts_pets: the mount mesh hangs under the rider mesh, whose scale (creator height) must not shrink the mount.
			const FVector ParentScale = RiderMesh->GetComponentScale();
			const float MountScale = Def->MeshScale > 0.f ? Def->MeshScale : 1.f;
			MountMesh->SetRelativeScale3D(FVector(MountScale / FMath::Max(0.01f, ParentScale.X), MountScale / FMath::Max(0.01f, ParentScale.Y), MountScale / FMath::Max(0.01f, ParentScale.Z)));
			MountMesh->SetVisibility(true, true);
		}
		if (Move) Move->JumpZVelocity = DefaultJumpZ * Def->JumpZMult;
	}
	else if (bWas && !bNow)
	{
		Capsule->SetCapsuleSize(DefaultCapsuleRadius, DefaultCapsuleHalfHeight, true);
		if (RiderMesh)
		{
			RiderMesh->SetRelativeLocation(DefaultMeshRelLoc);
			C->CacheInitialMeshOffset(DefaultMeshRelLoc, RiderMesh->GetRelativeRotation());
		}
		if (MountMesh) MountMesh->SetVisibility(false, true);
		if (Move) Move->JumpZVelocity = DefaultJumpZ;
	}

	// Loose tags on every machine (not replicated): skills read them locally.
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		ASC->SetLooseGameplayTagCount(DLTraversalTags::State_Mounted, bNow ? 1 : 0);
		ASC->SetLooseGameplayTagCount(DLTraversalTags::State_Mounted_CanFight, (bNow && Visual.bCanFight) ? 1 : 0);
	}

	if (Old.State != Visual.State)
	{
		OnMountStateChanged.Broadcast(Visual.State, Old.State);
	}
}

// ============================================================================ Pet actor

void UDLMountComponent::SpawnPet()
{
	ACharacter* C = Cast<ACharacter>(GetOwner());
	const FDLMountDefRow* Def = GetMountDef();
	if (!C || !Def || Pet) return;

	TSubclassOf<ADLPetCharacter> Cls = Def->PetClass.LoadSynchronous();
	if (!Cls) Cls = UDLTraversalSettings::Get()->DefaultPetClass.LoadSynchronous();
	if (!Cls) Cls = ADLPetCharacter::StaticClass();

	FActorSpawnParameters P;
	P.Owner = C;
	P.Instigator = C;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	const FVector Loc = C->GetActorLocation() - C->GetActorForwardVector() * 200.f + C->GetActorRightVector() * 150.f;
	Pet = GetWorld()->SpawnActor<ADLPetCharacter>(Cls, Loc, C->GetActorRotation(), P);
	if (Pet)
	{
		Pet->InitPet(C, Equipped.MountId, Equipped.LookSeed, Equipped.Rarity);
	}
}

void UDLMountComponent::DespawnPet()
{
	if (Pet)
	{
		Pet->Destroy();
		Pet = nullptr;
	}
}

// ============================================================================ Traits (server)

void UDLMountComponent::ClearTraits()
{
	for (UDLPetTraitBase* T : Traits)
	{
		if (T) T->TraitDeactivated();
	}
	Traits.Reset();
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		for (const FActiveGameplayEffectHandle& H : PassiveHandles)
		{
			if (H.IsValid()) ASC->RemoveActiveGameplayEffect(H);
		}
	}
	PassiveHandles.Reset();
}

void UDLMountComponent::RefreshTraits()
{
	if (!GetOwner()->HasAuthority()) return;
	ClearTraits();
	if (Visual.State != EDLMountState::Pet && Visual.State != EDLMountState::Mounted) return;

	UAbilitySystemComponent* ASC = GetASC();
	for (const FName& TraitId : Equipped.Traits)
	{
		const FDLPetTraitRow* Row = UDLMountLibrary::FindTrait(TraitId);
		if (!Row) continue;

		// R5: rows whose PassiveEffect is empty or points at a GE asset that was never made use the native GE.
		TSubclassOf<UGameplayEffect> NativePassive = FDLTraversalEffects::NativePassiveForTrait(TraitId);
		if (ASC && (!Row->PassiveEffect.IsNull() || NativePassive))
		{
			TSubclassOf<UGameplayEffect> LoadedPassive = Row->PassiveEffect.IsNull() ? nullptr : Row->PassiveEffect.LoadSynchronous();
			if (TSubclassOf<UGameplayEffect> GE = LoadedPassive ? LoadedPassive : NativePassive)
			{
				FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
				FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, 1.f, Ctx);
				if (Spec.IsValid())
				{
					Spec.Data->SetSetByCallerMagnitude(DLTraversalTags::Data_PetTraitMagnitude, Row->Magnitude);
					PassiveHandles.Add(ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get()));
				}
			}
		}
		if (TSubclassOf<UDLPetTraitBase> Cls = Row->TraitClass.LoadSynchronous())
		{
			UDLPetTraitBase* Trait = NewObject<UDLPetTraitBase>(this, Cls);
			Trait->Init(this, TraitId, *Row);
			Traits.Add(Trait);
			Trait->TraitActivated();
		}
	}
}

void UDLMountComponent::TickTraits()
{
	constexpr float Step = 0.25f;
	for (UDLPetTraitBase* T : Traits)
	{
		if (!T || T->GetInterval() <= 0.f) continue;
		if (IsMounted() && !T->GetRow().ActiveWhileRidden) continue;
		T->TimeUntilTick -= Step;
		if (T->TimeUntilTick <= 0.f)
		{
			T->TimeUntilTick = T->GetInterval();
			T->TraitTick();
		}
	}
}

// ============================================================================ Rules (server, 2 Hz)

void UDLMountComponent::ServerRulesTick()
{
	ACharacter* C = Cast<ACharacter>(GetOwner());
	if (!C || !Equipped.IsValid()) return;

	const UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this);
	const FDLTraversalRulesAt Rules = Sub ? Sub->GetRulesAt(C->GetActorLocation()) : FDLTraversalRulesAt();
	const UAbilitySystemComponent* ASC = GetASC();
	const bool bDown = ASC && (ASC->HasMatchingGameplayTag(DLTags::State_Downed) || ASC->HasMatchingGameplayTag(DLTags::State_Dead));

	if (IsMounted())
	{
		const UCharacterMovementComponent* Move = C->GetCharacterMovement();
		const bool bWaterOff = UDLTraversalSettings::Get()->bDismountInWaterIfCannotSwim && DLMoveIsSwimming(Move) && !MountCanSwim();
		if (bDown || Rules.bNoMount || Rules.bStowPets || bWaterOff)
		{
			ServerDismount(bDown || Rules.bStowPets);
		}
	}
	else if (Visual.State == EDLMountState::Pet)
	{
		if (bDown || Rules.bStowPets) SetState(EDLMountState::Stowed);
	}
	else if (Visual.State == EDLMountState::Stowed && !bDown && !Rules.bStowPets && GetResummonCooldownLeft() <= 0.f
		&& !GetWorld()->GetTimerManager().IsTimerActive(SpookTimer) && bAutoResummon)
	{
		// Left the dungeon / got revived: pet comes back by itself (unless the player dismissed it).
		ServerSummonPet();
	}
}

void UDLMountComponent::OnAbilityActivated(UGameplayAbility* Ability)
{
	if (!Ability || !IsMounted() || Visual.bCanFight) return;
	const FGameplayTagContainer& Tags = Ability->GetAssetTags();
	if (Tags.HasTag(DLTraversalTags::Ability_MountToggle) || Tags.HasTag(DLTraversalTags::Ability_NoDismount)) return;
	ServerDismount(false); // non-legendary mount: attacking dismounts (Whitie 2 Dec)
}

#undef LOCTEXT_NAMESPACE
