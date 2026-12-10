// All loot rolls live here and run on the server only, so nobody can cheat drops.
// Numbers follow the "Loot, Gear and Gem System v1" doc (most are first-pass guesses there).
#pragma once

#include "CoreMinimal.h"
#include "Core/DLTypes.h"

namespace DLLoot
{
	// Weighted rarity roll: Common 60 / Magic 28 / Rare 9 / Epic 2.5 / Legendary 0.5.
	// Magic Find raises the weight of Rare and above (100% doubles them, diminishing past 200%).
	// RareOrBetterMult is the source bonus (elites x3, dungeon chests x2...).
	EDLRarity RollRarity(FRandomStream& Stream, float MagicFindPct, float RareOrBetterMult, float LegendaryBonusPct = 0.f);

	// Rolls one complete item. Pass Slot = None for a random slot; ForceWeapon to pick the weapon type.
	FDLItem RollItem(FRandomStream& Stream, int32 ItemLevel, EDLRarity Rarity, EDLItemSlot Slot = EDLItemSlot::None, EDLWeaponType ForceWeapon = EDLWeaponType::None);

	// Everything one enemy drops when it dies.
	void RollEnemyDrops(FRandomStream& Stream, EDLEnemyRank Rank, int32 EnemyLevel, float MagicFindPct, TArray<FDLItem>& OutItems);

	// Lines for a tooltip (name line excluded).
	TArray<FString> DescribeItem(const FDLItem& Item);
}
