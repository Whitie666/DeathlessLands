#include "Inventory/DLInventoryRules.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "Inventory/DLInventorySettings.h"
#include "Inventory/DLInventoryComponent.h"
#include "Loot/DLItemCompareLibrary.h"
#include "Loot/DLLootSettings.h"
#include "Traversal/DLMountLibrary.h"
#include "Engine/DataTable.h"

// ================================================================================================ FDLInventoryEntry

EDLBag FDLInventoryEntry::HomeBagFor(EDLEntryKind InKind)
{
	switch (InKind)
	{
	case EDLEntryKind::Stack: return EDLBag::Materials;
	case EDLEntryKind::Gem:   return EDLBag::Gems;
	case EDLEntryKind::Mount: return EDLBag::Stable;
	default:                  return EDLBag::Gear; // Gear + Relic
	}
}

FDLInventoryEntry FDLInventoryEntry::MakeGear(const FDLItemInstance& InItem)
{
	FDLInventoryEntry E;
	E.Kind = EDLEntryKind::Gear;
	E.Item = InItem;
	if (!E.Item.ItemId.IsValid()) { E.Item.ItemId = FGuid::NewGuid(); }
	E.EntryId = E.Item.ItemId;
	E.Bag = EDLBag::Gear;
	return E;
}

FDLInventoryEntry FDLInventoryEntry::MakeStack(FName InStackId, int32 InCount, int32 InLevel)
{
	FDLInventoryEntry E;
	E.Kind = EDLEntryKind::Stack;
	E.EntryId = FGuid::NewGuid();
	E.StackId = InStackId;
	E.Count = FMath::Max(1, InCount);
	E.StackLevel = InLevel;
	E.Bag = EDLBag::Materials;
	E.SlotIndex = -1;
	return E;
}

FDLInventoryEntry FDLInventoryEntry::MakeGem(const FDLSocketedGem& InGem)
{
	FDLInventoryEntry E;
	E.Kind = EDLEntryKind::Gem;
	E.EntryId = FGuid::NewGuid();
	E.Gem = InGem;
	E.Bag = EDLBag::Gems;
	return E;
}

FDLInventoryEntry FDLInventoryEntry::MakeMount(const FDLMountInstance& InMount)
{
	FDLInventoryEntry E;
	E.Kind = EDLEntryKind::Mount;
	E.Mount = InMount;
	if (!E.Mount.ItemId.IsValid()) { E.Mount.ItemId = FGuid::NewGuid(); }
	E.EntryId = E.Mount.ItemId;
	E.Bag = EDLBag::Stable;
	return E;
}

FDLInventoryEntry FDLInventoryEntry::MakeRelic(FName InSkill, float InCooldownLeft, const FGuid& InId)
{
	FDLInventoryEntry E;
	E.Kind = EDLEntryKind::Relic;
	E.EntryId = InId.IsValid() ? InId : FGuid::NewGuid();
	E.RelicSkill = InSkill;
	E.RelicCooldownLeft = FMath::Max(0.f, InCooldownLeft);
	E.Bag = EDLBag::Gear;
	return E;
}

void FDLInventoryEntry::PreReplicatedRemove(const FDLInventoryList& L) { if (L.Owner) { L.Owner->HandleReplicatedEntry(*this, true); } }
void FDLInventoryEntry::PostReplicatedAdd(const FDLInventoryList& L)   { if (L.Owner) { L.Owner->HandleReplicatedEntry(*this, false); } }
void FDLInventoryEntry::PostReplicatedChange(const FDLInventoryList& L){ if (L.Owner) { L.Owner->HandleReplicatedEntry(*this, false); } }
void FDLInventoryList::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters) { if (Owner) { Owner->HandleReplicatedReceive(); } }

// ================================================================================================ FDLBagSpace

bool FDLBagSpace::Take(const FDLInventoryEntry& E)
{
	switch (FDLInventoryEntry::HomeBagFor(E.Kind))
	{
	case EDLBag::Gear:   if (Gear <= 0) return false; --Gear; return true;
	case EDLBag::Gems:   if (Gems <= 0) return false; --Gems; return true;
	case EDLBag::Stable: if (Stable <= 0) return false; --Stable; return true;
	case EDLBag::Materials:
	{
		const TPair<FName, int32> Key(E.StackId, E.StackLevel);
		if (ExistingStacks.Contains(Key)) return true;   // merges (stack cap is huge on purpose)
		if (MaterialTypes <= 0) return false;
		--MaterialTypes;
		ExistingStacks.Add(Key);
		return true;
	}
	default: return false;
	}
}

