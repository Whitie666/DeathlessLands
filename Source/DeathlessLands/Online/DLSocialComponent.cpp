#include "Online/DLSocialComponent.h"
#include "Online/DLEOSSubsystem.h"
#include "Online/DLDiscordPresenceSubsystem.h"
#include "Online/DLOnlineSettings.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "TimerManager.h"

UDLSocialComponent::UDLSocialComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = false;
}

void UDLSocialComponent::BeginPlay()
{
	Super::BeginPlay();
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (PC && PC->IsLocalController())
	{
		// Once a second: bind to the GameState's party list when it arrives, and send a pending Discord join.
		GetWorld()->GetTimerManager().SetTimer(DiscordJoinPoll, FTimerDelegate::CreateUObject(this, &ThisClass::PollPendingDiscordJoin), 1.0f, true, 0.5f);
	}
}

void UDLSocialComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(DiscordJoinPoll);
	if (UDLPartyComponent* P = BoundParties.Get()) P->OnPartiesChanged.RemoveDynamic(this, &ThisClass::HandlePartiesChanged);
	Super::EndPlay(Reason);
}

APlayerState* UDLSocialComponent::GetMyPlayerState() const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	return PC ? PC->PlayerState : nullptr;
}

UDLPartyComponent* UDLSocialComponent::GetParties() const
{
	return UDLPartyComponent::Get(this);
}

bool UDLSocialComponent::IsInteractionAllowed(APlayerState* Target) const
{
	// Cheap spam guard; block lists and range checks from the UI spec plug in here.
	return Target != nullptr && Target != GetMyPlayerState();
}

void UDLSocialComponent::Reply(EDLPartyResult Result)
{
	if (Result != EDLPartyResult::Ok) Client_GroupResult(Result);
}

// ======================================================================================
// Server RPCs (all validation happens in UDLPartyComponent)
// ======================================================================================

void UDLSocialComponent::Server_InviteToParty_Implementation(APlayerState* Target)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastRequestTime < 0.5 || !IsInteractionAllowed(Target)) return;
	LastRequestTime = Now;
	if (UDLPartyComponent* P = GetParties()) Reply(P->InviteToParty(GetMyPlayerState(), Target));
}

void UDLSocialComponent::Server_InviteToAlliance_Implementation(APlayerState* Target)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastRequestTime < 0.5 || !IsInteractionAllowed(Target)) return;
	LastRequestTime = Now;
	if (UDLPartyComponent* P = GetParties()) Reply(P->InviteToAlliance(GetMyPlayerState(), Target));
}

void UDLSocialComponent::Server_RespondToInvite_Implementation(APlayerState* From, bool bAlliance, bool bAccept)
{
	UDLPartyComponent* P = GetParties();
	if (!P || !From) return;
	if (!bAccept)
	{
		P->DeclineInvite(GetMyPlayerState(), From);
		return;
	}
	Reply(bAlliance ? P->AcceptAllianceInvite(GetMyPlayerState(), From) : P->AcceptPartyInvite(GetMyPlayerState(), From));
}

void UDLSocialComponent::Server_LeaveParty_Implementation()
{
	if (UDLPartyComponent* P = GetParties()) P->LeaveParty(GetMyPlayerState());
}

void UDLSocialComponent::Server_KickFromParty_Implementation(APlayerState* Target)
{
	if (UDLPartyComponent* P = GetParties()) Reply(P->Kick(GetMyPlayerState(), Target));
}

void UDLSocialComponent::Server_PromoteToLeader_Implementation(APlayerState* Target)
{
	if (UDLPartyComponent* P = GetParties()) Reply(P->Promote(GetMyPlayerState(), Target));
}

void UDLSocialComponent::Server_LeaveAlliance_Implementation()
{
	if (UDLPartyComponent* P = GetParties()) Reply(P->LeaveAlliance(GetMyPlayerState()));
}

void UDLSocialComponent::Server_SetAllowDiscordJoin_Implementation(bool bAllow)
{
	if (UDLPartyComponent* P = GetParties()) Reply(P->SetAllowDiscordJoin(GetMyPlayerState(), bAllow));
}

