// Admin / test commands. Run them where the server lives: a listen/standalone session, or "ServerExec <cmd>" from a
// client of the dedicated server if cheats are enabled. Names follow PACK_RULES: DL.Social.<Verb>.
#include "Social/DLSocialRecordsSubsystem.h"
#include "Social/DLHeroStatsComponent.h"
#include "Social/DLTitleComponent.h"
#include "Social/DLDuelSubsystem.h"

#include "Quests/DLExplorationComponent.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLSocialCmd, Log, All);

namespace DLSocialCmdPrivate
{
	APlayerState* SocialCmdPlayer(UWorld* World, int32 Index)
	{
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		return GS && GS->PlayerArray.IsValidIndex(Index) ? GS->PlayerArray[Index].Get() : nullptr;
	}

	static FAutoConsoleCommandWithWorldAndArgs CmdStat(TEXT("DL.Social.Stat"),
		TEXT("DL.Social.Stat <Stat> <Value> [PlayerIndex]: add (Counter) or set (Max/Min) a hero stat, e.g. DL.Social.Stat DuelsWon 25"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 2) { return; }
			APlayerState* PS = SocialCmdPlayer(World, Args.Num() > 2 ? FCString::Atoi(*Args[2]) : 0);
			if (UDLHeroStatsComponent* S = UDLHeroStatsComponent::FindFor(PS)) { S->ApplyByKind(FName(*Args[0]), FCString::Atoi64(*Args[1])); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdAchieve(TEXT("DL.Social.Achieve"),
		TEXT("DL.Social.Achieve <AchievementId> [PlayerIndex]: grant an achievement (and its title)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 1) { return; }
			APlayerState* PS = SocialCmdPlayer(World, Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 0);
			if (UDLExplorationComponent* E = PS ? PS->FindComponentByClass<UDLExplorationComponent>() : nullptr) { E->GrantAchievement(FName(*Args[0])); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdTitle(TEXT("DL.Social.Title"),
		TEXT("DL.Social.Title <TitleId> [PlayerIndex]: grant a title (TTL_*)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 1) { return; }
			APlayerState* PS = SocialCmdPlayer(World, Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 0);
			if (UDLTitleComponent* T = UDLTitleComponent::FindFor(PS)) { T->GrantTitle(FName(*Args[0])); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdBoard(TEXT("DL.Social.Board"),
		TEXT("DL.Social.Board <BoardId> [Count]: print a leaderboard to the log, e.g. DL.Social.Board LB_LivingLegends 20"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 1) { return; }
			if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(World)) { R->DumpBoard(FName(*Args[0]), Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 20); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdDuel(TEXT("DL.Social.Duel"),
		TEXT("DL.Social.Duel [A] [B]: start a duel between two players right away (default 0 and 1)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerState* A = SocialCmdPlayer(World, Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0);
			APlayerState* B = SocialCmdPlayer(World, Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 1);
			if (UDLDuelSubsystem* D = UDLDuelSubsystem::Get(World)) { D->ForceStart(A, B); }
		}));

	static FAutoConsoleCommandWithWorld CmdSave(TEXT("DL.Social.Save"),
		TEXT("DL.Social.Save: write DLSocialRecords.sav now"),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(World)) { R->SaveNow(false); UE_LOG(LogDLSocialCmd, Display, TEXT("Social records saved")); }
		}));
}
