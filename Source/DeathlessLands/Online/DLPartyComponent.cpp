#include "Online/DLPartyComponent.h"
#include "Online/DLSocialComponent.h"
#include "Online/DLOnlineSettings.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLParty, Log, All);

UDLPartyComponent::UDLPartyComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = false;
}

void UDLPartyComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLPartyComponent, Parties);
	DOREPLIFETIME(UDLPartyComponent, Alliances);
}

void UDLPartyComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
	{
		LogoutHandle = FGameModeEvents::GameModeLogoutEvent.AddUObject(this, &ThisClass::HandleLogout);
	}
}

void UDLPartyComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	FGameModeEvents::GameModeLogoutEvent.Remove(LogoutHandle);
	Super::EndPlay(Reason);
}

UDLPartyComponent* UDLPartyComponent::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS ? GS->FindComponentByClass<UDLPartyComponent>() : nullptr;
}

// ======================================================================================
// Queries
// ======================================================================================

const FDLParty* UDLPartyComponent::FindPartyOf(const APlayerState* PS) const
{
	if (!PS) return nullptr;
	for (const FDLParty& P : Parties)
	{
		if (P.Members.Contains(PS)) return &P;
	}
	return nullptr;
}

const FDLParty* UDLPartyComponent::FindParty(const FGuid& PartyId) const
{
	return Parties.FindByPredicate([&](const FDLParty& P) { return P.PartyId == PartyId; });
}

const FDLAlliance* UDLPartyComponent::FindAlliance(const FGuid& AllianceId) const
{
	return AllianceId.IsValid() ? Alliances.FindByPredicate([&](const FDLAlliance& A) { return A.AllianceId == AllianceId; }) : nullptr;
}

FDLParty UDLPartyComponent::GetPartyOf(const APlayerState* PS, bool& bFound) const
{
	const FDLParty* P = FindPartyOf(PS);
	bFound = P != nullptr;
	return P ? *P : FDLParty();
}

bool UDLPartyComponent::AreInSameParty(const APlayerState* A, const APlayerState* B) const
{
	const FDLParty* P = FindPartyOf(A);
	return P && P->Members.Contains(B);
}

bool UDLPartyComponent::AreAllies(const APlayerState* A, const APlayerState* B) const
{
	if (A == B) return true;
	const FDLParty* PA = FindPartyOf(A);
	const FDLParty* PB = FindPartyOf(B);
	if (!PA || !PB) return false;
	if (PA == PB) return true;
	return PA->AllianceId.IsValid() && PA->AllianceId == PB->AllianceId;
}

TArray<APlayerState*> UDLPartyComponent::GetGroupMembers(APlayerState* PS, bool bWholeAlliance) const
{
	TArray<APlayerState*> Out;
	const FDLParty* P = FindPartyOf(PS);
	if (!P)
	{
		if (PS) Out.Add(PS);
		return Out;
	}
	auto AddParty = [&Out](const FDLParty& Party)
	{
		for (APlayerState* M : Party.Members) { if (M) Out.AddUnique(M); }
	};
	const FDLAlliance* A = bWholeAlliance ? FindAlliance(P->AllianceId) : nullptr;
	if (!A)
	{
		AddParty(*P);
		return Out;
	}
	for (const FGuid& Id : A->PartyIds)
	{
		if (const FDLParty* Q = FindParty(Id)) AddParty(*Q);
	}
	return Out;
}

bool UDLPartyComponent::IsPartyLeader(const APlayerState* PS) const
{
	const FDLParty* P = FindPartyOf(PS);
	return P && P->Leader == PS;
}

int32 UDLPartyComponent::GetAllianceSize(const FGuid& AllianceId) const
{
	int32 N = 0;
	if (const FDLAlliance* A = FindAlliance(AllianceId))
	{
		for (const FGuid& Id : A->PartyIds)
		{
			if (const FDLParty* P = FindParty(Id)) N += P->Members.Num();
		}
	}
	return N;
}