void UDLSocialComponent::Server_SyncDiscordJoin_Implementation(bool bAllow)
{
	UDLPartyComponent* P = GetParties();
	APlayerState* Me = GetMyPlayerState();
	if (!P || !Me) return;
	P->SetSoloDiscordJoinOpen(Me, bAllow);
	if (P->IsPartyLeader(Me))
	{
		const FDLParty* Party = P->FindPartyOf(Me);
		if (Party && Party->bAllowDiscordJoin != bAllow) P->SetAllowDiscordJoin(Me, bAllow); // no Reply: silent sync
	}
	// The secret this player may publish (never the replicated PartyId / UniqueId: anyone on the server sees those).
	const FDLParty* Current = P->FindPartyOf(Me);
	Client_DiscordJoinKey(Current ? Current->PartyId : FGuid(), P->GetDiscordJoinKey(Me));
}

void UDLSocialComponent::Client_DiscordJoinKey_Implementation(const FGuid& PartyId, const FString& JoinKey)
{
	DiscordJoinKeyParty = PartyId;
	DiscordJoinKey = JoinKey;
	PushPartyToDiscord();
}

void UDLSocialComponent::Server_JoinPartyFromDiscord_Implementation(const FString& JoinKey)
{
	UDLPartyComponent* P = GetParties();
	if (!P || JoinKey.Len() > 200) return;
	FGuid Secret;
	if (JoinKey.StartsWith(TEXT("P:")))
	{
		const FDLParty* Party = FGuid::Parse(JoinKey.Mid(2), Secret) ? P->FindPartyByJoinSecret(Secret) : nullptr;
		Reply(Party ? P->JoinByDiscordSecret(GetMyPlayerState(), Party->PartyId) : EDLPartyResult::NotFound);
		return;
	}
	if (JoinKey.StartsWith(TEXT("S:")))
	{
		// Friend was solo when the Join button was pressed: find them by the secret they published.
		APlayerState* Host = FGuid::Parse(JoinKey.Mid(2), Secret) ? P->FindSoloHostByJoinSecret(Secret) : nullptr;
		Reply(Host ? P->JoinByDiscordHost(GetMyPlayerState(), Host) : EDLPartyResult::NotFound);
	}
}

// ======================================================================================
// Client side
// ======================================================================================

void UDLSocialComponent::Client_ReceiveGroupInvite_Implementation(APlayerState* From, bool bAlliance, float TimeoutSeconds)
{
	OnGroupInvite.Broadcast(From, bAlliance, TimeoutSeconds);
}

void UDLSocialComponent::Client_GroupMessage_Implementation(const FString& Message)
{
	OnGroupMessage.Broadcast(Message);
}

void UDLSocialComponent::Client_GroupResult_Implementation(EDLPartyResult Result)
{
	OnGroupResult.Broadcast(Result);
	OnGroupMessage.Broadcast(ResultToText(Result));
}

FString UDLSocialComponent::ResultToText(EDLPartyResult Result)
{
	switch (Result)
	{
	case EDLPartyResult::Ok:                return FString();
	case EDLPartyResult::PartyFull:         return TEXT("The party is full (4/4).");
	case EDLPartyResult::AllianceFull:      return TEXT("The alliance is full (16).");
	case EDLPartyResult::NotLeader:         return TEXT("Only the leader can do that.");
	case EDLPartyResult::TargetInParty:     return TEXT("That player is already in a party.");
	case EDLPartyResult::TargetInAlliance:  return TEXT("That party is already in an alliance.");
	case EDLPartyResult::NoInvite:          return TEXT("The invite has expired.");
	case EDLPartyResult::NotFound:          return TEXT("That party no longer exists.");
	case EDLPartyResult::DiscordJoinClosed: return TEXT("That party is not open for Discord joins.");
	case EDLPartyResult::Self:              return TEXT("You can't do that to yourself.");
	}
	return FString();
}

