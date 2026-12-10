// DeathlessLands - crafting, enchanting and support gems. See DLCraftingSubsystem.h.
#include "Crafting/DLCraftingSubsystem.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "Crafting/DLCraftingSettings.h"
#include "Crafting/DLCraftingInventory.h"
#include "Crafting/DLCraftingStationComponent.h"
#include "Crafting/DLDungeonLockoutComponent.h"
#include "Loot/DLLootSubsystem.h"
#include "Loot/DLLootSettings.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLCraft, Log, All);

#define LOCTEXT_NAMESPACE "DLCrafting"

namespace DLCraft
{
	static const FName RarityNames[6] = { TEXT("Common"), TEXT("Magic"), TEXT("Rare"), TEXT("Epic"), TEXT("Heroic"), TEXT("Legendary") };
	static const FName SupportGemStack(TEXT("ITEM_SupportGem"));
	static const FName EliteSigil(TEXT("ITEM_EliteSigil"));
	static const FName ResetScroll(TEXT("ITEM_ResetScroll"));
	static const FName RaidResetScroll(TEXT("ITEM_RaidResetScroll"));

	template <typename T>
	static T* LoadTable(const TSoftObjectPtr<UDataTable>& Soft)
	{
		return Soft.IsNull() ? nullptr : Cast<T>(Soft.LoadSynchronous());
	}

	static TArray<FName> SplitNames(const FString& Pipe)
	{
		TArray<FString> Parts;
		Pipe.ParseIntoArray(Parts, TEXT("|"));
		TArray<FName> Out;
		for (const FString& P : Parts) Out.Add(FName(*P.TrimStartAndEnd()));
		return Out;
	}

	static bool IsWeapon(const UDLLootSubsystem* Loot, const FDLItemInstance& Item)
	{
		const FDLItemBaseRow* Base = Loot ? Loot->FindBase(Item.BaseId) : nullptr;
		return Base && Base->Category == TEXT("Weapon");
	}

	static int32 Ceil(int32 N, float Mult) { return N <= 0 ? 0 : FMath::CeilToInt(N * Mult); }
}

// ---------------------------------------------------------------- lifetime

bool UDLCraftingSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void UDLCraftingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UDLLootSubsystem>();
	Super::Initialize(Collection);
	Rng.Initialize(FPlatformTime::Cycles() ^ 0x5EED);
	LoadTables();
}

void UDLCraftingSubsystem::Deinitialize()
{
	MaterialsByKind.Empty();
	Stations.Empty();
	Super::Deinitialize();
}

void UDLCraftingSubsystem::LoadTables()
{
	const UDLCraftingSettings* S = GetDefault<UDLCraftingSettings>();
	Globals = DLCraft::LoadTable<UDataTable>(S->CraftingGlobals);
	Recipes = DLCraft::LoadTable<UDataTable>(S->ForgeRecipes);
	Actions = DLCraft::LoadTable<UDataTable>(S->CraftActions);
	Salvage = DLCraft::LoadTable<UDataTable>(S->SalvageYield);
	Defenses = DLCraft::LoadTable<UDataTable>(S->TownDefenses);
	DefenseQuality = DLCraft::LoadTable<UDataTable>(S->DefenseQuality);
	Gems = DLCraft::LoadTable<UDataTable>(S->SupportGems);
	GemLevels = DLCraft::LoadTable<UDataTable>(S->GemLevels);
	Leans = DLCraft::LoadTable<UDataTable>(S->MaterialLean);
	Vendor = DLCraft::LoadTable<UDataTable>(S->CraftVendor);
	Materials = DLCraft::LoadTable<UDataTable>(GetDefault<UDLLootSettings>()->Materials);

	if (!Globals || !Recipes || !Actions || !Gems || !GemLevels)
	{
		UE_LOG(LogDLCraft, Error, TEXT("Crafting tables missing: set them in Project Settings > Game > DeathlessLands Crafting."));
	}

	MaterialsByKind.Empty();
	if (Materials)
	{
		TMap<FString, TArray<TPair<FName, int32>>> Sort;
		Materials->ForeachRow<FDLMaterialRow>(TEXT("DLCraft"), [&](const FName& Key, const FDLMaterialRow& Row)
		{
			Sort.FindOrAdd(Row.Kind).Emplace(Key, Row.Tier * 100000 + Row.SellGold); // cheapest (low tier, low value) first
		});
		for (TPair<FString, TArray<TPair<FName, int32>>>& It : Sort)
		{
			It.Value.Sort([](const TPair<FName, int32>& A, const TPair<FName, int32>& B) { return A.Value < B.Value; });
			TArray<FName>& Out = MaterialsByKind.FindOrAdd(It.Key);
			for (const TPair<FName, int32>& P : It.Value) Out.Add(P.Key);
		}
	}
}

UDLLootSubsystem* UDLCraftingSubsystem::Loot() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;
}

bool UDLCraftingSubsystem::IsServer() const
{
	return GetWorld() && GetWorld()->GetNetMode() != NM_Client;
}

// ---------------------------------------------------------------- lookups

float UDLCraftingSubsystem::GetGlobal(FName Name, float Default) const
{
	const FDLLootGlobalRow* Row = Globals ? Globals->FindRow<FDLLootGlobalRow>(Name, TEXT("DLCraft"), false) : nullptr;
	return Row ? Row->Value : Default;
}

const FDLSupportGemRow* UDLCraftingSubsystem::FindGem(FName GemId) const
{
	return Gems ? Gems->FindRow<FDLSupportGemRow>(GemId, TEXT("DLCraft"), false) : nullptr;
}

const FDLForgeRecipeRow* UDLCraftingSubsystem::FindRecipe(FName RecipeId) const
{
	return Recipes ? Recipes->FindRow<FDLForgeRecipeRow>(RecipeId, TEXT("DLCraft"), false) : nullptr;
}

const FDLTownDefenseRow* UDLCraftingSubsystem::FindDefense(FName DefenseId) const
{
	return Defenses ? Defenses->FindRow<FDLTownDefenseRow>(DefenseId, TEXT("DLCraft"), false) : nullptr;
}

FName UDLCraftingSubsystem::ActionRowName(EDLCraftAction Action)
{
	const UEnum* E = StaticEnum<EDLCraftAction>();
	return FName(*E->GetNameStringByValue(static_cast<int64>(Action)));
}

const FDLCraftActionRow* UDLCraftingSubsystem::FindAction(EDLCraftAction Action) const
{
	return Actions ? Actions->FindRow<FDLCraftActionRow>(ActionRowName(Action), TEXT("DLCraft"), false) : nullptr;
}

EDLCraftStation UDLCraftingSubsystem::ParseStation(const FString& S)
{
	if (S == TEXT("Blacksmith")) return EDLCraftStation::Blacksmith;
	if (S == TEXT("Enchanter")) return EDLCraftStation::Enchanter;
	if (S == TEXT("Vendor")) return EDLCraftStation::Vendor;
	return EDLCraftStation::None; // Anywhere
}

FString UDLCraftingSubsystem::MaterialKind(FName MaterialId) const
{
	const FDLMaterialRow* Row = Materials ? Materials->FindRow<FDLMaterialRow>(MaterialId, TEXT("DLCraft"), false) : nullptr;
	return Row ? Row->Kind : FString();
}

