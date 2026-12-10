// Admin / test console commands. They act on the world the console runs in and only do something with authority
// (Play Solo, listen host, or typed into the dedicated server console). Remote players cannot use them.
//
//   DL.Season Spring|Summer|Fall|Winter|Auto
//   DL.Weather <W_Name> [Region|All] [HoldMinutes]
//   DL.Time <Hours, e.g. 23 or 6.5>
//   DL.Extreme <EX_DeepFrost|EX_Heatwave|Stop> [Minutes]
//   DL.StoryState <SS_Name> <0|1>
//   DL.StoryState.List
//   DL.Revive.Add <N>          (all heroes in the world: test the free revive)
//   DL.Die                      (all heroes: force permadeath; test graves)
//   DL.SaveWorld

#include "CoreSystems/DLCoreTypes.h"
#include "CoreSystems/DLServerWorldSaveSubsystem.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/Environment/DLSeasonCalendar.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "CoreSystems/Story/DLStoryStateComponent.h"

#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"

namespace DLConsole
{
	static bool HasAuthority(UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogDLCore, Warning, TEXT("DL commands need authority (Play Solo, host, or the dedicated server console)."));
			return false;
		}
		return true;
	}

	static FAutoConsoleCommandWithWorldAndArgs Season(TEXT("DL.Season"), TEXT("DL.Season Spring|Summer|Fall|Winter|Auto"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!HasAuthority(World) || Args.Num() < 1) return;
			UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(World);
			if (!Env) return;
			EDLSeason S;
			if (Args[0].Equals(TEXT("Auto"), ESearchCase::IgnoreCase)) Env->AdminSetSeasonOverride(-1);
			else if (FDLSeasonCalendar::NameToSeason(FName(*Args[0]), S)) Env->AdminSetSeasonOverride(int32(S));
		}));

	static FAutoConsoleCommandWithWorldAndArgs Weather(TEXT("DL.Weather"), TEXT("DL.Weather <W_Name> [Region|All] [HoldMinutes]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!HasAuthority(World) || Args.Num() < 1) return;
			if (UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(World))
			{
				const FName Region = (Args.Num() > 1 && !Args[1].Equals(TEXT("All"), ESearchCase::IgnoreCase)) ? FName(*Args[1]) : NAME_None;
				const float Hold = Args.Num() > 2 ? FCString::Atof(*Args[2]) : 30.f;
				Env->AdminSetWeather(Region, FName(*Args[0]), Hold);
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs Time(TEXT("DL.Time"), TEXT("DL.Time <Hours 0-24>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!HasAuthority(World) || Args.Num() < 1) return;
			if (UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(World))
			{
				FString H = Args[0], M;
				float Hours = 0.f;
				if (H.Split(TEXT(":"), &H, &M)) Hours = FCString::Atof(*H) + FCString::Atof(*M) / 60.f;
				else Hours = FCString::Atof(*H);
				Env->AdminSetTimeOfDay(Hours);
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs Extreme(TEXT("DL.Extreme"), TEXT("DL.Extreme <EX_DeepFrost|EX_Heatwave|Stop> [Minutes=30]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!HasAuthority(World) || Args.Num() < 1) return;
			if (UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(World))
			{
				if (Args[0].Equals(TEXT("Stop"), ESearchCase::IgnoreCase)) Env->AdminStartExtremeEvent(NAME_None, 0.f);
				else Env->AdminStartExtremeEvent(FName(*Args[0]), Args.Num() > 1 ? FCString::Atof(*Args[1]) : 30.f);
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs StoryState(TEXT("DL.StoryState"), TEXT("DL.StoryState <SS_Name> <0|1>  (admin; states are permanent in game)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!HasAuthority(World) || Args.Num() < 2) return;
			if (UDLStoryStateComponent* Story = UDLStoryStateComponent::Get(World))
			{
				Story->AdminSetState(FName(*Args[0]), FCString::Atoi(*Args[1]) != 0);
			}
		}));

	static FAutoConsoleCommandWithWorld StoryList(TEXT("DL.StoryState.List"), TEXT("Lists story states set on this server."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UDLStoryStateComponent* Story = UDLStoryStateComponent::Get(World))
			{
				for (const FDLStoryStateRecord& R : Story->GetRecords())
				{
					UE_LOG(LogDLCore, Display, TEXT("%s  set %s UTC by %s"), *R.State.ToString(),
						*FDateTime::FromUnixTimestamp(R.SetUnixSeconds).ToIso8601(), *R.SetBy);
				}
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs ReviveAdd(TEXT("DL.Revive.Add"), TEXT("DL.Revive.Add <N>: give every hero N free revives."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!HasAuthority(World)) return;
			const int32 N = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 1;
			for (TActorIterator<APawn> It(World); It; ++It)
			{
				if (UDLDeathComponent* D = UDLDeathComponent::FindFor(*It)) D->AddFreeRevives(N);
			}
		}));

	static FAutoConsoleCommandWithWorld Die(TEXT("DL.Die"), TEXT("Permadeath for every hero (test graves)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (!HasAuthority(World)) return;
			for (TActorIterator<APawn> It(World); It; ++It)
			{
				if (UDLDeathComponent* D = UDLDeathComponent::FindFor(*It)) D->ForcePermadeath();
			}
		}));

	static FAutoConsoleCommandWithWorld SaveWorld(TEXT("DL.SaveWorld"), TEXT("Writes the server world save now."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (!HasAuthority(World)) return;
			if (UDLServerWorldSaveSubsystem* Save = UDLServerWorldSaveSubsystem::Get(World)) Save->SaveNow(false);
		}));
}
