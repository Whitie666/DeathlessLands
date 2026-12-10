#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/Death/DLGraveActor.h"
#include "CoreSystems/Death/DLGraveInventory.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "Abilities/DLAttributeSet.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Game/DLPlayerController.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Controller.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

UDLDeathComponent::UDLDeathComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLDeathComponent* UDLDeathComponent::FindFor(const AActor* Actor)
{
	// Integration review (4 Dec): the death component lives on the hero pawn, but callers from other packs
	// pass the PlayerState or the Controller too. Resolve all three to the pawn.
	if (!Actor) { return nullptr; }
	if (UDLDeathComponent* C = Actor->FindComponentByClass<UDLDeathComponent>()) { return C; }
	const APawn* Pawn = nullptr;
	if (const APlayerState* PS = Cast<APlayerState>(Actor)) { Pawn = PS->GetPawn(); }
	else if (const AController* Ctrl = Cast<AController>(Actor)) { Pawn = Ctrl->GetPawn(); }
	return Pawn ? Pawn->FindComponentByClass<UDLDeathComponent>() : nullptr;
}

void UDLDeathComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLDeathComponent, LifeState);
	DOREPLIFETIME(UDLDeathComponent, FreeRevivesRemaining);
	DOREPLIFETIME(UDLDeathComponent, ReviveDeadlineServerTime);
	DOREPLIFETIME(UDLDeathComponent, ReviveProtectionEndServerTime);
}

void UDLDeathComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority() && !bInitializedRevives)
	{
		// A fresh hero. The character save overrides this with SetFreeRevives() when loading an existing hero.
		FreeRevivesRemaining = UDLCoreSystemsSettings::Get()->FreeRevivesPerLife;
		bInitializedRevives = true;
	}
}

void UDLDeathComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReviveWindowTimer);
		World->GetTimerManager().ClearTimer(AutoReviveTimer);
		World->GetTimerManager().ClearTimer(ReviveProtectionTimer);
	}

	// Logged out while downed: the pawn is being destroyed (not a server shutdown or level change).
	if (GetOwner() && GetOwner()->HasAuthority() && LifeState == EDLLifeState::Downed
		&& EndPlayReason == EEndPlayReason::Destroyed
		&& UDLCoreSystemsSettings::Get()->bLogoutWhileDownedIsPermadeath)
	{
		DoPermadeath();
	}

	Super::EndPlay(EndPlayReason);
}

UAbilitySystemComponent* UDLDeathComponent::GetASC() const
{
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
}

float UDLDeathComponent::GetReviveSecondsLeft() const
{
	if (LifeState != EDLLifeState::Downed) return 0.f;
	const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	const float Now = GS ? GS->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	return FMath::Max(0.f, ReviveDeadlineServerTime - Now);
}

float UDLDeathComponent::GetReviveProtectionSecondsLeft() const
{
	if (ReviveProtectionEndServerTime <= 0.f || LifeState != EDLLifeState::Alive || !GetWorld()) return 0.f;
	const AGameStateBase* GS = GetWorld()->GetGameState();
	const float Now = GS ? GS->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	return FMath::Max(0.f, ReviveProtectionEndServerTime - Now);
}

// ---------------------------------------------------------------------------
// Server
// ---------------------------------------------------------------------------

bool UDLDeathComponent::HandleLethalDamage(AActor* Killer)
{
	if (!GetOwner()->HasAuthority()) return false;

	switch (LifeState)
	{
	case EDLLifeState::Alive:
		EnterDowned(Killer);
		return true;
	case EDLLifeState::Downed:
		// Downed heroes cannot be finished early; only the window ends them. (Give GE_Downed the State.Downed
		// tag immunity, or ignore damage while it is present, so this rarely gets called.)
		return true;
	default:
		return true; // already dead
	}
}

