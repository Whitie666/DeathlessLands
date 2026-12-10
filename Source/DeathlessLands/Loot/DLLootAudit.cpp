// DeathlessLands - loot_verify (8 Dec 2026). See DLLootAudit.h.
#include "Loot/DLLootAudit.h"
#include "Loot/DLLootSubsystem.h"
#include "Loot/DLLootSettings.h"
#include "Loot/DLLootTypes.h"
#include "Inventory/DLInventorySettings.h"
#include "Inventory/DLLootDropActor.h"
#include "Inventory/DLLootDropLookComponent.h"
#include "Inventory/DLLootDistributionSubsystem.h"
#include "Traversal/DLMountLibrary.h"
#include "AI/DLEnemyAISettings.h"
#include "AI/DLEnemyAITypes.h"
#include "AI/DLEnemyBrainComponent.h"
#include "WorldSpawn/DLWorldSpawnSettings.h"
#include "Panels/DLChat.h"

#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "NiagaraSystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLLootAudit, Log, All);

namespace DLLootAuditPrivate
{
	static TAutoConsoleVariable<int32> CVarLootAllowTestDrops(
		TEXT("dl.Loot.AllowTestDrops"), 0,
		TEXT("1 = /loot test and DL.Loot.Test may hand out real loot (host / solo only). Off by default: it is a cheat."));

	static FString LootAuditReadString(const UScriptStruct* Struct, const uint8* Row, const TCHAR* Column)
	{
		const FProperty* P = Struct ? Struct->FindPropertyByName(FName(Column)) : nullptr;
		if (!P || !Row) return FString();
		if (const FStrProperty* SP = CastField<FStrProperty>(P)) return SP->ContainerPtrToValuePtr<FString>(Row)->TrimStartAndEnd();
		if (const FNameProperty* NP = CastField<FNameProperty>(P))
		{
			const FName N = *NP->ContainerPtrToValuePtr<FName>(Row);
			return N.IsNone() ? FString() : N.ToString();
		}
		if (const FTextProperty* TP = CastField<FTextProperty>(P)) return TP->ContainerPtrToValuePtr<FText>(Row)->ToString().TrimStartAndEnd();
		if (const FBoolProperty* BP = CastField<FBoolProperty>(P)) return BP->GetPropertyValue_InContainer(Row) ? TEXT("True") : TEXT("False");
		if (const FNumericProperty* Num = CastField<FNumericProperty>(P))
		{
			const void* V = Num->ContainerPtrToValuePtr<void>(Row);
			return Num->IsFloatingPoint() ? FString::SanitizeFloat(Num->GetFloatingPointPropertyValue(V)) : FString::Printf(TEXT("%lld"), Num->GetSignedIntPropertyValue(V));
		}
		return FString();
	}

	static float LootAuditReadFloat(const UScriptStruct* Struct, const uint8* Row, const TCHAR* Column, float Default)
	{
		const FString S = LootAuditReadString(Struct, Row, Column);
		return S.IsEmpty() ? Default : FCString::Atof(*S);
	}

	static bool LootAuditReadBool(const UScriptStruct* Struct, const uint8* Row, const TCHAR* Column)
	{
		const FString S = LootAuditReadString(Struct, Row, Column);
		return S.Equals(TEXT("True"), ESearchCase::IgnoreCase) || S == TEXT("1");
	}

	/** DT_AllEnemies + every DT_<CODE>_Enemies next to it (the same tables UDLEnemyDirectorSubsystem reads). */
	static void LootAuditEnemyTables(TArray<TPair<FString, UDataTable*>>& Out)
	{
		UDataTable* All = UDLEnemyAISettings::Get()->EnemiesTable.LoadSynchronous();
		if (!All) return;
		Out.Emplace(TEXT("All"), All);
		const FString Folder = FPackageName::GetLongPackagePath(All->GetPackage()->GetName());
		for (const TPair<FName, FName>& It : UDLWorldSpawnSettings::Get()->RegionIdByCode)
		{
			const FString Name = FString::Printf(TEXT("DT_%s_Enemies"), *It.Key.ToString());
			const FString Path = FString::Printf(TEXT("%s/%s.%s"), *Folder, *Name, *Name);
			if (UDataTable* T = LoadObject<UDataTable>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				Out.Emplace(It.Key.ToString(), T);
			}
		}
	}

