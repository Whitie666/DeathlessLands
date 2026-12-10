// DeathlessLands - thin UMG base classes for the inventory, trade, vendor and loot-roll windows.
// Layout and look live in the WBP children (ui/INVENTORY_UMG_SPEC.md); these only bind data and forward clicks.
// No Tick anywhere: everything is event driven, and every delegate is unbound in NativeDestruct.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/DragDropOperation.h"
#include "Inventory/DLInventoryTypes.h"
#include "DLInventoryWidgets.generated.h"

class UDLInventoryComponent;
class UDLTradeComponent;
class UDLVendorComponent;
class APlayerState;

/** Payload while dragging an item (bag cell, worn slot, trade line). */
UCLASS(BlueprintType)
class DEATHLESSLANDS_API UDLItemDragOperation : public UDragDropOperation
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadWrite, Category = "Inventory") FDLItemRef From;
	UPROPERTY(BlueprintReadWrite, Category = "Inventory") FGuid EntryId;
	UPROPERTY(BlueprintReadWrite, Category = "Inventory") FDLInventoryEntry Entry;   // copy for the drag visual and slot highlighting
	UPROPERTY(BlueprintReadWrite, Category = "Inventory") int32 Count = 1;          // Shift-drag a stack = choose a count first
};

/** Base for WBP_InventoryWindow and WBP_CharacterWindow's equipment panel. */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLInventoryWidgetBase : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category = "Inventory") UDLInventoryComponent* GetInventory() const { return Inventory.Get(); }

	/** One element per cell (empty cells have an invalid EntryId), for a UTileView with BagSize entries. */
	UFUNCTION(BlueprintPure, Category = "Inventory") TArray<FDLInventoryEntry> GetCells(EDLBag Bag) const;
	/** Filtered + searched list (Materials tab, or the Gear tab with a filter active). */
	UFUNCTION(BlueprintPure, Category = "Inventory") TArray<FDLInventoryEntry> GetFiltered(EDLBag Bag, FName Filter, const FString& Search, int32 MinRarity) const;
	/** Gear slots that accept the dragged entry (green glow); everything else dims. */
	UFUNCTION(BlueprintPure, Category = "Inventory") TArray<EDLEquipSlot> GetValidSlotsFor(const FDLInventoryEntry& Entry) const;

	/** Drop handler for a cell / slot. Sends one request; the server checks everything again. */
	UFUNCTION(BlueprintCallable, Category = "Inventory") void DropOn(UDLItemDragOperation* Op, FDLItemRef Target);
	/** Dropped outside every window: ask to confirm for Epic+ (BP shows the modal, then calls ConfirmDropToGround). */
	UFUNCTION(BlueprintCallable, Category = "Inventory") bool NeedsDropConfirm(const FDLInventoryEntry& Entry) const;
	UFUNCTION(BlueprintCallable, Category = "Inventory") void ConfirmDropToGround(FGuid EntryId, int32 Count);

	/** Right-click (Shift = off hand), Alt+click (junk), double-click worn slot. */
	UFUNCTION(BlueprintCallable, Category = "Inventory") void RightClick(const FDLInventoryEntry& Entry, bool bShift);
	UFUNCTION(BlueprintCallable, Category = "Inventory") void AltClick(const FDLInventoryEntry& Entry);
	UFUNCTION(BlueprintCallable, Category = "Inventory") void SortBag(EDLBag Bag);

	UFUNCTION(BlueprintImplementableEvent, Category = "Inventory") void BP_Refresh();
	UFUNCTION(BlueprintImplementableEvent, Category = "Inventory") void BP_EntryChanged(const FDLInventoryEntry& Entry, bool bRemoved);
	UFUNCTION(BlueprintImplementableEvent, Category = "Inventory") void BP_GoldChanged(int64 Gold);
	UFUNCTION(BlueprintImplementableEvent, Category = "Inventory") void BP_Toast(EDLInvResult Result, const FText& Message);

	/** When a vendor or trade window is open, right-click sells / offers instead of equipping. */
	UPROPERTY(BlueprintReadWrite, Category = "Inventory") TObjectPtr<UDLVendorComponent> ActiveVendor;
	UPROPERTY(BlueprintReadWrite, Category = "Inventory") bool bTradeOpen = false;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UFUNCTION() void HandleChanged();
	UFUNCTION() void HandleEntry(const FDLInventoryEntry& Entry, bool bRemoved);
	UFUNCTION() void HandleGold(int64 NewGold);
	UFUNCTION() void HandleResult(EDLInvResult Result, const FText& Message);

	TWeakObjectPtr<UDLInventoryComponent> Inventory;
};

/** Base for WBP_LootRoll (one card per roll, stacked bottom-centre). */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLLootRollWidgetBase : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Loot") void Choose(int32 RollId, EDLRollChoice Choice);
	UFUNCTION(BlueprintPure, Category = "Loot") float GetSecondsLeft(const FDLLootRollView& Roll) const;

	UFUNCTION(BlueprintImplementableEvent, Category = "Loot") void BP_RollStarted(const FDLLootRollView& Roll);
	UFUNCTION(BlueprintImplementableEvent, Category = "Loot") void BP_RollFinished(const FDLLootRollResult& Result);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UFUNCTION() void HandleStarted(const FDLLootRollView& Roll) { BP_RollStarted(Roll); }
	UFUNCTION() void HandleFinished(const FDLLootRollResult& Result) { BP_RollFinished(Result); }
	TWeakObjectPtr<UDLInventoryComponent> Inventory;
};

/** Base for WBP_Trade. */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLTradeWidgetBase : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category = "Trade") UDLTradeComponent* GetTrade() const { return Trade.Get(); }
	/** Seconds until Trade can be pressed (0 = now, if both locked). */
	UFUNCTION(BlueprintPure, Category = "Trade") float GetConfirmSecondsLeft() const;
	UFUNCTION(BlueprintCallable, Category = "Trade") void OfferDragged(UDLItemDragOperation* Op);

	UFUNCTION(BlueprintImplementableEvent, Category = "Trade") void BP_Requested(const FString& FromName, APlayerState* From);
	UFUNCTION(BlueprintImplementableEvent, Category = "Trade") void BP_Updated(const FDLTradeView& View);
	UFUNCTION(BlueprintImplementableEvent, Category = "Trade") void BP_Ended(EDLTradeEndReason Reason);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	UFUNCTION() void HandleRequested(const FString& FromName, APlayerState* From) { BP_Requested(FromName, From); }
	UFUNCTION() void HandleUpdated(const FDLTradeView& View) { BP_Updated(View); }
	UFUNCTION() void HandleEnded(EDLTradeEndReason Reason) { BP_Ended(Reason); }
	TWeakObjectPtr<UDLTradeComponent> Trade;
};
