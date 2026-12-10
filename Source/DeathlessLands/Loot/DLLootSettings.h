// DeathlessLands - where the loot tables live. Project Settings > Game > DeathlessLands Loot.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLLootSettings.generated.h"

class UDataTable;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Loot"))
class DEATHLESSLANDS_API UDLLootSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLLootGlobalRow"))
	TSoftObjectPtr<UDataTable> LootGlobals;      // DT_LootGlobals

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLRarityRow"))
	TSoftObjectPtr<UDataTable> Rarity;           // DT_Rarity

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLItemStatRow"))
	TSoftObjectPtr<UDataTable> ItemStats;        // DT_ItemStats

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLItemBaseRow"))
	TSoftObjectPtr<UDataTable> ItemBases;        // DT_ItemBases

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLLootSourceRow"))
	TSoftObjectPtr<UDataTable> LootSources;      // DT_LootSources

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLRegionLootRow"))
	TSoftObjectPtr<UDataTable> RegionLoot;       // DT_RegionLoot

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLMobFamilyLootRow"))
	TSoftObjectPtr<UDataTable> MobFamilyLoot;    // DT_MobFamilyLoot

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLMaterialRow"))
	TSoftObjectPtr<UDataTable> Materials;        // DT_Materials_All

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLLegendarySpellRow"))
	TSoftObjectPtr<UDataTable> LegendarySpells;  // DT_LegendarySpells

	// skills/DT_Skills.csv (any row struct with FString/FName columns "Category", "Weapon", "Pool"). Read by reflection.
	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> Skills;

	// world/datatables/DT_NamedItems.csv: the named monsters' unique items (FNamedItemsRow, or any row struct with the
	// columns Rarity and SlotOrType or Slot, ItemLevel optional). Read by column name, like Skills.
	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TSoftObjectPtr<UDataTable> NamedItems;

	// loot_verify (8 Dec): the starting area and the regions keep their named monsters' items in their own tables
	// (/Game/Data/StartingArea/DT_SA_NamedItems, /Game/Data/Regions/All/DT_All_NamedItems ...). Searched after NamedItems,
	// first table with the row wins. Same columns (Rarity, SlotOrType or Slot, ItemLevel optional).
	UPROPERTY(Config, EditAnywhere, Category = "Tables")
	TArray<TSoftObjectPtr<UDataTable>> ExtraNamedItemTables;

	// loot_verify: a named monster whose spawn data has an item but no drop chance (0) uses this chance per kill.
	UPROPERTY(Config, EditAnywhere, Category = "Named", meta = (ClampMin = "0", ClampMax = "1"))
	float DefaultNamedItemDropChance = 0.2f;

	// loot_verify: named item Slot / SlotOrType words that are not a DT_ItemBases WeaponType or Slot ("Maul (2h)" ->
	// "Greathammer"). Text in brackets is dropped first ("Dagger (1h)" -> "Dagger"). No match = a random base (as before).
	UPROPERTY(Config, EditAnywhere, Category = "Named")
	TMap<FString, FString> NamedSlotAliases = {
		{ TEXT("Maul"), TEXT("Greathammer") }, { TEXT("Spear"), TEXT("Shortspear") }, { TEXT("Fan"), TEXT("Chakram") },
		{ TEXT("War Fan"), TEXT("Chakram") }, { TEXT("ThrowingKnives"), TEXT("Dagger") }, { TEXT("Orb"), TEXT("Wand") },
		{ TEXT("Offhand"), TEXT("Shield") }, { TEXT("Amulet"), TEXT("Coat") }, { TEXT("Charm"), TEXT("Coat") },
		{ TEXT("Belt"), TEXT("Legs") }, { TEXT("Gloves"), TEXT("Hands") }, { TEXT("Helm"), TEXT("Helmet") },
		{ TEXT("Head"), TEXT("Helmet") }, { TEXT("Feet"), TEXT("Boots") }, { TEXT("Cloak"), TEXT("Coat") },
		{ TEXT("Shoulder"), TEXT("Shoulders") }, { TEXT("Bow"), TEXT("Shortbow") }, { TEXT("Staff"), TEXT("Battlestaff") } };

	// loot_verify: the loot feed (right side of the screen: "+152 gold", "Ashmane's Fang"). Console dl.Loot.Feed 0/1.
	UPROPERTY(Config, EditAnywhere, Category = "Feed")
	bool bLootFeed = true;
	// Seconds a feed line stays (it fades out over the last second).
	UPROPERTY(Config, EditAnywhere, Category = "Feed", meta = (ClampMin = "1"))
	float LootFeedSeconds = 5.f;
	// Most lines at once (oldest go first).
	UPROPERTY(Config, EditAnywhere, Category = "Feed", meta = (ClampMin = "1", ClampMax = "16"))
	int32 LootFeedMaxLines = 7;
	// Gap from the right screen edge (X) and downwards from the screen centre (Y), in HUD units.
	UPROPERTY(Config, EditAnywhere, Category = "Feed")
	FVector2D LootFeedOffset = FVector2D(28.f, 90.f);
	// Rare and better also get a gold line in the chat box (Common / Magic only in the feed).
	UPROPERTY(Config, EditAnywhere, Category = "Feed")
	bool bLootChatLines = true;

	// Armor set ids the roller can tag on Rare+ armor (fill from icons/.../armor_sets.csv). Empty = no set pieces.
	UPROPERTY(Config, EditAnywhere, Category = "Sets")
	TArray<FName> ArmorSetIds;

	// Named weapon themes (DT_Skills Category=Named, Weapon=<Theme>).
	UPROPERTY(Config, EditAnywhere, Category = "Sets")
	TArray<FName> NamedThemes = { TEXT("Flameblade"), TEXT("FrostWarden"), TEXT("StormDuelist"), TEXT("Beastcaller") };
};
