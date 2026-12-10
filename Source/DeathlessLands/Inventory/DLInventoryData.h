// DeathlessLands - small read-only lookups into the inventory, loot and vendor tables (client + server).
#pragma once

#include "CoreMinimal.h"
#include "Inventory/DLInventoryTypes.h"

class UDataTable;

namespace DLInvData
{
	/** DT_InventoryGlobals row value, else DT_LootGlobals, else Default. */
	DEATHLESSLANDS_API float Global(FName Name, float Default);

	DEATHLESSLANDS_API const FDLConsumableRow* FindConsumable(FName StackId);
	DEATHLESSLANDS_API const FDLArmorSetBonusRow* FindSetBonus(FName SetId, EDLRarity Quality);
	DEATHLESSLANDS_API const FDLRarityRow* FindRarity(EDLRarity Rarity);
	DEATHLESSLANDS_API const FDLVendorRow* FindVendor(FName VendorId);
	DEATHLESSLANDS_API const FDLVendorStockRow* FindStock(FName StockRow);
	/** Every row name in skills/DT_RelicSpells. */
	DEATHLESSLANDS_API const TArray<FName>& RelicRows();

	/** Vendor sell price for Count of this entry. Gear: Rarity.SellGoldBase x (1 + ilvl x 0.1) x (1 + enchant x 0.1) + gems. */
	DEATHLESSLANDS_API int64 GetSellPrice(const FDLInventoryEntry& Entry, int32 Count);
}
