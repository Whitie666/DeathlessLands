#include "Inventory/DLInventoryData.h"
#include "Inventory/DLInventorySettings.h"
#include "Loot/DLLootSettings.h"
#include "Engine/DataTable.h"

namespace DLInventoryDataPrivate
{
	static UDataTable* InvTable(const TSoftObjectPtr<UDataTable>& Ptr) { return Ptr.IsNull() ? nullptr : Ptr.LoadSynchronous(); }

	static FName RarityRowName(EDLRarity R)
	{
		static const FName Names[] = { TEXT("Common"), TEXT("Magic"), TEXT("Rare"), TEXT("Epic"), TEXT("Heroic"), TEXT("Legendary") };
		return Names[FMath::Clamp((int32)R, 0, 5)];
	}

	static float FloatColumn(UDataTable* T, FName Row, const TCHAR* Column, float Default)
	{
		if (!T) return Default;
		const uint8* Data = T->FindRowUnchecked(Row);
		if (!Data) return Default;
		const FProperty* P = T->GetRowStruct()->FindPropertyByName(Column);
		if (const FNumericProperty* N = CastField<FNumericProperty>(P))
		{
			return N->IsFloatingPoint() ? (float)N->GetFloatingPointPropertyValue(N->ContainerPtrToValuePtr<void>(Data))
			                            : (float)N->GetSignedIntPropertyValue(N->ContainerPtrToValuePtr<void>(Data));
		}
		return Default;
	}
}

using namespace DLInventoryDataPrivate;

float DLInvData::Global(FName Name, float Default)
{
	if (UDataTable* T = InvTable(UDLInventorySettings::Get()->InventoryGlobals))
	{
		if (const FDLLootGlobalRow* R = T->FindRow<FDLLootGlobalRow>(Name, TEXT("InvGlobal"), false)) return R->Value;
	}
	if (UDataTable* T = InvTable(GetDefault<UDLLootSettings>()->LootGlobals))
	{
		if (const FDLLootGlobalRow* R = T->FindRow<FDLLootGlobalRow>(Name, TEXT("InvGlobal"), false)) return R->Value;
	}
	return Default;
}

const FDLConsumableRow* DLInvData::FindConsumable(FName StackId)
{
	UDataTable* T = InvTable(UDLInventorySettings::Get()->Consumables);
	return T ? T->FindRow<FDLConsumableRow>(StackId, TEXT("InvConsumable"), false) : nullptr;
}

const FDLArmorSetBonusRow* DLInvData::FindSetBonus(FName SetId, EDLRarity Quality)
{
	UDataTable* T = InvTable(UDLInventorySettings::Get()->ArmorSetBonuses);
	if (!T) return nullptr;
	const FName Row(*FString::Printf(TEXT("%s_%s"), *SetId.ToString(), *RarityRowName(Quality).ToString()));
	return T->FindRow<FDLArmorSetBonusRow>(Row, TEXT("InvSet"), false);
}

const FDLRarityRow* DLInvData::FindRarity(EDLRarity Rarity)
{
	UDataTable* T = InvTable(GetDefault<UDLLootSettings>()->Rarity);
	return T ? T->FindRow<FDLRarityRow>(RarityRowName(Rarity), TEXT("InvRarity"), false) : nullptr;
}

const FDLVendorRow* DLInvData::FindVendor(FName VendorId)
{
	UDataTable* T = InvTable(UDLInventorySettings::Get()->Vendors);
	return T ? T->FindRow<FDLVendorRow>(VendorId, TEXT("InvVendor"), false) : nullptr;
}

const FDLVendorStockRow* DLInvData::FindStock(FName StockRow)
{
	UDataTable* T = InvTable(UDLInventorySettings::Get()->VendorStock);
	return T ? T->FindRow<FDLVendorStockRow>(StockRow, TEXT("InvStock"), false) : nullptr;
}

const TArray<FName>& DLInvData::RelicRows()
{
	static TArray<FName> Rows;
	if (Rows.Num() == 0)
	{
		if (UDataTable* T = InvTable(UDLInventorySettings::Get()->RelicSpells)) Rows = T->GetRowNames();
	}
	return Rows;
}

int64 DLInvData::GetSellPrice(const FDLInventoryEntry& E, int32 Count)
{
	const UDLInventorySettings* S = UDLInventorySettings::Get();
	switch (E.Kind)
	{
	case EDLEntryKind::Gear:
	{
		const FDLRarityRow* R = FindRarity(E.Item.Rarity);
		const double Base = R ? R->SellGoldBase : 50.0;
		double Price = Base * (1.0 + E.Item.ItemLevel * S->SellPerItemLevel) * (1.0 + E.Item.EnchantLevel * S->EnchantSellPerLevel);
		Price += E.Item.Gems.Num() * Global(TEXT("SellGemBase"), 800.f) * 0.5;   // socketed gems sell at half
		return FMath::Max<int64>(1, (int64)Price);
	}
	case EDLEntryKind::Mount:
		return (int64)(Global(TEXT("SellMountBase"), 2000.f) * (1 + (int32)E.Mount.Rarity) * (1 + E.Mount.Traits.Num()));
	case EDLEntryKind::Relic:
		return (int64)Global(TEXT("SellRelicGold"), 25000.f);
	case EDLEntryKind::Gem:
	{
		const float GradeMult = E.Gem.Grade == EDLGemGrade::Legendary ? 10.f : (E.Gem.Grade == EDLGemGrade::Greater ? 3.f : 1.f);
		return (int64)(Global(TEXT("SellGemBase"), 800.f) * GradeMult * (1.f + 0.25f * (E.Gem.Level - 1)));
	}
	case EDLEntryKind::Stack:
	default:
	{
		const int32 N = FMath::Max(1, Count);
		if (const FDLConsumableRow* C = FindConsumable(E.StackId)) return C->SellGold * N;
		float Special = FloatColumn(InvTable(S->SpecialDrops), E.StackId, TEXT("SellOrPriceGold"), -1.f);
		if (Special < 0.f && E.StackLevel > 0)
		{
			// Stones are one stack id with Level = stone level (crafting pack); the table has a row per level.
			Special = FloatColumn(InvTable(S->SpecialDrops), FName(*FString::Printf(TEXT("%s_L%d"), *E.StackId.ToString(), E.StackLevel)), TEXT("SellOrPriceGold"), -1.f);
		}
		if (Special >= 0.f)
		{
			// DT_SpecialDrops lists buy prices for scrolls; vendors pay a fifth of that for those (Reset Scroll 50,000 -> 10,000).
			const bool bVendorItem = E.StackId == TEXT("ITEM_ResetScroll") || E.StackId == TEXT("ITEM_RaidResetScroll");
			return (int64)(Special * (bVendorItem ? 0.2f : 1.f)) * N;
		}
		const float Mat = FloatColumn(InvTable(GetDefault<UDLLootSettings>()->Materials), E.StackId, TEXT("SellGold"), 10.f);
		return (int64)Mat * N;
	}
	}
}
