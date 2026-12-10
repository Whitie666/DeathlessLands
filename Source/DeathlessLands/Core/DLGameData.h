// Static game data: weapon types and the spell library.
// This is the in-code first pass of what will become Data Tables. Row structs already
// derive from FTableRowBase so the same data can be exported and tuned in the editor later.
#pragma once

#include "CoreMinimal.h"
#include "Core/DLTypes.h"

namespace DLGameData
{
	// Attacks per second every character starts with, before the weapon type multiplier.
	// Whitie 8 Dec: all weapons attack 50% faster, then +20% more on all (0.5 x 1.5 x 1.2 = 0.9). Every weapon speed uses this one number.
	constexpr float BaseAttacksPerSecond = 0.9f;
	constexpr float MaxAttacksPerSecond = 3.0f;

	const FDLWeaponTypeDef& GetWeaponType(EDLWeaponType Type);
	const TArray<EDLWeaponType>& GetAllWeaponTypes();

	const FDLSkillDef* FindSkill(FName Id);
	const TArray<FName>& GetPersonalSkillPool();
	const TArray<FName>& GetUltimatePool();
	const TArray<FName>& GetLegendarySpellPool();

	// Name used when a weapon of this type drops at this item level, e.g. "Steel Katana".
	FString MakeWeaponName(EDLWeaponType Type, int32 ItemLevel);
	FString MakeArmorName(EDLItemSlot Slot, int32 ItemLevel);
}
