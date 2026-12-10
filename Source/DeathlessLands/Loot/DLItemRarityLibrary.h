// DeathlessLands - the one place rarity colours come from (slot rims, tooltip names, loot beams, chat links). Reads DT_Rarity.Color.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Loot/DLLootTypes.h"
#include "DLItemRarityLibrary.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLItemRarityLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** sRGB colour from DT_Rarity (falls back to the icon-frame colours if the table is missing). */
	UFUNCTION(BlueprintPure, Category = "Items|Rarity")
	static FLinearColor GetRarityColor(EDLRarity Rarity);

	UFUNCTION(BlueprintPure, Category = "Items|Rarity")
	static FText GetRarityName(EDLRarity Rarity);

	/** Content path of the slot background / frame textures from the icon set (Frames/T_SlotBG_Item_<Rarity>). */
	UFUNCTION(BlueprintPure, Category = "Items|Rarity")
	static FString GetRaritySuffix(EDLRarity Rarity);
};
