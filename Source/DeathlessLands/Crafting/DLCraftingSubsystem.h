// DeathlessLands - crafting, enchanting and support gems. All rules live here; the numbers live in code/crafting/datatables.
//
// Mutating calls (Forge, Perform, OpenSupportGems, AwardGemXP) run on the dedicated server only, normally through
// UDLCraftingComponent's server RPCs. The const preview functions work on clients too (the UI uses them for odds and costs).
//
// Hooks the rest of the game must call (server):
//   - whenever the hero earns XP:      CraftingSubsystem->AwardGemXP(Inventory, XP, LevelUps)
//   - when ITEM_SupportGem is picked up: CraftingSubsystem->OpenSupportGems(Inventory)  (or let the player right-click)
//   - when a static dungeon / raid is looted: LockoutComponent->StartLockout(DungeonId, bRaid)
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Math/RandomStream.h"
#include "Crafting/DLCraftingTypes.h"
#include "DLCraftingSubsystem.generated.h"

class UDataTable;
class IDLCraftingInventory;
class UDLLootSubsystem;
class UDLCraftingStationComponent;
class UDLDungeonLockoutComponent;
struct FDLMaterialRow;

/** Material counts a recipe needs (after the surprise discount), for the forge UI. */
USTRUCT(BlueprintType) struct FDLMaterialNeeds
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) int32 Scrap = 0;
	UPROPERTY(BlueprintReadOnly) int32 Family = 0;
	UPROPERTY(BlueprintReadOnly) int32 Essence = 0;
	UPROPERTY(BlueprintReadOnly) int32 DungeonShard = 0;
	UPROPERTY(BlueprintReadOnly) int32 BossCore = 0;
	UPROPERTY(BlueprintReadOnly) int32 EliteSigils = 0;
	UPROPERTY(BlueprintReadOnly) int32 Stones = 0;
	UPROPERTY(BlueprintReadOnly) FName EssenceId;   // defenses that need one specific Essence
	UPROPERTY(BlueprintReadOnly) int64 Gold = 0;
};

UCLASS()
class DEATHLESSLANDS_API UDLCraftingSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ---------------------------------------------------------------- server actions (C++: the inventory is an interface pointer)

	/** Forge a random weapon or armor piece from mob materials. Needs a Blacksmith nearby (checked by the caller). */
	FDLCraftOutcome Forge(IDLCraftingInventory& Inv, const FDLForgeRequest& Request);

	/** Every other crafting action. Stations = services offered by NPCs in range. Lockouts may be null (only UseResetScroll needs it). */
	FDLCraftOutcome Perform(IDLCraftingInventory& Inv, const FDLCraftRequest& Request, EDLCraftStation Stations, UDLDungeonLockoutComponent* Lockouts);

	/** Turns every unopened ITEM_SupportGem stack (Level = grade) into a random gem in the pouch while there is room. */
	FDLCraftOutcome OpenSupportGems(IDLCraftingInventory& Inv);

	/** Gives XP to every gem socketed in equipped gear (x GemXPShare). Returns true if any item changed. */
	bool AwardGemXP(IDLCraftingInventory& Inv, int64 HeroXP, TArray<FDLGemLevelUp>& OutLevelUps);

	/** A random gem of a grade (0 Normal, 1 Greater, 2 Legendary support). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Crafting|Gems")
	FDLSocketedGem RollSupportGem(EDLGemGrade Grade);

	/** Rarity a forge recipe rolls (Inspired included). Used by Forge and the DL.Craft.SimForge console command. */
	EDLRarity RollForgeRarity(const FDLForgeRecipeRow& Recipe, bool& bOutInspired);

	// ---------------------------------------------------------------- previews (clients too)

	UFUNCTION(BlueprintPure, Category = "Crafting")
	float GetGlobal(FName Name, float Default = 0.f) const;

	UFUNCTION(BlueprintPure, Category = "Crafting")
	int64 GetCraftFee(int32 HeroLevel) const;

	UFUNCTION(BlueprintPure, Category = "Crafting|Enchant")
	int64 GetEnchantFee(int32 ItemLevel) const;

	/** 1 / (1 + K x level). */
	UFUNCTION(BlueprintPure, Category = "Crafting|Enchant")
	float GetEnchantChance(int32 CurrentEnchantLevel) const;

	UFUNCTION(BlueprintPure, Category = "Crafting|Enchant")
	static FName GetStoneId(int32 StoneLevel);

	/** Elite Sigils to raise an item from Rarity to the next step (0 if Legendary). */
	UFUNCTION(BlueprintPure, Category = "Crafting")
	int32 GetSigilCost(EDLRarity CurrentRarity) const;

	/** Final odds per rarity (6 entries, Common..Legendary), Inspired included. */
	UFUNCTION(BlueprintPure, Category = "Crafting|Forge")
	TArray<float> GetForgeOdds(FName RecipeId) const;

	UFUNCTION(BlueprintPure, Category = "Crafting|Forge")
	FDLMaterialNeeds GetForgeNeeds(FName RecipeId, bool bSurprise, int32 HeroLevel) const;

	UFUNCTION(BlueprintPure, Category = "Crafting")
	FDLMaterialNeeds GetActionNeeds(EDLCraftAction Action, const FDLItemInstance& Item, int32 HeroLevel, FName DefenseId = NAME_None, int32 StoneLevel = 1) const;

	/** Value of one gem mod (0..2) at the gem's level and grade. */
	UFUNCTION(BlueprintPure, Category = "Crafting|Gems")
	float GetGemModValue(const FDLSocketedGem& Gem, int32 ModIndex) const;

	/** Description with the gem's numbers filled in. */
	UFUNCTION(BlueprintPure, Category = "Crafting|Gems")
	FText GetGemDescription(const FDLSocketedGem& Gem) const;

	/** XP the gem needs for its next level (0 = maxed). */
	UFUNCTION(BlueprintPure, Category = "Crafting|Gems")
	int64 GetGemXPToNext(int32 Level) const;

	/** Supports for every skill the given items feed (weapon spells + each armor piece's linked skill). Duplicate gems on one skill: the strongest counts. */
	UFUNCTION(BlueprintPure, Category = "Crafting|Gems")
	TArray<FDLSkillSupportMods> BuildSupportMods(const TArray<FDLItemInstance>& EquippedItems) const;

	const FDLSupportGemRow* FindGem(FName GemId) const;
	const FDLForgeRecipeRow* FindRecipe(FName RecipeId) const;
	const FDLCraftActionRow* FindAction(EDLCraftAction Action) const;
	const FDLTownDefenseRow* FindDefense(FName DefenseId) const;

	/** A random town defense stack id "DEF_<Row>_Q<quality>" (quality rolled like crafting), or None without tables. Used by loot drops. */
	FName RollDefenseStack();

	// ---------------------------------------------------------------- stations
	void RegisterStation(UDLCraftingStationComponent* Station);
	void UnregisterStation(UDLCraftingStationComponent* Station);
	/** Services offered by open stations within Range of Location. */
	EDLCraftStation GetStationsNear(const FVector& Location, float Range) const;

