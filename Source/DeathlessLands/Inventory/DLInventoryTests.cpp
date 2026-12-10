// DeathlessLands - inventory automation tests (pure rules, no world needed). Run: Session Frontend > Automation >
// "DeathlessLands.Inventory", or
//   UnrealEditor-Cmd.exe DeathlessLands.uproject -ExecCmds="Automation RunTests DeathlessLands.Inventory;Quit" -unattended -nullrhi

#include "Inventory/DLInventoryRules.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLInvRollNeedBeatsGreedTest, "DeathlessLands.Inventory.RollNeedBeatsGreed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLInvRollNeedBeatsGreedTest::RunTest(const FString&)
{
	FRandomStream Rng(1234);
	for (int32 i = 0; i < 500; ++i)
	{
		TArray<int32> Rolls;
		const int32 W = UDLInventoryRules::ResolveRoll({ EDLRollChoice::Greed, EDLRollChoice::Need, EDLRollChoice::Greed, EDLRollChoice::Pass }, Rng, Rolls);
		if (W != 1) { AddError(FString::Printf(TEXT("Need must win, got %d"), W)); return false; }
		TestTrue(TEXT("Need roll in 1..100"), Rolls[1] >= 1 && Rolls[1] <= 100);
		TestEqual(TEXT("Pass rolls 0"), Rolls[3], 0);
	}
	TArray<int32> Rolls;
	TestEqual(TEXT("All pass = no winner"), UDLInventoryRules::ResolveRoll({ EDLRollChoice::Pass, EDLRollChoice::Pass }, Rng, Rolls), -1);
	TestEqual(TEXT("No answer counts as no winner"), UDLInventoryRules::ResolveRoll({ EDLRollChoice::None }, Rng, Rolls), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLInvRollFairTest, "DeathlessLands.Inventory.RollIsFair",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLInvRollFairTest::RunTest(const FString&)
{
	// 4 players all Need: each should win about 25% (ties re-roll, never favour the first index).
	FRandomStream Rng(99);
	int32 Wins[4] = { 0 };
	const int32 N = 40000;
	for (int32 i = 0; i < N; ++i)
	{
		TArray<int32> Rolls;
		++Wins[UDLInventoryRules::ResolveRoll({ EDLRollChoice::Need, EDLRollChoice::Need, EDLRollChoice::Need, EDLRollChoice::Need }, Rng, Rolls)];
	}
	for (int32 i = 0; i < 4; ++i)
	{
		const float Share = (float)Wins[i] / N;
		TestTrue(FString::Printf(TEXT("Player %d share %.3f near 0.25"), i, Share), FMath::Abs(Share - 0.25f) < 0.015f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLInvBagSpaceTest, "DeathlessLands.Inventory.BagSpace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLInvBagSpaceTest::RunTest(const FString&)
{
	FDLBagSpace S;
	S.Gear = 1; S.Gems = 0; S.Stable = 1; S.MaterialTypes = 1;
	FDLItemInstance Item; Item.BaseId = TEXT("Sword_1H"); Item.ItemId = FGuid::NewGuid();
	TestTrue(TEXT("first gear fits"), S.Take(FDLInventoryEntry::MakeGear(Item)));
	Item.ItemId = FGuid::NewGuid();
	TestFalse(TEXT("second gear doesn't"), S.Take(FDLInventoryEntry::MakeGear(Item)));
	FDLSocketedGem Gem; Gem.GemId = TEXT("Gem_Echo");
	TestFalse(TEXT("gem pouch full"), S.Take(FDLInventoryEntry::MakeGem(Gem)));
	TestTrue(TEXT("new stack type"), S.Take(FDLInventoryEntry::MakeStack(TEXT("Mat_IronScrap"), 5)));
	TestTrue(TEXT("same stack merges"), S.Take(FDLInventoryEntry::MakeStack(TEXT("Mat_IronScrap"), 500)));
	TestFalse(TEXT("third type over the cap"), S.Take(FDLInventoryEntry::MakeStack(TEXT("Mat_Timber"), 1)));
	TestTrue(TEXT("relic goes in the gear bag"), FDLInventoryEntry::HomeBagFor(EDLEntryKind::Relic) == EDLBag::Gear);
	S.Give(FDLInventoryEntry::MakeGear(Item));
	TestTrue(TEXT("space back after an item leaves"), S.Take(FDLInventoryEntry::MakeGear(Item)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLInvStackRulesTest, "DeathlessLands.Inventory.StackRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLInvStackRulesTest::RunTest(const FString&)
{
	const FDLInventoryEntry A = FDLInventoryEntry::MakeStack(TEXT("ITEM_StoneOfEnchant_L1"), 3, 1);
	const FDLInventoryEntry B = FDLInventoryEntry::MakeStack(TEXT("ITEM_StoneOfEnchant_L1"), 2, 1);
	const FDLInventoryEntry C = FDLInventoryEntry::MakeStack(TEXT("ITEM_StoneOfEnchant_L1"), 2, 2);
	TestTrue(TEXT("same id + level stack"), UDLInventoryRules::CanStackTogether(A, B));
	TestFalse(TEXT("different level doesn't"), UDLInventoryRules::CanStackTogether(A, C));
	TestTrue(TEXT("stacks get their own ids"), A.EntryId != B.EntryId);
	FDLItemInstance Item; Item.BaseId = TEXT("Sword_1H");
	const FDLInventoryEntry G = FDLInventoryEntry::MakeGear(Item);
	TestTrue(TEXT("gear entry id = item id"), G.EntryId == G.Item.ItemId && G.EntryId.IsValid());
	TestFalse(TEXT("gear never stacks"), UDLInventoryRules::CanStackTogether(G, G));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLInvSetBonusTest, "DeathlessLands.Inventory.SetBonusParse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLInvSetBonusTest::RunTest(const FString&)
{
	TMap<FName, float> Sum;
	UDLInventoryRules::AccumulateSetBonus(TEXT("Life:pct:7|AttackSpeedPct:add:-7"), 3.f / 7.f, Sum);
	TestTrue(TEXT("pct -> AttrPct fraction"), FMath::IsNearlyEqual(Sum.FindRef(TEXT("Data.AttrPct.Life")), 0.03f, 1e-4f));
	TestTrue(TEXT("add -> Attr points"), FMath::IsNearlyEqual(Sum.FindRef(TEXT("Data.Attr.AttackSpeedPct")), -3.f, 1e-4f));
	return true;
}

#endif
