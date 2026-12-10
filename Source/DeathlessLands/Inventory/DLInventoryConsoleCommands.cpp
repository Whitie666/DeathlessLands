// DeathlessLands - inventory console commands (server / PIE, act on the first player unless a name is given).
//   DL.Inventory.Give <BaseId|StackId|Mount|Relic> [Count=1] [Rarity 0-5=2] [Player]   e.g. DL.Inventory.Give Greatsword 1 5
//   DL.Inventory.Gold <Amount> [Player]
//   DL.Inventory.Dump [Player]                 bags, worn gear, gold to the log
//   DL.Inventory.DropTest <LootSource=LS_Elite> [Level=20] [Kills=1]   runs DistributeKill at the first player (group rules apply)
//   DL.Inventory.SimRolls <Players=4> [Rolls=10000]                    Need/Greed fairness check
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryRules.h"
#include "Inventory/DLLootDistributionSubsystem.h"
#include "Loot/DLLootSubsystem.h"
#include "Traversal/DLMountLibrary.h"

#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLInvCmd, Log, All);

namespace DLInvCmdPrivate
{
	static APlayerState* InvCmdFindPlayer(UWorld* World, const FString& Name)
	{
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		if (!GS) return nullptr;
		for (APlayerState* PS : GS->PlayerArray)
		{
			if (PS && (Name.IsEmpty() || PS->GetPlayerName().Equals(Name, ESearchCase::IgnoreCase))) return PS;
		}
		return nullptr;
	}
}

using namespace DLInvCmdPrivate;

