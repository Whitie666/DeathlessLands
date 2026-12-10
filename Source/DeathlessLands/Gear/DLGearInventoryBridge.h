// Glue between the inventory pack and the gear visuals. This is the only gear file that includes inventory headers:
// leave it out and the rest still compiles.
#pragma once

#include "CoreMinimal.h"

class UDLGearVisualComponent;
class UDLInventoryComponent;

namespace DLGear
{
	/** Pushes the inventory's replicated EquipVisuals (armor slots only) to the pawn's gear component. */
	DEATHLESSLANDS_API void SyncFromInventory(UDLGearVisualComponent* Gear, const UDLInventoryComponent* Inventory);
}
