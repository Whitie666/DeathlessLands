// DeathlessLands - hud_edit_input: see DLUIInputGuard.h.
#include "UI/DLUIInputGuard.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Widgets/SWindow.h"
#include "HAL/IConsoleManager.h"

namespace DLUIInputGuardPrivate
{
	static TAutoConsoleVariable<int32> CVarClickGuard(
		TEXT("dl.UI.ClickGuard"), 1,
		TEXT("1 = mouse clicks over UI (windows, HUD buttons) never start attacks. 0 = off."),
		ECVF_Default);

	static const FName ViewportType(TEXT("SViewport"));
}

bool DLUIInputGuard::IsPointerOverUI(const APlayerController* PC)
{
	if (!PC || !PC->IsLocalController() || !PC->ShouldShowMouseCursor())
	{
		return false;
	}
	if (DLUIInputGuardPrivate::CVarClickGuard.GetValueOnGameThread() == 0 || !FSlateApplication::IsInitialized())
	{
		return false;
	}
	FSlateApplication& App = FSlateApplication::Get();
	const ULocalPlayer* LP = PC->GetLocalPlayer();
	const int32 UserIndex = LP ? LP->GetControllerId() : INDEX_NONE;
	const TArray<TSharedRef<SWindow>> Windows = App.GetInteractiveTopLevelWindows();
	const FWidgetPath Path = App.LocateWindowUnderMouse(App.GetCursorPos(), Windows, /*bIgnoreEnabledStatus*/ false, UserIndex);
	if (!Path.IsValid() || Path.Widgets.Num() == 0)
	{
		return false;   // outside every window: let the game decide
	}
	const TSharedRef<SWidget> Leaf = Path.Widgets.Last().Widget;
	return Leaf->GetType() != DLUIInputGuardPrivate::ViewportType;
}
