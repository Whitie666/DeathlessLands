// DeathlessLands - server-side loot roller. See DLLootSubsystem.h.
#include "Loot/DLLootSubsystem.h"
#include "Loot/DLLootSettings.h"
#include "Crafting/DLCraftingSubsystem.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLLoot, Log, All);

namespace DLLoot
{
	static const FName RarityNames[6] = { TEXT("Common"), TEXT("Magic"), TEXT("Rare"), TEXT("Epic"), TEXT("Heroic"), TEXT("Legendary") };

	static FString ReadRowString(const UScriptStruct* Struct, const uint8* Row, const TCHAR* Column)
	{
		const FProperty* P = Struct ? Struct->FindPropertyByName(FName(Column)) : nullptr;
		if (!P) return FString();
		if (const FStrProperty* SP = CastField<FStrProperty>(P)) return *SP->ContainerPtrToValuePtr<FString>(Row);
		if (const FNameProperty* NP = CastField<FNameProperty>(P)) return NP->ContainerPtrToValuePtr<FName>(Row)->ToString();
		if (const FTextProperty* TP = CastField<FTextProperty>(P)) return TP->ContainerPtrToValuePtr<FText>(Row)->ToString();
		return FString();
	}

	static int32 ReadRowInt(const UScriptStruct* Struct, const uint8* Row, const TCHAR* Column)
	{
		const FProperty* P = Struct ? Struct->FindPropertyByName(FName(Column)) : nullptr;
		if (const FNumericProperty* NP = CastField<FNumericProperty>(P))
		{
			const void* V = NP->ContainerPtrToValuePtr<void>(Row);
			return NP->IsFloatingPoint() ? FMath::RoundToInt(static_cast<float>(NP->GetFloatingPointPropertyValue(V))) : static_cast<int32>(NP->GetSignedIntPropertyValue(V));
		}
		const FString S = ReadRowString(Struct, Row, Column);
		return S.IsEmpty() ? 0 : FCString::Atoi(*S);
	}

	static bool HasToken(const FString& PipeList, const FString& Token)
	{
		TArray<FString> Parts;
		PipeList.ParseIntoArray(Parts, TEXT("|"));
		return Parts.Contains(Token);
	}

	template <typename T>
	static T* LoadTable(const TSoftObjectPtr<UDataTable>& Soft)
	{
		return Soft.IsNull() ? nullptr : Cast<T>(Soft.LoadSynchronous());
	}

	static EDLRarity ParseRarity(const FString& S, EDLRarity Fallback)
	{
		for (int32 i = 0; i < 6; ++i)
		{
			if (S.Equals(RarityNames[i].ToString(), ESearchCase::IgnoreCase)) return static_cast<EDLRarity>(i);
		}
		return Fallback;
	}
}

bool UDLLootSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Game worlds only (PIE, standalone, dedicated server). Rolls themselves refuse to run on clients.
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void UDLLootSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Rng.Initialize(FPlatformTime::Cycles());
	LoadTables();
	CacheSpellPools();
}

void UDLLootSubsystem::Deinitialize()
{
	WeaponSpellPools.Empty();
	NamedSpellPools.Empty();
	MaterialsBySet.Empty();
	MaterialsByKind.Empty();
	Super::Deinitialize();
}

void UDLLootSubsystem::LoadTables()
{
	const UDLLootSettings* S = GetDefault<UDLLootSettings>();
	Globals = DLLoot::LoadTable<UDataTable>(S->LootGlobals);
	RarityTable = DLLoot::LoadTable<UDataTable>(S->Rarity);
	StatTable = DLLoot::LoadTable<UDataTable>(S->ItemStats);
	BaseTable = DLLoot::LoadTable<UDataTable>(S->ItemBases);
	SourceTable = DLLoot::LoadTable<UDataTable>(S->LootSources);
	RegionTable = DLLoot::LoadTable<UDataTable>(S->RegionLoot);
	FamilyTable = DLLoot::LoadTable<UDataTable>(S->MobFamilyLoot);
	MaterialTable = DLLoot::LoadTable<UDataTable>(S->Materials);
	LegendaryTable = DLLoot::LoadTable<UDataTable>(S->LegendarySpells);
	SkillTable = DLLoot::LoadTable<UDataTable>(S->Skills);
	NamedItemTable = DLLoot::LoadTable<UDataTable>(S->NamedItems);
	// loot_verify: the starting area's and the regions' named items live in their own tables.
	ExtraNamedItemTables.Reset();
	for (const TSoftObjectPtr<UDataTable>& Extra : S->ExtraNamedItemTables)
	{
		if (UDataTable* T = DLLoot::LoadTable<UDataTable>(Extra))
		{
			if (T != NamedItemTable) ExtraNamedItemTables.AddUnique(T);
		}
		else if (!Extra.IsNull())
		{
			UE_LOG(LogDLLoot, Warning, TEXT("Extra named item table %s did not load (not imported or not cooked)."), *Extra.ToString());
		}
	}

	if (!RarityTable || !StatTable || !BaseTable || !SourceTable)
	{
		UE_LOG(LogDLLoot, Error, TEXT("Loot tables missing: set them in Project Settings > Game > DeathlessLands Loot."));
	}

	if (MaterialTable)
	{
		MaterialTable->ForeachRow<FDLMaterialRow>(TEXT("DLLoot"), [this](const FName& Key, const FDLMaterialRow& Row)
		{
			TArray<FString> Sets;
			Row.MaterialSet.ParseIntoArray(Sets, TEXT("|"));
			for (const FString& Set : Sets) MaterialsBySet.FindOrAdd(FName(*Set)).Add(Key);
			if (Row.Region == FName(TEXT("Any")) && Row.DropWeight > 0.f) MaterialsByKind.FindOrAdd(Row.Kind).Add(Key);
		});
	}
}

