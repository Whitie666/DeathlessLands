#include "Loot/DLLootGenerator.h"
#include "Core/DLGameData.h"

namespace
{
	struct FRarityDef
	{
		float Weight;
		int32 MinAffixes, MaxAffixes;
		float BandMin, BandMax;	// where inside an affix's range this rarity can roll
		int32 MinSockets, MaxSockets;
	};

	const FRarityDef& GetRarityDef(EDLRarity Rarity)
	{
		static const FRarityDef Defs[] =
		{
			{ 38.f,  0, 1, 0.00f, 0.40f, 1, 2 },	// Common (weights = DT_Rarity drop shares)
			{ 24.f,  1, 2, 0.20f, 0.60f, 1, 3 },	// Magic
			{ 15.5f, 3, 4, 0.40f, 0.80f, 2, 4 },	// Rare
			{ 12.f,  5, 5, 0.60f, 0.95f, 3, 5 },	// Epic
			{ 10.f,  5, 5, 0.70f, 1.00f, 3, 6 },	// Heroic (pack rarity, 10% of drops)
			{ 0.5f,  5, 5, 0.80f, 1.10f, 4, 6 },	// Legendary (can roll past the normal max)
		};
		return Defs[(int32)Rarity];
	}

	enum ESlotMask : uint32
	{
		M_Helmet = 1 << 0, M_Shoulders = 1 << 1, M_Chest = 1 << 2, M_Hands = 1 << 3, M_Legs = 1 << 4, M_Boots = 1 << 5, M_Coat = 1 << 6,
		M_Weapon = 1 << 7,
		M_Armor = M_Helmet | M_Shoulders | M_Chest | M_Hands | M_Legs | M_Boots | M_Coat
	};

	uint32 MaskFor(EDLItemSlot Slot)
	{
		switch (Slot)
		{
		case EDLItemSlot::Helmet:    return M_Helmet;
		case EDLItemSlot::Shoulders: return M_Shoulders;
		case EDLItemSlot::Chest:     return M_Chest;
		case EDLItemSlot::Hands:     return M_Hands;
		case EDLItemSlot::Legs:      return M_Legs;
		case EDLItemSlot::Boots:     return M_Boots;
		case EDLItemSlot::Coat:      return M_Coat;
		case EDLItemSlot::OneHand:
		case EDLItemSlot::TwoHand:   return M_Weapon;
		default:                     return 0;
		}
	}

	// Affix ranges at ilvl 1 and ilvl 50; values in between are interpolated, and keep growing past 50.
	struct FAffixDef
	{
		EDLStat Stat;
		uint32 Slots;
		float Min1, Max1, Min50, Max50;
		EDLRarity MinRarity;
	};

	const TArray<FAffixDef>& GetAffixPool()
	{
		static const TArray<FAffixDef> Pool =
		{
			{ EDLStat::MaxHealth,           M_Armor,                       8, 15,   56, 105,  EDLRarity::Common },
			{ EDLStat::MaxMana,             M_Helmet | M_Coat | M_Weapon,  5, 10,   35, 70,   EDLRarity::Common },
			{ EDLStat::PhysicalDamagePct,   M_Weapon | M_Hands,            5, 10,   35, 70,   EDLRarity::Common },
			{ EDLStat::SpellDamagePct,      M_Weapon | M_Helmet,           5, 10,   35, 70,   EDLRarity::Common },
			{ EDLStat::ElementalDamage,     M_Weapon | M_Hands,            2, 5,    14, 35,   EDLRarity::Common },
			{ EDLStat::AttackSpeedPct,      M_Weapon | M_Hands,            3, 6,    8, 15,    EDLRarity::Common },
			{ EDLStat::CritChance,          M_Weapon | M_Hands | M_Helmet, 1, 3,    4, 8,     EDLRarity::Common },
			{ EDLStat::CritMultiplier,      M_Weapon | M_Coat,             10, 20,  30, 60,   EDLRarity::Common },
			{ EDLStat::MoveSpeedPct,        M_Boots,                       5, 10,   15, 30,   EDLRarity::Common },
			{ EDLStat::CooldownRecoveryPct, M_Helmet | M_Shoulders,        3, 5,    8, 15,    EDLRarity::Common },
			{ EDLStat::ResistancePct,       M_Armor,                       5, 10,   20, 40,   EDLRarity::Common },
			{ EDLStat::LifeOnHit,           M_Hands | M_Weapon,            1, 3,    7, 21,    EDLRarity::Common },
			{ EDLStat::LifestealPct,        M_Weapon,                      0.5f, 1, 1, 2,     EDLRarity::Common },
			{ EDLStat::MagicFindPct,        M_Coat | M_Helmet | M_Boots,   5, 10,   20, 40,   EDLRarity::Common },
			{ EDLStat::AttackPower,         M_Weapon | M_Hands | M_Shoulders, 3, 6, 40, 90,   EDLRarity::Common },
			{ EDLStat::SpellPower,          M_Weapon | M_Helmet | M_Coat,  3, 6,    40, 90,   EDLRarity::Common },
			{ EDLStat::Defense,             M_Armor,                       4, 9,    60, 140,  EDLRarity::Common },
			{ EDLStat::AreaPct,             M_Shoulders | M_Weapon,        4, 8,    12, 25,   EDLRarity::Common },
			{ EDLStat::LifeRegen,           M_Chest | M_Legs,              0.5f, 1, 5, 15,    EDLRarity::Common },
			{ EDLStat::ManaRegen,           M_Helmet | M_Coat,             0.5f, 1, 3, 8,     EDLRarity::Common },
			{ EDLStat::DamageReductionPct,  M_Chest | M_Legs,              1, 2,    3, 8,     EDLRarity::Common },
			{ EDLStat::DodgeCharges,        M_Boots | M_Legs,              1, 1,    1, 1,     EDLRarity::Rare },
			{ EDLStat::SpellLevel,          M_Weapon,                      1, 1,    1, 2,     EDLRarity::Rare },
		};
		return Pool;
	}

