// Project Settings > Game > DeathlessLands Gear Looks. Tables are imported from code/gear-visuals/datatables.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLGearVisualSettings.generated.h"

class UDataTable;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Gear Looks"))
class DEATHLESSLANDS_API UDLGearVisualSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	static const UDLGearVisualSettings* Get() { return GetDefault<UDLGearVisualSettings>(); }

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLGearLookRow"))
	TSoftObjectPtr<UDataTable> Looks = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Gear/DT_GearLooks.DT_GearLooks")));

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLGearPaletteRow"))
	TSoftObjectPtr<UDataTable> Palettes = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Gear/DT_GearPalettes.DT_GearPalettes")));

	/** Written by the DLGearBuild commandlet: how far each rigid-part socket moves per body slider. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLGearSocketFitRow"))
	TSoftObjectPtr<UDataTable> SocketFit = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Gear/DT_GearSocketFit.DT_GearSocketFit")));

	/** Emissive strength per rarity (Common .. Legendary) before enchant glow. Kept low so HDR does not clip. */
	UPROPERTY(Config, EditAnywhere, Category = "Glow")
	TArray<float> RarityGlow = { 0.f, 0.f, 0.15f, 0.35f, 0.6f, 1.0f };

	UPROPERTY(Config, EditAnywhere, Category = "Glow")
	float GlowPerEnchantLevel = 0.02f;

	UPROPERTY(Config, EditAnywhere, Category = "Glow")
	float MaxGlow = 1.6f;
};
