// far_views (8 Dec 2026): main menu panorama. A slow, looping flyover of the world (pre-rendered in Unreal with
// Tools/menu_panorama, encoded to H.264) plays behind the menu instead of the painted backdrop.
// Clip choice: Content/Movies/MenuPanorama_<Season>.mp4 for the real-calendar season (Spring = week of 30 Nov 2026),
// else Content/Movies/MenuPanorama.mp4, else nothing (the painted T_MainMenu_Backdrop stays, as before).
// No live world in the menu: no streaming, no extra memory beyond one video decoder, works the same on every tier.
#pragma once

#include "CoreMinimal.h"

struct FSlateBrush;

struct DEATHLESSLANDS_API FDLMenuPanorama
{
	/** Call every frame from the menu backdrop. bWanted = the backdrop is visible.
	 *  Returns the video brush once frames are coming, else nullptr (show the painted art).
	 *  The player pauses while bWanted is false and is closed (decoder freed) 2 s after the last call. */
	static const FSlateBrush* Tick(bool bWanted);

	/** Which clip would play now (empty = none installed). */
	static FString ResolveClip();
};
