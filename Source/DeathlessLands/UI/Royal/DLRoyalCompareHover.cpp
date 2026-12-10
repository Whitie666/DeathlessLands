#include "UI/Royal/DLRoyalCompareHover.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "DLRoyalWidgets.h"
#include "Inventory/DLInventoryComponent.h"
#include "Loot/DLItemCompareLibrary.h"
#include "Loot/DLTooltipCompareWidget.h"

#include "Blueprint/SlateBlueprintLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Layout/Geometry.h"

#define LOCTEXT_NAMESPACE "DLRoyalCompare"

namespace DLRoyalCompareHoverPrivate
{
	TAutoConsoleVariable<FString> CVarCompareTooltipClass(
		TEXT("dl.UI.CompareTooltipClass"),
		TEXT("/Game/UI/Tooltips/WBP_TooltipCompare.WBP_TooltipCompare_C"),
		TEXT("Widget class (child of UDLTooltipCompareWidget) the Royal bag shows on hover. Missing = compare text in the plain tooltip."));

	TWeakObjectPtr<UDLTooltipCompareWidget> CompareHoverPooled;

	/** Loads the WBP class once per path (a missing asset is not looked up again on every hover). */
	UClass* CompareHoverWidgetClass()
	{
		static FString TriedPath;
		static TWeakObjectPtr<UClass> Cached;
		const FString Path = CVarCompareTooltipClass.GetValueOnGameThread();
		if (Path != TriedPath)
		{
			TriedPath = Path;
			UClass* C = Path.IsEmpty() ? nullptr : LoadClass<UDLTooltipCompareWidget>(nullptr, *Path, nullptr, LOAD_Quiet | LOAD_NoWarn);
			Cached = C;
		}
		return Cached.Get();
	}

	UDLInventoryComponent* CompareHoverInventory(const UUserWidget* W)
	{
		const APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
		const APlayerState* PS = PC ? PC->PlayerState.Get() : nullptr;
		return PS ? UDLInventoryComponent::FindFor(PS) : nullptr;
	}

	FDLItemInstance CompareHoverWorn(const UDLInventoryComponent* Inv, EDLEquipSlot Slot)
	{
		FDLInventoryEntry E;
		return (Inv && Slot != EDLEquipSlot::None && Inv->GetEquipped(Slot, E) && E.Kind == EDLEntryKind::Gear) ? E.Item : FDLItemInstance();
	}

	/** Gear that is in the bag (not worn) and can be worn: worth comparing. */
	bool CompareHoverWanted(const UDLInventoryComponent* Inv, const FDLInventoryEntry& Entry)
	{
		return Inv && Entry.Kind == EDLEntryKind::Gear && Entry.Item.IsValid() && !Inv->IsEquipped(Entry.Item.ItemId)
			&& UDLItemCompareLibrary::GetEquipSlot(Entry.Item) != EDLEquipSlot::None;
	}
}