	bool IsWholeNumberStat(EDLStat Stat)
	{
		return Stat != EDLStat::LifestealPct && Stat != EDLStat::LifeRegen && Stat != EDLStat::ManaRegen;
	}

	float RollAffixValue(FRandomStream& Stream, const FAffixDef& Def, int32 ItemLevel, const FRarityDef& Rarity)
	{
		const float T = (float)(ItemLevel - 1) / 49.f; // 0 at ilvl 1, 1 at ilvl 50, keeps going beyond
		const float Min = FMath::Lerp(Def.Min1, Def.Min50, T);
		const float Max = FMath::Lerp(Def.Max1, Def.Max50, T);
		const float Point = Stream.FRandRange(Rarity.BandMin, Rarity.BandMax);
		float Value = Min + (Max - Min) * Point;
		if (IsWholeNumberStat(Def.Stat))
		{
			Value = FMath::Max(1.f, FMath::RoundToFloat(Value));
		}
		else
		{
			Value = FMath::Max(0.1f, FMath::RoundToFloat(Value * 10.f) / 10.f);
		}
		return Value;
	}

	void AddImplicits(FDLItem& Item, FRandomStream& Stream)
	{
		const float Scale = DLUtil::LevelScale(Item.ItemLevel);
		const float Armor = FMath::RoundToFloat(6.f * Scale);
		auto Add = [&Item](EDLStat Stat, float Value) { Item.Implicits.Add({ Stat, Value }); };

		switch (Item.Slot)
		{
		case EDLItemSlot::Helmet:    Add(EDLStat::Defense, Armor);        Add(EDLStat::MaxMana, FMath::RoundToFloat(8.f * Scale)); break;
		case EDLItemSlot::Shoulders: Add(EDLStat::Defense, Armor);        Add(EDLStat::AreaPct, 5.f); break;
		case EDLItemSlot::Chest:     Add(EDLStat::Defense, Armor * 1.5f); Add(EDLStat::MaxHealth, FMath::RoundToFloat(12.f * Scale)); break;
		case EDLItemSlot::Hands:     Add(EDLStat::Defense, Armor);        Add(EDLStat::AttackSpeedPct, 4.f); break;
		case EDLItemSlot::Legs:      Add(EDLStat::Defense, Armor * 1.2f); Add(EDLStat::MaxHealth, FMath::RoundToFloat(8.f * Scale)); break;
		case EDLItemSlot::Boots:     Add(EDLStat::Defense, Armor);        Add(EDLStat::MoveSpeedPct, 5.f); break;
		case EDLItemSlot::Coat:      Add(EDLStat::ResistancePct, 5.f + FMath::Min(15.f, Item.ItemLevel * 0.2f)); break;
		case EDLItemSlot::OneHand:
		case EDLItemSlot::TwoHand:
		{
			// Every weapon of a type starts from the same base damage; only ilvl scales it.
			const FDLWeaponTypeDef& Type = DLGameData::GetWeaponType(Item.WeaponType);
			Add(EDLStat::WeaponDamage, FMath::RoundToFloat(Type.BaseDamage * Scale));
			break;
		}
		default: break;
		}
	}