FName UDLCraftingSubsystem::GetStoneId(int32 StoneLevel)
{
	return FName(*FString::Printf(TEXT("ITEM_StoneOfEnchant_L%d"), FMath::Max(1, StoneLevel)));
}

// ---------------------------------------------------------------- previews

int64 UDLCraftingSubsystem::GetCraftFee(int32 HeroLevel) const
{
	return static_cast<int64>(GetGlobal(TEXT("CraftFeeBase"), 1000.f)) + static_cast<int64>(GetGlobal(TEXT("CraftFeePerLevel"), 100.f)) * FMath::Max(1, HeroLevel);
}

int64 UDLCraftingSubsystem::GetEnchantFee(int32 ItemLevel) const
{
	return static_cast<int64>(GetGlobal(TEXT("EnchantFeeBase"), 500.f)) + static_cast<int64>(GetGlobal(TEXT("EnchantFeePerItemLevel"), 50.f)) * FMath::Max(1, ItemLevel);
}

float UDLCraftingSubsystem::GetEnchantChance(int32 CurrentEnchantLevel) const
{
	return 1.f / (1.f + GetGlobal(TEXT("EnchantSuccessK"), 0.15f) * FMath::Max(0, CurrentEnchantLevel));
}

int32 UDLCraftingSubsystem::GetSigilCost(EDLRarity CurrentRarity) const
{
	if (CurrentRarity == EDLRarity::Legendary) return 0;
	const UDLLootSubsystem* L = Loot();
	const FDLRarityRow* Next = L ? L->FindRarity(static_cast<EDLRarity>(static_cast<int32>(CurrentRarity) + 1)) : nullptr;
	return Next ? Next->SigilsToReachFromPrev : 0;
}

TArray<float> UDLCraftingSubsystem::GetForgeOdds(FName RecipeId) const
{
	TArray<float> Out;
	Out.Init(0.f, 6);
	const FDLForgeRecipeRow* R = FindRecipe(RecipeId);
	if (!R) return Out;
	float Total = 0.f;
	for (int32 i = 0; i < 6; ++i) Total += R->Weight(i);
	if (Total <= 0.f) return Out;
	const float Insp = GetGlobal(TEXT("ForgeInspiredChance"), 0.02f);
	for (int32 i = 0; i < 6; ++i)
	{
		const float P = R->Weight(i) / Total;
		Out[i] += P * (i < 5 ? 1.f - Insp : 1.f);
		if (i < 5) Out[i + 1] += P * Insp;
	}
	return Out;
}

FDLMaterialNeeds UDLCraftingSubsystem::GetForgeNeeds(FName RecipeId, bool bSurprise, int32 HeroLevel) const
{
	FDLMaterialNeeds N;
	const FDLForgeRecipeRow* R = FindRecipe(RecipeId);
	if (!R) return N;
	const float M = (bSurprise && !R->SurpriseOnly) ? GetGlobal(TEXT("ForgeAnyTargetCostMult"), 0.75f) : 1.f;
	N.Scrap = DLCraft::Ceil(R->Scrap, M);
	N.Family = DLCraft::Ceil(R->Family, M);
	N.Essence = DLCraft::Ceil(R->Essence, M);
	N.DungeonShard = DLCraft::Ceil(R->DungeonShard, M);
	N.BossCore = R->BossCore; // a Boss Core is never split
	N.Gold = GetCraftFee(HeroLevel);
	return N;
}

FDLMaterialNeeds UDLCraftingSubsystem::GetActionNeeds(EDLCraftAction Action, const FDLItemInstance& Item, int32 HeroLevel, FName DefenseId, int32 StoneLevel) const
{
	FDLMaterialNeeds N;
	if (Action == EDLCraftAction::CraftDefense)
	{
		if (const FDLTownDefenseRow* D = FindDefense(DefenseId))
		{
			N.Scrap = D->Scrap; N.Family = D->Family; N.Essence = D->Essence; N.EssenceId = D->EssenceId; N.DungeonShard = D->DungeonShard;
		}
		N.Gold = GetCraftFee(HeroLevel);
		return N;
	}
	if (const FDLCraftActionRow* A = FindAction(Action))
	{
		N.Scrap = A->Scrap; N.Family = A->Family; N.Essence = A->Essence; N.DungeonShard = A->DungeonShard; N.Stones = A->Stones;
		N.EliteSigils = A->EliteSigils < 0 ? GetSigilCost(Item.Rarity) : A->EliteSigils;
		if (A->FeeKind == TEXT("Craft")) N.Gold = GetCraftFee(HeroLevel);
		else if (A->FeeKind == TEXT("Enchant")) N.Gold = GetEnchantFee(Item.ItemLevel);
		else if (A->FeeKind == TEXT("Fuse"))
		{
			N.Gold = Action == EDLCraftAction::FuseGems ? static_cast<int64>(GetGlobal(TEXT("GemFuseFeeBase"), 5000.f))
				: static_cast<int64>(GetGlobal(TEXT("StoneFuseFeePerLevel"), 200.f)) * (StoneLevel + 1);
		}
	}
	if (Action == EDLCraftAction::BuyResetScroll) N.Gold = static_cast<int64>(GetGlobal(TEXT("ResetScrollPriceGold"), 50000.f));
	return N;
}

// ---------------------------------------------------------------- gems

float UDLCraftingSubsystem::GetGemModValue(const FDLSocketedGem& Gem, int32 ModIndex) const
{
	const FDLSupportGemRow* Row = FindGem(Gem.GemId);
	if (!Row || ModIndex < 0 || ModIndex > 2) return 0.f;
	const FName Key = ModIndex == 0 ? Row->Mod1Key : ModIndex == 1 ? Row->Mod2Key : Row->Mod3Key;
	if (Key.IsNone()) return 0.f;
	const float A = ModIndex == 0 ? Row->Mod1L1 : ModIndex == 1 ? Row->Mod2L1 : Row->Mod3L1;
	const float B = ModIndex == 0 ? Row->Mod1L20 : ModIndex == 1 ? Row->Mod2L20 : Row->Mod3L20;
	// Level 1 -> 20 is a straight line; past 20 (GemMaxLevel 0) it keeps going at the same rate.
	const float T = (FMath::Max(1, Gem.Level) - 1) / 19.f;
	float V = A + (B - A) * T;
	// Greater gems: x1.5 in the improving direction, only for mods that scale with level (constants like "-30% area" stay).
	if (Gem.Grade == EDLGemGrade::Greater && !FMath::IsNearlyEqual(A, B))
	{
		const float Extra = GetGlobal(TEXT("GreaterGemEffectMult"), 1.5f) - 1.f;
		V += FMath::Abs(V) * Extra * FMath::Sign(B - A);
	}
	const FString K = Key.ToString();
	if (K.EndsWith(TEXT("Count")) || K.EndsWith(TEXT("Targets"))) V = FMath::FloorToFloat(V);
	else V = FMath::RoundToFloat(V * 10.f) / 10.f;
	return V;
}

FText UDLCraftingSubsystem::GetGemDescription(const FDLSocketedGem& Gem) const
{
	const FDLSupportGemRow* Row = FindGem(Gem.GemId);
	if (!Row) return FText::GetEmpty();
	FFormatOrderedArguments Args;
	for (int32 i = 0; i < 3; ++i) Args.Add(FText::AsNumber(GetGemModValue(Gem, i)));
	return FText::Format(Row->Description, Args);
}