// ======================================================================================
// Server helpers
// ======================================================================================

FDLParty* UDLPartyComponent::FindPartyMutable(const APlayerState* PS)
{
	return const_cast<FDLParty*>(FindPartyOf(PS));
}

FDLParty* UDLPartyComponent::FindPartyMutableById(const FGuid& Id)
{
	return const_cast<FDLParty*>(FindParty(Id));
}

FDLAlliance* UDLPartyComponent::FindAllianceMutable(const FGuid& Id)
{
	return const_cast<FDLAlliance*>(FindAlliance(Id));
}

FDLParty& UDLPartyComponent::CreateParty(APlayerState* Leader)
{
	FDLParty& P = Parties.AddDefaulted_GetRef();
	P.PartyId = FGuid::NewGuid();
	P.Leader = Leader;
	P.Members.Add(Leader);
	return P;
}

void UDLPartyComponent::Changed()
{
	CleanupEmpty();
	for (auto It = PartyJoinSecrets.CreateIterator(); It; ++It)
	{
		if (!FindParty(It.Key())) It.RemoveCurrent(); // party gone: its Discord secret dies with it
	}
	GetOwner()->ForceNetUpdate();
	OnPartiesChanged.Broadcast(); // server-side listeners (loot, DPS meter)
}

void UDLPartyComponent::OnRep_Parties()
{
	OnPartiesChanged.Broadcast(); // UI, nameplates, Discord party size
}

void UDLPartyComponent::CleanupEmpty()
{
	// Drop null members (disconnected PlayerStates) and parties nobody is in.
	for (FDLParty& P : Parties)
	{
		P.Members.RemoveAll([](const TObjectPtr<APlayerState>& M) { return M == nullptr; });
		if (P.Members.Num() > 0 && !P.Members.Contains(P.Leader)) P.Leader = P.Members[0];
	}
	// A party of one only survives while it is part of an alliance.
	TArray<FGuid> Removed;
	Parties.RemoveAll([&Removed](const FDLParty& P)
	{
		const bool bDead = P.Members.Num() == 0 || (P.Members.Num() == 1 && !P.AllianceId.IsValid());
		if (bDead) Removed.Add(P.PartyId);
		return bDead;
	});
	for (const FGuid& Id : Removed) RemovePartyFromAlliance(Id);

	// An alliance needs at least two parties.
	for (int32 i = Alliances.Num() - 1; i >= 0; --i)
	{
		FDLAlliance& A = Alliances[i];
		A.PartyIds.RemoveAll([this](const FGuid& Id) { return FindParty(Id) == nullptr; });
		if (A.PartyIds.Num() >= 2)
		{
			if (!A.PartyIds.Contains(A.LeaderPartyId)) A.LeaderPartyId = A.PartyIds[0];
			continue;
		}
		for (const FGuid& Id : A.PartyIds)
		{
			if (FDLParty* P = FindPartyMutableById(Id)) P->AllianceId.Invalidate();
		}
		Alliances.RemoveAt(i);
	}
	// Re-run the solo-party rule for parties that just lost their alliance.
	Parties.RemoveAll([](const FDLParty& P) { return P.Members.Num() <= 1 && !P.AllianceId.IsValid(); });
}

void UDLPartyComponent::RemoveFromParty(APlayerState* PS)
{
	if (FDLParty* P = FindPartyMutable(PS))
	{
		P->Members.Remove(PS);
		if (P->Leader == PS) P->Leader = P->Members.Num() > 0 ? P->Members[0] : nullptr;
	}
}

void UDLPartyComponent::RemovePartyFromAlliance(const FGuid& PartyId)
{
	for (FDLAlliance& A : Alliances)
	{
		A.PartyIds.Remove(PartyId);
	}
}