	/** The loot source a kill of this row uses, the same way UDLLootDistributionSubsystem::DistributeEnemyKill decides
	 *  (rank from Stars here: the archetype table can still make a row Elite / Boss in game). */
	static void LootAuditResolve(const UDLLootSubsystem& Loot, const FString& LootTable, int32 Stars, bool bPassive, FName& OutSource, FName& OutFamily, bool& bOutByRank)
	{
		const FName LT = LootTable.IsEmpty() ? NAME_None : FName(*LootTable);
		OutFamily = NAME_None;
		bOutByRank = false;
		const FDLLootSourceRow* Carried = Loot.FindLootSource(LT);
		if (Carried && Carried->Tier != TEXT("BreachBoss"))
		{
			OutSource = LT;
			return;
		}
		if (!Carried && !LT.IsNone()) OutFamily = LT;
		OutSource = Stars >= 3 ? FName(TEXT("LS_RareBoss")) : (Stars == 2 ? FName(TEXT("LS_Elite")) : (bPassive ? FName(TEXT("LS_Passive")) : FName(TEXT("LS_Normal"))));
		if (!Loot.IsLootSource(OutSource)) OutSource = FName(TEXT("LS_Normal"));
		const UDataTable* Fam = Loot.GetFamilyTable();
		const FDLMobFamilyLootRow* FamRow = (!OutFamily.IsNone() && Fam) ? Fam->FindRow<FDLMobFamilyLootRow>(OutFamily, TEXT("DLLootAudit"), false) : nullptr;
		bOutByRank = FamRow == nullptr;
		// RollLoot: the family row's own LootSource wins (LT_Critter -> LS_Critter).
		if (FamRow && !FamRow->LootSource.IsNone() && Loot.IsLootSource(FamRow->LootSource)) OutSource = FamRow->LootSource;
	}

	static UDLChatComponent* LootAuditChat(const UObject* WorldContext)
	{
		const UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		return PC ? PC->FindComponentByClass<UDLChatComponent>() : nullptr;
	}

	static void LootAuditSay(const UObject* WorldContext, const FString& Line)
	{
		UE_LOG(LogDLLootAudit, Display, TEXT("[DLLootAudit] %s"), *Line);
		if (UDLChatComponent* Chat = LootAuditChat(WorldContext)) Chat->AddSystemLine(Line);
	}

	static void LootAuditPrintReport(const UObject* WorldContext, const FDLLootAuditReport& R)
	{
		for (const FString& L : R.Info) UE_LOG(LogDLLootAudit, Display, TEXT("[DLLootAudit] info: %s"), *L);
		for (const FString& L : R.Warnings) UE_LOG(LogDLLootAudit, Warning, TEXT("[DLLootAudit] WARN: %s"), *L);
		for (const FString& L : R.Problems) UE_LOG(LogDLLootAudit, Error, TEXT("[DLLootAudit] PROBLEM: %s"), *L);
		UE_LOG(LogDLLootAudit, Display, TEXT("[DLLootAudit] %s"), *R.Summary());
		if (UDLChatComponent* Chat = LootAuditChat(WorldContext))
		{
			Chat->AddSystemLine(R.Summary());
			// The chat box gets the problems (max 6) so a player sees why; the full list is in the log.
			for (int32 i = 0; i < R.Problems.Num() && i < 6; ++i) Chat->AddSystemLine(TEXT("! ") + R.Problems[i]);
			if (R.Problems.Num() > 6) Chat->AddSystemLine(FString::Printf(TEXT("... %d more in the log"), R.Problems.Num() - 6));
		}
	}

	static APlayerState* LootAuditFirstPlayer(UWorld* World)
	{
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		if (!GS) return nullptr;
		for (APlayerState* PS : GS->PlayerArray)
		{
			if (PS && PS->GetPawn()) return PS;
		}
		return nullptr;
	}
}

using namespace DLLootAuditPrivate;

// =====================================================================================================================

FString FDLLootAuditReport::Summary() const
{
	return FString::Printf(TEXT("LOOT AUDIT %s: %d problems, %d warnings | enemy rows %d (%d with a loot table) | named monsters %d (%d items found)"),
		IsOk() ? TEXT("OK") : TEXT("FAILED"), Problems.Num(), Warnings.Num(), EnemyRows, EnemyRowsWithTable, NamedMonsters, NamedItemsFound);
}