static FAutoConsoleCommandWithWorldAndArgs GDLInventoryGive(
	TEXT("DL.Inventory.Give"), TEXT("DL.Inventory.Give <BaseId|StackId|Mount|Relic> [Count=1] [Rarity=2] [Player]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_Client || Args.Num() == 0) return;
		APlayerState* PS = InvCmdFindPlayer(World, Args.Num() > 3 ? Args[3] : FString());
		UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(PS);
		if (!Inv) { UE_LOG(LogDLInvCmd, Warning, TEXT("No player with a UDLInventoryComponent.")); return; }
		const FName Id(*Args[0]);
		const int32 Count = Args.Num() > 1 ? FMath::Max(1, FCString::Atoi(*Args[1])) : 1;
		const EDLRarity Rarity = (EDLRarity)FMath::Clamp(Args.Num() > 2 ? FCString::Atoi(*Args[2]) : 2, 0, 5);
		UDLLootSubsystem* Loot = World->GetSubsystem<UDLLootSubsystem>();

		if (Id == TEXT("Mount"))
		{
			FRandomStream Rng(FPlatformTime::Cycles());
			for (int32 i = 0; i < Count; ++i)
			{
				const FDLMountInstance Rolled = UDLMountLibrary::RollMount(Rng, Rarity);
				if (Rolled.IsValid()) Inv->AddOrDrop(FDLInventoryEntry::MakeMount(Rolled)); // no DT_Mounts: nothing to give
			}
		}
		else if (Id == TEXT("Relic") || Id.ToString().StartsWith(TEXT("Relic_")))
		{
			for (int32 i = 0; i < Count; ++i) Inv->AddOrDrop(FDLInventoryEntry::MakeRelic(Id == TEXT("Relic") ? FName(TEXT("Relic_BlackSun")) : Id));
		}
		else if (Loot && Loot->FindBase(Id))
		{
			for (int32 i = 0; i < Count; ++i) Inv->AddOrDrop(FDLInventoryEntry::MakeGear(Loot->RollItem(Rarity, Inv->GetHeroLevel(), Id)));
		}
		else
		{
			Inv->AddOrDrop(FDLInventoryEntry::MakeStack(Id, Count, 0));
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLInventoryGold(
	TEXT("DL.Inventory.Gold"), TEXT("DL.Inventory.Gold <Amount> [Player]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_Client || Args.Num() == 0) return;
		if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(InvCmdFindPlayer(World, Args.Num() > 1 ? Args[1] : FString())))
		{
			Inv->AddGold(FCString::Atoi64(*Args[0]), TEXT("Console"));
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLInventoryDump(
	TEXT("DL.Inventory.Dump"), TEXT("DL.Inventory.Dump [Player]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(InvCmdFindPlayer(World, Args.Num() ? Args[0] : FString()));
		if (!Inv) return;
		UE_LOG(LogDLInvCmd, Display, TEXT("Gold %lld | Gear %d/%d | Gems %d/%d | Stable %d/%d | Material stacks %d | dry drops %d"),
			Inv->GetGoldAmount(), Inv->GetUsedSlots(EDLBag::Gear), Inv->GetBagSize(EDLBag::Gear), Inv->GetUsedSlots(EDLBag::Gems), Inv->GetBagSize(EDLBag::Gems),
			Inv->GetUsedSlots(EDLBag::Stable), Inv->GetBagSize(EDLBag::Stable), Inv->GetUsedSlots(EDLBag::Materials), Inv->GetLegendaryDryDrops());
		for (const FDLInventoryEntry& E : Inv->GetEntries())
		{
			UE_LOG(LogDLInvCmd, Display, TEXT("  %-9s %3d  %s x%d%s%s"), *StaticEnum<EDLBag>()->GetNameStringByValue((int64)E.Bag), E.SlotIndex,
				*UDLInventoryRules::GetEntryDisplayName(E).ToString(), E.IsStack() ? E.Count : 1, E.bJunk ? TEXT(" [junk]") : TEXT(""), E.bTradeLocked ? TEXT(" [in trade]") : TEXT(""));
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLInventoryDropTest(
	TEXT("DL.Inventory.DropTest"), TEXT("DL.Inventory.DropTest <LootSource=LS_Elite> [Level=20] [Kills=1]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_Client) return;
		UDLLootDistributionSubsystem* LD = World->GetSubsystem<UDLLootDistributionSubsystem>();
		APlayerState* PS = InvCmdFindPlayer(World, FString());
		if (!LD || !PS || !PS->GetPawn()) return;
		FDLKillLootRequest Req;
		Req.Killer = PS;
		Req.Location = PS->GetPawn()->GetActorLocation() + PS->GetPawn()->GetActorForwardVector() * 300.f;
		Req.Context.LootSource = FName(*(Args.Num() ? Args[0] : FString(TEXT("LS_Elite"))));
		Req.Context.Level = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 20;
		Req.SourceName = FText::FromString(TEXT("Test Dummy"));
		const int32 Kills = Args.Num() > 2 ? FMath::Clamp(FCString::Atoi(*Args[2]), 1, 200) : 1;
		for (int32 i = 0; i < Kills; ++i) LD->DistributeKill(Req);
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLInventorySimRolls(
	TEXT("DL.Inventory.SimRolls"), TEXT("DL.Inventory.SimRolls <Players=4> [Rolls=10000]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const int32 P = Args.Num() ? FMath::Clamp(FCString::Atoi(*Args[0]), 1, 16) : 4;
		const int32 N = Args.Num() > 1 ? FMath::Max(1, FCString::Atoi(*Args[1])) : 10000;
		FRandomStream Rng(FPlatformTime::Cycles());
		TArray<int32> Wins; Wins.Init(0, P);
		TArray<EDLRollChoice> Choices; Choices.Init(EDLRollChoice::Need, P);
		for (int32 i = 0; i < N; ++i) { TArray<int32> R; const int32 W = UDLInventoryRules::ResolveRoll(Choices, Rng, R); if (W >= 0) ++Wins[W]; }
		for (int32 i = 0; i < P; ++i) UE_LOG(LogDLInvCmd, Display, TEXT("Player %d won %.2f%%"), i + 1, 100.f * Wins[i] / N);
	}));