void UDLDeathComponent::EnterDowned(AActor* Killer)
{
	LastKiller = Killer;
	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	UWorld* World = GetWorld();
	const AGameStateBase* GS = World->GetGameState();
	const float Now = GS ? GS->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
	ReviveDeadlineServerTime = Now + S->ReviveWindowSeconds;
	if (ReviveProtectionEndServerTime > 0.f)
	{
		EndReviveProtection();	// downed anyway (an Override / self cost): the protection is over
	}

	if (UAbilitySystemComponent* ASC = GetASC())
	{
		ASC->CancelAllAbilities();
	}

	SetLifeState(EDLLifeState::Downed);
	SendLifeEvent(DLTags::Event_Downed, Killer);

	World->GetTimerManager().SetTimer(ReviveWindowTimer, this, &UDLDeathComponent::OnReviveWindowExpired, S->ReviveWindowSeconds, false);

	if (S->bAutoUseFreeRevive && FreeRevivesRemaining > 0)
	{
		World->GetTimerManager().SetTimer(AutoReviveTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (LifeState == EDLLifeState::Downed && FreeRevivesRemaining > 0)
			{
				--FreeRevivesRemaining;
				DoRevive(EDLReviveSource::FreeRevive, GetOwner());
			}
		}), 2.f, false);
	}
}

bool UDLDeathComponent::ReviveBy(AActor* Reviver)
{
	if (!GetOwner()->HasAuthority() || LifeState != EDLLifeState::Downed) return false;
	if (GetReviveSecondsLeft() <= 0.f) return false;
	DoRevive(EDLReviveSource::ReviveSkill, Reviver);
	return true;
}

void UDLDeathComponent::ServerUseFreeRevive_Implementation()
{
	ServerHandleFreeReviveRequest(TEXT("UDLDeathComponent::ServerUseFreeRevive"));
}

bool UDLDeathComponent::ServerHandleFreeReviveRequest(const TCHAR* Via)
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority())
	{
		// Smoke test 5 Dec: a Server RPC called from a Python script runs locally on the client (the script execution
		// guard makes AActor::GetFunctionCallspace answer Local), which revived the client's copy only. Never change
		// the life state where the server cannot see it.
		UE_LOG(LogDLCore, Warning, TEXT("Free revive via %s ignored on %s: no authority here (NetMode %d). Only the server may revive."),
			Via, *GetNameSafe(Owner), Owner ? (int32)Owner->GetNetMode() : -1);
		return false;
	}
	if (LifeState != EDLLifeState::Downed || FreeRevivesRemaining <= 0)
	{
		UE_LOG(LogDLCore, Log, TEXT("Free revive via %s refused for %s: state %d, %d free revives left."),
			Via, *GetNameSafe(Owner), (int32)LifeState, FreeRevivesRemaining);
		return false;
	}
	--FreeRevivesRemaining;
	DoRevive(EDLReviveSource::FreeRevive, Owner);
	UE_LOG(LogDLCore, Log, TEXT("Free revive via %s: %s revived, %d free revives left."), Via, *GetNameSafe(Owner), FreeRevivesRemaining);
	return true;
}

void UDLDeathComponent::RequestUseFreeRevive()
{
	AActor* Owner = GetOwner();
	if (!Owner) return;
	if (Owner->HasAuthority())
	{
		// Listen host / Play Solo: this machine is the server.
		ServerHandleFreeReviveRequest(TEXT("local authority"));
		return;
	}
	// Client: through the owning player controller (it always has the owning connection). No local state change; the
	// server's answer arrives through LifeState / FreeRevivesRemaining replication.
	const APawn* Pawn = Cast<APawn>(Owner);
	if (ADLPlayerController* PC = Pawn ? Cast<ADLPlayerController>(Pawn->GetController()) : nullptr)
	{
		PC->RequestFreeRevive();
		return;
	}
	UE_LOG(LogDLCore, Warning, TEXT("RequestUseFreeRevive on %s: no ADLPlayerController controls it here; sending ServerUseFreeRevive instead."), *GetNameSafe(Owner));
	ServerUseFreeRevive();
}