TArray<FString> FDLLootRollSimResult::Lines() const
{
	TArray<FString> L;
	if (!bValid)
	{
		L.Add(TEXT("Loot roll: ") + Error);
		return L;
	}
	const double N = FMath::Max(1, Kills);
	L.Add(FString::Printf(TEXT("Loot roll %s%s%s x%d kills:"), *LootSource.ToString(), FamilyRow.IsNone() ? TEXT("") : TEXT(" + "), FamilyRow.IsNone() ? TEXT("") : *FamilyRow.ToString(), Kills));
	L.Add(FString::Printf(TEXT("  gold min %lld / avg %.0f / max %lld (below 100: %d)"), GoldMin, GoldTotal / N, GoldMax, KillsBelowMinGold));
	L.Add(FString::Printf(TEXT("  items %d (%.1f%%): Common %d, Magic %d, Rare %d, Epic %d, Heroic %d, Legendary %d%s"), Items, 100.0 * Items / N,
		ItemsByRarity[0], ItemsByRarity[1], ItemsByRarity[2], ItemsByRarity[3], ItemsByRarity[4], ItemsByRarity[5],
		InvalidItems > 0 ? *FString::Printf(TEXT(", %d INVALID"), InvalidItems) : TEXT("")));
	L.Add(FString::Printf(TEXT("  materials %d, stones %d, reroll crystals %d, Reset Scrolls %d (1 in %.0f), mounts %d (1 in %.0f), relics %d, empty kills %d"),
		Materials, Stones, RerollCrystals, ResetScrolls, ResetScrolls > 0 ? N / ResetScrolls : 0.0, Mounts, Mounts > 0 ? N / Mounts : 0.0, Relics, KillsWithNothing));
	return L;
}

// =====================================================================================================================

