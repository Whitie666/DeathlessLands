// DeathlessLands (g7 R5) - gear comparison on the Royal UI item slots (loot-gear README step 7, integration backlog).
//   - Always: the slot's tooltip text gets a "Compared with what you wear" block (stat deltas from
//     UDLItemCompareLibrary::BuildCompare, gear score, DPS), so comparison works with no assets.
//   - When the WBP_TooltipCompare asset (parent UDLTooltipCompareWidget) exists at the path in the console variable
//     dl.UI.CompareTooltipClass, hovering a bag slot calls its ShowFor() and leaving calls Hide() instead, and the
//     text block is left out of the plain tooltip.
// The only call sites are in UDLRoyalItemSlot (SetEntry tooltip, NativeOnMouseEnter / NativeOnMouseLeave).
#pragma once

#include "CoreMinimal.h"
#include "Inventory/DLInventoryTypes.h"

class UUserWidget;
struct FGeometry;

namespace DLRoyalCompareHover
{
	/** Tip + the comparison block for a gear entry that is not worn (Tip unchanged otherwise, or when the WBP is used). */
	DEATHLESSLANDS_API FText AppendCompareText(const UUserWidget* Slot, const FDLInventoryEntry& Entry, const FText& Tip);
	/** Hover start / end on a slot that shows Entry (no-op without the compare WBP). */
	DEATHLESSLANDS_API void OnSlotHovered(UUserWidget* Slot, const FDLInventoryEntry& Entry, bool bHasEntry, const FGeometry& Geo);
	DEATHLESSLANDS_API void OnSlotUnhovered(UUserWidget* Slot);
}