void UDLDeathComponent::DoRevive(EDLReviveSource Source, AActor* Reviver)
{
	UWorld* World = GetWorld();
	World->GetTimerManager().ClearTimer(ReviveWindowTimer);
	World->GetTimerManager().ClearTimer(AutoReviveTimer);
	ReviveDeadlineServerTime = 0.f;

	SetLifeState(EDLLifeState::Alive);

	if (UAbilitySystemComponent* ASC = GetASC())
	{
		const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
		if (TSubclassOf<UGameplayEffect> Heal = S->ReviveHealEffect.LoadSynchronous())
		{
			FGameplayEffectContextHandle Ctx = ASC->MakeEffectContext();
			Ctx.AddInstigator(Reviver, Reviver);
			const FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(Heal, 1.f, Ctx);
			if (Spec.IsValid())
			{
				Spec.Data->SetSetByCallerMagnitude(DLTags::Data_ReviveHealthFraction, S->ReviveHealthFraction);
				ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
			}
		}
		else if (const UDLAttributeSet* Attr = ASC->GetSet<UDLAttributeSet>())
		{
			// No GE_ReviveHeal asset yet: set Health directly to the same fraction of max life (pack Life attribute).
			const float ReviveHealth = FMath::Max(1.f, Attr->GetLife() * S->ReviveHealthFraction);
			ASC->SetNumericAttributeBase(UDLAttributeSet::GetHealthAttribute(), FMath::Max(Attr->GetHealth(), ReviveHealth));
			UE_LOG(LogDLCore, Verbose, TEXT("Revive: ReviveHealEffect not set; healed to %.0f%% of max life in code."), S->ReviveHealthFraction * 100.f);
		}
		else
		{
			UE_LOG(LogDLCore, Warning, TEXT("Revive: ReviveHealEffect not set and no DLAttributeSet; hero revived at 1 HP."));
		}
		if (TSubclassOf<UGameplayEffect> Post = S->PostReviveEffect.LoadSynchronous())
		{
			ASC->ApplyGameplayEffectToSelf(Post.GetDefaultObject(), 1.f, ASC->MakeEffectContext());
		}
	}

	// Every revive path (free revive, ally Revive skill, auto free revive, DL.Test commands) ends here: a few seconds
	// of damage immunity so a crowd cannot down the hero again at once.
	StartReviveProtection();

	SendLifeEvent(DLTags::Event_Revived, Reviver);
	OnRevived.Broadcast(Source, Reviver);
}

void UDLDeathComponent::StartReviveProtection()
{
	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	const float Seconds = UDLCoreSystemsSettings::Get()->ReviveProtectionSeconds;
	if (!Owner || !Owner->HasAuthority() || !World || Seconds <= 0.f) return;

	// Server owns the tag (replicated like State.Downed so client-side checks / UI can see it too). UDLAttributeSet
	// zeroes IncomingDamage and skips Health loss while it is present; the ApplyModToAttribute call sites check it too.
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		ASC->SetLooseGameplayTagCount(DLTags::State_ReviveProtection, 1, EGameplayTagReplicationState::TagAndCountToAll);
	}
	const AGameStateBase* GS = World->GetGameState();
	const float Now = GS ? GS->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
	ReviveProtectionEndServerTime = Now + Seconds;
	World->GetTimerManager().SetTimer(ReviveProtectionTimer, this, &UDLDeathComponent::EndReviveProtection, Seconds, false);
	UE_LOG(LogDLCore, Log, TEXT("Revive protection: %s takes no damage for %.1f s."), *GetNameSafe(Owner), Seconds);
}

void UDLDeathComponent::EndReviveProtection()
{
	if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(ReviveProtectionTimer);
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		ASC->SetLooseGameplayTagCount(DLTags::State_ReviveProtection, 0, EGameplayTagReplicationState::TagAndCountToAll);
	}
	ReviveProtectionEndServerTime = 0.f;
}

void UDLDeathComponent::OnReviveWindowExpired()
{
	if (LifeState == EDLLifeState::Downed)
	{
		DoPermadeath();
	}
}

void UDLDeathComponent::ForcePermadeath()
{
	if (GetOwner()->HasAuthority() && LifeState != EDLLifeState::Dead)
	{
		DoPermadeath();
	}
}

