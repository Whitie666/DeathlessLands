#include "PairedUltimate/DLPairedInviteInput.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"

#if __has_include("Input/DLKeybindSubsystem.h")
	#include "Input/DLKeybindSubsystem.h"
	#define DL_PAIRED_INPUT_WITH_KEYBINDS 1
#else
	#define DL_PAIRED_INPUT_WITH_KEYBINDS 0
#endif

namespace DLPairedInviteInputPrivate
{
	constexpr int32 DLPairedInviteInputPriority = 10;   // above gameplay (IMC_Default 0, Skills 1, Relics 2)

	/** The player's binding for a pack mapping name, or the default when the keybind table has no such row yet. */
	FKey DLPairedInviteInputKey(const APlayerController* PC, const TCHAR* Mapping, const FKey& Default)
	{
#if DL_PAIRED_INPUT_WITH_KEYBINDS
		const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		if (const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr)
		{
			const FKey K = Keys->GetKey(FName(Mapping), 0);
			if (K.IsValid()) { return K; }
		}
#endif
		return Default;
	}
}

UDLPairedInviteInput::UDLPairedInviteInput()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);
}

void UDLPairedInviteInput::SetInviteOpen(APlayerController* PC, UDLPairedUltimateComponent* InPaired, bool bOpen)
{
	if (!PC || !PC->IsLocalController()) { return; }
	UDLPairedInviteInput* Comp = PC->FindComponentByClass<UDLPairedInviteInput>();
	if (!Comp)
	{
		if (!bOpen) { return; }
		Comp = NewObject<UDLPairedInviteInput>(PC, TEXT("DLPairedInviteInput"));
		Comp->RegisterComponent();
	}
	if (InPaired) { Comp->Paired = InPaired; }
	Comp->Apply(bOpen);
}

void UDLPairedInviteInput::Build()
{
	using namespace DLPairedInviteInputPrivate;
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC) { return; }
	if (!Context)
	{
		AcceptAction = NewObject<UInputAction>(this, TEXT("IA_PairedAccept"));
		AcceptAction->ValueType = EInputActionValueType::Boolean;
		AcceptAction->bConsumeInput = true;
		DeclineAction = NewObject<UInputAction>(this, TEXT("IA_PairedDecline"));
		DeclineAction->ValueType = EInputActionValueType::Boolean;
		DeclineAction->bConsumeInput = true;

		Context = NewObject<UInputMappingContext>(this, TEXT("IMC_PairedInvite"));
		Context->MapKey(AcceptAction, DLPairedInviteInputKey(PC, TEXT("Paired.Accept"), EKeys::Y));
		Context->MapKey(AcceptAction, DLPairedInviteInputKey(PC, TEXT("Paired.Accept.Pad"), EKeys::Gamepad_DPad_Up));
		Context->MapKey(DeclineAction, DLPairedInviteInputKey(PC, TEXT("Paired.Decline"), EKeys::N));
		Context->MapKey(DeclineAction, DLPairedInviteInputKey(PC, TEXT("Paired.Decline.Pad"), EKeys::Gamepad_DPad_Down));
	}
	// The controller's input component can be rebuilt (possession, seamless travel): bind again when it changed.
	UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PC->InputComponent);
	if (EIC && BoundTo.Get() != EIC)
	{
		EIC->BindAction(AcceptAction, ETriggerEvent::Started, this, &UDLPairedInviteInput::HandleAccept);
		EIC->BindAction(DeclineAction, ETriggerEvent::Started, this, &UDLPairedInviteInput::HandleDecline);
		BoundTo = EIC;
	}
}

void UDLPairedInviteInput::Apply(bool bOpen)
{
	using namespace DLPairedInviteInputPrivate;
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	UEnhancedInputLocalPlayerSubsystem* Input = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!Input) { return; }
	if (bOpen)
	{
		Build();
		if (Context && !bAdded)
		{
			Input->AddMappingContext(Context, DLPairedInviteInputPriority);
			bAdded = true;
		}
		// Closes itself when the invite goes away without a close call (expired on the server, lost RPC).
		if (UWorld* W = GetWorld()) { W->GetTimerManager().SetTimer(WatchTimer, FTimerDelegate::CreateUObject(this, &UDLPairedInviteInput::Watch), 0.25f, true); }
	}
	else
	{
		if (Context && bAdded) { Input->RemoveMappingContext(Context); }
		bAdded = false;
		if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(WatchTimer); }
	}
}

void UDLPairedInviteInput::Watch()
{
	const UDLPairedUltimateComponent* P = Paired.Get();
	if (!P || !P->HasIncomingInvite()) { Apply(false); }
}

void UDLPairedInviteInput::HandleAccept()
{
	if (UDLPairedUltimateComponent* P = Paired.Get()) { P->AnswerInvite(true); }   // ignored when no invite is open
	Apply(false);
}

void UDLPairedInviteInput::HandleDecline()
{
	if (UDLPairedUltimateComponent* P = Paired.Get()) { P->AnswerInvite(false); }
	Apply(false);
}

void UDLPairedInviteInput::EndPlay(const EEndPlayReason::Type Reason)
{
	Apply(false);
	Super::EndPlay(Reason);
}
