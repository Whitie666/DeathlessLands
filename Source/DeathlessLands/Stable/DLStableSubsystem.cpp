#include "Stable/DLStableSubsystem.h"
#include "Input/DLKeybindSubsystem.h"

#include "Stable/DLStableSettings.h"
#include "Stable/DLStableWidgets.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "UI/Royal/DLRoyalWidgets.h"

namespace DLStableSubPrivate
{
	const TCHAR* IniSection = TEXT("/Script/DeathlessLands.DLStablePlayer");

	TAutoConsoleVariable<int32> CVarDLStable(TEXT("dl.Stable"), 1,
		TEXT("Stable window + pet frame (mounts_pets pack). 0 = off (H still rides, the bag still equips)."), ECVF_Default);

	UClass* LoadWidgetClass(const TSoftClassPtr<UUserWidget>& Soft, UClass* Native)
	{
		UClass* C = Soft.IsNull() ? nullptr : Soft.LoadSynchronous();
		// A layout that was not built yet falls back to the bare C++ class (works, unstyled), never to nothing.
		return (C && C->IsChildOf(Native)) ? C : Native;
	}
}

void UDLStableSubsystem::Deinitialize()
{
	if (StableWindow) StableWindow->RemoveFromParent();
	if (PetFrame) PetFrame->RemoveFromParent();
	StableWindow = nullptr;
	PetFrame = nullptr;
	Super::Deinitialize();
}

TStatId UDLStableSubsystem::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLStableSubsystem, STATGROUP_Tickables); }

UWorld* UDLStableSubsystem::GetTickableGameObjectWorld() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetWorld() : nullptr;
}

bool UDLStableSubsystem::IsTickable() const
{
	return !HasAnyFlags(RF_ClassDefaultObject) && GetLocalPlayer() != nullptr && DLStableSubPrivate::CVarDLStable.GetValueOnGameThread() != 0;
}

APlayerController* UDLStableSubsystem::GetPC() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	UWorld* World = LP ? LP->GetWorld() : nullptr;
	return (LP && World) ? LP->GetPlayerController(World) : nullptr;
}

void UDLStableSubsystem::Tick(float DeltaTime)
{
	APlayerController* PC = GetPC();
	if (!PC || !PC->IsLocalController() || !PC->PlayerState) return;
	if (BoundPC.Get() != PC)
	{
		// travel: the old widgets belong to the old world
		if (StableWindow) StableWindow->RemoveFromParent();
		if (PetFrame) PetFrame->RemoveFromParent();
		StableWindow = nullptr;
		PetFrame = nullptr;
		BoundPC = PC;
	}
	EnsurePetFrame();

	const UDLStableSettings* S = UDLStableSettings::Get();
	// The rebindable keybind row wins (Settings > Keybinds > Interface > Stable); the settings key is the fallback.
	FKey Key;
	bool bNeedsShift = false;
	if (const UDLKeybindSubsystem* Keys = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UDLKeybindSubsystem>() : nullptr)
	{
		Key = S->StableMappingName.IsNone() ? FKey() : Keys->GetKey(S->StableMappingName, 0);
	}
	if (!Key.IsValid())
	{
		Key = S->StableKey;
		bNeedsShift = S->bStableKeyNeedsShift;
	}
	if (Key.IsValid() && PC->WasInputKeyJustPressed(Key))
	{
		const bool bShift = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
		if (!bNeedsShift || bShift) ToggleStable();
	}
	// Escape (Royal CloseTop) hides the window without telling us: stop the 3D preview then.
	const bool bOpen = IsStableOpen();
	if (bWasOpen && !bOpen)
	{
		if (UDLRoyalStableWindow* W = Cast<UDLRoyalStableWindow>(StableWindow)) W->OnShown(false);
	}
	bWasOpen = bOpen;
}

bool UDLStableSubsystem::IsStableOpen() const
{
	return StableWindow && StableWindow->IsInViewport() && StableWindow->GetVisibility() != ESlateVisibility::Collapsed && StableWindow->GetVisibility() != ESlateVisibility::Hidden;
}

void UDLStableSubsystem::ToggleStable()
{
	SetStableOpen(!IsStableOpen());
}

