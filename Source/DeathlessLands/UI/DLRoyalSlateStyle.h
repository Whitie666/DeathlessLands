// DeathlessLands - Royal look for the Slate menus (pause menu, settings, connect, credits, creator page).
// Fix pack royal_ui_wire (6 Dec 2026); fonts: fix pack game_font (8 Dec 2026). Same palette as the Royal UI kit v2 WBPs (ui/royal-style): deep plum fill,
// purple ring, gold text/highlights, rounded corners, a soft purple halo so the panel edges fade out, and gold corner
// braces (T_UI_Brace_Frame_Slate 9-slice) when that texture is in the project. All colours are LINEAR and <= 1 (HDR-safe UI).
#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateTypes.h"
#include "Fonts/SlateFontInfo.h"

class SWidget;

namespace DLRoyalSlate
{
	// Linear colours (sRGB hex in the comment).
	inline FLinearColor Gold()       { return FLinearColor(0.807f, 0.571f, 0.195f, 1.f); }  // #E8C579 (button label in WBP_RoyalButton)
	inline FLinearColor GoldBright() { return FLinearColor(0.95f, 0.72f, 0.28f, 1.f); }     // hover / titles
	inline FLinearColor Parchment()  { return FLinearColor(0.86f, 0.80f, 0.66f, 1.f); }
	inline FLinearColor Dim()        { return FLinearColor(0.40f, 0.34f, 0.47f, 1.f); }     // lavender grey
	inline FLinearColor Purple()     { return FLinearColor(0.254f, 0.107f, 0.672f, 1.f); }  // #8A5CD6 ring
	inline FLinearColor PurpleDim()  { return FLinearColor(0.118f, 0.050f, 0.300f, 1.f); }  // #5F3E95 idle ring
	inline FLinearColor Plum()       { return FLinearColor(0.010f, 0.005f, 0.018f, 1.f); }  // #1A0F24 fill
	inline FLinearColor Scrim()      { return FLinearColor(0.006f, 0.002f, 0.012f, 1.f); }  // screen dim (alpha set by caller)

	/** Pill button (radius 22): plum fill, purple ring; gold ring on hover/press. */
	const FButtonStyle& Button();
	/** Smaller rounded button for tabs, arrows and key rows (radius 12). */
	const FButtonStyle& SmallButton();
	/** Window panel: rounded 22, plum fill, purple ring. */
	const FSlateBrush* Panel();
	/** Outer halo rings (drawn behind Panel) so the edge fades out softly. 0 = outer, 1 = inner. */
	const FSlateBrush* Halo(int32 Ring);
	/** Rounded text box style. */
	const FEditableTextBoxStyle& TextBox();
	/** Plain white brush for tinted lines and scrims. */
	const FSlateBrush* White();
	/** Gold corner brace image (top-left orientation), or nullptr when the texture is not in the project. */
	const FSlateBrush* BraceCorner();

	/** Deathless Royal (game_font pack, /Game/UI/Fonts/Deathless/F_DeathlessRoyal): the blade-cut "Title" face from
	 *  size 26 up, the uncut "Regular" (Royal Small) below. Falls back to F_Cinzel, then the engine Bold font. */
	FSlateFontInfo TitleFont(int32 Size, int32 LetterSpacing = 0);
	/** Body font: Deathless Text (/Game/UI/Fonts/Deathless/F_DeathlessText), else the engine Roboto. */
	FSlateFontInfo BodyFont(int32 Size, bool bBold = true, int32 LetterSpacing = 0);
	/** Drop-in for FCoreStyle::GetDefaultFontStyle (same arguments): the same typeface name in Deathless Text
	 *  (Regular, Italic, Medium, Bold, BoldItalic, Light, BoldCondensed, Black ... are all mapped in the asset).
	 *  "Mono" and a missing asset use the engine font. dl.UI.GameFont 0 = engine/Cinzel fonts for newly built text. */
	FSlateFontInfo DefaultFontStyle(const FName InTypefaceFontName, const float InSize, const FFontOutlineSettings& InOutlineSettings = FFontOutlineSettings());

	/** Wraps Content in halo + panel + four gold corner braces. Padding is the inner padding of the panel. */
	TSharedRef<SWidget> Frame(const TSharedRef<SWidget>& Content, const FMargin& Padding);
}