FDLLootAuditReport FDLLootAudit::Run(UWorld* World)
{
	FDLLootAuditReport R;
	UDLLootSubsystem* Loot = World ? World->GetSubsystem<UDLLootSubsystem>() : nullptr;
	if (!Loot)
	{
		R.Problems.Add(TEXT("No loot subsystem in this world (not a game world)."));
		return R;
	}

	// ---- 1. tables
	if (!Loot->HasItemTables())
	{
		R.Problems.Add(TEXT("DT_LootSources / DT_ItemBases / DT_Rarity not loaded: kills use the prototype fallback (Project Settings > DeathlessLands Loot, cook /Game/Data)."));
	}
	if (!Loot->GetGlobalsTable()) R.Problems.Add(TEXT("DT_LootGlobals not loaded."));
	if (!Loot->GetFamilyTable()) R.Problems.Add(TEXT("DT_MobFamilyLoot not loaded: every enemy drops by rank only."));
	if (!Loot->GetMaterialTable()) R.Problems.Add(TEXT("DT_Materials_All not loaded: no materials drop."));
	if (!Loot->GetRegionTable()) R.Warnings.Add(TEXT("DT_RegionLoot not loaded: no region item level / gold / rarity bonus."));
	if (Loot->NumNamedItemTables() == 0) R.Problems.Add(TEXT("No named item table loaded: named monsters drop no unique item."));
	R.Info.Add(FString::Printf(TEXT("named item tables loaded: %d"), Loot->NumNamedItemTables()));

	const float MinGold = Loot->GetGlobal(TEXT("MinGoldPerMob"), -1.f);
	if (MinGold < 0.f) R.Warnings.Add(TEXT("DT_LootGlobals has no MinGoldPerMob row (code default 100 is used)."));
	else if (MinGold < 100.f) R.Problems.Add(FString::Printf(TEXT("MinGoldPerMob is %.0f (rule: at least 100 gold per mob)."), MinGold));

	// ---- 2. loot sources every kill can end up on
	static const TCHAR* Needed[] = { TEXT("LS_Normal"), TEXT("LS_Passive"), TEXT("LS_Prefixed"), TEXT("LS_Elite"), TEXT("LS_Named"), TEXT("LS_RareBoss") };
	for (const TCHAR* Src : Needed)
	{
		const FDLLootSourceRow* Row = Loot->FindLootSource(FName(Src));
		if (!Row) { R.Problems.Add(FString::Printf(TEXT("Loot source %s missing in DT_LootSources."), Src)); continue; }
		if (Row->GoldMax <= 0) R.Problems.Add(FString::Printf(TEXT("%s has GoldMax 0: kills there give no gold."), Src));
	}
	if (const FDLLootSourceRow* Normal = Loot->FindLootSource(FName(TEXT("LS_Normal"))))
	{
		if (Normal->MountChance <= 0.f) R.Problems.Add(TEXT("LS_Normal MountChance is 0 (rule: mount 1 in 300)."));
		else if (Normal->MountChance < 1.f / 400.f || Normal->MountChance > 1.f / 200.f) R.Warnings.Add(FString::Printf(TEXT("LS_Normal mount 1 in %.0f (rule 1 in 300)."), 1.f / Normal->MountChance));
		if (Normal->ResetScrollChance <= 0.f) R.Problems.Add(TEXT("LS_Normal ResetScrollChance is 0 (rule: about 1 in 1000)."));
		else if (Normal->ResetScrollChance < 1.f / 2000.f || Normal->ResetScrollChance > 1.f / 500.f) R.Warnings.Add(FString::Printf(TEXT("LS_Normal Reset Scroll 1 in %.0f (rule about 1 in 1000)."), 1.f / Normal->ResetScrollChance));
	}

	// ---- 3. family rows
	if (const UDataTable* Fam = Loot->GetFamilyTable())
	{
		int32 Rows = 0;
		Fam->ForeachRow<FDLMobFamilyLootRow>(TEXT("DLLootAudit"), [&](const FName& Key, const FDLMobFamilyLootRow& Row)
		{
			++Rows;
			const FString K = Key.ToString();
			const bool bCritterOrChest = K.Contains(TEXT("Critter")) || K.Contains(TEXT("Chest")) || Row.Family.Contains(TEXT("Critter"));
			if (!Row.LootSource.IsNone() && !Loot->IsLootSource(Row.LootSource))
			{
				R.Problems.Add(FString::Printf(TEXT("%s: LootSource %s is not in DT_LootSources (its kills roll nothing)."), *K, *Row.LootSource.ToString()));
			}
			if (!Row.MaterialSet.IsNone() && Row.MaterialChance > 0.f && Loot->NumMaterialsInSet(Row.MaterialSet) == 0)
			{
				R.Warnings.Add(FString::Printf(TEXT("%s: material set %s has no DT_Materials_All rows (no family materials)."), *K, *Row.MaterialSet.ToString()));
			}
			if (!bCritterOrChest && Row.MountChance <= 0.f) R.Warnings.Add(FString::Printf(TEXT("%s: MountChance 0 (overrides the 1 in 300 of its source)."), *K));
			if (!bCritterOrChest && Row.ResetScrollChance <= 0.f) R.Warnings.Add(FString::Printf(TEXT("%s: ResetScrollChance 0 (overrides its source)."), *K));
		});
		R.Info.Add(FString::Printf(TEXT("DT_MobFamilyLoot rows: %d"), Rows));
	}
	if (Loot->NumMaterialsOfKind(TEXT("Scrap")) == 0) R.Warnings.Add(TEXT("No 'Any' Scrap material rows: scrap never drops."));

	// ---- 4. every enemy row
	TArray<TPair<FString, UDataTable*>> EnemyTables;
	LootAuditEnemyTables(EnemyTables);
	if (EnemyTables.Num() == 0) R.Problems.Add(TEXT("Enemy table DT_AllEnemies not loaded (DLEnemyAISettings.EnemiesTable)."));
	TSet<FName> AllEnemyIds;
	int32 ByRank = 0;
	for (const TPair<FString, UDataTable*>& T : EnemyTables)
	{
		const UScriptStruct* Struct = T.Value->GetRowStruct();
		for (const TPair<FName, uint8*>& It : T.Value->GetRowMap())
		{
			AllEnemyIds.Add(It.Key);
			++R.EnemyRows;
			const FString LT = LootAuditReadString(Struct, It.Value, TEXT("LootTable"));
			const int32 Stars = FCString::Atoi(*LootAuditReadString(Struct, It.Value, TEXT("Stars")));
			const bool bPassive = LootAuditReadBool(Struct, It.Value, TEXT("Passive"));
			if (It.Key.ToString().StartsWith(TEXT("Dummy_"))) continue;   // training dummies never die
			if (!LT.IsEmpty()) ++R.EnemyRowsWithTable;
			FName Src, Family;
			bool bByRank = false;
			LootAuditResolve(*Loot, LT, Stars, bPassive, Src, Family, bByRank);
			if (!LT.IsEmpty() && bByRank)
			{
				++ByRank;
				R.Warnings.Add(FString::Printf(TEXT("%s/%s: LootTable %s not found, drops %s by rank."), *T.Key, *It.Key.ToString(), *LT, *Src.ToString()));
			}
		}
	}
	R.Info.Add(FString::Printf(TEXT("enemy tables %d, rows %d, with a LootTable %d, unknown LootTable (rank loot) %d"), EnemyTables.Num(), R.EnemyRows, R.EnemyRowsWithTable, ByRank));

	// ---- 5. named monsters and their unique items
	if (UDataTable* Named = UDLWorldSpawnSettings::Get()->NamedMonstersTable.LoadSynchronous())
	{
		const UScriptStruct* Struct = Named->GetRowStruct();
		for (const TPair<FName, uint8*>& It : Named->GetRowMap())
		{
			++R.NamedMonsters;
			const FString Base = LootAuditReadString(Struct, It.Value, TEXT("BaseMob"));
			const FString Item = LootAuditReadString(Struct, It.Value, TEXT("NamedItem"));
			const float Chance = LootAuditReadFloat(Struct, It.Value, TEXT("NamedItemDropChance"), 0.f);
			if (!Base.IsEmpty() && AllEnemyIds.Num() > 0 && !AllEnemyIds.Contains(FName(*Base)))
			{
				R.Warnings.Add(FString::Printf(TEXT("%s: base mob %s not in the enemy tables (it cannot spawn)."), *It.Key.ToString(), *Base));
			}
			if (Item.IsEmpty()) { R.Warnings.Add(FString::Printf(TEXT("%s: no NamedItem."), *It.Key.ToString())); continue; }
			const UScriptStruct* ItemStruct = nullptr;
			const uint8* ItemRow = nullptr;
			if (!Loot->FindNamedItemRow(FName(*Item), ItemStruct, ItemRow))
			{
				R.Problems.Add(FString::Printf(TEXT("%s: unique item %s is in no named item table (never drops)."), *It.Key.ToString(), *Item));
				continue;
			}
			++R.NamedItemsFound;
			FString Slot = LootAuditReadString(ItemStruct, ItemRow, TEXT("SlotOrType"));
			if (Slot.IsEmpty()) Slot = LootAuditReadString(ItemStruct, ItemRow, TEXT("Slot"));
			const FString Norm = UDLLootSubsystem::NormalizeNamedSlot(Slot);
			if (!Norm.IsEmpty() && !Loot->HasBaseFor(Norm))
			{
				R.Warnings.Add(FString::Printf(TEXT("%s: slot '%s' has no DT_ItemBases row, drops on a random base."), *Item, *Slot));
			}
			if (Chance <= 0.f)
			{
				R.Warnings.Add(FString::Printf(TEXT("%s: NamedItemDropChance 0, uses the default %.0f%%."), *It.Key.ToString(), 100.f * GetDefault<UDLLootSettings>()->DefaultNamedItemDropChance));
			}
		}
	}
	else
	{
		R.Warnings.Add(TEXT("DT_AllNamedMonsters not loaded (DLWorldSpawnSettings.NamedMonstersTable): named monsters not checked."));
	}

	// ---- 6. special stacks a kill hands out (names, prices, icons come from DT_SpecialDrops)
	if (UDataTable* Special = UDLInventorySettings::Get()->SpecialDrops.LoadSynchronous())
	{
		static const TCHAR* Ids[] = { TEXT("ITEM_ResetScroll"), TEXT("ITEM_RerollCrystal"), TEXT("ITEM_EliteSigil"), TEXT("ITEM_SupportGem"), TEXT("ITEM_StoneOfEnchant_L1") };
		for (const TCHAR* Id : Ids)
		{
			if (!Special->GetRowMap().Contains(FName(Id))) R.Warnings.Add(FString::Printf(TEXT("%s not in DT_SpecialDrops (drops, but shows a raw id and sells for 0)."), Id));
		}
	}
	else
	{
		R.Warnings.Add(TEXT("DT_SpecialDrops not loaded: scrolls / crystals / stones show raw ids."));
	}

	// ---- 7. mounts (1 in 300)
	{
		FRandomStream Rng(1234);
		int32 Valid = 0;
		for (int32 i = 0; i < 8; ++i) Valid += UDLMountLibrary::RollMount(Rng).IsValid() ? 1 : 0;
		if (Valid == 0) R.Problems.Add(TEXT("RollMount gives no mount (DT_Mounts / DT_MountRarity missing or empty): the 1 in 300 mount never drops."));
	}

	// ---- 8. the ground drop (Rare+ gear, mounts, relics, full bags)
	{
		const UDLInventorySettings* IS = UDLInventorySettings::Get();
		UClass* Cls = IS->LootDropClass.LoadSynchronous();
		if (!Cls)
		{
			R.Warnings.Add(FString::Printf(TEXT("LootDropClass %s did not load: the plain C++ ADLLootDropActor is used."), *IS->LootDropClass.ToString()));
			Cls = ADLLootDropActor::StaticClass();
		}
		const ADLLootDropActor* CDO = Cls ? Cls->GetDefaultObject<ADLLootDropActor>() : nullptr;
		const UDLLootDropLookComponent* Look = CDO ? CDO->FindComponentByClass<UDLLootDropLookComponent>() : nullptr;
		if (!Look)
		{
			R.Problems.Add(TEXT("Loot drop actor has no Look component: Rare+ drops are invisible."));
		}
		else
		{
			for (int32 i = 0; i < Look->RarityLooks.Num(); ++i)
			{
				const FDLLootDropLook& L = Look->RarityLooks[i];
				if (!L.Mesh.IsNull() && !L.Mesh.LoadSynchronous())
				{
					R.Problems.Add(FString::Printf(TEXT("Loot look %d mesh %s does not load (not cooked?): that rarity's drop is invisible."), i, *L.Mesh.ToString()));
				}
				if (!L.Sparkle.IsNull() && !L.Sparkle.LoadSynchronous())
				{
					R.Warnings.Add(FString::Printf(TEXT("Loot look %d sparkle %s does not load."), i, *L.Sparkle.ToString()));
				}
			}
		}
	}

	// ---- 9. enemies alive in this world (what the spawners really made)
	{
		int32 Alive = 0, Unknown = 0;
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			const UDLEnemyBrainComponent* Brain = It->FindComponentByClass<UDLEnemyBrainComponent>();
			if (!Brain || Brain->GetSpawnInit().EnemyId.IsNone()) continue;
			++Alive;
			const FDLEnemySpawnInit& S = Brain->GetSpawnInit();
			if (S.LootTable.IsNone()) continue;
			const UDataTable* Fam = Loot->GetFamilyTable();
			if (!Loot->IsLootSource(S.LootTable) && (!Fam || !Fam->GetRowMap().Contains(S.LootTable))) ++Unknown;
		}
		R.Info.Add(FString::Printf(TEXT("spawned enemies here: %d (unknown loot table %d)"), Alive, Unknown));
	}
	return R;
}

