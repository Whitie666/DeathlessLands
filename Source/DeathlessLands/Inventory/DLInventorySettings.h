// DeathlessLands - inventory, trading, vendor and loot distribution settings.
// Project Settings > Game > DeathlessLands Inventory. Saved to Config/DefaultGame.ini as [/Script/DeathlessLands.DLInventorySettings].
// Numbers that designers tune often also live in DT_InventoryGlobals (row names below); the table wins when it is set.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Loot/DLLootTypes.h"
#include "DLInventorySettings.generated.h"

class UDataTable;
class ADLLootDropActor;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Inventory"))
class DEATHLESSLANDS_API UDLInventorySettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	static const UDLInventorySettings* Get() { return GetDefault<UDLInventorySettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---------------------------------------------------------------- tables
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLLootGlobalRow"))
	TSoftObjectPtr<UDataTable> InventoryGlobals;   // DT_InventoryGlobals

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLVendorRow"))
	TSoftObjectPtr<UDataTable> Vendors;            // DT_Vendors

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLVendorStockRow"))
	TSoftObjectPtr<UDataTable> VendorStock;        // DT_VendorStock

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLConsumableRow"))
	TSoftObjectPtr<UDataTable> Consumables;        // DT_Consumables

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLArmorSetBonusRow"))
	TSoftObjectPtr<UDataTable> ArmorSetBonuses;    // DT_ArmorSetBonuses

	/** loot-gear DT_SpecialDrops (sell prices of scrolls, crystals, sigils, stones). */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLSpecialDropRow"))
	TSoftObjectPtr<UDataTable> SpecialDrops;

	/** skills/DT_RelicSpells.csv, for relic names and picking a random relic on a bRelicSpell drop. Read by row name only. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> RelicSpells;

	// ---------------------------------------------------------------- bags (loot doc: big inventories)
	UPROPERTY(Config, EditAnywhere, Category = "Bags") int32 GearSlots = 200;
	UPROPERTY(Config, EditAnywhere, Category = "Bags") int32 GemSlots = 100;
	UPROPERTY(Config, EditAnywhere, Category = "Bags") int32 StableSlots = 10;
	/** 0 = unlimited different stacks in the Materials bag. */
	UPROPERTY(Config, EditAnywhere, Category = "Bags") int32 MaterialStackTypesMax = 0;
	/** Split (Server_Split) refuses once one material (same id + level) already has this many separate stacks. 0 = no cap. */
	UPROPERTY(Config, EditAnywhere, Category = "Bags") int32 MaxSplitStacksPerMaterial = 16;
	/** Max per stack. Large on purpose (no weight, no stack hassle). */
	UPROPERTY(Config, EditAnywhere, Category = "Bags") int32 MaxStackCount = 999999;

	// ---------------------------------------------------------------- ground loot
	UPROPERTY(Config, EditAnywhere, Category = "Ground Loot") TSoftClassPtr<ADLLootDropActor> LootDropClass;
	/** Seconds a ground item is reserved for its owner(s) before anyone in range may take it. */
	UPROPERTY(Config, EditAnywhere, Category = "Ground Loot") float OwnerLockSeconds = 60.f;
	/** Seconds before an untouched ground item vanishes. */
	UPROPERTY(Config, EditAnywhere, Category = "Ground Loot") float DespawnSeconds = 300.f;
	/** Pickup range (cm). */
	UPROPERTY(Config, EditAnywhere, Category = "Ground Loot") float PickupRange = 400.f;
	/** Dropping Epic or better asks "Are you sure?" on the client. */
	UPROPERTY(Config, EditAnywhere, Category = "Ground Loot") EDLRarity ConfirmDropFromRarity = EDLRarity::Epic;
	/** Scatter radius (cm) when a kill drops several items. */
	UPROPERTY(Config, EditAnywhere, Category = "Ground Loot") float ScatterRadius = 180.f;

	// ---------------------------------------------------------------- group loot (also DT_LootGlobals: NeedGreedSeconds, GroupShareRadius_m)
	/** Gear of this rarity and better starts a Need / Greed / Pass roll in group play (owner decision 3: Rare and above).
	 *  Gear below it goes straight into a bag: round-robin among the eligible group members, or into the solo player's bag.
	 *  Also the roll threshold for mounts and relics. Replaces the DT_LootGlobals row NeedGreedMinRarity (no longer read). */
	UPROPERTY(Config, EditAnywhere, Category = "Group Loot") EDLRarity NeedGreedMinRarity = EDLRarity::Rare;
	/** Stacks (materials, stones, scrolls) in group play: true = round-robin to one nearby member per stack, false = everyone gets a copy. */
	UPROPERTY(Config, EditAnywhere, Category = "Group Loot") bool bRoundRobinStacks = true;
	/** Alliance members (not just the party) share drops and rolls. */
	UPROPERTY(Config, EditAnywhere, Category = "Group Loot") bool bAllianceSharesLoot = true;

	// ---------------------------------------------------------------- trading (loot doc: everything tradable, no auction house)
	/** Strangers must be this close (cm). Party and alliance members can trade from anywhere on the server (Whitie: trading works across the alliance). */
	UPROPERTY(Config, EditAnywhere, Category = "Trading") float TradeRangeStrangers = 1000.f;
	/** Seconds after the last change before Confirm is allowed (anti-scam). */
	UPROPERTY(Config, EditAnywhere, Category = "Trading") float TradeConfirmDelay = 3.f;
	UPROPERTY(Config, EditAnywhere, Category = "Trading") float TradeRequestTimeout = 30.f;
	UPROPERTY(Config, EditAnywhere, Category = "Trading") int32 TradeMaxLines = 24;
	UPROPERTY(Config, EditAnywhere, Category = "Trading") bool bTradeBlockedInCombat = true;

	// ---------------------------------------------------------------- vendors
	UPROPERTY(Config, EditAnywhere, Category = "Vendors") float VendorRange = 600.f;
	UPROPERTY(Config, EditAnywhere, Category = "Vendors") int32 BuybackSlots = 12;
	/** Gear sell price = Rarity.SellGoldBase x (1 + ilvl x this) x (1 + enchant x EnchantSellPerLevel). */
	UPROPERTY(Config, EditAnywhere, Category = "Vendors") float SellPerItemLevel = 0.1f;
	UPROPERTY(Config, EditAnywhere, Category = "Vendors") float EnchantSellPerLevel = 0.1f;

	// ---------------------------------------------------------------- equipment
	/** Gear changes (equip/unequip) are blocked in combat. Weapons too, so no mid-fight spell swapping. */
	UPROPERTY(Config, EditAnywhere, Category = "Equipment") bool bEquipBlockedInCombat = true;
	/** Weapon and set spell inputs (abilities pack): Z X C V G. */
	UPROPERTY(Config, EditAnywhere, Category = "Equipment") TArray<int32> WeaponSpellInputs = { 21, 22, 23, 24 };
	UPROPERTY(Config, EditAnywhere, Category = "Equipment") int32 SetSpellInput = 25;
	UPROPERTY(Config, EditAnywhere, Category = "Equipment") int32 PiecesPerSet = 7;
};
