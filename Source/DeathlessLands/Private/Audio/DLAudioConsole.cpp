// Console commands (client): DL.Audio.Debug, DL.Audio.Play <Slot>, DL.Audio.MusicState <State|Auto>, DL.Audio.Stinger <Slot>
#include "Audio/DLAmbienceComponent.h"
#include "Audio/DLAudioSubsystem.h"
#include "Audio/DLMusicComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace DLAudioConsolePrivate
{
	APlayerController* AudioConsolePC(UWorld* World) { return World ? World->GetFirstPlayerController() : nullptr; }

	FAutoConsoleCommandWithWorldAndArgs AudioDebugCmd(TEXT("DL.Audio.Debug"), TEXT("Print ambience + music state on screen"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
		{
			APlayerController* PC = AudioConsolePC(World);
			if (!PC || !GEngine) { return; }
			if (const UDLAmbienceComponent* A = PC->FindComponentByClass<UDLAmbienceComponent>()) { GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Cyan, A->GetDebugString()); }
			if (const UDLMusicComponent* M = PC->FindComponentByClass<UDLMusicComponent>()) { GEngine->AddOnScreenDebugMessage(-1, 8.f, FColor::Yellow, M->GetDebugString()); }
		}));

	FAutoConsoleCommandWithWorldAndArgs AudioPlayCmd(TEXT("DL.Audio.Play"), TEXT("DL.Audio.Play <Slot>: play a slot 2D (tests the slot fill)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLAudioSubsystem* A = UDLAudioSubsystem::Get(World);
			if (!A || Args.Num() == 0) { return; }
			FName Resolved;
			const bool bHas = A->ResolveSlot(FName(*Args[0]), &Resolved) != nullptr;
			if (GEngine) { GEngine->AddOnScreenDebugMessage(-1, 4.f, bHas ? FColor::Green : FColor::Red, FString::Printf(TEXT("%s -> %s"), *Args[0], bHas ? *Resolved.ToString() : TEXT("EMPTY"))); }
			A->PlaySlot2D(World, FName(*Args[0]));
		}));

	FAutoConsoleCommandWithWorldAndArgs AudioMusicCmd(TEXT("DL.Audio.MusicState"), TEXT("DL.Audio.MusicState <Explore|Town|Dungeon|Combat|CombatElite|Breach|Boss|Downed|Dead|Menu|Auto>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = AudioConsolePC(World);
			UDLMusicComponent* M = PC ? PC->FindComponentByClass<UDLMusicComponent>() : nullptr;
			if (!M || Args.Num() == 0) { return; }
			const int64 V = StaticEnum<EDLMusicState>()->GetValueByNameString(Args[0]);
			M->ForceState(V == INDEX_NONE ? EDLMusicState::Silence : static_cast<EDLMusicState>(V));
		}));

	FAutoConsoleCommandWithWorldAndArgs AudioStingerCmd(TEXT("DL.Audio.Stinger"), TEXT("DL.Audio.Stinger <Slot>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = AudioConsolePC(World);
			if (UDLMusicComponent* M = PC ? PC->FindComponentByClass<UDLMusicComponent>() : nullptr; M && Args.Num() > 0) { M->PlayStinger(FName(*Args[0])); }
		}));
}