int64 UDLCraftingSubsystem::GetGemXPToNext(int32 Level) const
{
	const int32 Max = static_cast<int32>(GetGlobal(TEXT("GemMaxLevel"), 20.f));
	if (Max > 0 && Level >= Max) return 0;
	if (GemLevels)
	{
		const FDLGemLevelRow* Row = GemLevels->FindRow<FDLGemLevelRow>(FName(*FString::Printf(TEXT("G%d"), Level)), TEXT("DLCraft"), false);
		if (Row && Row->XPToNext > 0) return Row->XPToNext;
		// Past the table (no cap): continue the curve from G19.
		const FDLGemLevelRow* Last = GemLevels->FindRow<FDLGemLevelRow>(TEXT("G19"), TEXT("DLCraft"), false);
		if (Last) return static_cast<int64>(Last->XPToNext * FMath::Pow(Level / 19.0, 1.5));
	}
	return 0;
}

FDLSocketedGem UDLCraftingSubsystem::RollSupportGem(EDLGemGrade Grade)
{
	FDLSocketedGem Gem;
	if (!Gems) return Gem;
	const bool bLegendary = Grade == EDLGemGrade::Legendary;
	TArray<TPair<FName, float>> Pool;
	float Total = 0.f;
	Gems->ForeachRow<FDLSupportGemRow>(TEXT("DLCraft"), [&](const FName& Key, const FDLSupportGemRow& Row)
	{
		if (Row.IsLegendary() != bLegendary || Row.DropWeight <= 0.f) return;
		Pool.Emplace(Key, Row.DropWeight);
		Total += Row.DropWeight;
	});
	float Pick = Rng.FRand() * Total;
	for (const TPair<FName, float>& P : Pool)
	{
		if (Pick < P.Value) { Gem.GemId = P.Key; break; }
		Pick -= P.Value;
	}
	if (Gem.GemId.IsNone() && Pool.Num()) Gem.GemId = Pool.Last().Key;
	Gem.Grade = Grade;
	Gem.Level = 1;
	return Gem;
}

FDLCraftOutcome UDLCraftingSubsystem::OpenSupportGems(IDLCraftingInventory& Inv)
{
	FDLCraftOutcome Out;
	Out.Action = EDLCraftAction::IdentifyGems;
	if (!IsServer()) return Fail(Out.Action, EDLCraftResult::InvalidRequest, TEXT("Server only."));
	for (int32 Grade = 2; Grade >= 0; --Grade) // best first, in case the pouch fills up
	{
		int32 N = Inv.CountStack(DLCraft::SupportGemStack, Grade);
		while (N-- > 0 && Inv.GetFreeGemSlots() > 0)
		{
			const FDLSocketedGem Gem = RollSupportGem(static_cast<EDLGemGrade>(Grade));
			if (!Gem.IsValid() || !Inv.RemoveStack(DLCraft::SupportGemStack, 1, Grade)) break;
			Inv.AddGem(Gem);
			Out.GemsGained.Add(Gem);
		}
	}
	Out.Result = Out.GemsGained.Num() ? EDLCraftResult::Success : EDLCraftResult::InvalidItem;
	if (Out.GemsGained.Num() == 0) Out.Message = LOCTEXT("NoGems", "No unopened gems, or the gem pouch is full.");
	return Out;
}

bool UDLCraftingSubsystem::AwardGemXP(IDLCraftingInventory& Inv, int64 HeroXP, TArray<FDLGemLevelUp>& OutLevelUps)
{
	if (!IsServer() || HeroXP <= 0) return false;
	const int64 XP = static_cast<int64>(HeroXP * GetGlobal(TEXT("GemXPShare"), 1.f));
	if (XP <= 0) return false;
	TArray<FGuid> Ids;
	Inv.GetEquippedItemIds(Ids);
	bool bAny = false;
	for (const FGuid& Id : Ids)
	{
		FDLItemInstance Item;
		if (!Inv.GetItem(Id, Item) || Item.Gems.Num() == 0) continue;
		bool bChanged = false;
		for (FDLSocketedGem& Gem : Item.Gems)
		{
			int64 Need = GetGemXPToNext(Gem.Level);
			if (Need <= 0) continue; // maxed
			Gem.XP += XP;
			bChanged = true;
			while (Need > 0 && Gem.XP >= Need)
			{
				Gem.XP -= Need;
				++Gem.Level;
				FDLGemLevelUp Up;
				Up.ItemId = Item.ItemId; Up.GemId = Gem.GemId; Up.NewLevel = Gem.Level;
				OutLevelUps.Add(Up);
				Need = GetGemXPToNext(Gem.Level);
			}
			if (Need <= 0) Gem.XP = 0;
		}
		if (bChanged) { Inv.UpdateItem(Item); bAny = true; }
	}
	return bAny;
}

TArray<FDLSkillSupportMods> UDLCraftingSubsystem::BuildSupportMods(const TArray<FDLItemInstance>& EquippedItems) const
{
	// 1) collect gems per skill; duplicates of the same gem on one skill: keep the strongest (grade, then level)
	TMap<FName, TMap<FName, FDLSocketedGem>> PerSkill;
	const UDLLootSubsystem* L = Loot();
	for (const FDLItemInstance& Item : EquippedItems)
	{
		if (Item.Gems.Num() == 0) continue;
		TArray<FName> Targets;
		if (DLCraft::IsWeapon(L, Item))
		{
			Targets = Item.GrantedSpells;                      // weapon sockets support the weapon's own spells
			if (!Item.LegendarySpell.IsNone()) Targets.Add(Item.LegendarySpell);
		}
		else if (!Item.AssignedSkill.IsNone())
		{
			Targets.Add(Item.AssignedSkill);                   // armor: the skill the player linked it to
		}
		for (const FName& Skill : Targets)
		{
			TMap<FName, FDLSocketedGem>& Map = PerSkill.FindOrAdd(Skill);
			for (const FDLSocketedGem& Gem : Item.Gems)
			{
				if (!Gem.IsValid()) continue;
				FDLSocketedGem* Have = Map.Find(Gem.GemId);
				if (!Have || Gem.Grade > Have->Grade || (Gem.Grade == Have->Grade && Gem.Level > Have->Level)) Map.Add(Gem.GemId, Gem);
			}
		}
	}
	// 2) sum mods, multiply mana, collect tags
	TArray<FDLSkillSupportMods> Out;
	for (const TPair<FName, TMap<FName, FDLSocketedGem>>& It : PerSkill)
	{
		FDLSkillSupportMods M;
		M.SkillId = It.Key;
		for (const TPair<FName, FDLSocketedGem>& G : It.Value)
		{
			const FDLSupportGemRow* Row = FindGem(G.Key);
			if (!Row) continue;
			M.Gems.Add(G.Value);
			M.ManaMult *= FMath::Max(0.f, Row->ManaMult);
			if (Row->Tag.IsValid()) M.Tags.AddTag(Row->Tag);
			const FName Keys[3] = { Row->Mod1Key, Row->Mod2Key, Row->Mod3Key };
			for (int32 i = 0; i < 3; ++i)
			{
				// winter_gem: "Gear.*" keys are worn-gear traits (UDLInventoryComponent sums them), not skill mods
				if (!Keys[i].IsNone() && !Keys[i].ToString().StartsWith(TEXT("Gear."))) M.Add(Keys[i], GetGemModValue(G.Value, i));
			}
		}
		Out.Add(MoveTemp(M));
	}
	return Out;
}