void FDLBagSpace::Give(const FDLInventoryEntry& E)
{
	switch (FDLInventoryEntry::HomeBagFor(E.Kind))
	{
	case EDLBag::Gear:   ++Gear; break;
	case EDLBag::Gems:   ++Gems; break;
	case EDLBag::Stable: ++Stable; break;
	default: break; // a stack leaving whole frees a type, but keeping it counted is the safe side
	}
}

// ================================================================================================ rules

EDLEquipSlot UDLInventoryRules::ArmorSlotFromString(const FString& Slot)
{
	static const TMap<FString, EDLEquipSlot> Map = {
		{ TEXT("Helmet"), EDLEquipSlot::Helmet }, { TEXT("Shoulders"), EDLEquipSlot::Shoulders }, { TEXT("Chest"), EDLEquipSlot::Chest },
		{ TEXT("Hands"), EDLEquipSlot::Hands }, { TEXT("Legs"), EDLEquipSlot::Legs }, { TEXT("Boots"), EDLEquipSlot::Boots }, { TEXT("Coat"), EDLEquipSlot::Coat },
		{ TEXT("Underwear"), EDLEquipSlot::Underwear } };
	const EDLEquipSlot* Found = Map.Find(Slot);
	return Found ? *Found : EDLEquipSlot::None;
}

bool UDLInventoryRules::CanEquipInSlot(const FDLInventoryEntry& Entry, EDLEquipSlot Slot)
{
	if (Slot == EDLEquipSlot::None) return false;
	if (Entry.Kind == EDLEntryKind::Mount) return Slot == EDLEquipSlot::Mount;
	if (Entry.Kind != EDLEntryKind::Gear || !Entry.Item.IsValid()) return false;

	const FDLItemInstance& I = Entry.Item;
	if (Slot == EDLEquipSlot::MainHand)
	{
		// 2h and 1h weapons; shields/bucklers are off-hand only.
		return UDLItemCompareLibrary::IsTwoHanded(I) || UDLItemCompareLibrary::IsOneHandWeapon(I);
	}
	if (Slot == EDLEquipSlot::OffHand)
	{
		// Any 1h weapon can be mixed with any other (Whitie), plus shields. Never a 2h.
		if (UDLItemCompareLibrary::IsTwoHanded(I)) return false;
		return UDLItemCompareLibrary::IsOneHandWeapon(I) || UDLItemCompareLibrary::GetEquipSlot(I, true) == EDLEquipSlot::OffHand;
	}
	if (Slot == EDLEquipSlot::Mount) return false;
	return UDLItemCompareLibrary::GetEquipSlot(I, false) == Slot;
}

EDLEquipSlot UDLInventoryRules::DefaultSlotFor(const FDLInventoryEntry& Entry, bool bOffHand)
{
	if (Entry.Kind == EDLEntryKind::Mount) return EDLEquipSlot::Mount;
	if (Entry.Kind != EDLEntryKind::Gear) return EDLEquipSlot::None;
	const EDLEquipSlot S = UDLItemCompareLibrary::GetEquipSlot(Entry.Item, bOffHand && UDLItemCompareLibrary::IsOneHandWeapon(Entry.Item));
	return CanEquipInSlot(Entry, S) ? S : EDLEquipSlot::None;
}

bool UDLInventoryRules::CanStackTogether(const FDLInventoryEntry& A, const FDLInventoryEntry& B)
{
	return A.Kind == EDLEntryKind::Stack && B.Kind == EDLEntryKind::Stack && A.StackId == B.StackId && A.StackLevel == B.StackLevel;
}

int32 UDLInventoryRules::ResolveRoll(const TArray<EDLRollChoice>& Choices, FRandomStream& Rng, TArray<int32>& OutRolls)
{
	OutRolls.Init(0, Choices.Num());
	TArray<int32> Tier;
	for (int32 i = 0; i < Choices.Num(); ++i) { if (Choices[i] == EDLRollChoice::Need) Tier.Add(i); }
	if (Tier.Num() == 0)
	{
		for (int32 i = 0; i < Choices.Num(); ++i) { if (Choices[i] == EDLRollChoice::Greed) Tier.Add(i); }
	}
	if (Tier.Num() == 0) return -1;

	// Everyone in the tier rolls once (these are the numbers shown). Ties for the top roll re-roll among the tied only;
	// the shown number of the winner stays their first roll, the tie-break is announced as "(won the tie)".
	for (int32 i : Tier) { OutRolls[i] = Rng.RandRange(1, 100); }
	TArray<int32> Contenders = Tier;
	TMap<int32, int32> Current;
	for (int32 i : Tier) { Current.Add(i, OutRolls[i]); }
	for (int32 Guard = 0; Guard < 64; ++Guard)
	{
		int32 Best = -1;
		for (int32 i : Contenders) { Best = FMath::Max(Best, Current[i]); }
		TArray<int32> Top;
		for (int32 i : Contenders) { if (Current[i] == Best) Top.Add(i); }
		if (Top.Num() == 1) return Top[0];
		Contenders = Top;
		for (int32 i : Contenders) { Current[i] = Rng.RandRange(1, 100); }
	}
	return Contenders[Rng.RandRange(0, Contenders.Num() - 1)];
}

