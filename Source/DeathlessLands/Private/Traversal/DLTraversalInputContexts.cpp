// DeathlessLands - see header.
#include "Traversal/DLTraversalInputContexts.h"

#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Input/DLInputSettings.h"
#include "Input/DLKeybindSubsystem.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"

namespace DLTraversalInputContextsPrivate
{
	ULocalPlayer* TraversalInputLocalPlayer(const AActor* Owner)
	{
		const APawn* Pawn = Cast<APawn>(Owner);
		const APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
		return (PC && PC->IsLocalController()) ? PC->GetLocalPlayer() : nullptr;
	}

	const UInputAction* TraversalInputFindAction(const UInputMappingContext* Context, const TCHAR* ActionName)
	{
		if (!Context) return nullptr;
		for (const FEnhancedActionKeyMapping& M : Context->GetMappings())
		{
			if (M.Action && M.Action->GetFName() == FName(ActionName)) return M.Action;
		}
		return nullptr;
	}
}

UDLTraversalInputContextComponent::UDLTraversalInputContextComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickInterval = 0.1f;
	SetIsReplicatedByDefault(false);
}

UDLTraversalInputContextComponent* UDLTraversalInputContextComponent::EnsureFor(AActor* Owner)
{
	if (!Owner || Owner->GetNetMode() == NM_DedicatedServer) return nullptr;
	if (UDLTraversalInputContextComponent* Existing = Owner->FindComponentByClass<UDLTraversalInputContextComponent>()) return Existing;
	UDLTraversalInputContextComponent* C = NewObject<UDLTraversalInputContextComponent>(Owner, TEXT("DLTraversalInputContexts"));
	C->RegisterComponent();
	return C;
}

void UDLTraversalInputContextComponent::LoadContextsOnce()
{
	if (bContextsLoaded) return;
	bContextsLoaded = true;
	const UDLTraversalSettings* S = UDLTraversalSettings::Get();
	const UDLInputSettings* InputSettings = UDLInputSettings::Get();
	if (!InputSettings) return;
	for (const TSoftObjectPtr<UInputMappingContext>& Soft : InputSettings->MappableContexts)
	{
		if (Soft.IsNull()) continue;
		const FString AssetName = Soft.ToSoftObjectPath().GetAssetName();
		if (!S->GliderContextName.IsNone() && AssetName == S->GliderContextName.ToString()) { GliderContext = Soft.LoadSynchronous(); }
		else if (!S->SwimContextName.IsNone() && AssetName == S->SwimContextName.ToString()) { SwimContext = Soft.LoadSynchronous(); }
	}
}

void UDLTraversalInputContextComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	ULocalPlayer* LP = DLTraversalInputContextsPrivate::TraversalInputLocalPlayer(GetOwner());
	if (!LP)
	{
		// Remote heroes, not possessed yet, or this body was just unpossessed (death): drop what we added.
		SetContextActive(GliderContext, false, bGliderContextActive);
		SetContextActive(SwimContext, false, bSwimContextActive);
		return;
	}
	CachedEnhancedInput = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	// Only with the settings-pack contexts: the hero's built-in IMC_Hero (no assets yet) keeps its own Space handling.
	const UDLKeybindSubsystem* Keys = LP->GetSubsystem<UDLKeybindSubsystem>();
	if (!Keys || !Keys->FindGameplayAction(TEXT("IA_Move")))
	{
		return;
	}
	LoadContextsOnce();
	if (!GliderContext && !SwimContext)
	{
		SetComponentTickEnabled(false); // assets not made: nothing to do
		return;
	}
	BindActionsIfNeeded();

	const ACharacter* Char = Cast<ACharacter>(GetOwner());
	const UCharacterMovementComponent* Move = Char ? Char->GetCharacterMovement() : nullptr;
	const UDLTraversalMovementComponent* Glide = Cast<UDLTraversalMovementComponent>(Move);
	const bool bGliding = Glide && Glide->IsGliding();
	const bool bSwimming = DLMoveIsSwimming(Move);

	SetContextActive(GliderContext, bGliding, bGliderContextActive);
	const bool bWasSwim = bSwimContextActive;
	SetContextActive(SwimContext, bSwimming, bSwimContextActive);
	if (bWasSwim && !bSwimContextActive)
	{
		ReleaseSwimInput();
	}
}

