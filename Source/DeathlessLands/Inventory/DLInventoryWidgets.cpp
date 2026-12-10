#include "Inventory/DLInventoryWidgets.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryRules.h"
#include "Inventory/DLInventorySettings.h"
#include "Inventory/DLTradeComponent.h"
#include "Inventory/DLVendorComponent.h"

#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/World.h"

namespace DLInvWidgetPrivate
{
	static APlayerState* WidgetPS(const UUserWidget* W)
	{
		const APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
		return PC ? PC->PlayerState : nullptr;
	}
	static float WidgetServerNow(const UUserWidget* W)
	{
		const UWorld* World = W ? W->GetWorld() : nullptr;
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		return GS ? GS->GetServerWorldTimeSeconds() : 0.f;
	}
}

using namespace DLInvWidgetPrivate;

// ================================================================================================ inventory window

void UDLInventoryWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	Inventory = UDLInventoryComponent::FindFor(WidgetPS(this));
	if (UDLInventoryComponent* Inv = Inventory.Get())
	{
		Inv->OnInventoryChanged.AddUniqueDynamic(this, &UDLInventoryWidgetBase::HandleChanged);
		Inv->OnEntryChanged.AddUniqueDynamic(this, &UDLInventoryWidgetBase::HandleEntry);
		Inv->OnGoldChanged.AddUniqueDynamic(this, &UDLInventoryWidgetBase::HandleGold);
		Inv->OnResult.AddUniqueDynamic(this, &UDLInventoryWidgetBase::HandleResult);
		BP_Refresh();
		BP_GoldChanged(Inv->GetGoldAmount());
	}
}

void UDLInventoryWidgetBase::NativeDestruct()
{
	if (UDLInventoryComponent* Inv = Inventory.Get())
	{
		Inv->OnInventoryChanged.RemoveDynamic(this, &UDLInventoryWidgetBase::HandleChanged);
		Inv->OnEntryChanged.RemoveDynamic(this, &UDLInventoryWidgetBase::HandleEntry);
		Inv->OnGoldChanged.RemoveDynamic(this, &UDLInventoryWidgetBase::HandleGold);
		Inv->OnResult.RemoveDynamic(this, &UDLInventoryWidgetBase::HandleResult);
	}
	Inventory.Reset();
	ActiveVendor = nullptr;
	Super::NativeDestruct();
}

void UDLInventoryWidgetBase::HandleChanged() { BP_Refresh(); }
void UDLInventoryWidgetBase::HandleEntry(const FDLInventoryEntry& Entry, bool bRemoved) { BP_EntryChanged(Entry, bRemoved); }
void UDLInventoryWidgetBase::HandleGold(int64 NewGold) { BP_GoldChanged(NewGold); }
void UDLInventoryWidgetBase::HandleResult(EDLInvResult Result, const FText& Message) { BP_Toast(Result, Message); }

TArray<FDLInventoryEntry> UDLInventoryWidgetBase::GetCells(EDLBag Bag) const
{
	TArray<FDLInventoryEntry> Cells;
	const UDLInventoryComponent* Inv = Inventory.Get();
	if (!Inv || Bag == EDLBag::Materials || Bag == EDLBag::Equipped) return Cells;
	Cells.SetNum(Inv->GetBagSize(Bag));
	for (int32 i = 0; i < Cells.Num(); ++i) { Cells[i].Bag = Bag; Cells[i].SlotIndex = i; }
	for (const FDLInventoryEntry& E : Inv->GetEntries())
	{
		if (E.Bag == Bag && Cells.IsValidIndex(E.SlotIndex)) Cells[E.SlotIndex] = E;
	}
	return Cells;
}

TArray<FDLInventoryEntry> UDLInventoryWidgetBase::GetFiltered(EDLBag Bag, FName Filter, const FString& Search, int32 MinRarity) const
{
	TArray<FDLInventoryEntry> Out;
	if (const UDLInventoryComponent* Inv = Inventory.Get())
	{
		for (const FDLInventoryEntry& E : Inv->GetEntries())
		{
			if (E.Bag == Bag && UDLInventoryRules::PassesFilter(E, Filter, Search, MinRarity)) Out.Add(E);
		}
	}
	if (Bag == EDLBag::Materials) Out.Sort([](const FDLInventoryEntry& A, const FDLInventoryEntry& B) { return UDLInventoryRules::SortLess(A, B); });
	return Out;
}

TArray<EDLEquipSlot> UDLInventoryWidgetBase::GetValidSlotsFor(const FDLInventoryEntry& Entry) const
{
	TArray<EDLEquipSlot> Out;
	const UDLInventoryComponent* Inv = Inventory.Get();
	for (uint8 s = (uint8)EDLEquipSlot::Helmet; s <= (uint8)EDLEquipSlot::Mount; ++s)
	{
		const EDLEquipSlot EquipSlot = (EDLEquipSlot)s;
		if (!UDLInventoryRules::CanEquipInSlot(Entry, EquipSlot)) continue;
		if (EquipSlot == EDLEquipSlot::OffHand && Inv && Inv->IsOffHandLocked()) continue;
		Out.Add(EquipSlot);
	}
	return Out;
}

