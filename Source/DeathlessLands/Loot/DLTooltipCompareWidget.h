// DeathlessLands - C++ base for WBP_TooltipCompare (Equipped tooltip left, Hovered tooltip right).
// The Blueprint child builds the look (two WBP_ItemTooltip inside WBP_RoyalFrame Small) and implements OnCompareReady.
// One pooled instance lives on the HUD; the inventory/character windows call ShowFor() on hover and Hide() on unhover.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Loot/DLLootTypes.h"
#include "DLTooltipCompareWidget.generated.h"

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLTooltipCompareWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	/** Show for a hovered item. Equipped* come from the inventory component (pass an empty item when the slot is empty). */
	UFUNCTION(BlueprintCallable, Category = "Tooltip")
	void ShowFor(const FDLItemInstance& InHovered, const FDLItemInstance& InMainHand, const FDLItemInstance& InOffHand,
		const FDLItemInstance& InSameSlot, const TArray<FDLItemInstance>& InEquippedAll, FVector2D AnchorScreenPos, FVector2D AnchorSize);

	UFUNCTION(BlueprintCallable, Category = "Tooltip")
	void Hide();

	/** Shift: toggles main hand / off hand target for 1h weapons (bound in IMC_UI as IA_CompareCycle). */
	UFUNCTION(BlueprintCallable, Category = "Tooltip")
	void CycleCompareTarget();

	/** Optional: character totals per stat (from the ASC) so rows can show "at cap". */
	UFUNCTION(BlueprintCallable, Category = "Tooltip")
	void SetCharacterTotals(const TMap<FName, float>& InTotals) { CharacterTotals = InTotals; }

	UPROPERTY(BlueprintReadOnly, Category = "Tooltip") FDLItemInstance Hovered;
	UPROPERTY(BlueprintReadOnly, Category = "Tooltip") FDLCompareResult Result;
	UPROPERTY(BlueprintReadOnly, Category = "Tooltip") bool bCompareOffHand = false;
	/** True when the hovered 1h weapon could go in either hand, so the hint "Shift: compare off hand" should show. */
	UPROPERTY(BlueprintReadOnly, Category = "Tooltip") bool bCanCycle = false;

	/** Gap between the hovered slot and the tooltip, and the screen margin it is clamped to (px at 1080p). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tooltip") float AnchorGap = 12.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tooltip") float ScreenMargin = 16.f;

protected:
	/** Fill the two tooltips. EquippedItems has 0 (empty slot), 1, or 2 items (2h vs two 1h). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Tooltip")
	void OnCompareReady(const FDLItemInstance& HoveredItem, const TArray<FDLItemInstance>& EquippedItems, const FDLCompareResult& Compare);

	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void Rebuild();
	void Reposition(const FGeometry& MyGeometry);

	FDLItemInstance MainHand, OffHand, SameSlot;
	TArray<FDLItemInstance> EquippedAll;
	TMap<FName, float> CharacterTotals;
	FVector2D AnchorPos = FVector2D::ZeroVector;
	FVector2D AnchorExtent = FVector2D::ZeroVector;
	bool bNeedsPosition = false;
};