void UDLLootSubsystem::CacheSpellPools()
{
	if (!SkillTable) return;
	const UScriptStruct* Struct = SkillTable->GetRowStruct();
	for (const TPair<FName, uint8*>& It : SkillTable->GetRowMap())
	{
		const FString Category = DLLoot::ReadRowString(Struct, It.Value, TEXT("Category"));
		const FName Weapon(*DLLoot::ReadRowString(Struct, It.Value, TEXT("Weapon")));
		if (Category == TEXT("Weapon")) WeaponSpellPools.FindOrAdd(Weapon).AddUnique(It.Key);
		else if (Category == TEXT("Named")) NamedSpellPools.FindOrAdd(Weapon).AddUnique(It.Key);
	}
}

float UDLLootSubsystem::GetGlobal(FName Name, float Default) const
{
	const FDLLootGlobalRow* Row = Globals ? Globals->FindRow<FDLLootGlobalRow>(Name, TEXT("DLLoot"), false) : nullptr;
	return Row ? Row->Value : Default;
}

const FDLItemStatRow* UDLLootSubsystem::FindStat(FName StatId) const
{
	return StatTable ? StatTable->FindRow<FDLItemStatRow>(StatId, TEXT("DLLoot"), false) : nullptr;
}

const FDLItemBaseRow* UDLLootSubsystem::FindBase(FName BaseId) const
{
	return BaseTable ? BaseTable->FindRow<FDLItemBaseRow>(BaseId, TEXT("DLLoot"), false) : nullptr;
}

const FDLRarityRow* UDLLootSubsystem::FindRarity(EDLRarity Rarity) const
{
	return RarityTable ? RarityTable->FindRow<FDLRarityRow>(DLLoot::RarityNames[static_cast<int32>(Rarity)], TEXT("DLLoot"), false) : nullptr;
}

// ---------------------------------------------------------------- stat ranges

float UDLLootSubsystem::CurveT(int32 ItemLevel) const
{
	// t = ln(1 + ilvl/K) / ln(1 + 50/K): 0.05 at ilvl 1, 0.39 at 10, 1.0 at 50, 1.34 at 100, 1.70 at 200. No ceiling.
	const float K = FMath::Max(1.f, GetGlobal(TEXT("PercentCurveK"), 10.f));
	return FMath::Loge(1.f + FMath::Max(1, ItemLevel) / K) / FMath::Loge(1.f + 50.f / K);
}

void UDLLootSubsystem::GetStatRange(FName StatId, int32 ItemLevel, float& OutMin, float& OutMax) const
{
	OutMin = OutMax = 0.f;
	const FDLItemStatRow* Stat = FindStat(StatId);
	if (!Stat) return;
	const int32 L = FMath::Max(1, ItemLevel);
	if (Stat->Kind == TEXT("Flat"))
	{
		// value = base x (1 + 0.12 x ilvl); the table stores the ilvl 50 range, so base = v50 / (1 + 0.12 x 50).
		const float K = GetGlobal(TEXT("ILvlFlatScale"), 0.12f);
		const float Scale = (1.f + K * L) / (1.f + K * 50.f);
		OutMin = Stat->Min_ilvl50 * Scale;
		OutMax = Stat->Max_ilvl50 * Scale;
	}
	else
	{
		// Percent and Count grow slowly forever: v1 + (v50 - v1) x t (see CurveT).
		const float T = CurveT(L);
		OutMin = Stat->Min_ilvl1 + (Stat->Min_ilvl50 - Stat->Min_ilvl1) * T;
		OutMax = Stat->Max_ilvl1 + (Stat->Max_ilvl50 - Stat->Max_ilvl1) * T;
	}
}

float UDLLootSubsystem::RollStatValue(const FDLItemStatRow& Stat, int32 ItemLevel, EDLRarity Rarity)
{
	float Min = 0.f, Max = 0.f;
	const int32 L = FMath::Max(1, ItemLevel);
	if (Stat.Kind == TEXT("Flat"))
	{
		const float K = GetGlobal(TEXT("ILvlFlatScale"), 0.12f);
		const float Scale = (1.f + K * L) / (1.f + K * 50.f);
		Min = Stat.Min_ilvl50 * Scale;
		Max = Stat.Max_ilvl50 * Scale;
	}
	else
	{
		const float T = CurveT(L);
		Min = Stat.Min_ilvl1 + (Stat.Min_ilvl50 - Stat.Min_ilvl1) * T;
		Max = Stat.Max_ilvl1 + (Stat.Max_ilvl50 - Stat.Max_ilvl1) * T;
	}
	const FDLRarityRow* R = FindRarity(Rarity);
	const float P = R ? Rng.FRandRange(R->BandMin, R->BandMax) : Rng.FRand();
	float V = Min + (Max - Min) * P; // Legendary band reaches 1.10, past the normal max
	if (Stat.Kind == TEXT("Percent")) V = FMath::RoundToFloat(V * 10.f) / 10.f;
	else V = FMath::Max(1.f, static_cast<float>(FMath::RoundToInt(V)));
	return V;
}

// ---------------------------------------------------------------- rarity