	int32 MaxSocketsFor(const FDLItem& Item)
	{
		switch (Item.Slot)
		{
		case EDLItemSlot::Chest:
		case EDLItemSlot::TwoHand: return 6;
		case EDLItemSlot::OneHand: return 3;
		default:                   return 4;
		}
	}
}

namespace DLLoot
{
	EDLRarity RollRarity(FRandomStream& Stream, float MagicFindPct, float RareOrBetterMult, float LegendaryBonusPct)
	{
		// Diminishing returns past 200% Magic Find.
		float MF = FMath::Max(0.f, MagicFindPct);
		if (MF > 200.f)
		{
			MF = 200.f + (MF - 200.f) * 0.5f;
		}
		const float Bonus = (1.f + MF / 100.f) * FMath::Max(1.f, RareOrBetterMult);

		float Weights[6];
		float Total = 0.f;
		for (int32 i = 0; i < 6; ++i)
		{
			Weights[i] = GetRarityDef((EDLRarity)i).Weight * (i >= (int32)EDLRarity::Rare ? Bonus : 1.f);
			Total += Weights[i];
		}
		Weights[5] += Total * LegendaryBonusPct / 100.f;
		Total += Total * LegendaryBonusPct / 100.f;

		float Roll = Stream.FRandRange(0.f, Total);
		for (int32 i = 5; i >= 0; --i)
		{
			if (Roll < Weights[i])
			{
				return (EDLRarity)i;
			}
			Roll -= Weights[i];
		}
		return EDLRarity::Common;
	}

	FDLItem RollItem(FRandomStream& Stream, int32 ItemLevel, EDLRarity Rarity, EDLItemSlot Slot, EDLWeaponType ForceWeapon)
	{
		FDLItem Item;
		Item.Id = FGuid::NewGuid();
		Item.ItemLevel = FMath::Max(1, ItemLevel);
		Item.Rarity = Rarity;
		Item.LookSeed = Stream.RandRange(1, MAX_int32 - 1);

		const FRarityDef& RarityDef = GetRarityDef(Rarity);

		// Pick what it is: 7 armor slots + weapons (weapons count double so they show up often).
		if (ForceWeapon != EDLWeaponType::None)
		{
			Item.WeaponType = ForceWeapon;
		}
		else if (Slot == EDLItemSlot::None)
		{
			const int32 Pick = Stream.RandRange(0, 8);
			if (Pick <= 6)
			{
				Slot = (EDLItemSlot)((int32)EDLItemSlot::Helmet + Pick);
			}
		}

		const bool bWeapon = ForceWeapon != EDLWeaponType::None || Slot == EDLItemSlot::None || Slot == EDLItemSlot::OneHand || Slot == EDLItemSlot::TwoHand;
		if (bWeapon)
		{
			if (Item.WeaponType == EDLWeaponType::None)
			{
				TArray<EDLWeaponType> Options;
				for (EDLWeaponType Type : DLGameData::GetAllWeaponTypes())
				{
					const bool b2H = DLGameData::GetWeaponType(Type).bTwoHanded;
					if (Slot == EDLItemSlot::None || (Slot == EDLItemSlot::TwoHand) == b2H)
					{
						Options.Add(Type);
					}
				}
				Item.WeaponType = Options[Stream.RandRange(0, Options.Num() - 1)];
			}
			const FDLWeaponTypeDef& Type = DLGameData::GetWeaponType(Item.WeaponType);
			Item.Slot = Type.bTwoHanded ? EDLItemSlot::TwoHand : EDLItemSlot::OneHand;
			Item.Name = DLGameData::MakeWeaponName(Item.WeaponType, Item.ItemLevel);

			// 1h grants 1 spell, 2h grants 2 different spells at +1 level.
			TArray<FName> Pool = Type.SpellPool;
			const int32 SpellCount = Type.bTwoHanded ? 2 : 1;
			for (int32 i = 0; i < SpellCount && Pool.Num() > 0; ++i)
			{
				const int32 Index = Stream.RandRange(0, Pool.Num() - 1);
				Item.GrantedSpells.Add(Pool[Index]);
				Pool.RemoveAt(Index);
			}
			// Spell level = 1 + ilvl / 10, +1 for 2h, +1 for Epic and above.
			Item.SpellLevel = 1 + Item.ItemLevel / 10 + (Type.bTwoHanded ? 1 : 0) + (Rarity >= EDLRarity::Epic ? 1 : 0);

			if (Rarity == EDLRarity::Legendary)
			{
				const TArray<FName>& Legendaries = DLGameData::GetLegendarySpellPool();
				if (Legendaries.Num() > 0)
				{
					Item.LegendarySpell = Legendaries[Stream.RandRange(0, Legendaries.Num() - 1)];
				}
			}
		}
		else
		{
			Item.Slot = Slot;
			Item.Name = DLGameData::MakeArmorName(Slot, Item.ItemLevel);
		}

		AddImplicits(Item, Stream);

		// Random affixes, each one unique on the item, rolled inside the rarity's band.
		const uint32 Mask = MaskFor(Item.Slot);
		TArray<const FAffixDef*> Options;
		for (const FAffixDef& Def : GetAffixPool())
		{
			if ((Def.Slots & Mask) != 0 && Rarity >= Def.MinRarity)
			{
				Options.Add(&Def);
			}
		}
		const int32 AffixCount = Stream.RandRange(RarityDef.MinAffixes, RarityDef.MaxAffixes);
		for (int32 i = 0; i < AffixCount && Options.Num() > 0; ++i)
		{
			const int32 Index = Stream.RandRange(0, Options.Num() - 1);
			const FAffixDef* Def = Options[Index];
			Options.RemoveAt(Index);
			Item.Affixes.Add({ Def->Stat, RollAffixValue(Stream, *Def, Item.ItemLevel, RarityDef) });
		}

		Item.Sockets = FMath::Min(Stream.RandRange(RarityDef.MinSockets, RarityDef.MaxSockets), MaxSocketsFor(Item));
		return Item;
	}