FText DLRoyalCompareHover::AppendCompareText(const UUserWidget* Slot, const FDLInventoryEntry& Entry, const FText& Tip)
{
	using namespace DLRoyalCompareHoverPrivate;
	const UDLInventoryComponent* Inv = CompareHoverInventory(Slot);
	if (!CompareHoverWanted(Inv, Entry) || CompareHoverWidgetClass()) { return Tip; }

	const FDLItemInstance& Hovered = Entry.Item;
	const FDLItemInstance Main = CompareHoverWorn(Inv, EDLEquipSlot::MainHand);
	const FDLItemInstance Off = CompareHoverWorn(Inv, EDLEquipSlot::OffHand);
	const FDLItemInstance Same = CompareHoverWorn(Inv, UDLItemCompareLibrary::GetEquipSlot(Hovered));
	const FDLCompareResult R = UDLItemCompareLibrary::BuildCompare(Hovered, Main, Off, Same, false, Inv->GetEquippedItems(), TMap<FName, float>());

	FString Block = TEXT("\n\n");
	const bool bNothingWorn = !Same.IsValid() && !Main.IsValid() && !Off.IsValid();
	Block += bNothingWorn ? LOCTEXT("CmpEmpty", "Nothing worn there yet").ToString() : LOCTEXT("CmpHead", "Compared with what you wear:").ToString();
	if (R.GearScoreHovered > 0.f || R.GearScoreEquipped > 0.f)
	{
		const int32 GS = FMath::RoundToInt(R.GearScoreHovered - R.GearScoreEquipped);
		Block += FString::Printf(TEXT("\n  Gear score %s%d"), GS >= 0 ? TEXT("+") : TEXT(""), GS);
	}
	if (R.DPSHovered > 0.f || R.DPSEquipped > 0.f)
	{
		Block += FString::Printf(TEXT("\n  DPS %s%.1f"), R.DPSHovered >= R.DPSEquipped ? TEXT("+") : TEXT(""), R.DPSHovered - R.DPSEquipped);
	}
	int32 Shown = 0;
	for (const FDLCompareRow& Row : R.Rows)
	{
		if (Row.State == EDLCompareState::Same) { continue; }
		if (++Shown > 8) { Block += TEXT("\n  ..."); break; }
		const TCHAR* Mark = (Row.State == EDLCompareState::Better || Row.State == EDLCompareState::New) ? TEXT("+") : TEXT("-");
		Block += FString::Printf(TEXT("\n  %s %s %s%s"), Mark, *Row.DisplayName.ToString(), *Row.DeltaText.ToString(), Row.bAtCap ? TEXT(" (cap)") : TEXT(""));
	}
	if (R.bReplacesBothHands) { Block += TEXT("\n  ") + LOCTEXT("CmpBoth", "Replaces both hands").ToString(); }
	if (R.SocketDelta != 0) { Block += FString::Printf(TEXT("\n  Sockets %s%d"), R.SocketDelta > 0 ? TEXT("+") : TEXT(""), R.SocketDelta); }
	return DLLoc::T(Tip.ToString() + Block);   // localization_sk
}

void DLRoyalCompareHover::OnSlotHovered(UUserWidget* Slot, const FDLInventoryEntry& Entry, bool bHasEntry, const FGeometry& Geo)
{
	using namespace DLRoyalCompareHoverPrivate;
	UClass* Cls = CompareHoverWidgetClass();
	APlayerController* PC = Slot ? Slot->GetOwningPlayer() : nullptr;
	const UDLInventoryComponent* Inv = CompareHoverInventory(Slot);
	if (!Cls || !PC || !bHasEntry || !CompareHoverWanted(Inv, Entry)) { OnSlotUnhovered(Slot); return; }

	UDLTooltipCompareWidget* W = CompareHoverPooled.Get();
	if (!W || W->GetOwningPlayer() != PC)
	{
		W = CreateWidget<UDLTooltipCompareWidget>(PC, Cls);
		if (!W) { return; }
		W->AddToViewport(1000);
		CompareHoverPooled = W;
	}
	FVector2D PixelPos, ViewportPos;
	USlateBlueprintLibrary::AbsoluteToViewport(Slot, Geo.GetAbsolutePosition(), PixelPos, ViewportPos);
	const FDLItemInstance& Hovered = Entry.Item;
	W->ShowFor(Hovered, CompareHoverWorn(Inv, EDLEquipSlot::MainHand), CompareHoverWorn(Inv, EDLEquipSlot::OffHand),
		CompareHoverWorn(Inv, UDLItemCompareLibrary::GetEquipSlot(Hovered)), Inv->GetEquippedItems(), ViewportPos, Geo.GetLocalSize());
}

void DLRoyalCompareHover::OnSlotUnhovered(UUserWidget* Slot)
{
	if (UDLTooltipCompareWidget* W = DLRoyalCompareHoverPrivate::CompareHoverPooled.Get())
	{
		if (!Slot || W->GetOwningPlayer() == Slot->GetOwningPlayer()) { W->Hide(); }
	}
}

// UDLRoyalItemSlot::NativeOnMouseLeave lives here so DLRoyalWidgets.cpp only gets the hover call.
void UDLRoyalItemSlot::NativeOnMouseLeave(const FPointerEvent& Mouse)
{
	Super::NativeOnMouseLeave(Mouse);
	DLRoyalCompareHover::OnSlotUnhovered(this);
}

#undef LOCTEXT_NAMESPACE
