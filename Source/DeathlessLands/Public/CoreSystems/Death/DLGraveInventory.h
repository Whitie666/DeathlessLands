// Bridge between the death/grave code and the (separate) inventory system.
// Implement on whatever owns the hero's inventory: the hero Character, its PlayerState, or an inventory component's owner.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "StructUtils/InstancedStruct.h"
#include "DLGraveInventory.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UDLGraveInventory : public UInterface
{
	GENERATED_BODY()
};

/**
 * Items travel as FInstancedStruct so this code does not depend on the item struct.
 * Wrap your item instance (e.g. FDLItemInstance with base id, rarity, rolled stats, enchants, gems) with
 * FInstancedStruct::Make(Item) and unwrap with Item.GetPtr<FDLItemInstance>().
 */
class DEATHLESSLANDS_API IDLGraveInventory
{
	GENERATED_BODY()

public:
	/** Server. Remove EVERYTHING the hero carries and wears (gear, bags, gems, materials, mount items) and return it. Nothing carries over. */
	virtual void TakeAllItemsForGrave(TArray<FInstancedStruct>& OutItems, int64& OutGold) = 0;

	/** Server. Try to add one grave item. Return false if it does not fit (it stays in the grave). */
	virtual bool GiveItemFromGrave(const FInstancedStruct& Item) = 0;

	/** Server. Add gold looted from a grave. */
	virtual void GiveGoldFromGrave(int64 Gold) = 0;

	/** Server. Items that can never break (quest items, Reset Scrolls?) return false. Default: everything can break. */
	virtual bool CanBreakOnDeath(const FInstancedStruct& Item) const { return true; }
};