EDLRarity UDLLootSubsystem::RollRarity(const float Weights[6], EDLRarity MinRarity, float RarePlusMult, int32 DryDrops)
{
	// Bad-luck protection: only after LegendaryPityStartAfter dry drops, then +LegendaryPityPerDrop each.
	const float LegendaryPity = FMath::Max(0, DryDrops - static_cast<int32>(GetGlobal(TEXT("LegendaryPityStartAfter"), 400.f))) * GetGlobal(TEXT("LegendaryPityPerDrop"), 0.0001f);
	if (Weights[5] > 0.f && LegendaryPity > 0.f && Rng.FRand() < LegendaryPity)
	{
		return EDLRarity::Legendary;
	}
	float W[6];
	float Total = 0.f;
	for (int32 i = 0; i < 6; ++i)
	{
		W[i] = (i < static_cast<int32>(MinRarity)) ? 0.f : Weights[i] * (i >= 2 ? RarePlusMult : 1.f);
		Total += W[i];
	}
	if (Total <= 0.f) return MinRarity;
	float Pick = Rng.FRand() * Total;
	for (int32 i = 0; i < 6; ++i)
	{
		if (Pick < W[i]) return static_cast<EDLRarity>(i);
		Pick -= W[i];
	}
	return EDLRarity::Common;
}

// ---------------------------------------------------------------- items

FName UDLLootSubsystem::PickBase(int32 ItemLevel, EDLRarity Rarity)
{
	if (!BaseTable) return NAME_None;
	const bool bWeapon = Rng.FRand() < GetGlobal(TEXT("WeaponDropShare"), 0.4f);
	const bool bTwoHand = Rng.FRand() < GetGlobal(TEXT("TwoHandShareOfWeapons"), 0.4f);
	TArray<TPair<FName, float>> Pool;
	float Total = 0.f;
	BaseTable->ForeachRow<FDLItemBaseRow>(TEXT("DLLoot"), [&](const FName& Key, const FDLItemBaseRow& Row)
	{
		if (Row.MinILvl > ItemLevel) return;
		if (Row.Category == TEXT("Underwear")) return; // base underwear: given to every hero, never loot
		if (Row.MinRarity > Rarity) return;            // accessory headgear: Rare or better only
		if (bWeapon != (Row.Category == TEXT("Weapon"))) return;
		if (bWeapon && bTwoHand != (Row.Hands == 2)) return;
		Pool.Emplace(Key, Row.DropWeight);
		Total += Row.DropWeight;
	});
	float Pick = Rng.FRand() * Total;
	for (const TPair<FName, float>& P : Pool)
	{
		if (Pick < P.Value) return P.Key;
		Pick -= P.Value;
	}
	return Pool.Num() ? Pool.Last().Key : NAME_None;
}

TArray<FString> UDLLootSubsystem::SlotTokens(const FDLItemBaseRow& Base) const
{
	TArray<FString> T;
	if (Base.Category == TEXT("Weapon"))
	{
		T.Add(TEXT("Weapon"));
		T.Add(Base.WeaponType);
	}
	else
	{
		T.Add(Base.Slot);
	}
	return T;
}

void UDLLootSubsystem::RollAffixes(FDLItemInstance& Item, const FDLItemBaseRow& Base, int32 Count, const TArray<FName>* OnlyFrom)
{
	if (!StatTable || Count <= 0) return;
	const TArray<FString> Tokens = SlotTokens(Base);
	for (int32 n = 0; n < Count; ++n)
	{
		TArray<TPair<FName, float>> Pool;
		float Total = 0.f;
		StatTable->ForeachRow<FDLItemStatRow>(TEXT("DLLoot"), [&](const FName& Key, const FDLItemStatRow& Row)
		{
			if (!Row.IsAffix || Row.Weight <= 0.f || Row.MinRarity > Item.Rarity) return;
			if (OnlyFrom && OnlyFrom->Num() > 0 && !OnlyFrom->Contains(Key)) return;
			if (Item.Affixes.ContainsByPredicate([&](const FDLRolledStat& S) { return S.StatId == Key; })) return;
			bool bAllowed = false, bFav = false;
			for (const FString& Tok : Tokens)
			{
				bAllowed |= DLLoot::HasToken(Row.AllowedOn, Tok);
				bFav |= DLLoot::HasToken(Row.FavouredOn, Tok);
			}
			if (!bAllowed) return;
			const float W = Row.Weight * (bFav ? 2.f : 1.f);
			Pool.Emplace(Key, W);
			Total += W;
		});
		if (Pool.Num() == 0) return;
		float Pick = Rng.FRand() * Total;
		FName Chosen = Pool.Last().Key;
		for (const TPair<FName, float>& P : Pool)
		{
			if (Pick < P.Value) { Chosen = P.Key; break; }
			Pick -= P.Value;
		}
		if (const FDLItemStatRow* Row = FindStat(Chosen))
		{
			Item.Affixes.Add(FDLRolledStat(Chosen, RollStatValue(*Row, Item.ItemLevel, Item.Rarity)));
		}
	}
}