bool UDLPartyComponent::TakeInvite(APlayerState* To, APlayerState* From, bool bAlliance)
{
	const double Now = GetWorld()->GetTimeSeconds();
	PendingInvites.RemoveAll([Now](const FPendingInvite& I) { return I.ExpireTime < Now || !I.From.IsValid() || !I.To.IsValid(); });
	const int32 Index = PendingInvites.IndexOfByPredicate([&](const FPendingInvite& I)
	{
		return I.To.Get() == To && I.From.Get() == From && I.bAlliance == bAlliance;
	});
	if (Index == INDEX_NONE) return false;
	PendingInvites.RemoveAtSwap(Index);
	return true;
}

void UDLPartyComponent::NotifyInvite(APlayerState* To, APlayerState* From, bool bAlliance)
{
	APlayerController* PC = To ? To->GetPlayerController() : nullptr;
	if (UDLSocialComponent* Social = PC ? PC->FindComponentByClass<UDLSocialComponent>() : nullptr)
	{
		Social->Client_ReceiveGroupInvite(From, bAlliance, UDLOnlineSettings::Get()->InviteTimeoutSeconds);
	}
}

void UDLPartyComponent::NotifyInfo(APlayerState* To, const FString& Message)
{
	APlayerController* PC = To ? To->GetPlayerController() : nullptr;
	if (UDLSocialComponent* Social = PC ? PC->FindComponentByClass<UDLSocialComponent>() : nullptr)
	{
		Social->Client_GroupMessage(Message);
	}
}

void UDLPartyComponent::HandleLogout(AGameModeBase* GM, AController* Exiting)
{
	if (APlayerState* PS = Exiting ? Exiting->GetPlayerState<APlayerState>() : nullptr)
	{
		SoloDiscordJoinOpen.Remove(TWeakObjectPtr<APlayerState>(PS));
		SoloJoinSecrets.Remove(TWeakObjectPtr<APlayerState>(PS));
		LeaveParty(PS);
	}
}

void UDLPartyComponent::SetSoloDiscordJoinOpen(APlayerState* PS, bool bOpen)
{
	if (!PS) return;
	if (bOpen) SoloDiscordJoinOpen.Add(TWeakObjectPtr<APlayerState>(PS));
	else SoloDiscordJoinOpen.Remove(TWeakObjectPtr<APlayerState>(PS));
}

FString UDLPartyComponent::GetDiscordJoinKey(APlayerState* PS)
{
	if (!PS) return FString();
	if (const FDLParty* P = FindPartyOf(PS))
	{
		if (P->AllianceId.IsValid()) return FString(); // alliance parties are never joinable from Discord
		FGuid& Secret = PartyJoinSecrets.FindOrAdd(P->PartyId);
		if (!Secret.IsValid()) Secret = FGuid::NewGuid();
		return TEXT("P:") + Secret.ToString(EGuidFormats::Digits);
	}
	FGuid& Secret = SoloJoinSecrets.FindOrAdd(TWeakObjectPtr<APlayerState>(PS));
	if (!Secret.IsValid()) Secret = FGuid::NewGuid();
	return TEXT("S:") + Secret.ToString(EGuidFormats::Digits);
}

const FDLParty* UDLPartyComponent::FindPartyByJoinSecret(const FGuid& Secret) const
{
	if (!Secret.IsValid()) return nullptr;
	for (const TPair<FGuid, FGuid>& It : PartyJoinSecrets)
	{
		if (It.Value == Secret) return FindParty(It.Key);
	}
	return nullptr;
}

APlayerState* UDLPartyComponent::FindSoloHostByJoinSecret(const FGuid& Secret) const
{
	if (!Secret.IsValid()) return nullptr;
	for (const TPair<TWeakObjectPtr<APlayerState>, FGuid>& It : SoloJoinSecrets)
	{
		if (It.Value == Secret) return It.Key.Get();
	}
	return nullptr;
}

// ======================================================================================
// Party
// ======================================================================================

