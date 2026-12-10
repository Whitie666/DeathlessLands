// DeathlessLands - where the crafting tables live. Project Settings > Game > DeathlessLands Crafting.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLCraftingSettings.generated.h"

class UDataTable;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Crafting"))
class DEATHLESSLANDS_API UDLCraftingSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLLootGlobalRow"))
	TSoftObjectPtr<UDataTable> CraftingGlobals;  // DT_CraftingGlobals

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLForgeRecipeRow"))
	TSoftObjectPtr<UDataTable> ForgeRecipes;     // DT_ForgeRecipes

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLCraftActionRow"))
	TSoftObjectPtr<UDataTable> CraftActions;     // DT_CraftActions

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLSalvageYieldRow"))
	TSoftObjectPtr<UDataTable> SalvageYield;     // DT_SalvageYield

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLEnchantStoneRow"))
	TSoftObjectPtr<UDataTable> EnchantStones;    // DT_EnchantStones

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLTownDefenseRow"))
	TSoftObjectPtr<UDataTable> TownDefenses;     // DT_TownDefenses

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLDefenseQualityRow"))
	TSoftObjectPtr<UDataTable> DefenseQuality;   // DT_DefenseQuality

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLSupportGemRow"))
	TSoftObjectPtr<UDataTable> SupportGems;      // DT_SupportGems

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLGemLevelRow"))
	TSoftObjectPtr<UDataTable> GemLevels;        // DT_GemLevels

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLMaterialLeanRow"))
	TSoftObjectPtr<UDataTable> MaterialLean;     // DT_MaterialLean

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLCraftVendorRow"))
	TSoftObjectPtr<UDataTable> CraftVendor;      // DT_CraftVendor

	/** Max distance (cm) between the hero and a crafting NPC for station actions. */
	UPROPERTY(Config, EditAnywhere, Category = "Rules")
	float StationRange = 600.f;
};