void UDLLootSubsystem::RollSpells(FDLItemInstance& Item, const FDLItemBaseRow& Base)
{
	if (Base.Category != TEXT("Weapon")) return;
	const TArray<FName>* Pool = !Item.NamedTheme.IsNone() ? NamedSpellPools.Find(Item.NamedTheme) : WeaponSpellPools.Find(FName(*Base.WeaponType));
	if (Pool && Pool->Num() > 0)
	{
		const int32 Want = FMath::Min(Base.Hands == 2 ? 2 : 1, Pool->Num());
		TArray<FName> Bag = *Pool;
		for (int32 i = 0; i < Want; ++i) // 2h: always two different spells
		{
			const int32 Idx = Rng.RandRange(0, Bag.Num() - 1);
			Item.GrantedSpells.Add(Bag[Idx]);
			Bag.RemoveAtSwap(Idx);
		}
	}
	if (Item.Rarity == EDLRarity::Legendary && LegendaryTable)
	{
		const TArray<FName> Names = LegendaryTable->GetRowNames();
		if (Names.Num()) Item.LegendarySpell = Names[Rng.RandRange(0, Names.Num() - 1)];
	}
}

// ---------------------------------------------------------------- crafting helpers

FName UDLLootSubsystem::PickBaseFor(int32 ItemLevel, FName WeaponTypeOrSlot, EDLRarity Rarity)
{
	if (WeaponTypeOrSlot.IsNone() || !BaseTable) return PickBase(ItemLevel, Rarity);
	const FString Want = WeaponTypeOrSlot.ToString();
	TArray<TPair<FName, float>> Pool;
	float Total = 0.f;
	BaseTable->ForeachRow<FDLItemBaseRow>(TEXT("DLLoot"), [&](const FName& Key, const FDLItemBaseRow& Row)
	{
		if (Row.MinILvl > ItemLevel) return;
		if (Row.Category == TEXT("Underwear")) return; // never crafted or bought
		if (Row.MinRarity > Rarity) return;
		const bool bMatch = Row.Category == TEXT("Weapon") ? Row.WeaponType.Equals(Want, ESearchCase::IgnoreCase) : Row.Slot.Equals(Want, ESearchCase::IgnoreCase);
		if (!bMatch) return;
		Pool.Emplace(Key, FMath::Max(1.f, Row.DropWeight));
		Total += FMath::Max(1.f, Row.DropWeight);
	});
	float Pick = Rng.FRand() * Total;
	for (const TPair<FName, float>& P : Pool)
	{
		if (Pick < P.Value) return P.Key;
		Pick -= P.Value;
	}
	return Pool.Num() ? Pool.Last().Key : NAME_None;
}

bool UDLLootSubsystem::AddAffixFrom(FDLItemInstance& Item, const TArray<FName>& OnlyFrom)
{
	const FDLItemBaseRow* Base = FindBase(Item.BaseId);
	if (!Base) return false;
	const int32 Before = Item.Affixes.Num();
	RollAffixes(Item, *Base, 1, &OnlyFrom);
	return Item.Affixes.Num() > Before;
}

float UDLLootSubsystem::RollAffixValue(FName StatId, int32 ItemLevel, EDLRarity Rarity)
{
	const FDLItemStatRow* Row = FindStat(StatId);
	return Row ? RollStatValue(*Row, ItemLevel, Rarity) : 0.f;
}

bool UDLLootSubsystem::SwapGrantedSpell(FDLItemInstance& Item, int32 SpellIndex)
{
	const FDLItemBaseRow* Base = FindBase(Item.BaseId);
	if (!Base || !Item.GrantedSpells.IsValidIndex(SpellIndex)) return false;
	const TArray<FName>* Pool = !Item.NamedTheme.IsNone() ? NamedSpellPools.Find(Item.NamedTheme) : WeaponSpellPools.Find(FName(*Base->WeaponType));
	if (!Pool) return false;
	TArray<FName> Bag;
	for (const FName& S : *Pool)
	{
		if (!Item.GrantedSpells.Contains(S)) Bag.Add(S); // never the same spell, never a duplicate of the other hand's spell
	}
	if (Bag.Num() == 0) return false;
	Item.GrantedSpells[SpellIndex] = Bag[Rng.RandRange(0, Bag.Num() - 1)];
	return true;
}

FName UDLLootSubsystem::PickLegendarySpell()
{
	if (!LegendaryTable) return NAME_None;
	const TArray<FName> Names = LegendaryTable->GetRowNames();
	return Names.Num() ? Names[Rng.RandRange(0, Names.Num() - 1)] : NAME_None;
}