EDLPartyResult UDLPartyComponent::InviteToParty(APlayerState* From, APlayerState* To)
{
	if (!From || !To) return EDLPartyResult::NotFound;
	if (From == To) return EDLPartyResult::Self;
	if (FindPartyOf(To)) return EDLPartyResult::TargetInParty;

	if (const FDLParty* P = FindPartyOf(From))
	{
		if (P->Leader != From) return EDLPartyResult::NotLeader;
		if (P->Members.Num() >= UDLOnlineSettings::Get()->MaxPartySize) return EDLPartyResult::PartyFull;
	}

	TakeInvite(To, From, false); // replace an older identical invite
	FPendingInvite& I = PendingInvites.AddDefaulted_GetRef();
	I.From = From;
	I.To = To;
	I.bAlliance = false;
	I.ExpireTime = GetWorld()->GetTimeSeconds() + UDLOnlineSettings::Get()->InviteTimeoutSeconds;
	NotifyInvite(To, From, false);
	return EDLPartyResult::Ok;
}

EDLPartyResult UDLPartyComponent::AcceptPartyInvite(APlayerState* Invitee, APlayerState* Inviter)
{
	if (!TakeInvite(Invitee, Inviter, false)) return EDLPartyResult::NoInvite;
	if (FindPartyOf(Invitee)) return EDLPartyResult::TargetInParty;

	FDLParty* P = FindPartyMutable(Inviter);
	// The inviter joined someone else's party or was demoted since: that leader never invited this player.
	if (P && P->Leader != Inviter) return EDLPartyResult::NotLeader;
	if (!P) P = &CreateParty(Inviter);
	if (P->Members.Num() >= UDLOnlineSettings::Get()->MaxPartySize) return EDLPartyResult::PartyFull;

	P->Members.Add(Invitee);
	for (APlayerState* M : P->Members) NotifyInfo(M, FString::Printf(TEXT("%s joined the party."), *Invitee->GetPlayerName()));
	Changed();
	return EDLPartyResult::Ok;
}

void UDLPartyComponent::DeclineInvite(APlayerState* Invitee, APlayerState* Inviter)
{
	if (TakeInvite(Invitee, Inviter, false) || TakeInvite(Invitee, Inviter, true))
	{
		NotifyInfo(Inviter, FString::Printf(TEXT("%s declined."), *Invitee->GetPlayerName()));
	}
}

EDLPartyResult UDLPartyComponent::JoinByDiscordSecret(APlayerState* Joiner, const FGuid& PartyId)
{
	FDLParty* P = FindPartyMutableById(PartyId);
	if (!P || !Joiner) return EDLPartyResult::NotFound;
	if (P->Members.Contains(Joiner)) return EDLPartyResult::Ok;
	if (FindPartyOf(Joiner)) return EDLPartyResult::TargetInParty;
	if (!P->bAllowDiscordJoin) return EDLPartyResult::DiscordJoinClosed;
	if (P->AllianceId.IsValid()) return EDLPartyResult::DiscordJoinClosed; // clients never publish a secret for alliance parties
	if (P->Members.Num() >= UDLOnlineSettings::Get()->MaxPartySize) return EDLPartyResult::PartyFull;

	P->Members.Add(Joiner);
	for (APlayerState* M : P->Members) NotifyInfo(M, FString::Printf(TEXT("%s joined the party via Discord."), *Joiner->GetPlayerName()));
	Changed();
	return EDLPartyResult::Ok;
}

