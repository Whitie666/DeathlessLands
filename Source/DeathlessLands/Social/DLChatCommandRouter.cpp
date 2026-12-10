#include "Social/DLChatCommandRouter.h"
#include "Social/DLDuelComponent.h"
#include "HUD/DLHUDSubsystem.h"
#include "Loot/DLLootAudit.h"   // loot_verify: /loot audit | roll | test

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLChatRouter, Log, All);

namespace DLChatCommandRouterPrivate
{
	/** "/duel accept [name]" and "/duel decline [name]". With no name, answers every pending request (the server ignores the rest). */
	bool DLChatRouterHandleDuelAnswer(UDLDuelComponent* Duel, const FString& Line)
	{
		TArray<FString> Args;
		Line.ParseIntoArrayWS(Args);
		if (Args.Num() < 2 || !Args[0].Equals(TEXT("/duel"), ESearchCase::IgnoreCase)) { return false; }
		const bool bAccept = Args[1].Equals(TEXT("accept"), ESearchCase::IgnoreCase) || Args[1].Equals(TEXT("yes"), ESearchCase::IgnoreCase);
		const bool bDecline = Args[1].Equals(TEXT("decline"), ESearchCase::IgnoreCase) || Args[1].Equals(TEXT("no"), ESearchCase::IgnoreCase);
		if (!bAccept && !bDecline) { return false; }

		const UWorld* World = Duel->GetWorld();
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		const AController* MyPC = Cast<AController>(Duel->GetOwner());
		const APlayerState* Me = MyPC ? MyPC->PlayerState : nullptr;
		if (!GS) { return true; }

		FString Name;
		for (int32 i = 2; i < Args.Num(); ++i) { Name += (i > 2 ? TEXT(" ") : TEXT("")) + Args[i]; }

		// A hero literally named "accept"/"decline": "/duel accept" with no name is then a request, not an answer.
		if (Name.IsEmpty())
		{
			for (APlayerState* PS : GS->PlayerArray)
			{
				if (PS && PS != Me && PS->GetPlayerName().Equals(Args[1], ESearchCase::IgnoreCase)) { return false; }
			}
		}
		for (APlayerState* PS : GS->PlayerArray)
		{
			if (!PS || PS == Me) { continue; }
			if (!Name.IsEmpty() && !PS->GetPlayerName().Equals(Name, ESearchCase::IgnoreCase)) { continue; }
			Duel->RespondToDuel(PS, bAccept);
		}
		return true;
	}

	UDLDuelComponent* DLChatRouterLocalDuel(const UObject* WorldContext)
	{
		return UDLDuelComponent::GetLocal(WorldContext);
	}
}

bool UDLChatCommandRouter::RouteChatLine(const UObject* WorldContext, const FString& Line)
{
	using namespace DLChatCommandRouterPrivate;
	const FString L = Line.TrimStartAndEnd();
	if (!L.StartsWith(TEXT("/"))) { return false; }

	if (FDLLootAudit::HandleChatCommand(WorldContext, L)) { return true; }   // loot_verify

	if (UDLDuelComponent* Duel = DLChatRouterLocalDuel(WorldContext))
	{
		if (DLChatRouterHandleDuelAnswer(Duel, L)) { return true; }
		if (Duel->HandleChatCommand(L)) { return true; }
	}
	if (UDLHUDSubsystem* HUD = UDLHUDSubsystem::GetPrimary(WorldContext))
	{
		if (HUD->HandleChatCommand(L)) { return true; }
	}
	return false;
}

namespace DLChatCommandRouterPrivate
{
	static FAutoConsoleCommandWithWorldAndArgs GDLChatRouterCmdChat(
		TEXT("DL.Chat"),
		TEXT("DL.Chat <line>: run a chat line through the chat command router, e.g. DL.Chat /duel Bob"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const FString Line = FString::Join(Args, TEXT(" "));
			if (!UDLChatCommandRouter::RouteChatLine(World, Line)) { UE_LOG(LogDLChatRouter, Warning, TEXT("Not a chat command: %s"), *Line); }
		}));

	static FAutoConsoleCommandWithWorldAndArgs GDLChatRouterCmdDuel(
		TEXT("DL.Duel"),
		TEXT("DL.Duel <name> | accept [name] | decline [name]: same as the /duel chat command"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLChatCommandRouter::RouteChatLine(World, TEXT("/duel ") + FString::Join(Args, TEXT(" ")));
		}));

	static FAutoConsoleCommandWithWorldAndArgs GDLChatRouterCmdYield(
		TEXT("DL.Yield"),
		TEXT("DL.Yield: give up the current duel (same as /yield)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLChatCommandRouter::RouteChatLine(World, TEXT("/yield"));
		}));
}