FDLItemInstance UDLLootSubsystem::RollItem(EDLRarity Rarity, int32 ItemLevel, FName BaseId)
{
	FDLItemInstance Item;
	if (BaseId.IsNone()) BaseId = PickBase(ItemLevel, Rarity);
	const FDLItemBaseRow* Base = FindBase(BaseId);
	// A base asked for by name (console, upgrades of an existing item) is never below its own floor.
	if (Base && Rarity < Base->MinRarity) Rarity = Base->MinRarity;
	const FDLRarityRow* R = FindRarity(Rarity);
	if (!Base || !R) return Item;

	Item.ItemId = FGuid::NewGuid();
	Item.BaseId = BaseId;
	Item.Rarity = Rarity;
	Item.ItemLevel = FMath::Max(1, ItemLevel);
	Item.LookSeed = Rng.RandHelper(MAX_int32);

	const float K = GetGlobal(TEXT("ILvlFlatScale"), 0.12f);
	const float Flat = 1.f + K * Item.ItemLevel;
	if (Base->BaseDefense > 0.f) Item.Implicits.Add(FDLRolledStat(FName(TEXT("Defense")), FMath::RoundToFloat(Base->BaseDefense * Flat)));
	if (Base->Category == TEXT("Weapon") && Base->BaseDamage > 0.f) Item.Implicits.Add(FDLRolledStat(FName(TEXT("WeaponDamage")), FMath::RoundToFloat(Base->BaseDamage * Flat)));
	if (!Base->ImplicitStat.IsNone() && Base->ImplicitStat != FName(TEXT("WeaponDamage")))
	{
		const FDLItemStatRow* IS = FindStat(Base->ImplicitStat);
		const bool bFlat = IS && IS->Kind == TEXT("Flat");
		const float T = CurveT(Item.ItemLevel);
		const float V = bFlat ? FMath::RoundToFloat(Base->ImplicitBase * Flat) : FMath::RoundToFloat(Base->ImplicitBase * (1.f + T) * 10.f) / 10.f;
		Item.Implicits.Add(FDLRolledStat(Base->ImplicitStat, V));
	}

	// Named theme (3% of Rare+ weapons) and set tag (10% of Rare+ armor)
	const UDLLootSettings* S = GetDefault<UDLLootSettings>();
	if (Rarity >= EDLRarity::Rare)
	{
		if (Base->Category == TEXT("Weapon") && S->NamedThemes.Num() && Rng.FRand() < GetGlobal(TEXT("NamedWeaponChanceRarePlus"), 0.03f))
		{
			Item.NamedTheme = S->NamedThemes[Rng.RandRange(0, S->NamedThemes.Num() - 1)];
		}
		if (Base->Category == TEXT("Armor") && S->ArmorSetIds.Num() && Rng.FRand() < GetGlobal(TEXT("SetPieceChanceRarePlusArmor"), 0.1f))
		{
			Item.SetId = S->ArmorSetIds[Rng.RandRange(0, S->ArmorSetIds.Num() - 1)];
		}
	}

	RollAffixes(Item, *Base, Rng.RandRange(R->AffixMin, R->AffixMax));
	Item.SocketCount = FMath::Clamp(Rng.RandRange(R->SocketsMin, R->SocketsMax), 0, Base->MaxSockets);
	RollSpells(Item, *Base);
	return Item;
}

FDLItemInstance UDLLootSubsystem::RollNamedItem(FName NamedItemId, int32 FallbackLevel)
{
	FDLItemInstance Item;
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || NamedItemId.IsNone()) return Item;
	const UScriptStruct* Struct = nullptr;
	const uint8* Row = nullptr;
	if (!FindNamedItemRow(NamedItemId, Struct, Row))
	{
		UE_LOG(LogDLLoot, Warning, TEXT("Named item %s: no row in DT_NamedItems or ExtraNamedItemTables (Project Settings > Game > DeathlessLands Loot)"), *NamedItemId.ToString());
		return Item;
	}
	const EDLRarity Rarity = DLLoot::ParseRarity(DLLoot::ReadRowString(Struct, Row, TEXT("Rarity")).TrimStartAndEnd(), EDLRarity::Rare);
	FString SlotOrType = DLLoot::ReadRowString(Struct, Row, TEXT("SlotOrType")).TrimStartAndEnd();
	if (SlotOrType.IsEmpty()) SlotOrType = DLLoot::ReadRowString(Struct, Row, TEXT("Slot")).TrimStartAndEnd();
	SlotOrType = NormalizeNamedSlot(SlotOrType);   // loot_verify: "Dagger (1h)" -> "Dagger"
	const int32 RowLevel = DLLoot::ReadRowInt(Struct, Row, TEXT("ItemLevel"));
	const int32 ILvl = FMath::Max(1, RowLevel > 0 ? RowLevel : FallbackLevel);

	FName BaseId = SlotOrType.IsEmpty() ? NAME_None : PickBaseFor(ILvl, FName(*SlotOrType), Rarity);
	if (BaseId.IsNone())
	{
		// No DT_ItemBases row for that slot / weapon type at this level: still drop the unique item, on any base.
		UE_LOG(LogDLLoot, Warning, TEXT("Named item %s: no item base for '%s' at ilvl %d, using a random base"), *NamedItemId.ToString(), *SlotOrType, ILvl);
		BaseId = PickBase(ILvl, Rarity);
	}
	Item = RollItem(Rarity, ILvl, BaseId);
	if (Item.IsValid()) Item.UniqueId = NamedItemId;
	return Item;
}

bool UDLLootSubsystem::FindNamedItemRow(FName NamedItemId, const UScriptStruct*& OutStruct, const uint8*& OutRow) const
{
	OutStruct = nullptr;
	OutRow = nullptr;
	if (NamedItemId.IsNone()) return false;
	auto TryTable = [&](const UDataTable* T) -> bool
	{
		const uint8* R = T ? T->GetRowMap().FindRef(NamedItemId) : nullptr;
		if (!R) return false;
		OutStruct = T->GetRowStruct();
		OutRow = R;
		return true;
	};
	if (TryTable(NamedItemTable)) return true;
	for (const TObjectPtr<UDataTable>& T : ExtraNamedItemTables)
	{
		if (TryTable(T)) return true;
	}
	return false;
}

FString UDLLootSubsystem::NormalizeNamedSlot(const FString& SlotOrType)
{
	FString S = SlotOrType.TrimStartAndEnd();
	int32 Paren = INDEX_NONE;
	if (S.FindChar(TEXT('('), Paren)) S = S.Left(Paren).TrimStartAndEnd();
	if (S.IsEmpty()) return S;
	for (const TPair<FString, FString>& It : GetDefault<UDLLootSettings>()->NamedSlotAliases)
	{
		if (It.Key.Equals(S, ESearchCase::IgnoreCase)) return It.Value;
	}
	return S;
}

