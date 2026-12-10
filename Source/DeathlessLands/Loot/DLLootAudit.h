// DeathlessLands - loot_verify (8 Dec 2026): checks that every kill can drop loot, from the LIVE tables in the game.
//
//   /loot audit                        (chat, works in a packaged Shipping build)  or  DL.Loot.Audit (console)
//       Tables loaded, loot sources, every enemy row's LootTable, named monsters' unique items, special stacks
//       (Reset Scroll, Reroll Crystal, stones), mounts, the ground drop actor + pouch/chest look. Problems = a kill would
//       drop less than it should. Summary line in the chat box, every line in the log ([DLLootAudit]).
//   /loot roll <EnemyId|LS_Source> [Kills=1000] [Level]   or  DL.Loot.Roll ...
//       Rolls that many kills of that enemy row (same table resolution as a real kill) WITHOUT handing anything out and
//       prints gold min/avg, items per rarity, materials, Reset Scrolls, mounts. Host / solo only (the server rolls loot).
//   /loot test [Kills=1]               or  DL.Loot.Test        (host / solo, and only with dl.Loot.AllowTestDrops 1)
//       A real kill's loot at your feet through the normal hand-out (bag, feed, ground pouch for Rare+).
#pragma once

#include "CoreMinimal.h"

class UWorld;

struct DEATHLESSLANDS_API FDLLootAuditReport
{
	TArray<FString> Problems;   // a kill drops less than it should (missing table, missing item row, no drop actor)
	TArray<FString> Warnings;   // works, but falls back (rank loot instead of a family row, random base for a named item)
	TArray<FString> Info;       // counts
	int32 EnemyRows = 0;
	int32 EnemyRowsWithTable = 0;
	int32 NamedMonsters = 0;
	int32 NamedItemsFound = 0;

	bool IsOk() const { return Problems.Num() == 0; }
	FString Summary() const;
};

struct DEATHLESSLANDS_API FDLLootRollSimResult
{
	bool bValid = false;
	FString Error;
	FName LootSource;
	FName FamilyRow;
	int32 Kills = 0;
	int64 GoldMin = 0, GoldMax = 0, GoldTotal = 0;
	int32 KillsBelowMinGold = 0;
	int32 Items = 0;
	int32 ItemsByRarity[6] = { 0, 0, 0, 0, 0, 0 };
	int32 InvalidItems = 0;
	int32 Materials = 0;
	int32 ResetScrolls = 0;
	int32 RerollCrystals = 0;
	int32 Stones = 0;
	int32 Mounts = 0;
	int32 Relics = 0;
	int32 KillsWithNothing = 0;   // no gold, no item, no stack (should be 0: min 100 gold per mob)

	TArray<FString> Lines() const;
};

class DEATHLESSLANDS_API FDLLootAudit
{
public:
	/** Needs a game world (UDLLootSubsystem). Client or server: it only reads the tables. */
	static FDLLootAuditReport Run(UWorld* World);

	/** Server / standalone only (RollLoot refuses on clients). Id = an enemy row (Mob_GreyWolf) or a loot source (LS_Elite). */
	static FDLLootRollSimResult RollSim(UWorld* World, FName Id, int32 Kills, int32 Level = 0);

	/** Every enemy row id in DT_AllEnemies and the DT_<CODE>_Enemies tables (training dummies left out). */
	static void ListEnemyIds(TArray<FName>& Out);
	/** (named monster, its NamedItem) for every DT_AllNamedMonsters row that has an item. */
	static void ListNamedItems(TArray<TPair<FName, FName>>& Out);

	/** "/loot ..." chat lines (UDLChatCommandRouter). Returns true when the line was a /loot command. */
	static bool HandleChatCommand(const UObject* WorldContext, const FString& Line);
};