UObject* UDLDeathComponent::FindGraveInventoryOwner() const
{
	AActor* Owner = GetOwner();
	if (Owner && Owner->Implements<UDLGraveInventory>()) return Owner;

	if (const APawn* Pawn = Cast<APawn>(Owner))
	{
		if (APlayerState* PS = Pawn->GetPlayerState())
		{
			if (PS->Implements<UDLGraveInventory>()) return PS;
		}
		if (AController* C = Pawn->GetController())
		{
			if (C->Implements<UDLGraveInventory>()) return C;
		}
	}
	// Inventory component on the pawn
	if (Owner)
	{
		for (UActorComponent* Comp : Owner->GetComponents())
		{
			if (Comp && Comp->Implements<UDLGraveInventory>()) return Comp;
		}
	}
	// Inventory component on the PlayerState (code/inventory: UDLInventoryComponent lives there)
	if (const APawn* Pawn = Cast<APawn>(Owner))
	{
		if (APlayerState* PS = Pawn->GetPlayerState())
		{
			for (UActorComponent* Comp : PS->GetComponents())
			{
				if (Comp && Comp->Implements<UDLGraveInventory>()) return Comp;
			}
		}
	}
	return nullptr;
}

void UDLDeathComponent::DoPermadeath()
{
	UWorld* World = GetWorld();
	if (!World) return;
	World->GetTimerManager().ClearTimer(ReviveWindowTimer);
	World->GetTimerManager().ClearTimer(AutoReviveTimer);

	const UDLCoreSystemsSettings* S = UDLCoreSystemsSettings::Get();
	AActor* Owner = GetOwner();

	// 1) Move the whole inventory into a grave, 20% of items break.
	ADLGraveActor* Grave = nullptr;
	TArray<FInstancedStruct> Items;
	int64 Gold = 0;
	if (UObject* InvObj = FindGraveInventoryOwner())
	{
		if (IDLGraveInventory* Inv = Cast<IDLGraveInventory>(InvObj))
		{
			Inv->TakeAllItemsForGrave(Items, Gold);
			const int32 Before = Items.Num();
			Items.RemoveAll([Inv, S](const FInstancedStruct& Item)
			{
				return Inv->CanBreakOnDeath(Item) && FMath::FRand() < S->GraveItemBreakChance;
			});
			UE_LOG(LogDLCore, Log, TEXT("Permadeath %s: %d items, %d broke, %lld gold to grave."), *GetNameSafe(Owner), Before, Before - Items.Num(), Gold);
		}
	}
	else
	{
		UE_LOG(LogDLCore, Warning, TEXT("Permadeath %s: no IDLGraveInventory found on pawn, PlayerState, Controller or components. Grave is empty."), *GetNameSafe(Owner));
	}

	UClass* GraveClass = S->GraveClass.LoadSynchronous();
	if (!GraveClass) GraveClass = ADLGraveActor::StaticClass();

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	FVector Loc = Owner->GetActorLocation();
	if (const ACharacter* Char = Cast<ACharacter>(Owner))
	{
		Loc.Z -= Char->GetSimpleCollisionHalfHeight(); // on the ground
	}
	Grave = World->SpawnActor<ADLGraveActor>(GraveClass, Loc, FRotator(0.f, Owner->GetActorRotation().Yaw, 0.f), Params);
	if (Grave)
	{
		FString HeroName = Owner->GetName();
		APlayerState* DeadPS = nullptr;
		if (const APawn* Pawn = Cast<APawn>(Owner))
		{
			DeadPS = Pawn->GetPlayerState();
			if (DeadPS) HeroName = DeadPS->GetPlayerName();
		}
		Grave->InitGrave(MoveTemp(Items), Gold, HeroName, S->GraveLootWindowSeconds, DeadPS);
	}

	// 2) State + events. The save system (bound to OnPermadeath) deletes the character.
	SetLifeState(EDLLifeState::Dead);
	SendLifeEvent(DLTags::Event_Permadeath, LastKiller.Get());
	OnPermadeath.Broadcast(Owner, Grave);
}