bool UDLLootSubsystem::HasBaseFor(const FString& Want) const
{
	if (!BaseTable || Want.IsEmpty()) return false;
	bool bFound = false;
	BaseTable->ForeachRow<FDLItemBaseRow>(TEXT("DLLoot"), [&](const FName&, const FDLItemBaseRow& Row)
	{
		if (bFound || Row.Category == TEXT("Underwear")) return;
		bFound = Row.Category == TEXT("Weapon") ? Row.WeaponType.Equals(Want, ESearchCase::IgnoreCase) : Row.Slot.Equals(Want, ESearchCase::IgnoreCase);
	});
	return bFound;
}

int32 UDLLootSubsystem::NumMaterialsInSet(FName MaterialSet) const
{
	const TArray<FName>* Pool = MaterialsBySet.Find(MaterialSet);
	return Pool ? Pool->Num() : 0;
}

int32 UDLLootSubsystem::NumMaterialsOfKind(const FString& Kind) const
{
	const TArray<FName>* Pool = MaterialsByKind.Find(Kind);
	return Pool ? Pool->Num() : 0;
}

const FDLLootSourceRow* UDLLootSubsystem::FindLootSource(FName Row) const
{
	return (!Row.IsNone() && SourceTable) ? SourceTable->FindRow<FDLLootSourceRow>(Row, TEXT("DLLoot"), false) : nullptr;
}

void UDLLootSubsystem::RerollAffixValues(FDLItemInstance& Item)
{
	for (FDLRolledStat& A : Item.Affixes)
	{
		if (const FDLItemStatRow* Row = FindStat(A.StatId)) A.Value = RollStatValue(*Row, Item.ItemLevel, Item.Rarity);
	}
}

bool UDLLootSubsystem::RaiseRarity(FDLItemInstance& Item)
{
	if (Item.Rarity == EDLRarity::Legendary) return false;
	const FDLItemBaseRow* Base = FindBase(Item.BaseId);
	Item.Rarity = static_cast<EDLRarity>(static_cast<int32>(Item.Rarity) + 1);
	const FDLRarityRow* R = FindRarity(Item.Rarity);
	if (!Base || !R) return false;
	const int32 Target = Rng.RandRange(R->AffixMin, R->AffixMax);
	if (Item.Affixes.Num() < Target) RollAffixes(Item, *Base, Target - Item.Affixes.Num());
	Item.SocketCount = FMath::Clamp(FMath::Max(Item.SocketCount, R->SocketsMin), 0, Base->MaxSockets);
	if (Item.Rarity == EDLRarity::Legendary && Base->Category == TEXT("Weapon") && LegendaryTable && Item.LegendarySpell.IsNone())
	{
		const TArray<FName> Names = LegendaryTable->GetRowNames();
		if (Names.Num()) Item.LegendarySpell = Names[Rng.RandRange(0, Names.Num() - 1)];
	}
	return true;
}

// ---------------------------------------------------------------- stacks

int32 UDLLootSubsystem::RollStoneLevel(const FString& Weights)
{
	TArray<FString> Parts;
	Weights.ParseIntoArray(Parts, TEXT("|"));
	float Total = 0.f;
	TArray<TPair<int32, float>> W;
	for (const FString& P : Parts)
	{
		FString L, Wt;
		if (P.Split(TEXT(":"), &L, &Wt))
		{
			W.Emplace(FCString::Atoi(*L), FCString::Atof(*Wt));
			Total += W.Last().Value;
		}
	}
	float Pick = Rng.FRand() * Total;
	for (const TPair<int32, float>& E : W)
	{
		if (Pick < E.Value) return E.Key;
		Pick -= E.Value;
	}
	return 1;
}

FName UDLLootSubsystem::PickMaterial(FName MaterialSet, const FString& Kind)
{
	const TArray<FName>* Pool = !MaterialSet.IsNone() ? MaterialsBySet.Find(MaterialSet) : MaterialsByKind.Find(Kind);
	if (!Pool || Pool->Num() == 0) return NAME_None;
	return (*Pool)[Rng.RandRange(0, Pool->Num() - 1)];
}

void UDLLootSubsystem::AddStack(FDLLootResult& R, FName Id, int32 Count, int32 Level)
{
	if (Id.IsNone() || Count <= 0) return;
	for (FDLStackDrop& S : R.Stacks)
	{
		if (S.ItemId == Id && S.Level == Level) { S.Count += Count; return; }
	}
	R.Stacks.Add(FDLStackDrop(Id, Count, Level));
}

// ---------------------------------------------------------------- full drop