// ---------------------------------------------------------------- stations

void UDLCraftingSubsystem::RegisterStation(UDLCraftingStationComponent* Station)
{
	Stations.AddUnique(Station);
}

void UDLCraftingSubsystem::UnregisterStation(UDLCraftingStationComponent* Station)
{
	Stations.Remove(Station);
}

EDLCraftStation UDLCraftingSubsystem::GetStationsNear(const FVector& Location, float Range) const
{
	EDLCraftStation Flags = EDLCraftStation::None;
	for (const TWeakObjectPtr<UDLCraftingStationComponent>& W : Stations)
	{
		const UDLCraftingStationComponent* S = W.Get();
		if (!S || !S->IsOpen() || !S->GetOwner()) continue;
		if (FVector::DistSquared(S->GetOwner()->GetActorLocation(), Location) <= FMath::Square(Range)) Flags |= S->GetServices();
	}
	return Flags;
}

// ---------------------------------------------------------------- material plans

bool UDLCraftingSubsystem::PlanStack(IDLCraftingInventory& Inv, FName StackId, int32 Need, TArray<FDLStackDrop>& InOutPlan, int32 Level) const
{
	if (Need <= 0) return true;
	int32 Planned = 0;
	for (const FDLStackDrop& P : InOutPlan) if (P.ItemId == StackId && P.Level == Level) Planned += P.Count;
	if (Inv.CountStack(StackId, Level) - Planned < Need) return false;
	InOutPlan.Add(FDLStackDrop(StackId, Need, Level));
	return true;
}

bool UDLCraftingSubsystem::PlanKind(IDLCraftingInventory& Inv, const FString& Kind, int32 Need, const TArray<FDLStackDrop>& Chosen, TArray<FDLStackDrop>& InOutPlan, FName OnlyId) const
{
	if (Need <= 0) return true;
	auto Available = [&](FName Id)
	{
		int32 Planned = 0;
		for (const FDLStackDrop& P : InOutPlan) if (P.ItemId == Id) Planned += P.Count;
		return Inv.CountStack(Id) - Planned;
	};
	int32 Left = Need;
	// 1) what the player dragged in, in their order
	for (const FDLStackDrop& C : Chosen)
	{
		if (Left <= 0) break;
		if (!OnlyId.IsNone() && C.ItemId != OnlyId) continue;
		if (MaterialKind(C.ItemId) != Kind) continue;
		const int32 Take = FMath::Min3(Left, FMath::Max(0, C.Count), Available(C.ItemId));
		if (Take > 0) { InOutPlan.Add(FDLStackDrop(C.ItemId, Take, -1)); Left -= Take; }
	}
	// 2) auto-fill from the cheapest rows of that kind
	if (Left > 0)
	{
		const TArray<FName>* Rows = MaterialsByKind.Find(Kind);
		if (Rows)
		{
			for (const FName& Id : *Rows)
			{
				if (Left <= 0) break;
				if (!OnlyId.IsNone() && Id != OnlyId) continue;
				const int32 Take = FMath::Min(Left, Available(Id));
				if (Take > 0) { InOutPlan.Add(FDLStackDrop(Id, Take, -1)); Left -= Take; }
			}
		}
	}
	return Left <= 0;
}

void UDLCraftingSubsystem::ConsumePlan(IDLCraftingInventory& Inv, const TArray<FDLStackDrop>& Plan) const
{
	for (const FDLStackDrop& P : Plan) Inv.RemoveStack(P.ItemId, P.Count, P.Level);
}

// ---------------------------------------------------------------- affix shaping

TArray<FName> UDLCraftingSubsystem::LeanStats(FName MaterialId, bool bWeapon) const
{
	const FDLMaterialLeanRow* Row = Leans ? Leans->FindRow<FDLMaterialLeanRow>(MaterialId, TEXT("DLCraft"), false) : nullptr;
	return Row ? DLCraft::SplitNames(bWeapon ? Row->WeaponStats : Row->ArmorStats) : TArray<FName>();
}

bool UDLCraftingSubsystem::ForceAffixFrom(FDLItemInstance& Item, const TArray<FName>& Stats, TSet<int32>& Locked)
{
	UDLLootSubsystem* L = Loot();
	if (!L || Stats.Num() == 0) return false;
	// Already has one of them: lock it and stop.
	for (int32 i = 0; i < Item.Affixes.Num(); ++i)
	{
		if (Stats.Contains(Item.Affixes[i].StatId)) { Locked.Add(i); return true; }
	}
	// Replace a random unlocked affix (or add one if the item has none).
	TArray<int32> Free;
	for (int32 i = 0; i < Item.Affixes.Num(); ++i) if (!Locked.Contains(i)) Free.Add(i);
	if (Item.Affixes.Num() > 0 && Free.Num() == 0) return false;
	FDLRolledStat Removed;
	int32 Slot = INDEX_NONE;
	if (Free.Num())
	{
		Slot = Free[Rng.RandRange(0, Free.Num() - 1)];
		Removed = Item.Affixes[Slot];
		Item.Affixes.RemoveAt(Slot);
	}
	if (L->AddAffixFrom(Item, Stats))
	{
		const FDLRolledStat New = Item.Affixes.Pop();
		const int32 At = Slot == INDEX_NONE ? Item.Affixes.Num() : Slot;
		Item.Affixes.Insert(New, At);
		Locked.Add(At);
		return true;
	}
	if (Slot != INDEX_NONE) Item.Affixes.Insert(Removed, Slot); // no stat of that lean fits this slot: undo
	return false;
}

void UDLCraftingSubsystem::ApplyMasterwork(FDLItemInstance& Item)
{
	UDLLootSubsystem* L = Loot();
	const FDLItemBaseRow* Base = L ? L->FindBase(Item.BaseId) : nullptr;
	const FDLRarityRow* R = L ? L->FindRarity(Item.Rarity) : nullptr;
	if (!Base || !R) return;
	Item.SocketCount = FMath::Min(Item.SocketCount + 1, Base->MaxSockets);
	if (Item.Affixes.Num())
	{
		FDLRolledStat& A = Item.Affixes[Rng.RandRange(0, Item.Affixes.Num() - 1)];
		float Min = 0.f, Max = 0.f;
		L->GetStatRange(A.StatId, Item.ItemLevel, Min, Max);
		const FDLItemStatRow* S = L->FindStat(A.StatId);
		float V = Min + (Max - Min) * R->BandMax;
		V = (S && S->Kind == TEXT("Percent")) ? FMath::RoundToFloat(V * 10.f) / 10.f : FMath::Max(1.f, static_cast<float>(FMath::RoundToInt(V)));
		A.Value = FMath::Max(A.Value, V);
	}
}

