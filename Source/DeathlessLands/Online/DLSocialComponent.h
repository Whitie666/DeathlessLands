// DeathlessLands - per-player social RPCs (party + alliance part). Add to your PlayerController class.
// The UI spec (ui-mockups.md 7b) puts Server_RequestDuel / Server_RequestTrade / Server_RequestInspect on this same
// component; if you already have a UDLSocialComponent, merge these functions into it instead of adding a second class.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Online/DLPartyComponent.h"
#include "DLSocialComponent.generated.h"

class APlayerState;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FDLOnGroupInvite, APlayerState*, From, bool, bAlliance, float, TimeoutSeconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnGroupMessage, const FString&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnGroupResult, EDLPartyResult, Result);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLSocialComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLSocialComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	// ---- Called by the context menu / party frames / request toasts (owning client) ----
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Party") void Server_InviteToParty(APlayerState* Target);
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Party") void Server_InviteToAlliance(APlayerState* Target);
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Party") void Server_RespondToInvite(APlayerState* From, bool bAlliance, bool bAccept);
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Party") void Server_LeaveParty();
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Party") void Server_KickFromParty(APlayerState* Target);
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Party") void Server_PromoteToLeader(APlayerState* Target);
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Party") void Server_LeaveAlliance();
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Party") void Server_SetAllowDiscordJoin(bool bAllow);
	// JoinKey from the Discord secret: "P:<party join secret>" or "S:<solo host join secret>" (server-made, see
	// UDLPartyComponent::GetDiscordJoinKey; sent to this client with Client_DiscordJoinKey).
	UFUNCTION(Server, Reliable) void Server_JoinPartyFromDiscord(const FString& JoinKey);
	// Owning client -> server, automatic and silent: the local "allow Discord join" setting for the player's solo
	// profile and, when leader, for the party. Sent by PushPartyToDiscord when party / leadership / setting change.
	UFUNCTION(Server, Reliable) void Server_SyncDiscordJoin(bool bAllow);

	// ---- Server -> owning client ----
	UFUNCTION(Client, Reliable) void Client_ReceiveGroupInvite(APlayerState* From, bool bAlliance, float TimeoutSeconds);
	UFUNCTION(Client, Reliable) void Client_GroupMessage(const FString& Message);
	UFUNCTION(Client, Reliable) void Client_GroupResult(EDLPartyResult Result);
	// Reply to Server_SyncDiscordJoin: the join key to publish while in PartyId (invalid = solo). Owner only.
	UFUNCTION(Client, Reliable) void Client_DiscordJoinKey(const FGuid& PartyId, const FString& JoinKey);

	// Bind WBP_RequestToast / chat / error text to these.
	UPROPERTY(BlueprintAssignable, Category = "Party") FDLOnGroupInvite OnGroupInvite;
	UPROPERTY(BlueprintAssignable, Category = "Party") FDLOnGroupMessage OnGroupMessage;
	UPROPERTY(BlueprintAssignable, Category = "Party") FDLOnGroupResult OnGroupResult;

	static FString ResultToText(EDLPartyResult Result);

private:
	APlayerState* GetMyPlayerState() const;
	UDLPartyComponent* GetParties() const;
	void Reply(EDLPartyResult Result);
	void PollPendingDiscordJoin();
	void PushPartyToDiscord();
	bool IsInteractionAllowed(APlayerState* Target) const;

	FTimerHandle DiscordJoinPoll;
	TWeakObjectPtr<UDLPartyComponent> BoundParties;
	UFUNCTION() void HandlePartiesChanged();
	double LastRequestTime = 0.0;
	FString LastDiscordJoinSyncKey; // client: last state sent with Server_SyncDiscordJoin
	FGuid DiscordJoinKeyParty;      // client: the party DiscordJoinKey belongs to (invalid = solo)
	FString DiscordJoinKey;         // client: server-made join secret, empty until the server answered
};