FDLLootResult UDLLootSubsystem::RollLoot(const FDLLootContext& Ctx)
{
	FDLLootResult R;
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !SourceTable) return R;

	const FDLMobFamilyLootRow* Fam = (!Ctx.FamilyRow.IsNone() && FamilyTable) ? FamilyTable->FindRow<FDLMobFamilyLootRow>(Ctx.FamilyRow, TEXT("DLLoot"), false) : nullptr;
	const FName SourceName = (Fam && !Fam->LootSource.IsNone()) ? Fam->LootSource : Ctx.LootSource;
	const FDLLootSourceRow* Src = SourceTable->FindRow<FDLLootSourceRow>(SourceName, TEXT("DLLoot"), false);
	if (!Src) { UE_LOG(LogDLLoot, Warning, TEXT("Unknown loot source %s"), *SourceName.ToString()); return R; }
	const FDLRegionLootRow* Reg = (!Ctx.Region.IsNone() && RegionTable) ? RegionTable->FindRow<FDLRegionLootRow>(Ctx.Region, TEXT("DLLoot"), false) : nullptr;

	R.bPersonal = Src->PersonalLoot;
	const int32 ILvl = FMath::Max(1, Ctx.Level + Src->ILvlBonus + (Reg ? Reg->ILvlOffset : 0));

	// Weights: family row overrides the tier defaults
	const float Weights[6] = {
		Fam ? Fam->W_Common : Src->W_Common, Fam ? Fam->W_Magic : Src->W_Magic, Fam ? Fam->W_Rare : Src->W_Rare,
		Fam ? Fam->W_Epic : Src->W_Epic, Fam ? Fam->W_Heroic : Src->W_Heroic, Fam ? Fam->W_Legendary : Src->W_Legendary };
	const EDLRarity MinRarity = Fam ? Fam->MinRarity : Src->MinRarity;

	// Magic Find: 100% doubles Rare+; half value past the 200% soft cap. Region bonus multiplies on top.
	const float SoftCap = GetGlobal(TEXT("MagicFindSoftCap"), 2.f);
	const float MF = Ctx.MagicFind <= SoftCap ? Ctx.MagicFind : SoftCap + (Ctx.MagicFind - SoftCap) * 0.5f;
	const float RarePlusMult = (1.f + MF * GetGlobal(TEXT("MagicFindRarePlusMult"), 1.f)) * (1.f + (Reg ? Reg->RarityBonus : 0.f));

	// Group drop bonus (shared loot only; raids and personal loot use their own counts)
	float GroupMult = 1.f;
	if (!Src->PersonalLoot && Src->Tier != TEXT("RaidBoss"))
	{
		GroupMult += FMath::Min(GetGlobal(TEXT("GroupExtraDropPerPlayer"), 0.5f) * FMath::Max(0, Ctx.NearbyPlayers - 1), GetGlobal(TEXT("GroupExtraDropMax"), 1.5f));
	}

	// ---- items
	const float ItemChance = Fam ? Fam->ItemChance : Src->ItemChance;
	int32 Count = 0;
	if (ItemChance >= 1.f)
	{
		const float Base = static_cast<float>(Rng.RandRange(Src->ItemsMin, FMath::Max(Src->ItemsMin, Fam && Fam->MaxItems > 0 ? Fam->MaxItems : Src->ItemsMax)));
		const float Scaled = Base * GroupMult;
		Count = FMath::FloorToInt(Scaled) + (Rng.FRand() < FMath::Frac(Scaled) ? 1 : 0);
	}
	else if (ItemChance > 0.f)
	{
		const int32 Rolls = FMath::FloorToInt(GroupMult) + (Rng.FRand() < FMath::Frac(GroupMult) ? 1 : 0);
		for (int32 i = 0; i < Rolls; ++i) Count += (Rng.FRand() < ItemChance) ? 1 : 0;
	}

	int32 Dry = Ctx.LegendaryDryDrops;
	for (int32 i = 0; i < Count; ++i)
	{
		const EDLRarity Rar = RollRarity(Weights, MinRarity, RarePlusMult, Dry);
		Dry = (Rar == EDLRarity::Legendary) ? 0 : Dry + 1;
		FDLItemInstance Item = RollItem(Rar, ILvl);
		if (Item.IsValid()) R.Items.Add(MoveTemp(Item));
	}

	// Guarantees: "at least N items of X" upgrades the lowest rolls; then the boss's legendary roll.
	if (Src->GuaranteedCount > 0 && R.Items.Num() > 0)
	{
		const EDLRarity Floor = DLLoot::ParseRarity(Src->GuaranteedMinRarity, EDLRarity::Epic);
		int32 Have = 0;
		for (const FDLItemInstance& It : R.Items) Have += (It.Rarity >= Floor) ? 1 : 0;
		for (FDLItemInstance& It : R.Items)
		{
			if (Have >= Src->GuaranteedCount) break;
			if (It.Rarity < Floor) { It = RollItem(Floor, ILvl, It.BaseId); ++Have; }
		}
	}
	if (Src->LegendaryGuaranteedRoll > 0.f && R.Items.Num() > 0 && Rng.FRand() < Src->LegendaryGuaranteedRoll)
	{
		FDLItemInstance* Target = R.Items.FindByPredicate([](const FDLItemInstance& It) { return It.Rarity != EDLRarity::Legendary; });
		if (Target) *Target = RollItem(EDLRarity::Legendary, ILvl, Target->BaseId);
	}
	for (const FDLItemInstance& It : R.Items)
	{
		(It.Rarity == EDLRarity::Legendary ? R.LegendaryDropped : R.NonLegendaryDropped)++;
	}
	R.DryDropsAfter = R.LegendaryDropped > 0 ? 0 : Dry;

	// ---- gold (min 100 per mob, never below)
	if (Src->GoldMax > 0)
	{
		const int64 Raw = Rng.RandRange(Src->GoldMin, Src->GoldMax) + static_cast<int64>(Src->GoldPerLevel) * Ctx.Level;
		const double Mult = (1.0 + Ctx.GoldFind) * (1.0 + (Reg ? Reg->GoldBonus : 0.f));
		R.Gold = FMath::Max<int64>(static_cast<int64>(GetGlobal(TEXT("MinGoldPerMob"), 100.f)), static_cast<int64>(Raw * Mult));
	}

	// ---- materials
	const float MatMult = 1.f + Ctx.MaterialFind;
	const int32 MatRolls = FMath::RoundToInt(Rng.RandRange(Src->MatRollsMin, Src->MatRollsMax) * MatMult);
	const FName FamSet = Fam ? Fam->MaterialSet : NAME_None;
	const float FamChance = Fam ? Fam->MaterialChance : Src->FamilyChance;
	for (int32 i = 0; i < MatRolls; ++i)
	{
		if (Rng.FRand() < Src->ScrapChance) AddStack(R, PickMaterial(NAME_None, TEXT("Scrap")), 1);
		if (!FamSet.IsNone() && Rng.FRand() < FamChance) AddStack(R, PickMaterial(FamSet, FString()), 1);
	}
	if (Rng.FRand() < Src->EssenceChance) AddStack(R, PickMaterial(NAME_None, TEXT("Essence")), 1);
	if (Src->DungeonShardMax > 0) AddStack(R, TEXT("Mat_ShardOfDepths"), Rng.RandRange(Src->DungeonShardMin, Src->DungeonShardMax));
	if (Rng.FRand() < Src->BossCoreChance) AddStack(R, TEXT("Mat_BossCore"), 1);

	// ---- specials
	const float Reroll = Fam ? Fam->RerollCrystalChance : Src->RerollCrystalChance;  // not affected by Magic Find
	if (Rng.FRand() < Reroll) AddStack(R, TEXT("ITEM_RerollCrystal"), Rng.RandRange(Src->RerollMin, Src->RerollMax));
	const float Stone = Fam ? Fam->StoneOfEnchantChance : Src->StoneChance;
	if (Rng.FRand() < Stone)
	{
		for (int32 i = 0; i < FMath::Max(1, Src->StoneCount); ++i)
		{
			const int32 L = RollStoneLevel(Src->StoneLevelWeights);
			AddStack(R, FName(*FString::Printf(TEXT("ITEM_StoneOfEnchant_L%d"), FMath::Clamp(L, 1, 7))), 1, L);
		}
	}
	if (Rng.FRand() < Src->EliteSigilChance) AddStack(R, TEXT("ITEM_EliteSigil"), Rng.RandRange(Src->SigilMin, Src->SigilMax));
	if (Rng.FRand() < (Fam ? Fam->ResetScrollChance : Src->ResetScrollChance)) AddStack(R, TEXT("ITEM_ResetScroll"), 1);
	if (Rng.FRand() < Src->DefenseChance)
	{
		// A real, placeable town defense (DEF_<Row>_Q<n>, the same id crafting makes); stack Level = drop level.
		UDLCraftingSubsystem* DefCraft = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
		const FName DefId = DefCraft ? DefCraft->RollDefenseStack() : NAME_None;
		if (DefId.IsNone()) AddStack(R, TEXT("ITEM_MysteryDefense"), 1);
		else AddStack(R, DefId, 1, FMath::Max(1, Ctx.Level));
	}
	for (int32 i = 0; i < Src->SupportGemCount; ++i)
	{
		if (Rng.FRand() < Src->SupportGemChance)
		{
			// grade: 0 Normal, 1 Greater (1 in 10), 2 Legendary support (1 in 100, bosses only)
			const bool bBoss = Src->Tier.Contains(TEXT("Boss"));
			const float G = Rng.FRand();
			const int32 Grade = (bBoss && G < 0.01f) ? 2 : (G < 0.1f ? 1 : 0);
			AddStack(R, TEXT("ITEM_SupportGem"), 1, Grade);
		}
	}
	R.bMount = Rng.FRand() < (Fam ? Fam->MountChance : Src->MountChance);
	R.bRelicSpell = Rng.FRand() < Src->RelicSpellChance;
	return R;
}