void UDLInventoryRules::AccumulateSetBonus(const FString& Bonuses, float Fraction, TMap<FName, float>& InOut)
{
	TArray<FString> Parts;
	Bonuses.ParseIntoArray(Parts, TEXT("|"));
	for (const FString& P : Parts)
	{
		TArray<FString> F;
		P.TrimStartAndEnd().ParseIntoArray(F, TEXT(":"));
		if (F.Num() != 3) continue;
		const float V = FCString::Atof(*F[2]) * Fraction;
		if (FMath::IsNearlyZero(V)) continue;
		if (F[1].Equals(TEXT("pct"), ESearchCase::IgnoreCase))
		{
			InOut.FindOrAdd(FName(*(TEXT("Data.AttrPct.") + F[0]))) += V / 100.f;
		}
		else
		{
			InOut.FindOrAdd(FName(*(TEXT("Data.Attr.") + F[0]))) += V;
		}
	}
}

EDLRarity UDLInventoryRules::GetEntryRarity(const FDLInventoryEntry& E)
{
	switch (E.Kind)
	{
	case EDLEntryKind::Gear:  return E.Item.Rarity;
	case EDLEntryKind::Mount: return E.Mount.Rarity;
	case EDLEntryKind::Relic: return EDLRarity::Legendary;
	case EDLEntryKind::Gem:   return E.Gem.Grade == EDLGemGrade::Legendary ? EDLRarity::Legendary : (E.Gem.Grade == EDLGemGrade::Greater ? EDLRarity::Epic : EDLRarity::Rare);
	default:                  return EDLRarity::Common;
	}
}

bool UDLInventoryRules::SortLess(const FDLInventoryEntry& A, const FDLInventoryEntry& B)
{
	if (A.Kind != B.Kind) return (uint8)A.Kind < (uint8)B.Kind;
	const EDLRarity RA = GetEntryRarity(A), RB = GetEntryRarity(B);
	if (RA != RB) return (uint8)RA > (uint8)RB;
	if (A.Kind == EDLEntryKind::Gear)
	{
		const EDLEquipSlot SA = UDLItemCompareLibrary::GetEquipSlot(A.Item), SB = UDLItemCompareLibrary::GetEquipSlot(B.Item);
		if (SA != SB) return (uint8)SA < (uint8)SB;
		if (A.Item.ItemLevel != B.Item.ItemLevel) return A.Item.ItemLevel > B.Item.ItemLevel;
		if (A.Item.EnchantLevel != B.Item.EnchantLevel) return A.Item.EnchantLevel > B.Item.EnchantLevel;
	}
	if (A.Kind == EDLEntryKind::Gem && A.Gem.Level != B.Gem.Level) return A.Gem.Level > B.Gem.Level;
	return GetEntryDisplayName(A).ToString() < GetEntryDisplayName(B).ToString();
}

namespace DLInvRulesPrivate
{
	static FText LookupStackName(FName StackId, int32 Level)
	{
		// DT_Consumables, DT_SpecialDrops-like rows and DT_Materials_All all have a DisplayName column.
		auto TryTable = [StackId](UDataTable* T) -> FText
		{
			if (!T) return FText::GetEmpty();
			const uint8* Row = T->FindRowUnchecked(StackId);
			if (!Row) return FText::GetEmpty();
			if (const FTextProperty* P = FindFProperty<FTextProperty>(T->GetRowStruct(), TEXT("DisplayName")))
			{
				return P->GetPropertyValue_InContainer(Row);
			}
			return FText::GetEmpty();
		};
		const UDLInventorySettings* S = UDLInventorySettings::Get();
		const UDLLootSettings* LS = GetDefault<UDLLootSettings>();
		for (UDataTable* T : { S->Consumables.LoadSynchronous(), LS->Materials.LoadSynchronous() })
		{
			const FText N = TryTable(T);
			if (!N.IsEmpty()) return N;
		}
		FString Pretty = StackId.ToString();
		Pretty.RemoveFromStart(TEXT("ITEM_"));
		Pretty.RemoveFromStart(TEXT("Mat_"));
		return Level > 0 ? DLLoc::T(FString::Printf(TEXT("%s (Level %d)"), *Pretty, Level)) : DLLoc::T(Pretty);   // localization_sk
	}
}

