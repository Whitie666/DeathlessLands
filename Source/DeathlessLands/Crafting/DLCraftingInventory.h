// DeathlessLands - bridge between the crafting code and the (separate) inventory.
// Implement on whatever owns the hero's bags: the hero Character, its PlayerState or an inventory component's owner
// (the same object that implements IDLGraveInventory is a good fit). Server-side calls only.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Loot/DLLootTypes.h"
#include "DLCraftingInventory.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UDLCraftingInventory : public UInterface
{
	GENERATED_BODY()
};

class DEATHLESSLANDS_API IDLCraftingInventory
{
	GENERATED_BODY()

public:
	// ---- hero
	virtual int32 GetHeroLevel() const = 0;
	/** True while the hero has State.InCombat (socket changes are blocked then). */
	virtual bool IsInCombat() const = 0;

	// ---- gold (int64: no level cap, prices keep growing)
	virtual int64 GetGold() const = 0;
	virtual bool SpendGold(int64 Amount) = 0;

	// ---- stacks: materials bag (no weight limit), stones (Level = stone level), defenses (Level = crafter level), scrolls, sigils
	/** Level -1 = any level. */
	virtual int32 CountStack(FName StackId, int32 Level = -1) const = 0;
	virtual bool RemoveStack(FName StackId, int32 Count, int32 Level = -1) = 0;
	virtual void AddStack(FName StackId, int32 Count, int32 Level = 0) = 0;

	// ---- gear (bag + equipped). Items are identified by FDLItemInstance::ItemId.
	virtual bool GetItem(const FGuid& ItemId, FDLItemInstance& OutItem) const = 0;
	/** Overwrite the stored copy (same ItemId). If it is equipped, the owner re-applies stats / abilities / gem links. */
	virtual bool UpdateItem(const FDLItemInstance& Item) = 0;
	virtual bool AddItem(const FDLItemInstance& Item) = 0;        // false = bag full (crafting refunds nothing, so check HasFreeItemSlot first)
	virtual bool RemoveItem(const FGuid& ItemId) = 0;
	virtual bool HasFreeItemSlot() const = 0;
	virtual bool IsEquipped(const FGuid& ItemId) const = 0;
	virtual void GetEquippedItemIds(TArray<FGuid>& OutIds) const = 0;

	// ---- gem pouch (loose gems; 100 slots in the loot doc)
	virtual int32 GetGemCount() const = 0;
	virtual bool GetGem(int32 Index, FDLSocketedGem& OutGem) const = 0;
	virtual bool AddGem(const FDLSocketedGem& Gem) = 0;           // false = pouch full
	virtual bool RemoveGemAt(int32 Index) = 0;
	virtual int32 GetFreeGemSlots() const = 0;
};