void UDLDeathComponent::ServerLootGrave_Implementation(ADLGraveActor* Grave)
{
	if (!Grave || LifeState != EDLLifeState::Alive) return;
	APawn* Looter = Cast<APawn>(GetOwner());
	if (!Looter) return;

	// The looter's inventory: same lookup rules as for the dead hero.
	UObject* InvObj = FindGraveInventoryOwner();
	if (IDLGraveInventory* Inv = Cast<IDLGraveInventory>(InvObj))
	{
		Grave->TryLoot(Looter, *Inv);
	}
}

void UDLDeathComponent::AddFreeRevives(int32 Count)
{
	if (GetOwner()->HasAuthority())
	{
		FreeRevivesRemaining = FMath::Max(0, FreeRevivesRemaining + Count);
	}
}

void UDLDeathComponent::SetFreeRevives(int32 Count)
{
	if (GetOwner()->HasAuthority())
	{
		FreeRevivesRemaining = FMath::Max(0, Count);
		bInitializedRevives = true;
	}
}

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

void UDLDeathComponent::SetLifeState(EDLLifeState NewState)
{
	if (NewState == LifeState) return;
	const EDLLifeState Old = LifeState;
	LifeState = NewState;

	// Server owns the replicated tags; movement is set on both sides for prediction.
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		ASC->SetLooseGameplayTagCount(DLTags::State_Downed, NewState == EDLLifeState::Downed ? 1 : 0, EGameplayTagReplicationState::TagAndCountToAll);
		ASC->SetLooseGameplayTagCount(DLTags::State_Dead, NewState == EDLLifeState::Dead ? 1 : 0, EGameplayTagReplicationState::TagAndCountToAll);
	}

	ApplyLocalStateEffects(NewState, Old);
	OnLifeStateChanged.Broadcast(NewState, Old);
}

void UDLDeathComponent::OnRep_LifeState(EDLLifeState OldState)
{
	ApplyLocalStateEffects(LifeState, OldState);
	OnLifeStateChanged.Broadcast(LifeState, OldState);
}

void UDLDeathComponent::ApplyLocalStateEffects(EDLLifeState NewState, EDLLifeState OldState)
{
	ACharacter* Char = Cast<ACharacter>(GetOwner());
	if (!Char) return;
	UCharacterMovementComponent* Move = Char->GetCharacterMovement();
	if (!Move) return;

	if (NewState == EDLLifeState::Alive)
	{
		if (OldState != EDLLifeState::Alive) Move->SetMovementMode(MOVE_Walking);
	}
	else
	{
		// Downed (or dead) in the air (jump, knockback, ledge, glide or climb): put the body on the floor below first,
		// so it does not hang there for the revive window out of reach and the grave spawns on the ground.
		// Swimming is left as is (the body stays where it went down). No floor found (a chasm): stay in place.
		const bool bAirborne = Move->IsFalling() || (Move->MovementMode == MOVE_Custom && !DLMoveIsSwimming(Move));
		if (OldState == EDLLifeState::Alive && bAirborne)
		{
			const FVector Start = Char->GetActorLocation();
			const FVector End = Start - FVector(0.f, 0.f, 5000.f);
			FCollisionQueryParams Params(SCENE_QUERY_STAT(DLDownedFloor), false, Char);
			FHitResult Hit;
			if (Char->GetWorld() && Char->GetWorld()->LineTraceSingleByObjectType(Hit, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params))
			{
				Char->SetActorLocation(Hit.ImpactPoint + FVector(0.f, 0.f, Char->GetSimpleCollisionHalfHeight()), false, nullptr, ETeleportType::TeleportPhysics);
			}
		}
		Move->StopMovementImmediately();
		Move->DisableMovement();
	}
}

void UDLDeathComponent::SendLifeEvent(const FGameplayTag& EventTag, AActor* InstigatorActor)
{
	FGameplayEventData Payload;
	Payload.EventTag = EventTag;
	Payload.Instigator = InstigatorActor;
	Payload.Target = GetOwner();
	UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(GetOwner(), EventTag, Payload);
}
