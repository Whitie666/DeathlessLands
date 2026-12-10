// DeathlessLands - quest_markers_autostart (7 Dec 2026): the animated quest marker icons of UMG spec §7a, drawn on the
// HUD canvas in code (no texture or widget asset needed). One shape per quest type, so colour-blind players can tell
// them apart too:
//   Campaign (yellow) gold diamond + turning dashed ring     Side (green) shield
//   Town board (blue) notice board with pins                 Red Omen (red) flame, flickers, orange back-flame
//   Second Breath (black) hourglass with silver rim, smoke   World event (orange) hexagon
// Glyph inside: ! available, ? (type colour) ready to turn in, grey ? in progress, dim + lock + "Lv N" too low.
// All markers bob (9 px, 1.6 s) and pulse their glow. Used by UDLQuestControlsComponent (NPC heads, enemy kill markers,
// the "quest started" banner).
#pragma once

#include "CoreMinimal.h"
#include "Quests/DLQuestSystemTypes.h"

class UCanvas;
class UFont;

namespace DLQuestMarkerDraw
{
	enum class EShape : uint8 { Diamond, Shield, Board, Flame, Hourglass, Hexagon };

	struct FMarkerStyle
	{
		EQuestMarker Type = EQuestMarker::Green;
		EDLMarkerGlyph Glyph = EDLMarkerGlyph::Available;
		bool bWorldEvent = false;        // orange hexagon (Breach, timed events)
		int32 LockedLevel = 0;           // Locked: "Lv N" under the icon
		FString GlyphOverride;           // e.g. "x" for kill targets; empty = from Glyph
		float Alpha = 1.f;               // distance / occlusion fade
		bool bAnimate = true;            // false = "Reduce UI motion" (glow stays, nothing moves)
	};

	EShape ShapeFor(EQuestMarker Type, bool bWorldEvent = false);
	FLinearColor BaseColour(EQuestMarker Type, bool bWorldEvent = false);

	/** Draws one marker centred at Center (screen px). Size = icon height in px. Time = world seconds (animation).
	 *  Returns the bottom of the drawing (for a name line under it). */
	float DrawMarker(UCanvas* Canvas, const FVector2D& Center, float Size, const FMarkerStyle& Style, float Time);

	/** Filled polygon (fan from Center) with a vertex colour gradient from Inner (centre) to Outer (rim). */
	void FillPolygon(UCanvas* Canvas, const FVector2D& Center, const TArray<FVector2D>& Rim, const FLinearColor& Inner, const FLinearColor& Outer);
	/** Closed outline. */
	void StrokePolygon(UCanvas* Canvas, const TArray<FVector2D>& Rim, const FLinearColor& Colour, float Thickness);
	/** Unit outline of a shape (radius ~1, y down), transformed to Center / Size (half height). */
	TArray<FVector2D> ShapePoints(EShape Shape, const FVector2D& Center, float HalfSize, float FlickerX = 1.f);
	TArray<FVector2D> CirclePoints(const FVector2D& Center, float Radius, int32 Segments = 20);
}
