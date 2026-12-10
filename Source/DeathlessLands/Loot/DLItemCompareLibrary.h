// DeathlessLands - gear comparison (equipped vs hovered) and item stat helpers for the tooltip.
// Pure functions, run on the client for UI only; they never change items.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Loot/DLLootTypes.h"
#include "DLItemCompareLibrary.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLItemCompareLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** All stats on an item (implicits + affixes), enchant applied (+5% per level). Includes WeaponDamage, AttacksPerSecond, Reach, Sockets. */
	UFUNCTION(BlueprintPure, Category = "Items|Compare")
	static TMap<FName, float> GetItemStats(const FDLItemInstance& Item);

	/** Which slot an item goes into. 1h weapons return MainHand (bOffHand picks OffHand); shields and bucklers always OffHand. */
	UFUNCTION(BlueprintPure, Category = "Items|Compare")
	static EDLEquipSlot GetEquipSlot(const FDLItemInstance& Item, bool bOffHand = false);

	UFUNCTION(BlueprintPure, Category = "Items|Compare")
	static bool IsTwoHanded(const FDLItemInstance& Item);

	UFUNCTION(BlueprintPure, Category = "Items|Compare")
	static bool IsOneHandWeapon(const FDLItemInstance& Item);

	/** Display-only score: ilvl x 10 x (1 + 0.15 per rarity step) x enchant, +5 per socket. Guess, tune freely. */
	UFUNCTION(BlueprintPure, Category = "Items|Compare")
	static float GetGearScore(const FDLItemInstance& Item);

	/** Item-only DPS estimate for a weapon: (damage + AP) x (1 + phys%) x attacks/s x crit factor. The character sheet DPS comes from GAS. */
	UFUNCTION(BlueprintPure, Category = "Items|Compare")
	static float GetWeaponDPS(const FDLItemInstance& Item);

	/**
	 * Build the compare rows for the hovered item against what is equipped.
	 *  - Armor: vs the same slot.
	 *  - 1h weapon: vs MainHand, or vs OffHand when bCompareOffHand (Shift cycles). If a 2h is equipped: vs the 2h (bReplacesBothHands).
	 *  - Shield/Buckler: vs OffHand.
	 *  - 2h weapon: vs MainHand + OffHand together (bReplacesBothHands).
	 * EquippedAll is every equipped item (for set piece counts); CharacterTotals (optional) flags stats that would hit their cap.
	 */
	UFUNCTION(BlueprintCallable, Category = "Items|Compare", meta = (AutoCreateRefTerm = "EquippedAll,CharacterTotals"))
	static FDLCompareResult BuildCompare(const FDLItemInstance& Hovered, const FDLItemInstance& EquippedMainHand, const FDLItemInstance& EquippedOffHand,
		const FDLItemInstance& EquippedSameSlot, bool bCompareOffHand, const TArray<FDLItemInstance>& EquippedAll, const TMap<FName, float>& CharacterTotals);

	/** "+12", "+3.5%", from the stat's Format column. */
	UFUNCTION(BlueprintPure, Category = "Items|Compare")
	static FText FormatStat(FName StatId, float Value, bool bSigned = false);

	/** Name line: "+7 Flameblade Katana", rarity colour comes from UDLItemRarityLibrary. */
	UFUNCTION(BlueprintPure, Category = "Items|Compare")
	static FText GetItemDisplayName(const FDLItemInstance& Item);
};