private:
	void LoadTables();
	UDLLootSubsystem* Loot() const;
	bool IsServer() const;
	static FName ActionRowName(EDLCraftAction Action);
	static EDLCraftStation ParseStation(const FString& S);

	// material plans: what will be consumed. Chosen stacks first, then auto-fill from the cheapest rows of that kind.
	bool PlanKind(IDLCraftingInventory& Inv, const FString& Kind, int32 Need, const TArray<FDLStackDrop>& Chosen, TArray<FDLStackDrop>& InOutPlan, FName OnlyId = NAME_None) const;
	bool PlanStack(IDLCraftingInventory& Inv, FName StackId, int32 Need, TArray<FDLStackDrop>& InOutPlan, int32 Level = -1) const;
	void ConsumePlan(IDLCraftingInventory& Inv, const TArray<FDLStackDrop>& Plan) const;
	FString MaterialKind(FName MaterialId) const;

	// affix shaping
	TArray<FName> LeanStats(FName MaterialId, bool bWeapon) const;
	bool ForceAffixFrom(FDLItemInstance& Item, const TArray<FName>& Stats, TSet<int32>& Locked);
	void ApplyMasterwork(FDLItemInstance& Item);
	FName PickMaterialOfKind(const FString& Kind, const TArray<FName>& PreferStats, bool bWeapon);

	FDLCraftOutcome Fail(EDLCraftAction Action, EDLCraftResult Result, const FString& Msg) const;
	int32 RollDefenseQuality(); // DT_DefenseQuality weights -> Order (0 Common .. 3 Epic); 0 without the table
	FDLCraftOutcome DoSalvage(IDLCraftingInventory& Inv, const FDLCraftRequest& R);
	FDLCraftOutcome DoItemAction(IDLCraftingInventory& Inv, const FDLCraftRequest& R);
	FDLCraftOutcome DoEnchant(IDLCraftingInventory& Inv, const FDLCraftRequest& R);
	FDLCraftOutcome DoFuseStones(IDLCraftingInventory& Inv, const FDLCraftRequest& R);
	FDLCraftOutcome DoFuseGems(IDLCraftingInventory& Inv, const FDLCraftRequest& R);
	FDLCraftOutcome DoSocket(IDLCraftingInventory& Inv, const FDLCraftRequest& R);
	FDLCraftOutcome DoCraftDefense(IDLCraftingInventory& Inv, const FDLCraftRequest& R);
	FDLCraftOutcome DoResetScroll(IDLCraftingInventory& Inv, const FDLCraftRequest& R, UDLDungeonLockoutComponent* Lockouts);

	UPROPERTY(Transient) TObjectPtr<UDataTable> Globals;
	UPROPERTY(Transient) TObjectPtr<UDataTable> Recipes;
	UPROPERTY(Transient) TObjectPtr<UDataTable> Actions;
	UPROPERTY(Transient) TObjectPtr<UDataTable> Salvage;
	UPROPERTY(Transient) TObjectPtr<UDataTable> Defenses;
	UPROPERTY(Transient) TObjectPtr<UDataTable> DefenseQuality;
	UPROPERTY(Transient) TObjectPtr<UDataTable> Gems;
	UPROPERTY(Transient) TObjectPtr<UDataTable> GemLevels;
	UPROPERTY(Transient) TObjectPtr<UDataTable> Leans;
	UPROPERTY(Transient) TObjectPtr<UDataTable> Vendor;
	UPROPERTY(Transient) TObjectPtr<UDataTable> Materials; // DT_Materials_All from the loot settings

	TMap<FString, TArray<FName>> MaterialsByKind; // Scrap/Family/Essence/DungeonShard/BossCore -> rows, cheapest first
	TArray<TWeakObjectPtr<UDLCraftingStationComponent>> Stations;
	FRandomStream Rng;
};
