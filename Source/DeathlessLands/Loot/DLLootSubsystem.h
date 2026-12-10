// DeathlessLands - server-side loot roller. Every item, gold amount and material is rolled here, on the dedicated server only.
//
// Usage (server, on enemy death):
//   FDLLootContext Ctx; Ctx.LootSource = "LS_Elite"; Ctx.FamilyRow = "LT_GV_Beast"; Ctx.Region = "R_Greenvale";
//   Ctx.Level = Enemy->Level; Ctx.NearbyPlayers = N; Ctx.MagicFind = Killer MF; Ctx.LegendaryDryDrops = Killer->DryDrops;
//   FDLLootResult R = GetWorld()->GetSubsystem<UDLLootSubsystem>()->RollLoot(Ctx);
//   Killer->DryDrops = R.DryDropsAfter;
//   -> spawn ground drops for R.Items (Need/Greed on Rare+), give R.Gold split evenly, add R.Stacks.
//   Then per nearby player in group play: RollPersonalBonus(Ctx, Rolls) (Rolls = LootSource.PersonalBonusRolls).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Math/RandomStream.h"
#include "Loot/DLLootTypes.h"
#include "DLLootSubsystem.generated.h"

class UDataTable;

UCLASS()
class DEATHLESSLANDS_API UDLLootSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Full drop for one kill or chest. Server only (returns empty on clients). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	FDLLootResult RollLoot(const FDLLootContext& Context);

	/** Group play only: small personal bonus per nearby player (gold, family material, stone, crystal). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	FDLLootResult RollPersonalBonus(const FDLLootContext& Context, int32 Rolls);

	/** One item of a given rarity at an item level. BaseId None = random base allowed at that ilvl. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	FDLItemInstance RollItem(EDLRarity Rarity, int32 ItemLevel, FName BaseId = NAME_None);

	/** A named monster's unique item (DT_NamedItems row NamedItemId): the row's rarity and slot / weapon type, a normal
	 *  random roll for that rarity, UniqueId = the row. Item level = the row's ItemLevel, else FallbackLevel.
	 *  Returns an invalid item when the table, the row or a fitting base is missing. Server only. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	FDLItemInstance RollNamedItem(FName NamedItemId, int32 FallbackLevel);

	/** True when the tables RollLoot needs to roll gear are loaded (DT_LootSources, DT_ItemBases, DT_Rarity). */
	bool HasItemTables() const { return SourceTable && BaseTable && RarityTable; }
	/** True when Row is a DT_LootSources row (LS_Normal, LS_BreachMob...). */
	bool IsLootSource(FName Row) const { return FindLootSource(Row) != nullptr; }
	const FDLLootSourceRow* FindLootSource(FName Row) const;

	/** Re-roll the numbers of every affix, keeping which affixes (Blacksmith action). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Crafting")
	void RerollAffixValues(UPARAM(ref) FDLItemInstance& Item);

	/** Raise rarity one step with Elite Sigils (always succeeds): adds the new rarity's extra affixes and sockets. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Crafting")
	bool RaiseRarity(UPARAM(ref) FDLItemInstance& Item);

	// ---- helpers for the crafting code (code/crafting). Server only.

	/** Random base for a weapon type ("Sword") or armor slot ("Chest"). None = any base (normal drop odds). */
	/** Rarity: the item's rarity; bases with a higher MinRarity are left out. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Crafting")
	FName PickBaseFor(int32 ItemLevel, FName WeaponTypeOrSlot, EDLRarity Rarity = EDLRarity::Legendary);

	/** Adds one new affix. OnlyFrom non-empty = pick only from those stats (if none fits the slot, returns false and adds nothing). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Crafting")
	bool AddAffixFrom(UPARAM(ref) FDLItemInstance& Item, const TArray<FName>& OnlyFrom);

	/** One affix value for the item's level and rarity band. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Crafting")
	float RollAffixValue(FName StatId, int32 ItemLevel, EDLRarity Rarity);

	/** Replace granted spell SpellIndex with a different one from the same weapon (or named theme) pool. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Crafting")
	bool SwapGrantedSpell(UPARAM(ref) FDLItemInstance& Item, int32 SpellIndex);

	/** Random row from DT_LegendarySpells (None if the table is empty). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot|Crafting")
	FName PickLegendarySpell();

	/** Min/max of an affix at an item level (before the rarity band). */
	UFUNCTION(BlueprintPure, Category = "Loot")
	void GetStatRange(FName StatId, int32 ItemLevel, float& OutMin, float& OutMax) const;

	UFUNCTION(BlueprintPure, Category = "Loot")
	float GetGlobal(FName Name, float Default = 0.f) const;

	// ---- loot_verify (8 Dec): lookups for the named items in every named-item table, and read access for the audit.

	/** The named item row NamedItemId: DT_NamedItems first, then ExtraNamedItemTables (starting area, regions). */
	bool FindNamedItemRow(FName NamedItemId, const UScriptStruct*& OutStruct, const uint8*& OutRow) const;
	/** "Dagger (1h)" -> "Dagger", "Maul (2h)" -> "Greathammer" (UDLLootSettings::NamedSlotAliases). */
	static FString NormalizeNamedSlot(const FString& SlotOrType);
	/** True when a DT_ItemBases row exists for that weapon type or armor slot (any level / rarity). */
	bool HasBaseFor(const FString& WeaponTypeOrSlot) const;
	/** Number of DT_Materials_All rows in a material set (0 = the set drops nothing). */
	int32 NumMaterialsInSet(FName MaterialSet) const;
	int32 NumMaterialsOfKind(const FString& Kind) const;
	const UDataTable* GetSourceTable() const { return SourceTable; }
	const UDataTable* GetFamilyTable() const { return FamilyTable; }
	const UDataTable* GetBaseTable() const { return BaseTable; }
	const UDataTable* GetRarityTable() const { return RarityTable; }
	const UDataTable* GetGlobalsTable() const { return Globals; }
	const UDataTable* GetRegionTable() const { return RegionTable; }
	const UDataTable* GetMaterialTable() const { return MaterialTable; }
	int32 NumNamedItemTables() const { return (NamedItemTable ? 1 : 0) + ExtraNamedItemTables.Num(); }

	const FDLItemStatRow* FindStat(FName StatId) const;
	const FDLItemBaseRow* FindBase(FName BaseId) const;
	const FDLRarityRow* FindRarity(EDLRarity Rarity) const;

