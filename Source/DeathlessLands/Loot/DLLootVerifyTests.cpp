// DeathlessLands - loot_verify automation tests (8 Dec 2026): a kill really drops loot, from the project's own tables.
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -ExecCmds="Automation RunTests DeathlessLands.Loot;Quit" -unattended -nullrhi
// Each test makes a small empty Game world (no map) so UDLLootSubsystem loads the live tables like a game server does.

#include "Loot/DLLootAudit.h"
#include "Loot/DLLootSubsystem.h"
#include "Loot/DLLootTypes.h"
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace DLLootVerifyTestsPrivate
{
	/** An empty standalone Game world: its world subsystems (loot roller, distribution) initialise from the settings. */
	struct FDLLootTestWorld
	{
		UWorld* World = nullptr;
		FDLLootTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("DLLootTestWorld"));
			if (World && GEngine)
			{
				FWorldContext& Ctx = GEngine->CreateNewWorldContext(EWorldType::Game);
				Ctx.SetCurrentWorld(World);
			}
		}
		~FDLLootTestWorld()
		{
			if (World)
			{
				if (GEngine) GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
				World = nullptr;
			}
		}
	};
}

using namespace DLLootVerifyTestsPrivate;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLLootSlotNormalizeTest, "DeathlessLands.Loot.NamedSlotNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLLootSlotNormalizeTest::RunTest(const FString&)
{
	TestEqual(TEXT("brackets dropped"), UDLLootSubsystem::NormalizeNamedSlot(TEXT("Dagger (1h)")), FString(TEXT("Dagger")));
	TestEqual(TEXT("maul alias"), UDLLootSubsystem::NormalizeNamedSlot(TEXT("Maul (2h)")), FString(TEXT("Greathammer")));
	TestEqual(TEXT("plain slot kept"), UDLLootSubsystem::NormalizeNamedSlot(TEXT("Hands")), FString(TEXT("Hands")));
	TestEqual(TEXT("alias case-insensitive"), UDLLootSubsystem::NormalizeNamedSlot(TEXT("war fan")), FString(TEXT("Chakram")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLLootAuditTest, "DeathlessLands.Loot.Audit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLLootAuditTest::RunTest(const FString&)
{
	FDLLootTestWorld W;
	if (!TestNotNull(TEXT("test world"), W.World)) return false;
	const FDLLootAuditReport R = FDLLootAudit::Run(W.World);
	for (const FString& L : R.Info) AddInfo(L);
	for (const FString& L : R.Warnings) AddWarning(L);
	for (const FString& L : R.Problems) AddError(L);
	AddInfo(R.Summary());
	TestTrue(TEXT("enemy rows found"), R.EnemyRows > 0);
	return R.IsOk();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLLootKillDropsTest, "DeathlessLands.Loot.KillDrops",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLLootKillDropsTest::RunTest(const FString&)
{
	FDLLootTestWorld W;
	if (!TestNotNull(TEXT("test world"), W.World)) return false;

	// Normal mob, 30,000 kills: min 100 gold every kill, gear drops, mount ~1/300 (~100), Reset Scroll ~1/1000 (~30).
	const FDLLootRollSimResult N = FDLLootAudit::RollSim(W.World, TEXT("LS_Normal"), 30000, 10);
	for (const FString& L : N.Lines()) AddInfo(L);
	if (!TestTrue(TEXT("LS_Normal roll ran"), N.bValid)) { AddError(N.Error); return false; }
	TestEqual(TEXT("no kill below 100 gold"), N.KillsBelowMinGold, 0);
	TestEqual(TEXT("no empty kill"), N.KillsWithNothing, 0);
	TestEqual(TEXT("no invalid item"), N.InvalidItems, 0);
	TestTrue(TEXT("gear drops"), N.Items > 1000);
	TestTrue(TEXT("mounts drop (1 in 300)"), N.Mounts >= 40 && N.Mounts <= 200);
	TestTrue(TEXT("Reset Scrolls drop (about 1 in 1000)"), N.ResetScrolls >= 5 && N.ResetScrolls <= 80);
	TestTrue(TEXT("materials drop"), N.Materials > 0);

	// Elites and bosses drop more than normal mobs.
	static const TCHAR* BigSources[] = { TEXT("LS_Elite"), TEXT("LS_RareBoss"), TEXT("LS_Named") };
	for (const TCHAR* Src : BigSources)
	{
		const FDLLootRollSimResult R = FDLLootAudit::RollSim(W.World, FName(Src), 2000, 20);
		for (const FString& L : R.Lines()) AddInfo(L);
		if (!TestTrue(FString::Printf(TEXT("%s roll ran"), Src), R.bValid)) { AddError(R.Error); continue; }
		TestEqual(FString::Printf(TEXT("%s: no kill below 100 gold"), Src), R.KillsBelowMinGold, 0);
		TestTrue(FString::Printf(TEXT("%s: gear drops"), Src), R.Items > 0);
		TestEqual(FString::Printf(TEXT("%s: no invalid item"), Src), R.InvalidItems, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLLootEveryEnemyTest, "DeathlessLands.Loot.EveryEnemyDrops",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLLootEveryEnemyTest::RunTest(const FString&)
{
	FDLLootTestWorld W;
	if (!TestNotNull(TEXT("test world"), W.World)) return false;
	TArray<FName> Ids;
	FDLLootAudit::ListEnemyIds(Ids);
	if (!TestTrue(TEXT("enemy rows found"), Ids.Num() > 0)) return false;
	int32 Bad = 0;
	for (const FName& Id : Ids)
	{
		const FDLLootRollSimResult R = FDLLootAudit::RollSim(W.World, Id, 200, 0);
		if (!R.bValid) { AddError(FString::Printf(TEXT("%s: %s"), *Id.ToString(), *R.Error)); ++Bad; continue; }
		// Critters (rats, birds: LS_Critter) drop only critter materials by design, no gold.
		const bool bCritter = R.LootSource == FName(TEXT("LS_Critter"));
		if (R.InvalidItems > 0 || (!bCritter && (R.KillsBelowMinGold > 0 || R.KillsWithNothing > 0)))
		{
			AddError(FString::Printf(TEXT("%s (%s %s): %d kills below 100 gold, %d empty kills, %d invalid items"), *Id.ToString(),
				*R.LootSource.ToString(), *R.FamilyRow.ToString(), R.KillsBelowMinGold, R.KillsWithNothing, R.InvalidItems));
			++Bad;
		}
	}
	AddInfo(FString::Printf(TEXT("%d enemy rows rolled 200 kills each, %d bad"), Ids.Num(), Bad));
	return Bad == 0;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLLootNamedItemsTest, "DeathlessLands.Loot.NamedItemsDrop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLLootNamedItemsTest::RunTest(const FString&)
{
	FDLLootTestWorld W;
	if (!TestNotNull(TEXT("test world"), W.World)) return false;
	UDLLootSubsystem* Loot = W.World->GetSubsystem<UDLLootSubsystem>();
	if (!TestNotNull(TEXT("loot subsystem"), Loot)) return false;
	TArray<TPair<FName, FName>> Named;
	FDLLootAudit::ListNamedItems(Named);
	if (!TestTrue(TEXT("named monsters found"), Named.Num() > 0)) return false;
	int32 Bad = 0;
	for (const TPair<FName, FName>& It : Named)
	{
		const FDLItemInstance Item = Loot->RollNamedItem(It.Value, 10);
		if (!Item.IsValid() || Item.UniqueId != It.Value)
		{
			AddError(FString::Printf(TEXT("%s: unique item %s does not roll"), *It.Key.ToString(), *It.Value.ToString()));
			++Bad;
		}
	}
	AddInfo(FString::Printf(TEXT("%d named items rolled, %d bad"), Named.Num(), Bad));
	return Bad == 0;
}

#endif // WITH_DEV_AUTOMATION_TESTS
