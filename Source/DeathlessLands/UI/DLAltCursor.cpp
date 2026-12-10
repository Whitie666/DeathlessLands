// DeathlessLands - see header (fix pack playtest_8dec_b).
#include "UI/DLAltCursor.h"
#include "UI/Royal/DLRoyalWidgets.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UnrealClient.h"

namespace DLAltCursorPrivate
{
	static TAutoConsoleVariable<int32> CVarAltCursor(TEXT("dl.UI.AltCursor"), 1,
		TEXT("1 = hold Left Alt for a free mouse cursor (camera stops following the mouse). 0 = off."));
	static TAutoConsoleVariable<int32> CVarAltCursorToggle(TEXT("dl.UI.AltCursorToggle"), 0,
		TEXT("1 = a Left Alt tap toggles the free cursor instead of holding it."));
}

UWorld* UDLAltCursorSubsystem::GetTickableGameObjectWorld() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetWorld() : nullptr;
}

void UDLAltCursorSubsystem::Deinitialize()
{
	bActive = false;
	Super::Deinitialize();
}

void UDLAltCursorSubsystem::Tick(float /*DeltaTime*/)
{
	using namespace DLAltCursorPrivate;
	ULocalPlayer* LP = GetLocalPlayer();
	APlayerController* PC = LP ? LP->GetPlayerController(LP->GetWorld()) : nullptr;
	if (!PC || !PC->IsLocalController() || !FSlateApplication::IsInitialized())
	{
		return;
	}
	const UGameViewportClient* GVC = LP->ViewportClient;
	const bool bFocused = GVC && GVC->Viewport && GVC->Viewport->HasFocus();
	const bool bDown = CVarAltCursor.GetValueOnGameThread() != 0 && bFocused && FSlateApplication::Get().GetModifierKeys().IsLeftAltDown();

	if (CVarAltCursorToggle.GetValueOnGameThread() != 0)
	{
		if (bDown && !bWasDown) { bActive ? End(PC) : Begin(PC); }
	}
	else if (bDown && !bActive)
	{
		Begin(PC);
	}
	else if (!bDown && bActive)
	{
		End(PC);
	}
	bWasDown = bDown;
	// A window closed while Alt is held may have hidden the cursor again: Alt still wins.
	if (bActive && bFocused && !PC->ShouldShowMouseCursor())
	{
		PC->SetShowMouseCursor(true);
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
	// Lost focus (Alt+Tab): never leave the camera stuck.
	if (bActive && !bFocused) End(PC);
}

void UDLAltCursorSubsystem::Begin(APlayerController* PC)
{
	if (PC->ShouldShowMouseCursor())
	{
		return; // a menu or window already shows the cursor: nothing to do, nothing to undo later
	}
	bActive = true;
	PC->SetShowMouseCursor(true);
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	bTookLook = !PC->IsLookInputIgnored();
	if (bTookLook) PC->SetIgnoreLookInput(true);
	// Start at the screen centre (the hidden cursor may be parked anywhere).
	if (const ULocalPlayer* LP = GetLocalPlayer(); LP && LP->ViewportClient && LP->ViewportClient->Viewport)
	{
		const FIntPoint Size = LP->ViewportClient->Viewport->GetSizeXY();
		PC->SetMouseLocation(Size.X / 2, Size.Y / 2);
	}
}

void UDLAltCursorSubsystem::End(APlayerController* PC)
{
	if (!bActive) return;
	bActive = false;
	if (bTookLook) { PC->ResetIgnoreLookInput(); bTookLook = false; }
	// Something else (inventory, map, menu) may have taken the cursor while Alt was held: then it stays.
	const ULocalPlayer* LP = GetLocalPlayer();
	const UDLRoyalWindowSubsystem* RW = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
	if (PC->ShouldShowMouseCursor() && !PC->IsPaused() && !(RW && RW->HasOpenWindow()))
	{
		PC->SetShowMouseCursor(false);
		PC->SetInputMode(FInputModeGameOnly());
		PC->FlushPressedKeys();
	}
}