// =====================================================================================================================

FDLLootRollSimResult FDLLootAudit::RollSim(UWorld* World, FName Id, int32 Kills, int32 Level)
{
	FDLLootRollSimResult S;
	UDLLootSubsystem* Loot = World ? World->GetSubsystem<UDLLootSubsystem>() : nullptr;
	if (!Loot) { S.Error = TEXT("no loot subsystem in this world"); return S; }
	if (World->GetNetMode() == NM_Client) { S.Error = TEXT("the server rolls loot: run it on the host or in Play Solo"); return S; }
	if (!Loot->HasItemTables()) { S.Error = TEXT("loot tables not loaded (run /loot audit)"); return S; }

	FDLLootContext Ctx;
	Ctx.Level = Level;
	if (Loot->IsLootSource(Id))
	{
		Ctx.LootSource = Id;
	}
	else
	{
		TArray<TPair<FString, UDataTable*>> EnemyTables;
		LootAuditEnemyTables(EnemyTables);
		const uint8* Row = nullptr;
		const UScriptStruct* Struct = nullptr;
		for (const TPair<FString, UDataTable*>& T : EnemyTables)
		{
			if (const uint8* Found = T.Value->GetRowMap().FindRef(Id)) { Row = Found; Struct = T.Value->GetRowStruct(); break; }
		}
		if (!Row) { S.Error = FString::Printf(TEXT("'%s' is neither an enemy row nor a loot source"), *Id.ToString()); return S; }
		bool bByRank = false;
		LootAuditResolve(*Loot, LootAuditReadString(Struct, Row, TEXT("LootTable")), FCString::Atoi(*LootAuditReadString(Struct, Row, TEXT("Stars"))),
			LootAuditReadBool(Struct, Row, TEXT("Passive")), Ctx.LootSource, Ctx.FamilyRow, bByRank);
		if (bByRank) Ctx.FamilyRow = NAME_None;
		if (Ctx.Level <= 0)
		{
			const int32 LMin = FCString::Atoi(*LootAuditReadString(Struct, Row, TEXT("LevelMin")));
			const int32 LMax = FCString::Atoi(*LootAuditReadString(Struct, Row, TEXT("LevelMax")));
			Ctx.Level = FMath::Max(1, (LMin + FMath::Max(LMin, LMax)) / 2);
		}
	}
	Ctx.Level = FMath::Max(1, Ctx.Level > 0 ? Ctx.Level : 10);
	S.LootSource = Ctx.LootSource;
	S.FamilyRow = Ctx.FamilyRow;
	S.Kills = FMath::Clamp(Kills, 1, 100000);
	S.GoldMin = MAX_int64;

	for (int32 k = 0; k < S.Kills; ++k)
	{
		const FDLLootResult R = Loot->RollLoot(Ctx);
		Ctx.LegendaryDryDrops = R.DryDropsAfter;
		S.GoldTotal += R.Gold;
		S.GoldMin = FMath::Min(S.GoldMin, R.Gold);
		S.GoldMax = FMath::Max(S.GoldMax, R.Gold);
		if (R.Gold < 100) ++S.KillsBelowMinGold;
		for (const FDLItemInstance& It : R.Items)
		{
			if (!It.IsValid()) { ++S.InvalidItems; continue; }
			++S.Items;
			++S.ItemsByRarity[FMath::Clamp((int32)It.Rarity, 0, 5)];
		}
		for (const FDLStackDrop& St : R.Stacks)
		{
			const FString Sid = St.ItemId.ToString();
			if (Sid == TEXT("ITEM_ResetScroll")) S.ResetScrolls += St.Count;
			else if (Sid == TEXT("ITEM_RerollCrystal")) S.RerollCrystals += St.Count;
			else if (Sid.StartsWith(TEXT("ITEM_StoneOfEnchant"))) S.Stones += St.Count;
			else if (!Sid.StartsWith(TEXT("ITEM_")) && !Sid.StartsWith(TEXT("DEF_"))) S.Materials += St.Count;
		}
		S.Mounts += R.bMount ? 1 : 0;
		S.Relics += R.bRelicSpell ? 1 : 0;
		if (R.Gold <= 0 && R.Items.Num() == 0 && R.Stacks.Num() == 0 && !R.bMount && !R.bRelicSpell) ++S.KillsWithNothing;
	}
	if (S.GoldMin == MAX_int64) S.GoldMin = 0;
	S.bValid = true;
	return S;
}

