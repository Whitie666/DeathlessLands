// DeathlessLands - gear comparison helpers. See DLItemCompareLibrary.h.
#include "Loot/DLItemCompareLibrary.h"
#include "Core/DLGameData.h"   // cook_list pack: BaseAttacksPerSecond (Whitie 8 Dec: +50%)
#include "Localization/DLLoc.h"   // localization_sk
#include "Loot/DLLootSettings.h"
#include "Engine/DataTable.h"
#include "UObject/UnrealType.h"

namespace DLCompare
{
	static const UDataTable* Stats() { return GetDefault<UDLLootSettings>()->ItemStats.LoadSynchronous(); }
	static const UDataTable* Bases() { return GetDefault<UDLLootSettings>()->ItemBases.LoadSynchronous(); }

	static const FDLItemBaseRow* Base(const FDLItemInstance& Item)
	{
		const UDataTable* T = Bases();
		return T ? T->FindRow<FDLItemBaseRow>(Item.BaseId, TEXT("DLCompare"), false) : nullptr;
	}

	static const FDLItemStatRow* Stat(FName Id)
	{
		const UDataTable* T = Stats();
		return T ? T->FindRow<FDLItemStatRow>(Id, TEXT("DLCompare"), false) : nullptr;
	}

	static void Add(TMap<FName, float>& Into, const TMap<FName, float>& From)
	{
		for (const TPair<FName, float>& P : From) Into.FindOrAdd(P.Key) += P.Value;
	}

	/** A named monster item's name from DT_NamedItems (column ItemName, or DisplayName); empty when not found. */
	static FString NamedItemName(FName UniqueId)
	{
		const UDataTable* T = UniqueId.IsNone() ? nullptr : GetDefault<UDLLootSettings>()->NamedItems.LoadSynchronous();
		const uint8* Row = T ? T->GetRowMap().FindRef(UniqueId) : nullptr;
		if (!Row) return FString();
		static const TCHAR* const Columns[] = { TEXT("ItemName"), TEXT("DisplayName") };
		for (const TCHAR* Column : Columns)
		{
			const FProperty* P = T->GetRowStruct()->FindPropertyByName(FName(Column));
			if (const FStrProperty* SP = CastField<FStrProperty>(P)) return *SP->ContainerPtrToValuePtr<FString>(Row);
			if (const FTextProperty* TP = CastField<FTextProperty>(P)) return TP->ContainerPtrToValuePtr<FText>(Row)->ToString();
		}
		return FString();
	}

	static FString Number(float V, bool bPercent)
	{
		const float A = FMath::Abs(V);
		if (bPercent || !FMath::IsNearlyEqual(A, FMath::RoundToFloat(A), 0.01f)) return FString::SanitizeFloat(FMath::RoundToFloat(A * 10.f) / 10.f);
		return FString::FromInt(FMath::RoundToInt(A));
	}
}

TMap<FName, float> UDLItemCompareLibrary::GetItemStats(const FDLItemInstance& Item)
{
	TMap<FName, float> Out;
	if (!Item.IsValid()) return Out;
	const float Ench = 1.f + 0.05f * Item.EnchantLevel; // DT_LootGlobals EnchantStatPerLevel
	for (const FDLRolledStat& S : Item.Implicits) Out.FindOrAdd(S.StatId) += S.Value * Ench;
	for (const FDLRolledStat& S : Item.Affixes)
	{
		const FDLItemStatRow* Row = DLCompare::Stat(S.StatId);
		const bool bCount = Row && Row->Kind == TEXT("Count");
		Out.FindOrAdd(S.StatId) += bCount ? S.Value : S.Value * Ench; // counts (+1 dodge charge) don't scale
	}
	if (const FDLItemBaseRow* B = DLCompare::Base(Item))
	{
		if (B->Category == TEXT("Weapon"))
		{
			Out.Add(TEXT("AttacksPerSecond"), DLGameData::BaseAttacksPerSecond * B->SpeedMult * (1.f + Out.FindRef(TEXT("AttackSpeedPct")) / 100.f));
			Out.Add(TEXT("Reach"), B->Reach_m);
		}
	}
	if (Item.SocketCount > 0) Out.Add(TEXT("Sockets"), Item.SocketCount);
	// Every 5 enchant levels adds +1 to granted spells
	if (Item.EnchantLevel >= 5 && !Item.GrantedSpells.IsEmpty()) Out.FindOrAdd(TEXT("SpellLevel")) += Item.EnchantLevel / 5;
	return Out;
}

