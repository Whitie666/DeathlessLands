// DeathlessLands - parent class for WBP_Blacksmith, WBP_Enchanter and WBP_GemSockets (ui/CRAFTING_UMG_SPEC.md).
// Gives the widget previews (odds, costs, chances, gem text) and forwards the server's answer to OnOutcome.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Crafting/DLCraftingTypes.h"
#include "Crafting/DLCraftingSubsystem.h"
#include "DLCraftingWidgetBase.generated.h"

class UDLCraftingComponent;

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLCraftingWidgetBase : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category = "Crafting")
	UDLCraftingComponent* GetCraftingComponent() const;

	UFUNCTION(BlueprintPure, Category = "Crafting")
	UDLCraftingSubsystem* GetCrafting() const;

	// ---- previews (client, from the same tables the server uses)
	UFUNCTION(BlueprintPure, Category = "Crafting|Preview")
	TArray<float> GetForgeOdds(FName RecipeId) const;

	UFUNCTION(BlueprintPure, Category = "Crafting|Preview")
	FDLMaterialNeeds GetForgeNeeds(FName RecipeId, bool bSurprise, int32 HeroLevel) const;

	UFUNCTION(BlueprintPure, Category = "Crafting|Preview")
	FDLMaterialNeeds GetActionNeeds(EDLCraftAction Action, const FDLItemInstance& Item, int32 HeroLevel, FName DefenseId, int32 StoneLevel) const;

	UFUNCTION(BlueprintPure, Category = "Crafting|Preview")
	float GetEnchantChance(int32 CurrentEnchantLevel) const;

	UFUNCTION(BlueprintPure, Category = "Crafting|Preview")
	FText GetGemDescription(const FDLSocketedGem& Gem) const;

	/** 0..1 progress to the gem's next level (1 when maxed). */
	UFUNCTION(BlueprintPure, Category = "Crafting|Preview")
	float GetGemProgress(const FDLSocketedGem& Gem) const;

	UFUNCTION(BlueprintPure, Category = "Crafting|Preview")
	bool IsStationInRange(EDLCraftStation Station) const;

	// ---- actions (wrap UDLCraftingComponent)
	UFUNCTION(BlueprintCallable, Category = "Crafting")
	void Forge(const FDLForgeRequest& Request);

	UFUNCTION(BlueprintCallable, Category = "Crafting")
	void Craft(const FDLCraftRequest& Request);

	/** Server answer for this hero: play the hammer/spark/fail animation, refresh the panes. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Crafting")
	void OnOutcome(const FDLCraftOutcome& Outcome);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UFUNCTION() void HandleOutcome(const FDLCraftOutcome& Outcome);
};