// =====================================================================================================================

void FDLLootAudit::ListEnemyIds(TArray<FName>& Out)
{
	TArray<TPair<FString, UDataTable*>> EnemyTables;
	LootAuditEnemyTables(EnemyTables);
	for (const TPair<FString, UDataTable*>& T : EnemyTables)
	{
		for (const TPair<FName, uint8*>& It : T.Value->GetRowMap())
		{
			if (!It.Key.ToString().StartsWith(TEXT("Dummy_"))) Out.AddUnique(It.Key);
		}
	}
}

void FDLLootAudit::ListNamedItems(TArray<TPair<FName, FName>>& Out)
{
	UDataTable* Named = UDLWorldSpawnSettings::Get()->NamedMonstersTable.LoadSynchronous();
	if (!Named) return;
	const UScriptStruct* Struct = Named->GetRowStruct();
	for (const TPair<FName, uint8*>& It : Named->GetRowMap())
	{
		const FString Item = LootAuditReadString(Struct, It.Value, TEXT("NamedItem"));
		if (!Item.IsEmpty()) Out.Emplace(It.Key, FName(*Item));
	}
}

// =====================================================================================================================

bool FDLLootAudit::HandleChatCommand(const UObject* WorldContext, const FString& Line)
{
	TArray<FString> Args;
	Line.TrimStartAndEnd().ParseIntoArrayWS(Args);
	if (Args.Num() == 0 || !Args[0].Equals(TEXT("/loot"), ESearchCase::IgnoreCase)) return false;
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const FString Sub = Args.Num() > 1 ? Args[1].ToLower() : FString(TEXT("audit"));

	if (Sub == TEXT("audit"))
	{
		LootAuditPrintReport(WorldContext, Run(World));
		return true;
	}
	if (Sub == TEXT("roll"))
	{
		if (Args.Num() < 3) { LootAuditSay(WorldContext, TEXT("Usage: /loot roll <EnemyId|LS_Source> [Kills=1000] [Level]")); return true; }
		const int32 Kills = Args.Num() > 3 ? FCString::Atoi(*Args[3]) : 1000;
		const int32 Level = Args.Num() > 4 ? FCString::Atoi(*Args[4]) : 0;
		for (const FString& L : RollSim(World, FName(*Args[2]), Kills, Level).Lines()) LootAuditSay(WorldContext, L);
		return true;
	}
	if (Sub == TEXT("test"))
	{
		if (!World || World->GetNetMode() == NM_Client) { LootAuditSay(WorldContext, TEXT("/loot test: host or Play Solo only.")); return true; }
		if (CVarLootAllowTestDrops.GetValueOnGameThread() == 0) { LootAuditSay(WorldContext, TEXT("/loot test is off (set dl.Loot.AllowTestDrops 1).")); return true; }
		UDLLootDistributionSubsystem* LD = World->GetSubsystem<UDLLootDistributionSubsystem>();
		APlayerState* PS = LootAuditFirstPlayer(World);
		if (!LD || !PS) { LootAuditSay(WorldContext, TEXT("/loot test: no hero in the world.")); return true; }
		const int32 Kills = FMath::Clamp(Args.Num() > 2 ? FCString::Atoi(*Args[2]) : 1, 1, 50);
		FDLKillLootRequest Req;
		Req.Killer = PS;
		Req.Location = PS->GetPawn()->GetActorLocation() + PS->GetPawn()->GetActorForwardVector() * 250.f;
		Req.Context.LootSource = FName(TEXT("LS_Elite"));
		Req.Context.Level = 10;
		Req.SourceName = FText::FromString(TEXT("Loot Test"));
		for (int32 i = 0; i < Kills; ++i) LD->DistributeKill(Req);
		LootAuditSay(WorldContext, FString::Printf(TEXT("/loot test: %d elite kill(s) handed out."), Kills));
		return true;
	}
	LootAuditSay(WorldContext, TEXT("Usage: /loot audit | /loot roll <EnemyId|LS_Source> [Kills] [Level] | /loot test [Kills]"));
	return true;
}

namespace DLLootAuditPrivate
{
	static FAutoConsoleCommandWithWorldAndArgs GDLLootAuditCmd(
		TEXT("DL.Loot.Audit"), TEXT("DL.Loot.Audit: check every loot table, enemy row, named item, mount and the drop actor (same as /loot audit)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			FDLLootAudit::HandleChatCommand(World, TEXT("/loot audit"));
		}));

	static FAutoConsoleCommandWithWorldAndArgs GDLLootRollCmd(
		TEXT("DL.Loot.Roll"), TEXT("DL.Loot.Roll <EnemyId|LS_Source> [Kills=1000] [Level]: simulate kills, nothing is handed out (same as /loot roll)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FDLLootAudit::HandleChatCommand(World, TEXT("/loot roll ") + FString::Join(Args, TEXT(" ")));
		}));

	static FAutoConsoleCommandWithWorldAndArgs GDLLootTestCmd(
		TEXT("DL.Loot.Test"), TEXT("DL.Loot.Test [Kills=1]: real elite-kill loot at your feet (needs dl.Loot.AllowTestDrops 1; host / solo)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FDLLootAudit::HandleChatCommand(World, TEXT("/loot test ") + FString::Join(Args, TEXT(" ")));
		}));
}