FName UDLCraftingSubsystem::PickMaterialOfKind(const FString& Kind, const TArray<FName>& PreferStats, bool bWeapon)
{
	const TArray<FName>* Rows = MaterialsByKind.Find(Kind);
	if (!Rows || Rows->Num() == 0) return NAME_None;
	TArray<FName> Match;
	for (const FName& Id : *Rows)
	{
		for (const FName& S : LeanStats(Id, bWeapon))
		{
			if (PreferStats.Contains(S)) { Match.Add(Id); break; }
		}
	}
	const TArray<FName>& Pool = Match.Num() ? Match : *Rows;
	return Pool[Rng.RandRange(0, Pool.Num() - 1)];
}

// ---------------------------------------------------------------- forge

EDLRarity UDLCraftingSubsystem::RollForgeRarity(const FDLForgeRecipeRow& Recipe, bool& bOutInspired)
{
	float Total = 0.f;
	for (int32 i = 0; i < 6; ++i) Total += Recipe.Weight(i);
	int32 Pick = 0;
	for (int32 i = 0; i < 6; ++i) if (Recipe.Weight(i) > 0.f) Pick = i; // float-rounding fallback: the best rarity that has weight
	float P = Rng.FRand() * Total;
	for (int32 i = 0; i < 6; ++i)
	{
		if (Recipe.Weight(i) <= 0.f) continue;
		if (P < Recipe.Weight(i)) { Pick = i; break; }
		P -= Recipe.Weight(i);
	}
	bOutInspired = Pick < 5 && Rng.FRand() < GetGlobal(TEXT("ForgeInspiredChance"), 0.02f);
	return static_cast<EDLRarity>(bOutInspired ? Pick + 1 : Pick);
}

FDLCraftOutcome UDLCraftingSubsystem::Forge(IDLCraftingInventory& Inv, const FDLForgeRequest& Req)
{
	const EDLCraftAction Act = EDLCraftAction::Forge;
	if (!IsServer()) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Server only."));
	UDLLootSubsystem* L = Loot();
	const FDLForgeRecipeRow* Recipe = FindRecipe(Req.RecipeId);
	if (!L || !Recipe) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Unknown recipe."));
	const int32 Hero = FMath::Max(1, Inv.GetHeroLevel());
	if (Hero < Recipe->MinCharacterLevel) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Level too low for this recipe."));
	if (!Inv.HasFreeItemSlot()) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Your bag is full."));

	const FName Target = Recipe->SurpriseOnly ? NAME_None : Req.Target;
	const FDLMaterialNeeds Need = GetForgeNeeds(Req.RecipeId, Target.IsNone(), Hero);
	if (Inv.GetGold() < Need.Gold) return Fail(Act, EDLCraftResult::NotEnoughGold, TEXT("Not enough gold."));

	TArray<FDLStackDrop> Plan;
	const bool bHave = PlanKind(Inv, TEXT("Scrap"), Need.Scrap, Req.Materials, Plan)
		&& PlanKind(Inv, TEXT("Family"), Need.Family, Req.Materials, Plan)
		&& PlanKind(Inv, TEXT("Essence"), Need.Essence, Req.Materials, Plan)
		&& PlanKind(Inv, TEXT("DungeonShard"), Need.DungeonShard, Req.Materials, Plan)
		&& PlanKind(Inv, TEXT("BossCore"), Need.BossCore, Req.Materials, Plan);
	if (!bHave) return Fail(Act, EDLCraftResult::MissingMaterials, TEXT("Missing materials."));

	// Roll first, pay after: nothing below can fail once the base exists.
	bool bInspired = false;
	const EDLRarity Rarity = RollForgeRarity(*Recipe, bInspired);
	const int32 ILvl = Hero + Recipe->ILvlBonus;
	const FName BaseId = L->PickBaseFor(ILvl, Target, Rarity);   // accessory headgear only at Rare or better
	if (BaseId.IsNone()) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Nothing of that type can be forged at your level."));
	FDLItemInstance Item = L->RollItem(Rarity, ILvl, BaseId);
	if (!Item.IsValid()) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Forge tables missing."));

	if (!Inv.SpendGold(Need.Gold)) return Fail(Act, EDLCraftResult::NotEnoughGold, TEXT("Not enough gold."));
	ConsumePlan(Inv, Plan);

	// Materials steer the result: each Essence guarantees one affix of its element, each of the 2 biggest family stacks has a 50% lean.
	const bool bWeapon = DLCraft::IsWeapon(L, Item);
	TSet<int32> Locked;
	TArray<FName> Essences;
	TArray<TPair<FName, int32>> Families;
	for (const FDLStackDrop& P : Plan)
	{
		const FString Kind = MaterialKind(P.ItemId);
		if (Kind == TEXT("Essence")) Essences.AddUnique(P.ItemId);
		else if (Kind == TEXT("Family"))
		{
			TPair<FName, int32>* F = Families.FindByPredicate([&](const TPair<FName, int32>& E) { return E.Key == P.ItemId; });
			if (F) F->Value += P.Count; else Families.Emplace(P.ItemId, P.Count);
		}
	}
	if (GetGlobal(TEXT("EssenceGuaranteedAffix"), 1.f) > 0.f)
	{
		for (const FName& E : Essences) ForceAffixFrom(Item, LeanStats(E, bWeapon), Locked);
	}
	Families.Sort([](const TPair<FName, int32>& A, const TPair<FName, int32>& B) { return A.Value > B.Value; });
	for (int32 i = 0; i < FMath::Min(2, Families.Num()); ++i)
	{
		if (Rng.FRand() < GetGlobal(TEXT("FamilyLeanChance"), 0.5f)) ForceAffixFrom(Item, LeanStats(Families[i].Key, bWeapon), Locked);
	}

	FDLCraftOutcome Out;
	Out.Action = Act;
	Out.bInspired = bInspired;
	if (Rng.FRand() < GetGlobal(TEXT("ForgeMasterworkChance"), 0.05f)) { ApplyMasterwork(Item); Out.bMasterwork = true; }
	if (Recipe->GrantsLegendarySpell)
	{
		if (bWeapon && Item.LegendarySpell.IsNone()) Item.LegendarySpell = L->PickLegendarySpell();
		const TArray<FName>& Sets = GetDefault<UDLLootSettings>()->ArmorSetIds;
		if (!bWeapon && Item.SetId.IsNone() && Sets.Num()) Item.SetId = Sets[Rng.RandRange(0, Sets.Num() - 1)];
	}
	Inv.AddItem(Item);
	Out.Result = EDLCraftResult::Success;
	Out.Item = Item;
	Out.GoldSpent = Need.Gold;
	return Out;
}

// ---------------------------------------------------------------- actions

FDLCraftOutcome UDLCraftingSubsystem::Fail(EDLCraftAction Action, EDLCraftResult Result, const FString& Msg) const
{
	FDLCraftOutcome O;
	O.Action = Action;
	O.Result = Result;
	O.Message = DLLoc::T(Msg);   // localization_sk
	return O;
}