EDLPartyResult UDLPartyComponent::JoinByDiscordHost(APlayerState* Joiner, APlayerState* Host)
{
	if (!Joiner || !Host) return EDLPartyResult::NotFound;
	if (Joiner == Host) return EDLPartyResult::Self;
	if (const FDLParty* Existing = FindPartyOf(Host))
	{
		// Host formed a party meanwhile: treat it like a party join.
		return JoinByDiscordSecret(Joiner, Existing->PartyId);
	}
	if (FindPartyOf(Joiner)) return EDLPartyResult::TargetInParty;
	// Only a solo player whose client said "allow Discord join" can be joined this way.
	if (!SoloDiscordJoinOpen.Contains(TWeakObjectPtr<APlayerState>(Host))) return EDLPartyResult::DiscordJoinClosed;

	FDLParty& P = CreateParty(Host);
	P.bAllowDiscordJoin = true; // the host just consented; their client re-syncs the setting as leader
	P.Members.Add(Joiner);
	NotifyInfo(Host, FString::Printf(TEXT("%s joined you via Discord."), *Joiner->GetPlayerName()));
	NotifyInfo(Joiner, FString::Printf(TEXT("You joined %s's party."), *Host->GetPlayerName()));
	Changed();
	return EDLPartyResult::Ok;
}

void UDLPartyComponent::LeaveParty(APlayerState* PS)
{
	FDLParty* P = FindPartyMutable(PS);
	if (!P) return;
	const TArray<TObjectPtr<APlayerState>> Others = P->Members;
	RemoveFromParty(PS);
	for (APlayerState* M : Others)
	{
		if (M && M != PS) NotifyInfo(M, FString::Printf(TEXT("%s left the party."), *PS->GetPlayerName()));
	}
	Changed();
}

EDLPartyResult UDLPartyComponent::Kick(APlayerState* Leader, APlayerState* Target)
{
	FDLParty* P = FindPartyMutable(Leader);
	if (!P || P->Leader != Leader) return EDLPartyResult::NotLeader;
	if (!P->Members.Contains(Target) || Target == Leader) return EDLPartyResult::NotFound;
	RemoveFromParty(Target);
	NotifyInfo(Target, TEXT("You were removed from the party."));
	Changed();
	return EDLPartyResult::Ok;
}

EDLPartyResult UDLPartyComponent::Promote(APlayerState* Leader, APlayerState* Target)
{
	FDLParty* P = FindPartyMutable(Leader);
	if (!P || P->Leader != Leader) return EDLPartyResult::NotLeader;
	if (!P->Members.Contains(Target)) return EDLPartyResult::NotFound;
	P->Leader = Target;
	Changed();
	return EDLPartyResult::Ok;
}

EDLPartyResult UDLPartyComponent::SetAllowDiscordJoin(APlayerState* Leader, bool bAllow)
{
	FDLParty* P = FindPartyMutable(Leader);
	if (!P || P->Leader != Leader) return EDLPartyResult::NotLeader;
	P->bAllowDiscordJoin = bAllow;
	Changed();
	return EDLPartyResult::Ok;
}

// ======================================================================================
// Alliance (4 parties x 4 = 16)
// ======================================================================================

EDLPartyResult UDLPartyComponent::InviteToAlliance(APlayerState* FromLeader, APlayerState* TargetPartyMember)
{
	if (!FromLeader || !TargetPartyMember) return EDLPartyResult::NotFound;
	if (FromLeader == TargetPartyMember || AreInSameParty(FromLeader, TargetPartyMember)) return EDLPartyResult::Self;

	const FDLParty* Mine = FindPartyOf(FromLeader);
	if (Mine && Mine->Leader != FromLeader) return EDLPartyResult::NotLeader;
	if (Mine && Mine->AllianceId.IsValid())
	{
		const FDLAlliance* A = FindAlliance(Mine->AllianceId);
		if (A && A->LeaderPartyId != Mine->PartyId) return EDLPartyResult::NotLeader;
		if (A && A->PartyIds.Num() >= UDLOnlineSettings::Get()->MaxPartiesPerAlliance) return EDLPartyResult::AllianceFull;
	}

	// The invite goes to the other party's leader (or the player if solo).
	APlayerState* To = TargetPartyMember;
	if (const FDLParty* Theirs = FindPartyOf(TargetPartyMember))
	{
		if (Theirs->AllianceId.IsValid()) return EDLPartyResult::TargetInAlliance;
		To = Theirs->Leader;
	}

	TakeInvite(To, FromLeader, true);
	FPendingInvite& I = PendingInvites.AddDefaulted_GetRef();
	I.From = FromLeader;
	I.To = To;
	I.bAlliance = true;
	I.ExpireTime = GetWorld()->GetTimeSeconds() + UDLOnlineSettings::Get()->InviteTimeoutSeconds;
	NotifyInvite(To, FromLeader, true);
	return EDLPartyResult::Ok;
}

