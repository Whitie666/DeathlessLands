// DeathlessLands - pure inventory rules (no actors, no networking), so they can be unit tested
// (DLInventoryTests.cpp) and shared by the server and the UI (dim wrong slots while dragging).
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Math/RandomStream.h"
#include "Inventory/DLInventoryTypes.h"
#include "DLInventoryRules.generated.h"

/** Free cells per bag, for "will it fit" checks (trades, loot, grave). Materials = unlimited unless capped. */
USTRUCT()
struct FDLBagSpace
{
	GENERATED_BODY()
	int32 Gear = 0;
	int32 Gems = 0;
	int32 Stable = 0;
	int32 MaterialTypes = MAX_int32;   // new stack types allowed
	TSet<TPair<FName, int32>> ExistingStacks;

	/** Consumes space for one incoming entry. False = no room. */
	bool Take(const FDLInventoryEntry& E);
	/** Frees the space an outgoing entry used (whole entry leaving). */
	void Give(const FDLInventoryEntry& E);
};

UCLASS()
class DEATHLESSLANDS_API UDLInventoryRules : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/** Can this entry go into this equip slot, ignoring what is already there? (2H lock is checked separately.) */
	UFUNCTION(BlueprintPure, Category = "Inventory|Rules")
	static bool CanEquipInSlot(const FDLInventoryEntry& Entry, EDLEquipSlot Slot);

	/** Default slot for right-click equip. bOffHand = Shift+right-click for a 1h weapon. None = not equippable. */
	UFUNCTION(BlueprintPure, Category = "Inventory|Rules")
	static EDLEquipSlot DefaultSlotFor(const FDLInventoryEntry& Entry, bool bOffHand);

	/** "Helmet" .. "Coat" -> slot. */
	static EDLEquipSlot ArmorSlotFromString(const FString& Slot);

	/** Two entries that can merge into one stack. */
	UFUNCTION(BlueprintPure, Category = "Inventory|Rules")
	static bool CanStackTogether(const FDLInventoryEntry& A, const FDLInventoryEntry& B);

	/**
	 * Need beats Greed beats Pass. Rolls 1..100 for every Need (or every Greed if nobody needed), re-rolls ties among the tied.
	 * OutRolls has one value per choice (0 for players who didn't take part in the winning tier). Returns the winner index or -1.
	 */
	static int32 ResolveRoll(const TArray<EDLRollChoice>& Choices, FRandomStream& Rng, TArray<int32>& OutRolls);

	/** "Life:pct:4|AttackSpeedPct:add:-5" -> SetByCaller names (Data.AttrPct.Life = 0.04 * Fraction, Data.Attr.AttackSpeedPct = -5 * Fraction). */
	static void AccumulateSetBonus(const FString& Bonuses, float Fraction, TMap<FName, float>& InOutSetByCaller);

	/** Sort key for the Sort button: equipped first, then kind, rarity (high first), slot, item level, name. */
	static bool SortLess(const FDLInventoryEntry& A, const FDLInventoryEntry& B);

	/** UI filter: "All", "Weapons", "Armor", "Sets", "Named", "Relics", "Junk"; Search = substring of the display name. */
	UFUNCTION(BlueprintPure, Category = "Inventory|Rules")
	static bool PassesFilter(const FDLInventoryEntry& Entry, FName Filter, const FString& Search, int32 MinRarity = 0);

	/** Name for lists and chat links. */
	UFUNCTION(BlueprintPure, Category = "Inventory|Rules")
	static FText GetEntryDisplayName(const FDLInventoryEntry& Entry);

	UFUNCTION(BlueprintPure, Category = "Inventory|Rules")
	static EDLRarity GetEntryRarity(const FDLInventoryEntry& Entry);

	/** Junk rule tokens: "Common", "Magic" (gear of that rarity and lower), or an exact stack id. */
	static bool MatchesJunkRules(const FDLInventoryEntry& Entry, const TArray<FName>& Rules);
};