FDLCraftOutcome UDLCraftingSubsystem::Perform(IDLCraftingInventory& Inv, const FDLCraftRequest& R, EDLCraftStation StationsNear, UDLDungeonLockoutComponent* Lockouts)
{
	if (!IsServer()) return Fail(R.Action, EDLCraftResult::InvalidRequest, TEXT("Server only."));
	if (R.Action == EDLCraftAction::Forge) return Fail(R.Action, EDLCraftResult::InvalidRequest, TEXT("Use Forge()."));
	if (R.Action == EDLCraftAction::IdentifyGems) return OpenSupportGems(Inv);

	const FDLCraftActionRow* Row = FindAction(R.Action);
	if (!Row) return Fail(R.Action, EDLCraftResult::Disabled, TEXT("This action is not in DT_CraftActions."));
	const EDLCraftStation Need = ParseStation(Row->Station);
	if (Need != EDLCraftStation::None && !EnumHasAnyFlags(StationsNear, Need))
	{
		return Fail(R.Action, EDLCraftResult::WrongStation, FString::Printf(TEXT("Visit the %s."), *Row->Station));
	}

	switch (R.Action)
	{
	case EDLCraftAction::Salvage:         return DoSalvage(Inv, R);
	case EDLCraftAction::Enchant:         return DoEnchant(Inv, R);
	case EDLCraftAction::FuseStones:      return DoFuseStones(Inv, R);
	case EDLCraftAction::FuseGems:        return DoFuseGems(Inv, R);
	case EDLCraftAction::SocketGem:
	case EDLCraftAction::UnsocketGem:
	case EDLCraftAction::LinkSkill:       return DoSocket(Inv, R);
	case EDLCraftAction::CraftDefense:    return DoCraftDefense(Inv, R);
	case EDLCraftAction::BuyResetScroll:
	case EDLCraftAction::UseResetScroll:  return DoResetScroll(Inv, R, Lockouts);
	default:                              return DoItemAction(Inv, R);
	}
}

