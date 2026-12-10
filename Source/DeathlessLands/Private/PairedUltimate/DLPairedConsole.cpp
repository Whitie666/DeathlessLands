// DL.Paired.Why (group 6, fix pack R5): why is there no paired-ultimate candidate? Logs ValidatePair's reason for the
// local hero against every other hero, as this machine sees it (client prediction) - the R5 smoke test showed
// "candidate=none" with no reason. Run it on the client that pressed the key.
#include "PairedUltimate/DLPairedUltimateComponent.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"

namespace DLPairedConsolePrivate
{
	static FAutoConsoleCommandWithWorld GDLPairedWhyCmd(
		TEXT("DL.Paired.Why"),
		TEXT("Log why each other hero is or is not a paired-ultimate partner for the local hero (meter not checked)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
			const UDLPairedUltimateComponent* Me = PC ? UDLPairedUltimateComponent::FindFor(PC->PlayerState) : nullptr;
			if (!Me || !GS)
			{
				UE_LOG(LogDLPaired, Warning, TEXT("DL.Paired.Why: no local paired-ultimate component"));
				return;
			}
			UE_LOG(LogDLPaired, Log, TEXT("DL.Paired.Why: %s, cached candidate=%s, cooldown=%.1f s"), *GetNameSafe(PC->PlayerState),
				Me->GetCandidate() ? *Me->GetCandidate()->GetName() : TEXT("none"), Me->GetCooldownRemaining());
			for (const APlayerState* PS : GS->PlayerArray)
			{
				if (!PS || PS == PC->PlayerState) { continue; }
				FString Why;
				const bool bOk = Me->ValidatePair(PS, /*bCheckMeter*/ false, &Why);
				UE_LOG(LogDLPaired, Log, TEXT("DL.Paired.Why:   %s -> %s"), *PS->GetPlayerName(), bOk ? TEXT("OK") : *Why);
			}
		}));
}
