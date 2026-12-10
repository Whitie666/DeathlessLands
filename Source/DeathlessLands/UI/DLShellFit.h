// DeathlessLands - fix pack card_draft_royal (7 Dec 2026): keep Royal UI "shell" WBPs from covering the whole screen.
//
// The 41 "shell" layouts of the Royal UI kit v2 (ui/royal-style/layouts, "kind": "shell") have an Overlay root named
// DL_Root with the fill image as a direct child and no SizeBox. Added to the viewport they stretch over the full screen
// (the purple screen Whitie saw with WBP_DiscoveryToast). Hand-made layouts wrap their panel in a sized SizeBox.
// FitIfShell gives such a widget a fixed size and place in the viewport; a real (hand-made) layout is left alone.
// Console: dl.UI.ShellFit 0 turns it off.
#pragma once

#include "CoreMinimal.h"

class UUserWidget;

namespace DLShellFit
{
	/** True for a Royal kit shell: root panel named DL_Root with no SizeBox child. */
	DEATHLESSLANDS_API bool IsRoyalShell(const UUserWidget* Widget);

	/**
	 * If Widget is a Royal shell (and dl.UI.ShellFit is on), size and place it in the viewport.
	 * Size in Slate units (1080p layout units, DPI scaled by the engine), Anchor = point of the viewport (0..1),
	 * Alignment = pivot of the widget (0..1). Call after the widget was added to the viewport / player screen.
	 * Returns true when it was fitted.
	 */
	DEATHLESSLANDS_API bool FitIfShell(UUserWidget* Widget, const FVector2D& Size, const FVector2D& Anchor, const FVector2D& Alignment);
}