	void RollEnemyDrops(FRandomStream& Stream, EDLEnemyRank Rank, int32 EnemyLevel, float MagicFindPct, TArray<FDLItem>& OutItems)
	{
		int32 Count = 0;
		float RareMult = 1.f;
		float LegendaryBonus = 0.f;
		bool bGuaranteeEpic = false;

		switch (Rank)
		{
		case EDLEnemyRank::Normal:
			// The doc says 8%. The test arena uses 20% so loot shows up while we tune combat.
			Count = Stream.FRand() < 0.20f ? 1 : 0;
			break;
		case EDLEnemyRank::Elite:
			Count = Stream.RandRange(1, 2);
			RareMult = 3.f;
			break;
		case EDLEnemyRank::Boss:
			Count = Stream.RandRange(4, 6);
			RareMult = 3.f;
			LegendaryBonus = 25.f;
			bGuaranteeEpic = true;
			break;
		}

		for (int32 i = 0; i < Count; ++i)
		{
			EDLRarity Rarity = RollRarity(Stream, MagicFindPct, RareMult, LegendaryBonus);
			if (bGuaranteeEpic && i == 0 && Rarity < EDLRarity::Epic)
			{
				Rarity = EDLRarity::Epic;
			}
			OutItems.Add(RollItem(Stream, EnemyLevel, Rarity));
		}
	}

	TArray<FString> DescribeItem(const FDLItem& Item)
	{
		TArray<FString> Lines;
		FString TypeLine = FString::Printf(TEXT("%s %s  -  item level %d"), *DLUtil::RarityName(Item.Rarity), *DLUtil::ItemSlotName(Item.Slot), Item.ItemLevel);
		Lines.Add(TypeLine);

		if (Item.IsWeapon())
		{
			const FDLWeaponTypeDef& Type = DLGameData::GetWeaponType(Item.WeaponType);
			Lines.Add(FString::Printf(TEXT("%d damage   %.2f attacks/s   %d%% crit   %.1f m reach"),
				FMath::RoundToInt(Item.GetStatTotal(EDLStat::WeaponDamage)), DLGameData::BaseAttacksPerSecond * Type.SpeedMult, FMath::RoundToInt(Type.BaseCrit), Type.Reach / 100.f));
		}
		for (const FDLAffix& A : Item.Implicits)
		{
			if (A.Stat != EDLStat::WeaponDamage)
			{
				Lines.Add(DLUtil::FormatAffix(A));
			}
		}
		for (const FDLAffix& A : Item.Affixes)
		{
			Lines.Add(FString::Printf(TEXT("* %s"), *DLUtil::FormatAffix(A)));
		}
		for (const FName& Spell : Item.GrantedSpells)
		{
			if (const FDLSkillDef* Def = DLGameData::FindSkill(Spell))
			{
				Lines.Add(FString::Printf(TEXT("Grants: %s (level %d)"), *Def->DisplayName, Item.SpellLevel));
			}
		}
		if (const FDLSkillDef* Legendary = DLGameData::FindSkill(Item.LegendarySpell))
		{
			Lines.Add(FString::Printf(TEXT("LEGENDARY: %s"), *Legendary->DisplayName));
		}
		if (Item.Sockets > 0)
		{
			Lines.Add(FString::Printf(TEXT("Sockets: %d"), Item.Sockets));
		}
		return Lines;
	}
}