void UDLStableSubsystem::SetStableOpen(bool bOpen)
{
	APlayerController* PC = GetPC();
	if (!PC) return;
	if (!StableWindow && bOpen)
	{
		UClass* C = DLStableSubPrivate::LoadWidgetClass(UDLStableSettings::Get()->StableWindowClass, UDLRoyalStableWindow::StaticClass());
		StableWindow = CreateWidget<UUserWidget>(PC, C);
		if (!StableWindow) return;
		StableWindow->AddToPlayerScreen(13);
		StableWindow->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (!StableWindow) return;
	const ULocalPlayer* LP = GetLocalPlayer();
	UDLRoyalWindowSubsystem* Royal = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
	if (Royal && Royal->IsRoyalUIActive())
	{
		Royal->ShowExternal(StableWindow, bOpen);   // one window stack: Escape, cursor and sounds like the bag
	}
	else
	{
		StableWindow->SetVisibility(bOpen ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		PC->SetShowMouseCursor(bOpen);
		if (bOpen) { FInputModeGameAndUI Mode; Mode.SetHideCursorDuringCapture(false); PC->SetInputMode(Mode); }
		else PC->SetInputMode(FInputModeGameOnly());
	}
	if (UDLRoyalStableWindow* W = Cast<UDLRoyalStableWindow>(StableWindow)) W->OnShown(bOpen);
	bWasOpen = bOpen;
}

void UDLStableSubsystem::EnsurePetFrame()
{
	if (!PetFrame)
	{
		APlayerController* PC = GetPC();
		if (!PC) return;
		UClass* C = DLStableSubPrivate::LoadWidgetClass(UDLStableSettings::Get()->PetFrameClass, UDLRoyalPetFrame::StaticClass());
		PetFrame = CreateWidget<UUserWidget>(PC, C);
		if (!PetFrame) return;
		PetFrame->AddToPlayerScreen(5);   // under the windows, over the world
		if (PetFramePos.X < 0.f)
		{
			PetFramePos = UDLStableSettings::Get()->PetFrameDefaultPos;
			FString Saved;
			if (GConfig && GConfig->GetString(DLStableSubPrivate::IniSection, TEXT("PetFramePos"), Saved, GGameUserSettingsIni))
			{
				FVector2D Parsed;
				if (Parsed.InitFromString(Saved)) PetFramePos = Parsed;
			}
		}
		ApplyPetFramePos();
		UpdatePetFrameVisibility();
	}
}

void UDLStableSubsystem::ApplyPetFramePos()
{
	if (!PetFrame) return;
	PetFrame->SetAlignmentInViewport(FVector2D(0.f, 0.f));
	PetFrame->SetPositionInViewport(PetFramePos, false);   // viewport units (DPI scaled), like the HUD layout
}

void UDLStableSubsystem::UpdatePetFrameVisibility()
{
	UDLRoyalPetFrame* F = Cast<UDLRoyalPetFrame>(PetFrame);
	if (!F) return;
	F->Refresh();
	const bool bShow = F->HasMount() || !UDLStableSettings::Get()->bHidePetFrameWithoutMount;
	F->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}

void UDLStableSubsystem::MovePetFrameTo(const FVector2D& ScreenPos, const FVector2D& GrabOffset)
{
	APlayerController* PC = GetPC();
	if (!PC || !PetFrame) return;
	// absolute screen -> viewport units
	float MouseX = 0.f, MouseY = 0.f;
	if (!PC->GetMousePosition(MouseX, MouseY)) return;
	const float Scale = FMath::Max(0.1f, UWidgetLayoutLibrary::GetViewportScale(PC));
	PetFramePos = FVector2D(MouseX, MouseY) / Scale - GrabOffset;
	PetFramePos.X = FMath::Max(0.f, PetFramePos.X);
	PetFramePos.Y = FMath::Max(0.f, PetFramePos.Y);
	ApplyPetFramePos();
}

void UDLStableSubsystem::SavePetFramePos()
{
	if (!GConfig) return;
	GConfig->SetString(DLStableSubPrivate::IniSection, TEXT("PetFramePos"), *PetFramePos.ToString(), GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

static FAutoConsoleCommandWithWorldAndArgs GDLStableOpenCmd(
	TEXT("DL.Stable.Open"),
	TEXT("DL.Stable.Open [0|1] - toggles (or sets) the stable window for the first local player."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		UDLStableSubsystem* S = LP ? LP->GetSubsystem<UDLStableSubsystem>() : nullptr;
		if (!S) return;
		if (Args.Num() > 0) S->SetStableOpen(FCString::Atoi(*Args[0]) != 0);
		else S->ToggleStable();
	}));