void UDLSocialComponent::PollPendingDiscordJoin()
{
	UDLPartyComponent* Parties = GetParties();
	if (!Parties || !GetMyPlayerState()) return; // GameState / PlayerState not replicated yet

	if (!BoundParties.IsValid())
	{
		BoundParties = Parties;
		Parties->OnPartiesChanged.AddDynamic(this, &ThisClass::HandlePartiesChanged);
	}
	PushPartyToDiscord(); // cheap: the Discord subsystem ignores unchanged values

	UGameInstance* GI = GetWorld()->GetGameInstance();
	UDLEOSSubsystem* EOS = GI ? GI->GetSubsystem<UDLEOSSubsystem>() : nullptr;
	FString JoinKey;
	// Only on the owner's server: during Play Solo / Host the key waits for the travel JoinPartyFromInvite started.
	if (GetWorld()->GetNetMode() == NM_Client && EOS && EOS->ConsumePendingPartyJoin(JoinKey))
	{
		Server_JoinPartyFromDiscord(JoinKey);
	}
}

void UDLSocialComponent::HandlePartiesChanged()
{
	PushPartyToDiscord();
}

void UDLSocialComponent::PushPartyToDiscord()
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	UDLDiscordPresenceSubsystem* Discord = LP ? LP->GetSubsystem<UDLDiscordPresenceSubsystem>() : nullptr;
	UDLPartyComponent* Parties = BoundParties.Get();
	APlayerState* Me = GetMyPlayerState();
	if (!Parties || !Me) return;

	const UDLOnlineSettings* S = UDLOnlineSettings::Get();
	const bool bAllowJoin = UDLOnlineUserSettings::Get()->bAllowDiscordJoin;
	const FDLParty* P = Parties->FindPartyOf(Me);

	// The server keeps Discord joins closed until this player's own setting arrives (solo profile, and the party
	// when leader). Resend only when party, leadership or the setting changed, so the 1 s poll does not spam RPCs.
	if (PC && PC->IsLocalController())
	{
		const bool bLeader = P && P->Leader == Me;
		const bool bAlliance = P && P->AllianceId.IsValid(); // the join key differs in and out of an alliance
		const FString SyncKey = FString::Printf(TEXT("%s|%d|%d|%d"), P ? *P->PartyId.ToString() : TEXT("solo"), bLeader ? 1 : 0, bAllowJoin ? 1 : 0, bAlliance ? 1 : 0);
		if (SyncKey != LastDiscordJoinSyncKey)
		{
			LastDiscordJoinSyncKey = SyncKey;
			Server_SyncDiscordJoin(bAllowJoin);
		}
	}

	if (!Discord) return;
	if (!P)
	{
		// Solo: show "1 of 4" with a Join button so friends can drop in; the server makes the party when they arrive.
		const FString MyId = Me->GetUniqueId().IsValid() ? Me->GetUniqueId().ToString() : FString();
		if (MyId.IsEmpty()) { Discord->ClearParty(); return; } // not logged in to EOS: nothing to join by
		const FString SoloPartyId = FString::Printf(TEXT("solo-%08x"), GetTypeHash(MyId));
		const bool bSoloKey = !DiscordJoinKeyParty.IsValid() && DiscordJoinKey.StartsWith(TEXT("S:"));
		Discord->SetParty(SoloPartyId, bAllowJoin && bSoloKey ? DiscordJoinKey : FString(), 1, S->MaxPartySize, false);
		return;
	}

	if (P->AllianceId.IsValid())
	{
		const int32 Size = Parties->GetAllianceSize(P->AllianceId);
		Discord->SetParty(P->AllianceId.ToString(EGuidFormats::Digits), FString(), Size, S->MaxPartySize * S->MaxPartiesPerAlliance, true);
	}
	else
	{
		// Joinable only with the server's secret for this very party (it arrives a moment after the party changes).
		const bool bJoin = bAllowJoin && P->bAllowDiscordJoin && DiscordJoinKeyParty == P->PartyId && DiscordJoinKey.StartsWith(TEXT("P:"));
		Discord->SetParty(P->PartyId.ToString(EGuidFormats::Digits), bJoin ? DiscordJoinKey : FString(),
			P->Members.Num(), S->MaxPartySize, false);
	}
}