FDLLootResult UDLLootSubsystem::RollPersonalBonus(const FDLLootContext& Ctx, int32 Rolls)
{
	FDLLootResult R;
	R.bPersonal = true;
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || Ctx.NearbyPlayers < 2) return R; // group play only
	const FDLMobFamilyLootRow* Fam = (!Ctx.FamilyRow.IsNone() && FamilyTable) ? FamilyTable->FindRow<FDLMobFamilyLootRow>(Ctx.FamilyRow, TEXT("DLLoot"), false) : nullptr;
	for (int32 i = 0; i < Rolls; ++i)
	{
		if (Rng.FRand() < GetGlobal(TEXT("PersonalBonus_Gold_Chance"), 0.75f))
		{
			R.Gold += Rng.RandRange(static_cast<int32>(GetGlobal(TEXT("PersonalBonus_Gold_Min"), 100.f)), static_cast<int32>(GetGlobal(TEXT("PersonalBonus_Gold_Max"), 200.f)));
		}
		if (Fam && Rng.FRand() < GetGlobal(TEXT("PersonalBonus_Material_Chance"), 0.2f)) AddStack(R, PickMaterial(Fam->MaterialSet, FString()), 1);
		if (Rng.FRand() < GetGlobal(TEXT("PersonalBonus_Stone_Chance"), 0.03f)) AddStack(R, TEXT("ITEM_StoneOfEnchant_L1"), 1, 1);
		if (Rng.FRand() < GetGlobal(TEXT("PersonalBonus_Reroll_Chance"), 0.02f)) AddStack(R, TEXT("ITEM_RerollCrystal"), 1);
	}
	return R;
}