void UDLTraversalInputContextComponent::SetContextActive(UInputMappingContext* Context, bool bOn, bool& bInOutActive)
{
	if (!Context || bOn == bInOutActive) return;
	UEnhancedInputLocalPlayerSubsystem* EI = CachedEnhancedInput.Get();
	if (!EI)
	{
		bInOutActive = false;
		return;
	}
	if (bOn)
	{
		if (!EI->HasMappingContext(Context)) { EI->AddMappingContext(Context, UDLTraversalSettings::Get()->GliderSwimContextPriority); }
	}
	else if (EI->HasMappingContext(Context))
	{
		EI->RemoveMappingContext(Context);
	}
	bInOutActive = bOn;
}

void UDLTraversalInputContextComponent::BindActionsIfNeeded()
{
	UInputComponent* IC = GetOwner() ? GetOwner()->InputComponent.Get() : nullptr;
	UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(IC);
	if (!EIC || BoundInputComponent.Get() == IC) return;
	BoundInputComponent = IC;
	using namespace DLTraversalInputContextsPrivate;
	if (const UInputAction* A = TraversalInputFindAction(GliderContext, TEXT("IA_GliderClose")))
	{
		EIC->BindAction(A, ETriggerEvent::Started, this, &UDLTraversalInputContextComponent::HandleGliderClose);
	}
	if (const UInputAction* A = TraversalInputFindAction(SwimContext, TEXT("IA_SwimUp")))
	{
		EIC->BindAction(A, ETriggerEvent::Started, this, &UDLTraversalInputContextComponent::HandleSwimUpStarted);
		EIC->BindAction(A, ETriggerEvent::Completed, this, &UDLTraversalInputContextComponent::HandleSwimUpCompleted);
	}
	if (const UInputAction* A = TraversalInputFindAction(SwimContext, TEXT("IA_SwimDown")))
	{
		EIC->BindAction(A, ETriggerEvent::Started, this, &UDLTraversalInputContextComponent::HandleSwimDownStarted);
		EIC->BindAction(A, ETriggerEvent::Completed, this, &UDLTraversalInputContextComponent::HandleSwimDownCompleted);
	}
}

void UDLTraversalInputContextComponent::HandleGliderClose()
{
	const ACharacter* Char = Cast<ACharacter>(GetOwner());
	if (UDLTraversalMovementComponent* Glide = Char ? Cast<UDLTraversalMovementComponent>(Char->GetCharacterMovement()) : nullptr)
	{
		if (Glide->IsGliding()) { Glide->RequestCloseGlider(); }
	}
}

void UDLTraversalInputContextComponent::HandleSwimUpStarted()
{
	ACharacter* Char = Cast<ACharacter>(GetOwner());
	UDLCharacterMovementComponent* Move = Char ? Cast<UDLCharacterMovementComponent>(Char->GetCharacterMovement()) : nullptr;
	if (!Move) return;
	bSwimUpHeld = true;
	Char->Jump();
	Move->bWantsToClimb = true;   // the swim code rises on it and climbs out at a bank (same as the hero's Space)
}

void UDLTraversalInputContextComponent::HandleSwimUpCompleted()
{
	if (!bSwimUpHeld) return;
	bSwimUpHeld = false;
	ACharacter* Char = Cast<ACharacter>(GetOwner());
	UDLCharacterMovementComponent* Move = Char ? Cast<UDLCharacterMovementComponent>(Char->GetCharacterMovement()) : nullptr;
	if (!Move) return;
	Char->StopJumping();
	Move->bWantsToClimb = false;
}

void UDLTraversalInputContextComponent::HandleSwimDownStarted()
{
	if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		bSwimDownHeld = true;
		Char->Crouch();               // crouch held = dive while swimming
	}
}

void UDLTraversalInputContextComponent::HandleSwimDownCompleted()
{
	if (!bSwimDownHeld) return;
	bSwimDownHeld = false;
	if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		Char->UnCrouch();
	}
}

void UDLTraversalInputContextComponent::ReleaseSwimInput()
{
	HandleSwimUpCompleted();
	HandleSwimDownCompleted();
}

void UDLTraversalInputContextComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetContextActive(GliderContext, false, bGliderContextActive);
	SetContextActive(SwimContext, false, bSwimContextActive);
	Super::EndPlay(EndPlayReason);
}
