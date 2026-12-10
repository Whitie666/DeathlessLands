// DeathlessLands - main_menu_modern (8 Dec 2026): modern, translucent Royal main menu with hover effects.
// Whitie 8 Dec: "make the game main menu ... more translucent and more modern, with hover effects too",
// "modern with retained royal ui look".
//
// Runtime only (no WBP rebuild, no new assets): WBP_MainMenu gets frosted-glass panels (background blur behind
// the plum fill, which is made see-through), a soft top sheen, a calmer backdrop with a vignette, panels that fade
// and rise in when the menu opens, and buttons that glow purple, grow slightly, widen their letter spacing and
// get a light shine sweep on hover or gamepad/keyboard focus (UI.Hover sound, UI.Click on press). The Slate pages
// opened from the main menu (Connect / Settings / Credits) get the same glass frame and hover scale.
// All colours are linear and <= 1 (same look in SDR and HDR). Blur scales with Post Process quality (off on Low).
//
// CVars (read when a menu opens, no rebuild):
//   dl.UI.MenuModern 1         0 = the old opaque look (everything below off)
//   dl.UI.MenuGlassOpacity 0.45 how much of the plum panel fill stays (1 = old opaque panels)
//   dl.UI.MenuGlassBlur 8      background blur strength behind panels (0 = no blur; auto 0 on Low post process)
//   dl.UI.MenuHoverSound 1     UI.Hover sound when a button lights up
#pragma once

#include "CoreMinimal.h"
#include "Layout/Margin.h"
#include "Rendering/SlateRenderTransform.h"
#include "Templates/SharedPointer.h"

class UUserWidget;
class UCommonButtonBase;
class SWidget;
class SImage;
struct FSlateBrush;

namespace DLMenuModern
{
	/** dl.UI.MenuModern != 0. */
	bool IsEnabled();

	/** Panel fill opacity (dl.UI.MenuGlassOpacity, 0.2..1). */
	float GlassOpacity();

	/** Blur strength for glass panels after the scalability rule (0 = none). */
	float GlassBlur();

	/**
	 * Modernises a WBP_MainMenu instance before it is added to the viewport (after DLFrontEndLibrary's
	 * WireRoyalMenu): glass panels, row spacing, entrance animation and hover effects on every WBP_RoyalButton.
	 */
	void ApplyToRoyalMenu(UUserWidget* Menu);

	/** Adds glow + shine + scale hover effects to one CommonUI button of Menu (also used for the language picker). */
	void AddHoverFx(UUserWidget* Menu, UCommonButtonBase* Button);

	/** Backdrop layers that keep text readable over the bright panorama: radial vignette + left-side shade. */
	const FSlateBrush* VignetteBrush();
	const FSlateBrush* LeftShadeBrush();

	/** Royal frame (halo, plum fill, purple ring, gold braces, side gems) as frosted glass: blur + see-through fill + sheen. */
	TSharedRef<SWidget> GlassFrame(const TSharedRef<SWidget>& Content, const FMargin& Padding);

	/** Smooth hover scale for a Slate button: returns the render transform for the button's hover state. */
	TOptional<FSlateRenderTransform> HoverTransform(const TWeakPtr<SWidget>& Button, const TSharedRef<float>& State, float MaxScale = 1.03f);
}