FText UDLInventoryRules::GetEntryDisplayName(const FDLInventoryEntry& E)
{
	switch (E.Kind)
	{
	case EDLEntryKind::Gear:  return UDLItemCompareLibrary::GetItemDisplayName(E.Item);
	case EDLEntryKind::Mount: return UDLMountLibrary::GetMountDisplayName(E.Mount);
	case EDLEntryKind::Gem:   return DLLoc::T(FString::Printf(TEXT("%s (Level %d)"), *E.Gem.GemId.ToString().Replace(TEXT("Gem_"), TEXT("")), E.Gem.Level));   // localization_sk
	case EDLEntryKind::Relic:
	{
		if (UDataTable* T = UDLInventorySettings::Get()->RelicSpells.LoadSynchronous())
		{
			if (const uint8* Row = T->FindRowUnchecked(E.RelicSkill))
			{
				if (const FStrProperty* P = FindFProperty<FStrProperty>(T->GetRowStruct(), TEXT("DisplayName"))) return DLLoc::T(P->GetPropertyValue_InContainer(Row));   // localization_sk
				if (const FTextProperty* P2 = FindFProperty<FTextProperty>(T->GetRowStruct(), TEXT("DisplayName"))) return P2->GetPropertyValue_InContainer(Row);
			}
		}
		return FText::FromName(E.RelicSkill);
	}
	default: return DLInvRulesPrivate::LookupStackName(E.StackId, E.StackLevel);
	}
}

bool UDLInventoryRules::PassesFilter(const FDLInventoryEntry& E, FName Filter, const FString& Search, int32 MinRarity)
{
	if ((int32)GetEntryRarity(E) < MinRarity) return false;
	static const FName NWeapons(TEXT("Weapons")), NArmor(TEXT("Armor")), NSets(TEXT("Sets")), NNamed(TEXT("Named")), NRelics(TEXT("Relics")), NJunk(TEXT("Junk"));
	if (Filter == NWeapons && !(E.Kind == EDLEntryKind::Gear && (UDLItemCompareLibrary::IsOneHandWeapon(E.Item) || UDLItemCompareLibrary::IsTwoHanded(E.Item) || UDLItemCompareLibrary::GetEquipSlot(E.Item) == EDLEquipSlot::OffHand))) return false;
	if (Filter == NArmor)
	{
		const EDLEquipSlot S = E.Kind == EDLEntryKind::Gear ? UDLItemCompareLibrary::GetEquipSlot(E.Item) : EDLEquipSlot::None;
		if (S < EDLEquipSlot::Helmet || S > EDLEquipSlot::Coat) return false;
	}
	if (Filter == NSets && !(E.Kind == EDLEntryKind::Gear && !E.Item.SetId.IsNone())) return false;
	if (Filter == NNamed && !(E.Kind == EDLEntryKind::Gear && (!E.Item.NamedTheme.IsNone() || !E.Item.UniqueId.IsNone()))) return false;
	if (Filter == NRelics && E.Kind != EDLEntryKind::Relic) return false;
	if (Filter == NJunk && !E.bJunk) return false;
	if (!Search.IsEmpty() && !GetEntryDisplayName(E).ToString().Contains(Search, ESearchCase::IgnoreCase)) return false;
	return true;
}

bool UDLInventoryRules::MatchesJunkRules(const FDLInventoryEntry& E, const TArray<FName>& Rules)
{
	for (const FName& R : Rules)
	{
		if (E.Kind == EDLEntryKind::Stack && R == E.StackId) return true;
		if (E.Kind == EDLEntryKind::Gear)
		{
			// "Magic" = Magic and everything below it. Named/set/legendary-spell items are never auto-junked.
			if (!E.Item.SetId.IsNone() || !E.Item.NamedTheme.IsNone() || !E.Item.UniqueId.IsNone() || !E.Item.LegendarySpell.IsNone()) continue;
			const int64 V = StaticEnum<EDLRarity>()->GetValueByName(FName(*(TEXT("EDLRarity::") + R.ToString())));
			if (V != INDEX_NONE && (int64)E.Item.Rarity <= V) return true;
		}
	}
	return false;
}
