// Admin / test commands (server, or standalone PIE). Not shipped to players: guarded by !UE_BUILD_SHIPPING.
//   DL.Quest.Accept <QuestId>      DL.Quest.Complete <QuestId>   DL.Quest.Step <QuestId>   DL.Quest.Reset <QuestId|All>
//   DL.Quest.List                  DL.Quest.Level <N>            DL.Quest.Kill <EnemyId>   DL.Quest.Event <Type> <Target> [Count]
//   DL.Fog.RevealAll               DL.Fog.Reset                  DL.Discover <LocationId>  DL.Waystone.AttuneAll
//   DL.Return <WaystoneId>
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLExplorationComponent.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING

namespace
{
	DEFINE_LOG_CATEGORY_STATIC(LogDLQuestCmd, Log, All);

	/** First player on the server world (admin acts on themselves in PIE / on the only player). */
	APlayerState* FirstHero(UWorld* World)
	{
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		if (!GS || !GS->HasAuthority()) return nullptr;
		return GS->PlayerArray.Num() ? GS->PlayerArray[0].Get() : nullptr;
	}

	FName Arg(const TArray<FString>& Args, int32 I) { return Args.IsValidIndex(I) ? FName(*Args[I]) : NAME_None; }

	FAutoConsoleCommandWithWorldAndArgs CmdAccept(TEXT("DL.Quest.Accept"), TEXT("Accept a quest ignoring requirements"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
		{
			if (UDLQuestComponent* Q = UDLQuestComponent::FindFor(FirstHero(W))) Q->AcceptQuest(Arg(Args, 0), true);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdComplete(TEXT("DL.Quest.Complete"), TEXT("Complete a quest with rewards"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
		{
			if (UDLQuestComponent* Q = UDLQuestComponent::FindFor(FirstHero(W))) Q->AdminCompleteQuest(Arg(Args, 0));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdStep(TEXT("DL.Quest.Step"), TEXT("Finish the current objective"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
		{
			if (UDLQuestComponent* Q = UDLQuestComponent::FindFor(FirstHero(W))) Q->AdminAdvanceStep(Arg(Args, 0));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdReset(TEXT("DL.Quest.Reset"), TEXT("Forget a quest (or All)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
		{
			UDLQuestComponent* Q = UDLQuestComponent::FindFor(FirstHero(W));
			if (!Q) return;
			if (Args.Num() && Args[0] == TEXT("All")) Q->ResetAll(); else Q->AdminResetQuest(Arg(Args, 0));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdQuestList(TEXT("DL.Quest.List"), TEXT("Log active quests"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
		{
			const UDLQuestComponent* Q = UDLQuestComponent::FindFor(FirstHero(W));
			const UDLQuestDatabase* DB = UDLQuestDatabase::Get(W);
			if (!Q || !DB) return;
			for (const FDLQuestProgress& P : Q->GetActiveQuests())
			{
				const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step);
				UE_LOG(LogDLQuestCmd, Display, TEXT("%s  step %d  %s %s %d/%d  state %d"), *P.QuestId.ToString(), P.Step,
					O ? *O->Type.ToString() : TEXT("-"), O ? *O->Target.ToString() : TEXT("-"), P.Count, O ? O->Count : 0, (int32)P.State);
			}
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdLevel(TEXT("DL.Quest.Level"), TEXT("Tell the quest log the hero is level N (pool rolls, ReachLevel)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
		{
			if (UDLQuestComponent* Q = UDLQuestComponent::FindFor(FirstHero(W))) Q->NotifyLevelChanged(Args.Num() ? FCString::Atoi(*Args[0]) : 1);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdKill(TEXT("DL.Quest.Kill"), TEXT("Pretend the hero killed EnemyId [RegionId]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
		{
			FDLQuestKillInfo K;
			K.EnemyId = Arg(Args, 0);
			K.NamedId = Arg(Args, 0);
			K.RegionId = Arg(Args, 1);
			UDLQuestEvents::ReportKill(FirstHero(W), K);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdEvent(TEXT("DL.Quest.Event"), TEXT("Report Type Target [Count] as a group event"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
		{
			UDLQuestEvents::ReportGroupEvent(FirstHero(W), Arg(Args, 0), Arg(Args, 1), Args.IsValidIndex(2) ? FCString::Atoi(*Args[2]) : 1);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdRevealAll(TEXT("DL.Fog.RevealAll"), TEXT("Remove the fog for the hero"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
		{
			if (UDLExplorationComponent* E = UDLExplorationComponent::FindFor(FirstHero(W))) E->AdminRevealAll();
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdFogReset(TEXT("DL.Fog.Reset"), TEXT("Fog, discoveries, waystones and achievements back to a new hero"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
		{
			if (UDLExplorationComponent* E = UDLExplorationComponent::FindFor(FirstHero(W))) { E->ResetAll(); E->InitNewHero(); }
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdDiscover(TEXT("DL.Discover"), TEXT("Discover a DT_WorldLocations row"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
		{
			if (UDLExplorationComponent* E = UDLExplorationComponent::FindFor(FirstHero(W))) E->DiscoverLocation(Arg(Args, 0));
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdAttuneAll(TEXT("DL.Waystone.AttuneAll"), TEXT("Attune every Waystone"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* W)
		{
			UDLExplorationComponent* E = UDLExplorationComponent::FindFor(FirstHero(W));
			const UDLQuestDatabase* DB = UDLQuestDatabase::Get(W);
			if (E && DB) for (const FName& Id : DB->GetAllWaystoneIds()) E->AttuneWaystone(Id);
		}));

	FAutoConsoleCommandWithWorldAndArgs CmdReturn(TEXT("DL.Return"), TEXT("Teleport to a Waystone now (no channel)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
		{
			if (UDLExplorationComponent* E = UDLExplorationComponent::FindFor(FirstHero(W)))
			{
				E->AttuneWaystone(Arg(Args, 0));
				E->PerformReturn(Arg(Args, 0));
			}
		}));
}

#endif
