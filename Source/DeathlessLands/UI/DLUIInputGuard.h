// DeathlessLands - hud_edit_input: tells game input whether the mouse pointer is over UI.
// Clicks on windows (inventory, character, map, crafting ...) or HUD widgets must never start an attack.
#pragma once

#include "CoreMinimal.h"

class APlayerController;

namespace DLUIInputGuard
{
	/**
	 * True while the mouse cursor is shown and the topmost hit-testable widget under it is anything other than the
	 * bare game viewport (a window, a HUD button, the edit panel ...). Always false with the cursor hidden (normal
	 * combat), so mouse-look fighting is untouched. CVar dl.UI.ClickGuard 0 turns the check off.
	 */
	DEATHLESSLANDS_API bool IsPointerOverUI(const APlayerController* PC);
}