bool UDLItemCompareLibrary::IsTwoHanded(const FDLItemInstance& Item)
{
	const FDLItemBaseRow* B = DLCompare::Base(Item);
	return B && B->Category == TEXT("Weapon") && B->Hands == 2;
}

bool UDLItemCompareLibrary::IsOneHandWeapon(const FDLItemInstance& Item)
{
	const FDLItemBaseRow* B = DLCompare::Base(Item);
	// Shields/bucklers are Category=Weapon, Hands=1 but Slot=OffHand: they are not one-hand weapons
	// (no main-hand equip, no dual-wield averaging/speed bonus).
	return B && B->Category == TEXT("Weapon") && B->Hands == 1 && B->Slot != TEXT("OffHand");
}

EDLEquipSlot UDLItemCompareLibrary::GetEquipSlot(const FDLItemInstance& Item, bool bOffHand)
{
	const FDLItemBaseRow* B = DLCompare::Base(Item);
	if (!B) return EDLEquipSlot::None;
	if (B->Category == TEXT("Weapon"))
	{
		if (B->Slot == TEXT("OffHand")) return EDLEquipSlot::OffHand;
		if (B->Hands == 2) return EDLEquipSlot::MainHand;
		return bOffHand ? EDLEquipSlot::OffHand : EDLEquipSlot::MainHand;
	}
	static const TMap<FString, EDLEquipSlot> Map = {
		{ TEXT("Helmet"), EDLEquipSlot::Helmet }, { TEXT("Shoulders"), EDLEquipSlot::Shoulders }, { TEXT("Chest"), EDLEquipSlot::Chest },
		{ TEXT("Hands"), EDLEquipSlot::Hands }, { TEXT("Legs"), EDLEquipSlot::Legs }, { TEXT("Boots"), EDLEquipSlot::Boots }, { TEXT("Coat"), EDLEquipSlot::Coat },
		{ TEXT("Underwear"), EDLEquipSlot::Underwear } };
	const EDLEquipSlot* S = Map.Find(B->Slot);
	return S ? *S : EDLEquipSlot::None;
}

float UDLItemCompareLibrary::GetGearScore(const FDLItemInstance& Item)
{
	if (!Item.IsValid()) return 0.f;
	const float R = static_cast<float>(static_cast<int32>(Item.Rarity));
	return FMath::RoundToFloat(Item.ItemLevel * 10.f * (1.f + 0.15f * R) * (1.f + 0.05f * Item.EnchantLevel) + 5.f * Item.SocketCount);
}

float UDLItemCompareLibrary::GetWeaponDPS(const FDLItemInstance& Item)
{
	const TMap<FName, float> S = GetItemStats(Item);
	const float Dmg = S.FindRef(TEXT("WeaponDamage")) + S.FindRef(TEXT("AttackPower"))
		+ S.FindRef(TEXT("FireDamage")) + S.FindRef(TEXT("ColdDamage")) + S.FindRef(TEXT("LightningDamage")) + S.FindRef(TEXT("PoisonDamage")) + S.FindRef(TEXT("ShadowDamage"));
	const FDLItemBaseRow* B = DLCompare::Base(Item);
	const float Crit = FMath::Clamp((B ? B->CritChance : 0.f) + S.FindRef(TEXT("CritChance")) / 100.f, 0.f, 0.75f);
	const float CritMult = 1.5f + S.FindRef(TEXT("CritMultiplier")) / 100.f;
	return Dmg * (1.f + S.FindRef(TEXT("PhysicalDamagePct")) / 100.f) * S.FindRef(TEXT("AttacksPerSecond")) * (1.f + Crit * (CritMult - 1.f));
}

FText UDLItemCompareLibrary::FormatStat(FName StatId, float Value, bool bSigned)
{
	const FDLItemStatRow* Row = DLCompare::Stat(StatId);
	const bool bPct = Row && Row->Kind == TEXT("Percent");
	FString Num = DLCompare::Number(Value, bPct);
	if (bSigned) Num = (Value < 0.f ? TEXT("-") : TEXT("+")) + Num;
	else if (Value < 0.f) Num = TEXT("-") + Num;
	FString Fmt = Row ? Row->Format : TEXT("{0}");
	if (bSigned) Fmt.ReplaceInline(TEXT("+{0}"), TEXT("{0}")); // sign already added
	return DLLoc::T(Fmt.Replace(TEXT("{0}"), *Num));   // localization_sk
}