EDLPartyResult UDLPartyComponent::AcceptAllianceInvite(APlayerState* InviteeLeader, APlayerState* InviterLeader)
{
	if (!TakeInvite(InviteeLeader, InviterLeader, true)) return EDLPartyResult::NoInvite;

	// Both must still lead what the invite was about (checked before any party-of-one is created below).
	const FDLParty* TheirsC = FindPartyOf(InviteeLeader);
	if (TheirsC && TheirsC->Leader != InviteeLeader) return EDLPartyResult::NotLeader;
	if (TheirsC && TheirsC->AllianceId.IsValid()) return EDLPartyResult::TargetInAlliance;
	const FDLParty* MineC = FindPartyOf(InviterLeader);
	if (MineC && MineC->Leader != InviterLeader) return EDLPartyResult::NotLeader;
	if (TheirsC && MineC && TheirsC->PartyId == MineC->PartyId) return EDLPartyResult::Self;
	if (MineC && MineC->AllianceId.IsValid())
	{
		const FDLAlliance* AC = FindAlliance(MineC->AllianceId);
		if (AC && AC->LeaderPartyId != MineC->PartyId) return EDLPartyResult::NotLeader;
	}

	// Solo players become a party of one inside the alliance.
	FDLParty* Theirs = FindPartyMutable(InviteeLeader);
	if (!Theirs) Theirs = &CreateParty(InviteeLeader);
	const FGuid TheirsId = Theirs->PartyId;
	if (Theirs->AllianceId.IsValid()) return EDLPartyResult::TargetInAlliance;

	FDLParty* Mine = FindPartyMutable(InviterLeader);
	if (!Mine) Mine = &CreateParty(InviterLeader); // may reallocate: re-find Theirs below
	const FGuid MineId = Mine->PartyId;

	FDLAlliance* A = FindAllianceMutable(Mine->AllianceId);
	if (!A)
	{
		A = &Alliances.AddDefaulted_GetRef();
		A->AllianceId = FGuid::NewGuid();
		A->LeaderPartyId = MineId;
		A->PartyIds.Add(MineId);
		Mine->AllianceId = A->AllianceId;
	}
	if (A->PartyIds.Num() >= UDLOnlineSettings::Get()->MaxPartiesPerAlliance)
	{
		Changed(); // drops any party-of-one created above
		return EDLPartyResult::AllianceFull;
	}

	A->PartyIds.Add(TheirsId);
	if (FDLParty* T = FindPartyMutableById(TheirsId)) T->AllianceId = A->AllianceId;

	for (APlayerState* M : GetGroupMembers(InviterLeader, true))
	{
		NotifyInfo(M, FString::Printf(TEXT("%s's party joined the alliance."), *InviteeLeader->GetPlayerName()));
	}
	Changed();
	return EDLPartyResult::Ok;
}

EDLPartyResult UDLPartyComponent::LeaveAlliance(APlayerState* PartyLeader)
{
	FDLParty* P = FindPartyMutable(PartyLeader);
	if (!P || P->Leader != PartyLeader) return EDLPartyResult::NotLeader;
	if (!P->AllianceId.IsValid()) return EDLPartyResult::NotFound;
	RemovePartyFromAlliance(P->PartyId);
	P->AllianceId.Invalidate();
	Changed();
	return EDLPartyResult::Ok;
}
