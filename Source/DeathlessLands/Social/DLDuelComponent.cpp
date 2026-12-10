#include "Social/DLDuelComponent.h"
#include "Social/DLDuelSubsystem.h"
#include "Social/DLDuelArena.h"
#include "Social/DLSocialSettings.h"

#include "Abilities/DLAbilityTags.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Online/DLDiscordPresenceSubsystem.h"

#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"

#define LOCTEXT_NAMESPACE "DLDuel"

UDLDuelComponent::UDLDuelComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLDuelComponent* UDLDuelComponent::FindFor(const AActor* Actor)
{
	if (!Actor) { return nullptr; }
	if (UDLDuelComponent* C = Actor->FindComponentByClass<UDLDuelComponent>()) { return C; }
	const AController* PC = Cast<AController>(Actor);
	if (!PC)
	{
		if (const APlayerState* PS = Cast<APlayerState>(Actor)) { PC = Cast<AController>(PS->GetOwner()); }
		else if (const APawn* P = Cast<APawn>(Actor)) { PC = P->GetController(); }
	}
	return PC ? PC->FindComponentByClass<UDLDuelComponent>() : nullptr;
}

UDLDuelComponent* UDLDuelComponent::GetLocal(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? PC->FindComponentByClass<UDLDuelComponent>() : nullptr;
}

APlayerState* UDLDuelComponent::GetPlayerState() const
{
	const AController* C = Cast<AController>(GetOwner());
	return C ? C->PlayerState : nullptr;
}

// ============================================================================ client helpers

bool UDLDuelComponent::CanRequestDuel(APlayerState* Target, FText& OutReason) const
{
	const APlayerState* Me = GetPlayerState();
	if (!Me || !Target || Target == Me || !Me->GetPawn() || !Target->GetPawn()) { OutReason = DescribeRequestResult(EDLDuelRequestResult::Invalid); return false; }
	if (UDLDuelSubsystem::IsDueling(Me)) { OutReason = DescribeRequestResult(EDLDuelRequestResult::AlreadyDueling); return false; }
	if (UDLDuelSubsystem::IsDueling(Target)) { OutReason = DescribeRequestResult(EDLDuelRequestResult::TargetBusy); return false; }
	const UDLSocialSettings* S = UDLSocialSettings::Get();
	for (const APlayerState* PS : { Me, static_cast<const APlayerState*>(Target) })
	{
		const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS);
		if (!ASC && PS->GetPawn()) { ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS->GetPawn()); }
		if (!ASC) { continue; }
		if (ASC->HasMatchingGameplayTag(DLAbilityTags::State_InCombat)) { OutReason = DescribeRequestResult(EDLDuelRequestResult::InCombat); return false; }
		if (!S->DuelBlockedTags.IsEmpty() && ASC->HasAnyMatchingGameplayTags(S->DuelBlockedTags)) { OutReason = DescribeRequestResult(EDLDuelRequestResult::BlockedHere); return false; }
	}
	if (FVector::Dist(Me->GetPawn()->GetActorLocation(), Target->GetPawn()->GetActorLocation()) > S->RequestRange_m * 100.f)
	{
		OutReason = DescribeRequestResult(EDLDuelRequestResult::TooFar);
		return false;
	}
	OutReason = FText::GetEmpty();
	return true;
}

bool UDLDuelComponent::HandleChatCommand(const FString& Line)
{
	FString L = Line.TrimStartAndEnd();
	if (L.Equals(TEXT("/yield"), ESearchCase::IgnoreCase) || L.Equals(TEXT("/forfeit"), ESearchCase::IgnoreCase))
	{
		Forfeit();
		return true;
	}
	if (L.StartsWith(TEXT("/duel "), ESearchCase::IgnoreCase))
	{
		const FString Name = L.Mid(6).TrimStartAndEnd();
		const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr;
		if (GS)
		{
			for (APlayerState* PS : GS->PlayerArray)
			{
				if (PS && PS->GetPlayerName().Equals(Name, ESearchCase::IgnoreCase)) { RequestDuel(PS); return true; }
			}
		}
		OnDuelRequestResult.Broadcast(nullptr, EDLDuelRequestResult::Invalid);
		return true;
	}
	return false;
}