void UDLInventoryWidgetBase::DropOn(UDLItemDragOperation* Op, FDLItemRef Target)
{
	UDLInventoryComponent* Inv = Inventory.Get();
	if (!Op || !Inv) return;
	Inv->Server_Move(Op->From, Target);
}

bool UDLInventoryWidgetBase::NeedsDropConfirm(const FDLInventoryEntry& Entry) const
{
	return (uint8)UDLInventoryRules::GetEntryRarity(Entry) >= (uint8)UDLInventorySettings::Get()->ConfirmDropFromRarity;
}

void UDLInventoryWidgetBase::ConfirmDropToGround(FGuid EntryId, int32 Count)
{
	if (UDLInventoryComponent* Inv = Inventory.Get()) Inv->Server_Drop(EntryId, Count);
}

void UDLInventoryWidgetBase::RightClick(const FDLInventoryEntry& Entry, bool bShift)
{
	UDLInventoryComponent* Inv = Inventory.Get();
	if (!Inv || !Entry.IsValid()) return;
	if (ActiveVendor && !Entry.IsEquipped()) { Inv->Server_VendorSell(ActiveVendor, Entry.EntryId, Entry.IsStack() ? Entry.Count : 1); return; }
	if (bTradeOpen && !Entry.IsEquipped())
	{
		if (UDLTradeComponent* T = UDLTradeComponent::FindFor(Inv->GetOwner())) { T->Server_OfferItem(Entry.EntryId, Entry.IsStack() ? Entry.Count : 1); return; }
	}
	if (Entry.Kind == EDLEntryKind::Gear && !Entry.IsEquipped()) { Inv->Server_Equip(Entry.EntryId, bShift); return; }
	Inv->Server_Use(Entry.EntryId);
}

void UDLInventoryWidgetBase::AltClick(const FDLInventoryEntry& Entry)
{
	if (UDLInventoryComponent* Inv = Inventory.Get()) Inv->Server_ToggleJunk(Entry.EntryId);
}

void UDLInventoryWidgetBase::SortBag(EDLBag Bag)
{
	if (UDLInventoryComponent* Inv = Inventory.Get()) Inv->Server_Sort(Bag);
}

// ================================================================================================ loot roll

void UDLLootRollWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	Inventory = UDLInventoryComponent::FindFor(WidgetPS(this));
	if (UDLInventoryComponent* Inv = Inventory.Get())
	{
		Inv->OnLootRollStarted.AddUniqueDynamic(this, &UDLLootRollWidgetBase::HandleStarted);
		Inv->OnLootRollFinished.AddUniqueDynamic(this, &UDLLootRollWidgetBase::HandleFinished);
	}
}

void UDLLootRollWidgetBase::NativeDestruct()
{
	if (UDLInventoryComponent* Inv = Inventory.Get())
	{
		Inv->OnLootRollStarted.RemoveDynamic(this, &UDLLootRollWidgetBase::HandleStarted);
		Inv->OnLootRollFinished.RemoveDynamic(this, &UDLLootRollWidgetBase::HandleFinished);
	}
	Inventory.Reset();
	Super::NativeDestruct();
}

void UDLLootRollWidgetBase::Choose(int32 RollId, EDLRollChoice Choice)
{
	if (UDLInventoryComponent* Inv = Inventory.Get()) Inv->Server_RollChoice(RollId, Choice);
}

float UDLLootRollWidgetBase::GetSecondsLeft(const FDLLootRollView& Roll) const
{
	return FMath::Max(0.f, Roll.EndServerTime - WidgetServerNow(this));
}

// ================================================================================================ trade

void UDLTradeWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	Trade = UDLTradeComponent::FindFor(WidgetPS(this));
	if (UDLTradeComponent* T = Trade.Get())
	{
		T->OnTradeRequested.AddUniqueDynamic(this, &UDLTradeWidgetBase::HandleRequested);
		T->OnTradeUpdated.AddUniqueDynamic(this, &UDLTradeWidgetBase::HandleUpdated);
		T->OnTradeEnded.AddUniqueDynamic(this, &UDLTradeWidgetBase::HandleEnded);
	}
}

void UDLTradeWidgetBase::NativeDestruct()
{
	if (UDLTradeComponent* T = Trade.Get())
	{
		T->OnTradeRequested.RemoveDynamic(this, &UDLTradeWidgetBase::HandleRequested);
		T->OnTradeUpdated.RemoveDynamic(this, &UDLTradeWidgetBase::HandleUpdated);
		T->OnTradeEnded.RemoveDynamic(this, &UDLTradeWidgetBase::HandleEnded);
	}
	Trade.Reset();
	Super::NativeDestruct();
}

float UDLTradeWidgetBase::GetConfirmSecondsLeft() const
{
	const UDLTradeComponent* T = Trade.Get();
	return T ? FMath::Max(0.f, T->GetView().ConfirmAllowedServerTime - WidgetServerNow(this)) : 0.f;
}

void UDLTradeWidgetBase::OfferDragged(UDLItemDragOperation* Op)
{
	if (UDLTradeComponent* T = Trade.Get()) { if (Op) T->Server_OfferItem(Op->EntryId, FMath::Max(1, Op->Count)); }
}