FDLCraftOutcome UDLCraftingSubsystem::DoSalvage(IDLCraftingInventory& Inv, const FDLCraftRequest& R)
{
	const EDLCraftAction Act = R.Action;
	FDLItemInstance Item;
	if (!Inv.GetItem(R.ItemId, Item)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Item not found."));
	if (Inv.IsEquipped(R.ItemId)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Unequip it first."));
	const bool bGemsBack = GetGlobal(TEXT("SalvageReturnsGems"), 1.f) > 0.f;
	if (bGemsBack && Item.Gems.Num() > Inv.GetFreeGemSlots()) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Make room in your gem pouch first."));
	const FDLSalvageYieldRow* Y = Salvage ? Salvage->FindRow<FDLSalvageYieldRow>(DLCraft::RarityNames[static_cast<int32>(Item.Rarity)], TEXT("DLCraft"), false) : nullptr;
	if (!Y) return Fail(Act, EDLCraftResult::Disabled, TEXT("DT_SalvageYield missing."));

	if (!Inv.RemoveItem(R.ItemId)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Item is locked.")); // e.g. offered in a trade
	FDLCraftOutcome Out;
	Out.Action = Act;
	Out.Item = Item;
	const bool bWeapon = DLCraft::IsWeapon(Loot(), Item);
	TArray<FName> Stats;
	for (const FDLRolledStat& A : Item.Affixes) Stats.Add(A.StatId);

	auto Give = [&](FName Id, int32 Count, int32 Level = 0)
	{
		if (Id.IsNone() || Count <= 0) return;
		Inv.AddStack(Id, Count, Level);
		Out.Gained.Add(FDLStackDrop(Id, Count, Level));
	};
	Give(PickMaterialOfKind(TEXT("Scrap"), {}, bWeapon), Rng.RandRange(Y->ScrapMin, Y->ScrapMax));
	if (Rng.FRand() < Y->FamilyChance) Give(PickMaterialOfKind(TEXT("Family"), Stats, bWeapon), 1);            // a material that matches one of its affixes
	const int32 Ess = Rng.RandRange(Y->EssenceMin, Y->EssenceMax);
	for (int32 i = 0; i < Ess; ++i) Give(PickMaterialOfKind(TEXT("Essence"), Stats, bWeapon), 1);
	if (Rng.FRand() < Y->ShardChance) Give(TEXT("Mat_ShardOfDepths"), 1);
	if (Rng.FRand() < Y->SigilChance) Give(DLCraft::EliteSigil, 1);
	const int32 Per = static_cast<int32>(GetGlobal(TEXT("SalvageEnchantStonesPer"), 5.f));
	if (Per > 0 && Item.EnchantLevel >= Per) Give(GetStoneId(1), Item.EnchantLevel / Per, 1);
	if (bGemsBack)
	{
		for (const FDLSocketedGem& G : Item.Gems) { if (Inv.AddGem(G)) Out.GemsGained.Add(G); }
	}
	Out.Result = EDLCraftResult::Success;
	return Out;
}

FDLCraftOutcome UDLCraftingSubsystem::DoItemAction(IDLCraftingInventory& Inv, const FDLCraftRequest& R)
{
	const EDLCraftAction Act = R.Action;
	UDLLootSubsystem* L = Loot();
	FDLItemInstance Item;
	if (!L || !Inv.GetItem(R.ItemId, Item)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Item not found."));
	const FDLItemBaseRow* Base = L->FindBase(Item.BaseId);
	if (!Base) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Unknown item base."));
	const bool bWeapon = Base->Category == TEXT("Weapon");

	// validate the target before anything is paid
	switch (Act)
	{
	case EDLCraftAction::RerollValues:    if (Item.Affixes.Num() == 0) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("No affixes to re-roll.")); break;
	case EDLCraftAction::RerollOneAffix:  if (!Item.Affixes.IsValidIndex(R.Index)) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Pick an affix.")); break;
	case EDLCraftAction::AddSocket:       if (Item.SocketCount >= Base->MaxSockets) return Fail(Act, EDLCraftResult::AtMaximum, TEXT("No room for another socket.")); break;
	case EDLCraftAction::SwapWeaponSpell: if (!bWeapon || !Item.GrantedSpells.IsValidIndex(R.Index)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Pick one of the weapon's spells.")); break;
	case EDLCraftAction::RaiseRarity:     if (Item.Rarity == EDLRarity::Legendary) return Fail(Act, EDLCraftResult::AtMaximum, TEXT("Already Legendary.")); break;
	default: return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Unknown action."));
	}

	const FDLMaterialNeeds Need = GetActionNeeds(Act, Item, Inv.GetHeroLevel());
	if (Inv.GetGold() < Need.Gold) return Fail(Act, EDLCraftResult::NotEnoughGold, TEXT("Not enough gold."));
	TArray<FDLStackDrop> Plan;
	const bool bHave = PlanKind(Inv, TEXT("Scrap"), Need.Scrap, R.Materials, Plan)
		&& PlanKind(Inv, TEXT("Family"), Need.Family, R.Materials, Plan)
		&& PlanKind(Inv, TEXT("Essence"), Need.Essence, R.Materials, Plan, Act == EDLCraftAction::RerollOneAffix ? R.Id : NAME_None)
		&& PlanKind(Inv, TEXT("DungeonShard"), Need.DungeonShard, R.Materials, Plan)
		&& PlanStack(Inv, DLCraft::EliteSigil, Need.EliteSigils, Plan);
	if (!bHave) return Fail(Act, EDLCraftResult::MissingMaterials, TEXT("Missing materials."));
	Inv.SpendGold(Need.Gold);
	ConsumePlan(Inv, Plan);

	FDLCraftOutcome Out;
	Out.Action = Act;
	Out.GoldSpent = Need.Gold;
	Out.Result = EDLCraftResult::Success;
	switch (Act)
	{
	case EDLCraftAction::RerollValues:
		L->RerollAffixValues(Item);
		break;
	case EDLCraftAction::RerollOneAffix:
	{
		// The Essence used picks the new affix's element; the old affix can't come straight back.
		FName EssenceUsed = NAME_None;
		for (const FDLStackDrop& P : Plan) if (MaterialKind(P.ItemId) == TEXT("Essence")) { EssenceUsed = P.ItemId; break; }
		// AddAffixFrom skips stats already on the item, so the old affix stays in place while rolling and can't come straight back.
		const int32 Before = Item.Affixes.Num();
		if (!L->AddAffixFrom(Item, LeanStats(EssenceUsed, bWeapon))) L->AddAffixFrom(Item, TArray<FName>());
		if (Item.Affixes.Num() > Before) Item.Affixes[R.Index] = Item.Affixes.Pop();
		else Out.Message = LOCTEXT("NoOtherAffix", "No other affix fits this item.");
		break;
	}
	case EDLCraftAction::AddSocket:
		Out.Chance = GetGlobal(TEXT("AddSocketChance"), 0.3f);
		if (Rng.FRand() < Out.Chance) ++Item.SocketCount;
		else Out.Result = EDLCraftResult::RollFailed;
		break;
	case EDLCraftAction::SwapWeaponSpell:
		if (!L->SwapGrantedSpell(Item, R.Index)) Out.Message = LOCTEXT("NoOtherSpell", "This weapon's pool has no other spell.");
		break;
	case EDLCraftAction::RaiseRarity:
		L->RaiseRarity(Item);
		break;
	default: break;
	}
	Inv.UpdateItem(Item);
	Out.Item = Item;
	return Out;
}

FDLCraftOutcome UDLCraftingSubsystem::DoEnchant(IDLCraftingInventory& Inv, const FDLCraftRequest& R)
{
	const EDLCraftAction Act = R.Action;
	FDLItemInstance Item;
	if (!Inv.GetItem(R.ItemId, Item)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Item not found."));
	const int32 StoneLevel = FMath::Max(1, R.Level);
	const FName Stone = GetStoneId(StoneLevel);
	const int64 Fee = GetEnchantFee(Item.ItemLevel);
	if (Inv.GetGold() < Fee) return Fail(Act, EDLCraftResult::NotEnoughGold, TEXT("Not enough gold."));
	if (Inv.CountStack(Stone) < 1) return Fail(Act, EDLCraftResult::MissingMaterials, TEXT("No Stone of Enchantment of that level."));
	Inv.SpendGold(Fee);
	Inv.RemoveStack(Stone, 1);

	FDLCraftOutcome Out;
	Out.Action = Act;
	Out.GoldSpent = Fee;
	Out.EnchantBefore = Item.EnchantLevel;
	Out.Chance = GetEnchantChance(Item.EnchantLevel);
	if (Rng.FRand() < Out.Chance)
	{
		Item.EnchantLevel += StoneLevel;
		Out.Result = EDLCraftResult::Success;
	}
	else
	{
		Item.EnchantLevel = FMath::Max(0, Item.EnchantLevel - static_cast<int32>(GetGlobal(TEXT("EnchantFailLoss"), 1.f)));
		Out.Result = EDLCraftResult::RollFailed; // never breaks
	}
	Out.EnchantAfter = Item.EnchantLevel;
	Inv.UpdateItem(Item);
	Out.Item = Item;
	return Out;
}

FDLCraftOutcome UDLCraftingSubsystem::DoFuseStones(IDLCraftingInventory& Inv, const FDLCraftRequest& R)
{
	const EDLCraftAction Act = R.Action;
	const int32 L = FMath::Max(1, R.Level);
	const int32 N = FMath::Max(2, static_cast<int32>(GetGlobal(TEXT("StoneFuseCount"), 3.f)));
	const int64 Fee = static_cast<int64>(GetGlobal(TEXT("StoneFuseFeePerLevel"), 200.f)) * (L + 1);
	if (Inv.GetGold() < Fee) return Fail(Act, EDLCraftResult::NotEnoughGold, TEXT("Not enough gold."));
	if (Inv.CountStack(GetStoneId(L)) < N) return Fail(Act, EDLCraftResult::MissingMaterials, FString::Printf(TEXT("Need %d stones of level %d."), N, L));
	Inv.SpendGold(Fee);
	Inv.RemoveStack(GetStoneId(L), N);
	Inv.AddStack(GetStoneId(L + 1), 1, L + 1);
	FDLCraftOutcome Out;
	Out.Action = Act;
	Out.Result = EDLCraftResult::Success;
	Out.GoldSpent = Fee;
	Out.Gained.Add(FDLStackDrop(GetStoneId(L + 1), 1, L + 1));
	return Out;
}

FDLCraftOutcome UDLCraftingSubsystem::DoFuseGems(IDLCraftingInventory& Inv, const FDLCraftRequest& R)
{
	const EDLCraftAction Act = R.Action;
	const int32 N = FMath::Max(2, static_cast<int32>(GetGlobal(TEXT("GemFuseCount"), 3.f)));
	TArray<int32> Idx = R.GemIndices;
	Idx.Sort();
	for (int32 i = 1; i < Idx.Num(); ++i) if (Idx[i] == Idx[i - 1]) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Pick different gems."));
	if (Idx.Num() != N) return Fail(Act, EDLCraftResult::InvalidRequest, FString::Printf(TEXT("Pick %d identical gems."), N));
	FDLSocketedGem Best;
	for (int32 I : Idx)
	{
		FDLSocketedGem G;
		if (!Inv.GetGem(I, G)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Gem not found."));
		if (G.Grade != EDLGemGrade::Normal) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Only Normal gems can be fused."));
		if (Best.IsValid() && G.GemId != Best.GemId) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("The gems must be the same kind."));
		if (!Best.IsValid() || G.Level > Best.Level) Best = G;
	}
	const int64 Fee = static_cast<int64>(GetGlobal(TEXT("GemFuseFeeBase"), 5000.f));
	if (Inv.GetGold() < Fee) return Fail(Act, EDLCraftResult::NotEnoughGold, TEXT("Not enough gold."));
	Inv.SpendGold(Fee);
	for (int32 i = Idx.Num() - 1; i >= 0; --i) Inv.RemoveGemAt(Idx[i]); // highest index first so the others stay valid
	Best.Grade = EDLGemGrade::Greater;
	Best.XP = 0;
	Inv.AddGem(Best);
	FDLCraftOutcome Out;
	Out.Action = Act;
	Out.Result = EDLCraftResult::Success;
	Out.GoldSpent = Fee;
	Out.GemsGained.Add(Best);
	return Out;
}

FDLCraftOutcome UDLCraftingSubsystem::DoSocket(IDLCraftingInventory& Inv, const FDLCraftRequest& R)
{
	const EDLCraftAction Act = R.Action;
	if (GetGlobal(TEXT("SocketChangeOutOfCombatOnly"), 1.f) > 0.f && Inv.IsInCombat()) return Fail(Act, EDLCraftResult::InCombat, TEXT("Not while in combat."));
	FDLItemInstance Item;
	if (!Inv.GetItem(R.ItemId, Item)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Item not found."));
	FDLCraftOutcome Out;
	Out.Action = Act;
	if (Act == EDLCraftAction::SocketGem)
	{
		if (Item.Gems.Num() >= Item.SocketCount) return Fail(Act, EDLCraftResult::AtMaximum, TEXT("No free socket."));
		FDLSocketedGem Gem;
		if (!Inv.GetGem(R.Index, Gem) || !FindGem(Gem.GemId)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Gem not found."));
		if (!Inv.RemoveGemAt(R.Index)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Gem is locked."));
		Item.Gems.Add(Gem);
		if (!Inv.UpdateItem(Item))
		{
			Inv.AddGem(Gem); // the item refused the change: give the gem back
			return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Item is locked."));
		}
	}
	else if (Act == EDLCraftAction::UnsocketGem)
	{
		if (!Item.Gems.IsValidIndex(R.Index)) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Pick a socketed gem."));
		if (Inv.GetFreeGemSlots() <= 0) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Your gem pouch is full."));
		const FDLSocketedGem Gem = Item.Gems[R.Index];
		Item.Gems.RemoveAt(R.Index);
		if (!Inv.UpdateItem(Item)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Item is locked.")); // gem only moves once the item lost it
		Inv.AddGem(Gem);
		Out.GemsGained.Add(Gem);
	}
	else // LinkSkill: armor only. Which skills the hero owns is checked by the skill code (an unknown skill just gets no support).
	{
		if (DLCraft::IsWeapon(Loot(), Item)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Weapons always support their own spells."));
		Item.AssignedSkill = R.Id;
		if (!Inv.UpdateItem(Item)) return Fail(Act, EDLCraftResult::InvalidItem, TEXT("Item is locked."));
	}
	Out.Result = EDLCraftResult::Success;
	Out.Item = Item;
	return Out;
}

int32 UDLCraftingSubsystem::RollDefenseQuality()
{
	int32 Q = 0;
	if (DefenseQuality)
	{
		TArray<FDLDefenseQualityRow*> Rows;
		DefenseQuality->GetAllRows<FDLDefenseQualityRow>(TEXT("DLCraft"), Rows);
		float Total = 0.f;
		for (const FDLDefenseQualityRow* Row : Rows) Total += Row->Weight;
		float P = Rng.FRand() * Total;
		for (const FDLDefenseQualityRow* Row : Rows)
		{
			if (P < Row->Weight) { Q = Row->Order; break; }
			P -= Row->Weight;
		}
	}
	return Q;
}

FName UDLCraftingSubsystem::RollDefenseStack()
{
	if (!Defenses) return NAME_None;
	const TArray<FName> Names = Defenses->GetRowNames();
	if (Names.Num() == 0) return NAME_None;
	const FName Row = Names[Rng.RandRange(0, Names.Num() - 1)];
	return FName(*FString::Printf(TEXT("%s_Q%d"), *Row.ToString(), RollDefenseQuality()));
}

FDLCraftOutcome UDLCraftingSubsystem::DoCraftDefense(IDLCraftingInventory& Inv, const FDLCraftRequest& R)
{
	const EDLCraftAction Act = R.Action;
	const FDLTownDefenseRow* D = FindDefense(R.Id);
	if (!D) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("Unknown defense."));
	const int32 Hero = FMath::Max(1, Inv.GetHeroLevel());
	const FDLMaterialNeeds Need = GetActionNeeds(Act, FDLItemInstance(), Hero, R.Id);
	if (Inv.GetGold() < Need.Gold) return Fail(Act, EDLCraftResult::NotEnoughGold, TEXT("Not enough gold."));
	TArray<FDLStackDrop> Plan;
	const bool bHave = PlanKind(Inv, TEXT("Scrap"), Need.Scrap, R.Materials, Plan)
		&& PlanKind(Inv, TEXT("Family"), Need.Family, R.Materials, Plan)
		&& PlanKind(Inv, TEXT("Essence"), Need.Essence, R.Materials, Plan, Need.EssenceId)
		&& PlanKind(Inv, TEXT("DungeonShard"), Need.DungeonShard, R.Materials, Plan);
	if (!bHave) return Fail(Act, EDLCraftResult::MissingMaterials, TEXT("Missing materials."));
	Inv.SpendGold(Need.Gold);
	ConsumePlan(Inv, Plan);

	// Quality: Common / Magic / Rare / Epic. Stack id DEF_<Name>_Q<0..3>, stack Level = crafter level (strength scales with it).
	const int32 Q = RollDefenseQuality();
	const FName StackId(*FString::Printf(TEXT("%s_Q%d"), *R.Id.ToString(), Q));
	Inv.AddStack(StackId, 1, Hero);
	FDLCraftOutcome Out;
	Out.Action = Act;
	Out.Result = EDLCraftResult::Success;
	Out.GoldSpent = Need.Gold;
	Out.Gained.Add(FDLStackDrop(StackId, 1, Hero));
	return Out;
}

FDLCraftOutcome UDLCraftingSubsystem::DoResetScroll(IDLCraftingInventory& Inv, const FDLCraftRequest& R, UDLDungeonLockoutComponent* Lockouts)
{
	const EDLCraftAction Act = R.Action;
	const bool bRaid = R.Level == 2; // Level 2 = the raid scroll (only when RaidResetScrollEnabled)
	if (bRaid && GetGlobal(TEXT("RaidResetScrollEnabled"), 0.f) <= 0.f) return Fail(Act, EDLCraftResult::Disabled, TEXT("Raid lockouts can't be reset."));
	const FName ScrollId = bRaid ? DLCraft::RaidResetScroll : DLCraft::ResetScroll;
	FDLCraftOutcome Out;
	Out.Action = Act;
	if (Act == EDLCraftAction::BuyResetScroll)
	{
		const int64 Price = static_cast<int64>(GetGlobal(bRaid ? TEXT("RaidResetScrollPriceGold") : TEXT("ResetScrollPriceGold"), bRaid ? 250000.f : 50000.f));
		if (!Inv.SpendGold(Price)) return Fail(Act, EDLCraftResult::NotEnoughGold, TEXT("Not enough gold."));
		Inv.AddStack(ScrollId, 1);
		Out.GoldSpent = Price;
		Out.Gained.Add(FDLStackDrop(ScrollId, 1, 0));
		Out.Result = EDLCraftResult::Success;
		return Out;
	}
	// Use: only when actually locked out, so a scroll is never wasted.
	if (!Lockouts) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("No lockout record."));
	if (!Lockouts->IsLockedOut(R.Id)) return Fail(Act, EDLCraftResult::InvalidRequest, TEXT("You are not locked out of that dungeon."));
	if (Lockouts->IsRaid(R.Id) != bRaid) return Fail(Act, EDLCraftResult::InvalidRequest, bRaid ? TEXT("That is not a raid.") : TEXT("Raids need a Raid Reset Scroll."));
	if (!Inv.RemoveStack(ScrollId, 1)) return Fail(Act, EDLCraftResult::MissingMaterials, TEXT("No Reset Scroll."));
	Lockouts->ClearLockout(R.Id);
	Out.Result = EDLCraftResult::Success;
	return Out;
}

#undef LOCTEXT_NAMESPACE