FText UDLDuelComponent::DescribeRequestResult(EDLDuelRequestResult Result)
{
	switch (Result)
	{
	case EDLDuelRequestResult::Sent:           return LOCTEXT("Sent", "Duel request sent.");
	case EDLDuelRequestResult::Accepted:       return LOCTEXT("Accepted", "Duel accepted!");
	case EDLDuelRequestResult::Declined:       return LOCTEXT("Declined", "They declined the duel.");
	case EDLDuelRequestResult::Expired:        return LOCTEXT("Expired", "No answer to your duel request.");
	case EDLDuelRequestResult::TooFar:         return LOCTEXT("TooFar", "Too far away to duel.");
	case EDLDuelRequestResult::InCombat:       return LOCTEXT("InCombat", "Can't duel during a fight.");
	case EDLDuelRequestResult::BlockedHere:    return LOCTEXT("Blocked", "You can't duel here.");
	case EDLDuelRequestResult::AlreadyDueling: return LOCTEXT("Already", "You are already in a duel.");
	case EDLDuelRequestResult::TargetBusy:     return LOCTEXT("Busy", "They are busy with another duel or request.");
	case EDLDuelRequestResult::AutoDeclined:   return LOCTEXT("Auto", "They are not accepting duels.");
	case EDLDuelRequestResult::NotAlive:       return LOCTEXT("NotAlive", "Only the living can duel.");
	case EDLDuelRequestResult::Cooldown:       return LOCTEXT("Cooldown", "Give them a moment before asking again.");
	default:                                   return LOCTEXT("Invalid", "Can't duel that.");
	}
}

// ============================================================================ RPCs to the server

void UDLDuelComponent::Server_RequestDuel_Implementation(APlayerState* Target)
{
	UDLDuelSubsystem* S = UDLDuelSubsystem::Get(this);
	if (!S) { return; }
	const EDLDuelRequestResult R = S->RequestDuel(GetPlayerState(), Target);
	Client_RequestResult(Target, R);
}

void UDLDuelComponent::Server_RespondDuel_Implementation(APlayerState* From, bool bAccept)
{
	if (UDLDuelSubsystem* S = UDLDuelSubsystem::Get(this)) { S->Respond(GetPlayerState(), From, bAccept); }
}

void UDLDuelComponent::Server_Forfeit_Implementation()
{
	if (UDLDuelSubsystem* S = UDLDuelSubsystem::Get(this)) { S->Forfeit(GetPlayerState(), EDLDuelEndReason::Forfeit); }
}

void UDLDuelComponent::Server_SetAutoDecline_Implementation(bool bOn)
{
	bAutoDecline = bOn;
}

// ============================================================================ server -> client

void UDLDuelComponent::Client_DuelRequested_Implementation(APlayerState* From, float ExpiresIn)
{
	if (bAutoDecline) { RespondToDuel(From, false); return; }
	OnDuelRequested.Broadcast(From, ExpiresIn);
}

void UDLDuelComponent::Client_RequestResult_Implementation(APlayerState* Target, EDLDuelRequestResult Result)
{
	OnDuelRequestResult.Broadcast(Target, Result);
}

void UDLDuelComponent::Client_DuelStarted_Implementation(APlayerState* Opponent, ADLDuelArena* Arena)
{
	CurrentArena = Arena;
	OnDuelStarted.Broadcast(Opponent, Arena);
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr)
	{
		if (UDLDiscordPresenceSubsystem* P = LP->GetSubsystem<UDLDiscordPresenceSubsystem>())
		{
			P->SetActivity(EDLPresenceActivity::Duel, Opponent ? Opponent->GetPlayerName() : FString());
		}
	}
}

void UDLDuelComponent::Client_DuelEnded_Implementation(const FDLDuelResult& Result)
{
	CurrentArena.Reset();
	OnDuelEnded.Broadcast(Result);
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr)
	{
		if (UDLDiscordPresenceSubsystem* P = LP->GetSubsystem<UDLDiscordPresenceSubsystem>())
		{
			P->SetActivity(EDLPresenceActivity::Exploring); // the zone trigger sets InTown again when needed
		}
	}
}

void UDLDuelComponent::Client_OutOfBounds_Implementation(float SecondsToForfeit)
{
	OnOutOfBounds.Broadcast(SecondsToForfeit);
}

#undef LOCTEXT_NAMESPACE
