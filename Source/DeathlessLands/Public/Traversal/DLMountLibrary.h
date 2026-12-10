// DeathlessLands - mount item rolls and display helpers.
// Loot hook: when UDLLootSubsystem returns FDLLootResult.bMount, call RollMount and give the item (wrap in FInstancedStruct).
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Traversal/DLTraversalTypes.h"
#include "DLMountLibrary.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLMountLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Server: roll a new mount. Type = enabled DT_Mounts rows by DropWeight; rarity by DT_MountRarity (unless ForceRarity);
	 *  speed bonus by rarity; traits: TraitChance1/2/3 (only legendary has 2 and 3), no duplicates, weighted by DT_PetTraits.Weight. */
	static FDLMountInstance RollMount(FRandomStream& Rng, TOptional<EDLRarity> ForceRarity = TOptional<EDLRarity>());

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount", meta = (DisplayName = "Roll Mount"))
	static FDLMountInstance K2_RollMount(int32 Seed, bool bForceRarity, EDLRarity ForcedRarity);

	/** Make a specific mount (quest rewards, admin). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount")
	static FDLMountInstance MakeMount(FName MountId, EDLRarity Rarity, const TArray<FName>& Traits, int32 Seed);

	/** "Legendary Dire Wolf" or the custom name. */
	UFUNCTION(BlueprintPure, Category = "Mount") static FText GetMountDisplayName(const FDLMountInstance& Mount);
	/** Tooltip lines: speed, swim, fight from saddle, each trait with its filled-in description. */
	UFUNCTION(BlueprintPure, Category = "Mount") static TArray<FText> GetMountTooltipLines(const FDLMountInstance& Mount);
	UFUNCTION(BlueprintPure, Category = "Mount") static FText GetTraitDescription(FName TraitId);

	static const FDLMountDefRow* FindMount(FName MountId);
	static const FDLMountRarityRow* FindRarity(EDLRarity Rarity);
	static const FDLPetTraitRow* FindTrait(FName TraitId);
	static FName RarityRowName(EDLRarity Rarity);
};