FText UDLItemCompareLibrary::GetItemDisplayName(const FDLItemInstance& Item)
{
	const FDLItemBaseRow* B = DLCompare::Base(Item);
	FString Name = B ? (!B->DisplayName.IsEmpty() ? B->DisplayName
		: (B->Category == TEXT("Weapon") ? B->WeaponType : FString::Printf(TEXT("%s %s"), *B->ArmorClass, *B->Slot))) : Item.BaseId.ToString();
	if (!Item.NamedTheme.IsNone()) Name = Item.NamedTheme.ToString() + TEXT(" ") + Name;
	const FString Unique = DLCompare::NamedItemName(Item.UniqueId);
	if (!Unique.IsEmpty()) Name = Unique;   // named monster item: "Gnawbelly's Cleaver"
	if (Item.EnchantLevel > 0) Name = FString::Printf(TEXT("+%d %s"), Item.EnchantLevel, *Name);
	return DLLoc::T(Name);   // localization_sk
}

FDLCompareResult UDLItemCompareLibrary::BuildCompare(const FDLItemInstance& Hovered, const FDLItemInstance& MainHand, const FDLItemInstance& OffHand,
	const FDLItemInstance& SameSlot, bool bCompareOffHand, const TArray<FDLItemInstance>& EquippedAll, const TMap<FName, float>& CharacterTotals)
{
	FDLCompareResult R;
	if (!Hovered.IsValid()) return R;

	// 1) What is being replaced
	TArray<const FDLItemInstance*> Replaced;
	const FDLItemBaseRow* HB = DLCompare::Base(Hovered);
	const bool bWeapon = HB && HB->Category == TEXT("Weapon");
	if (!bWeapon)
	{
		R.ComparedSlot = GetEquipSlot(Hovered);
		if (SameSlot.IsValid()) Replaced.Add(&SameSlot);
	}
	else if (IsTwoHanded(Hovered))
	{
		R.ComparedSlot = EDLEquipSlot::MainHand;
		if (MainHand.IsValid()) Replaced.Add(&MainHand);
		if (OffHand.IsValid()) Replaced.Add(&OffHand);
		R.bReplacesBothHands = Replaced.Num() > 1 || (MainHand.IsValid() && !IsTwoHanded(MainHand));
	}
	else
	{
		const bool bShield = HB->Slot == TEXT("OffHand");
		if (MainHand.IsValid() && IsTwoHanded(MainHand))
		{
			R.ComparedSlot = bShield ? EDLEquipSlot::OffHand : (bCompareOffHand ? EDLEquipSlot::OffHand : EDLEquipSlot::MainHand);
			Replaced.Add(&MainHand); // equipping any 1h removes the 2h
			R.bReplacesBothHands = true;
		}
		else
		{
			const bool bOff = bShield || bCompareOffHand;
			R.ComparedSlot = bOff ? EDLEquipSlot::OffHand : EDLEquipSlot::MainHand;
			const FDLItemInstance& T = bOff ? OffHand : MainHand;
			if (T.IsValid()) Replaced.Add(&T);
		}
	}

	// 2) Stat totals on both sides
	const TMap<FName, float> HS = GetItemStats(Hovered);
	TMap<FName, float> ES;
	for (const FDLItemInstance* E : Replaced) DLCompare::Add(ES, GetItemStats(*E));
	if (Replaced.Num() > 1) // two weapons: attacks/s and reach are not additive
	{
		float Aps = 0.f, Reach = 0.f;
		for (const FDLItemInstance* E : Replaced) { const TMap<FName, float> S = GetItemStats(*E); Aps = FMath::Max(Aps, S.FindRef(TEXT("AttacksPerSecond"))); Reach = FMath::Max(Reach, S.FindRef(TEXT("Reach"))); }
		if (Aps > 0.f) ES.Add(TEXT("AttacksPerSecond"), Aps * 1.5f); // dual wield x1.5 (DT_LootGlobals DualWieldSpeedBonus)
		if (Reach > 0.f) ES.Add(TEXT("Reach"), Reach);
	}

	// 3) Rows in DT_ItemStats order (grouped), only stats either side has
	if (const UDataTable* T = DLCompare::Stats())
	{
		T->ForeachRow<FDLItemStatRow>(TEXT("DLCompare"), [&](const FName& Key, const FDLItemStatRow& Row)
		{
			const float* H = HS.Find(Key);
			const float* E = ES.Find(Key);
			if (!H && !E) return;
			FDLCompareRow C;
			C.StatId = Key;
			C.DisplayName = Row.DisplayName;
			C.Group = Row.Group;
			C.HoveredValue = H ? *H : 0.f;
			C.EquippedValue = E ? *E : 0.f;
			C.Delta = C.HoveredValue - C.EquippedValue;
			const bool bBetter = Row.BetterLower ? C.Delta < 0.f : C.Delta > 0.f;
			if (!E && H) C.State = EDLCompareState::New;
			else if (E && !H) C.State = EDLCompareState::Lost;
			else if (FMath::IsNearlyZero(C.Delta, 0.05f)) C.State = EDLCompareState::Same;
			else C.State = bBetter ? EDLCompareState::Better : EDLCompareState::Worse;
			C.HoveredText = FormatStat(Key, C.HoveredValue);
			C.DeltaText = C.State == EDLCompareState::New ? NSLOCTEXT("DL", "CompareNew", "new")
				: C.State == EDLCompareState::Same ? FText::GetEmpty() : FormatStat(Key, C.Delta, true);
			if (Row.Cap > 0.f)
			{
				const float Now = CharacterTotals.FindRef(Key);
				C.bAtCap = (Now - C.EquippedValue + C.HoveredValue) >= Row.Cap;
			}
			R.Rows.Add(C);
		});
	}

	// 4) Summary line
	R.GearScoreHovered = GetGearScore(Hovered);
	for (const FDLItemInstance* E : Replaced) R.GearScoreEquipped += GetGearScore(*E);
	if (bWeapon)
	{
		// Dual wield (x1.5 speed, averaged hands) only applies to two 1h weapons; a shield does not swing.
		R.DPSHovered = GetWeaponDPS(Hovered);
		if (!IsTwoHanded(Hovered) && !R.bReplacesBothHands) // keep the other hand when swapping a 1h
		{
			const FDLItemInstance& Other = R.ComparedSlot == EDLEquipSlot::OffHand ? MainHand : OffHand;
			if (Other.IsValid() && IsOneHandWeapon(Other))
			{
				R.DPSHovered = IsOneHandWeapon(Hovered) ? (R.DPSHovered + GetWeaponDPS(Other)) * 0.75f // 2 hands x1.5 speed / 2
					: GetWeaponDPS(Other); // hovered shield: the other hand attacks alone
			}
		}
		float Eq = 0.f;
		for (const FDLItemInstance* E : Replaced) Eq += GetWeaponDPS(*E);
		if (!IsTwoHanded(Hovered) && !R.bReplacesBothHands)
		{
			const FDLItemInstance& Other = R.ComparedSlot == EDLEquipSlot::OffHand ? MainHand : OffHand;
			if (Other.IsValid() && IsOneHandWeapon(Other))
			{
				const bool bReplacedOneHand = Replaced.Num() == 1 && IsOneHandWeapon(*Replaced[0]);
				Eq = bReplacedOneHand ? (Eq + GetWeaponDPS(Other)) * 0.75f : GetWeaponDPS(Other);
			}
		}
		else if (Replaced.Num() > 1)
		{
			// 2h over main + off: average only when the off hand is a 1h weapon (not a shield)
			Eq = IsOneHandWeapon(*Replaced[1]) ? Eq * 0.75f : GetWeaponDPS(*Replaced[0]);
		}
		R.DPSEquipped = Eq;
	}
	int32 EqSockets = 0;
	for (const FDLItemInstance* E : Replaced)
	{
		EqSockets += E->SocketCount;
		for (const FName& S : E->GrantedSpells) if (!Hovered.GrantedSpells.Contains(S)) R.SpellsLost.Add(S);
		if (!E->LegendarySpell.IsNone() && E->LegendarySpell != Hovered.LegendarySpell) R.SpellsLost.Add(E->LegendarySpell);
	}
	R.SocketDelta = Hovered.SocketCount - EqSockets;
	for (const FName& S : Hovered.GrantedSpells)
	{
		bool bHad = false;
		for (const FDLItemInstance* E : Replaced) bHad |= E->GrantedSpells.Contains(S);
		if (!bHad) R.SpellsGained.Add(S);
	}
	if (!Hovered.LegendarySpell.IsNone()) R.SpellsGained.AddUnique(Hovered.LegendarySpell);

	// 5) Set pieces before/after for the hovered item's set
	if (!Hovered.SetId.IsNone())
	{
		for (const FDLItemInstance& E : EquippedAll) R.SetPiecesBefore += (E.SetId == Hovered.SetId) ? 1 : 0;
		R.SetPiecesAfter = R.SetPiecesBefore + 1;
		for (const FDLItemInstance* E : Replaced) R.SetPiecesAfter -= (E->SetId == Hovered.SetId) ? 1 : 0;
	}
	return R;
}