private:
	void LoadTables();
	void CacheSpellPools();
	EDLRarity RollRarity(const float Weights[6], EDLRarity MinRarity, float RarePlusMult, int32 DryDrops);
	float CurveT(int32 ItemLevel) const;
	FName PickBase(int32 ItemLevel, EDLRarity Rarity = EDLRarity::Legendary);
	void RollAffixes(FDLItemInstance& Item, const FDLItemBaseRow& Base, int32 Count, const TArray<FName>* OnlyFrom = nullptr);
	float RollStatValue(const FDLItemStatRow& Stat, int32 ItemLevel, EDLRarity Rarity);
	void RollSpells(FDLItemInstance& Item, const FDLItemBaseRow& Base);
	int32 RollStoneLevel(const FString& Weights);
	FName PickMaterial(FName MaterialSet, const FString& Kind);
	void AddStack(FDLLootResult& R, FName Id, int32 Count, int32 Level = 0);
	TArray<FString> SlotTokens(const FDLItemBaseRow& Base) const;

	UPROPERTY(Transient) TObjectPtr<UDataTable> Globals;
	UPROPERTY(Transient) TObjectPtr<UDataTable> RarityTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> StatTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> BaseTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> SourceTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> RegionTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> FamilyTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> MaterialTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> LegendaryTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> SkillTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> NamedItemTable;
	UPROPERTY(Transient) TArray<TObjectPtr<UDataTable>> ExtraNamedItemTables;   // loot_verify

	TMap<FName, TArray<FName>> WeaponSpellPools;  // WeaponType -> skill rows (Category=Weapon)
	TMap<FName, TArray<FName>> NamedSpellPools;   // Theme -> skill rows (Category=Named)
	TMap<FName, TArray<FName>> MaterialsBySet;    // MaterialSet -> material rows
	TMap<FString, TArray<FName>> MaterialsByKind; // Scrap/Essence/... -> rows (Region=Any)
	FRandomStream Rng;
};
