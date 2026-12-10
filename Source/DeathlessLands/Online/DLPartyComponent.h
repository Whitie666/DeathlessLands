// DeathlessLands - server-authoritative parties (max 4) and alliances (max 4 parties = 16 players).
// Add to your GameState class (CreateDefaultSubobject). Replicates to everyone, so nameplates, party frames,
// the DPS meter, Need/Greed loot and the group kill bonus can all ask "are these two allies?".
// Clients never call this directly: UDLSocialComponent (on the PlayerController) forwards their requests.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DLPartyComponent.generated.h"

class APlayerState;
class AController;
class AGameModeBase;

USTRUCT(BlueprintType)
struct FDLParty
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FGuid PartyId;
	UPROPERTY(BlueprintReadOnly) TArray<TObjectPtr<APlayerState>> Members; // [0] is not special, see Leader
	UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> Leader = nullptr;
	UPROPERTY(BlueprintReadOnly) FGuid AllianceId;                          // invalid = not in an alliance
	// Closed until the leader's client sends its "allow Discord join" setting (UDLSocialComponent::Server_SyncDiscordJoin).
	UPROPERTY(BlueprintReadOnly) bool bAllowDiscordJoin = false;
};

USTRUCT(BlueprintType)
struct FDLAlliance
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FGuid AllianceId;
	UPROPERTY(BlueprintReadOnly) TArray<FGuid> PartyIds;
	UPROPERTY(BlueprintReadOnly) FGuid LeaderPartyId;
};

UENUM(BlueprintType)
enum class EDLPartyResult : uint8
{
	Ok,
	PartyFull,
	AllianceFull,
	NotLeader,
	TargetInParty,
	TargetInAlliance,
	NoInvite,
	NotFound,
	DiscordJoinClosed,
	Self
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnPartiesChanged);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLPartyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLPartyComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	static UDLPartyComponent* Get(const UObject* WorldContext);

	// ---------- Queries (client + server) ----------
	UFUNCTION(BlueprintPure, Category = "Party") FDLParty GetPartyOf(const APlayerState* PS, bool& bFound) const;
	const FDLParty* FindPartyOf(const APlayerState* PS) const;
	const FDLParty* FindParty(const FGuid& PartyId) const;
	const FDLAlliance* FindAlliance(const FGuid& AllianceId) const;
	UFUNCTION(BlueprintPure, Category = "Party") bool AreInSameParty(const APlayerState* A, const APlayerState* B) const;
	// Same party or same alliance. Use for friendly fire, loot rolls, shared kill credit.
	UFUNCTION(BlueprintPure, Category = "Party") bool AreAllies(const APlayerState* A, const APlayerState* B) const;
	// Everyone in the player's party (or alliance if bWholeAlliance), including the player. Solo = just the player.
	UFUNCTION(BlueprintPure, Category = "Party") TArray<APlayerState*> GetGroupMembers(APlayerState* PS, bool bWholeAlliance) const;
	UFUNCTION(BlueprintPure, Category = "Party") bool IsPartyLeader(const APlayerState* PS) const;
	UFUNCTION(BlueprintPure, Category = "Party") int32 GetAllianceSize(const FGuid& AllianceId) const;

	UPROPERTY(BlueprintAssignable, Category = "Party") FDLOnPartiesChanged OnPartiesChanged;

	// ---------- Server only ----------
	EDLPartyResult InviteToParty(APlayerState* From, APlayerState* To);
	EDLPartyResult AcceptPartyInvite(APlayerState* Invitee, APlayerState* Inviter);
	void DeclineInvite(APlayerState* Invitee, APlayerState* Inviter);
	EDLPartyResult InviteToAlliance(APlayerState* FromLeader, APlayerState* TargetPartyMember);
	EDLPartyResult AcceptAllianceInvite(APlayerState* InviteeLeader, APlayerState* InviterLeader);
	EDLPartyResult JoinByDiscordSecret(APlayerState* Joiner, const FGuid& PartyId);
	// Joiner pressed Join on a solo player's Discord profile: forms a party with Host as leader.
	EDLPartyResult JoinByDiscordHost(APlayerState* Joiner, APlayerState* Host);
	void LeaveParty(APlayerState* PS);
	EDLPartyResult Kick(APlayerState* Leader, APlayerState* Target);
	EDLPartyResult Promote(APlayerState* Leader, APlayerState* Target);
	EDLPartyResult LeaveAlliance(APlayerState* PartyLeader);
	EDLPartyResult SetAllowDiscordJoin(APlayerState* Leader, bool bAllow);
	// A solo player's consent to be joined from their Discord profile ("S:" secret). Closed by default.
	void SetSoloDiscordJoinOpen(APlayerState* PS, bool bOpen);
	// The key PS may publish as its Discord join secret: "P:<party secret>" (party not in an alliance) or
	// "S:<player secret>" (solo). Secrets are server-only random ids, never the replicated PartyId / UniqueId,
	// so only people the member shows it to (Discord) can use it. Empty for alliance parties.
	FString GetDiscordJoinKey(APlayerState* PS);
	const FDLParty* FindPartyByJoinSecret(const FGuid& Secret) const;
	APlayerState* FindSoloHostByJoinSecret(const FGuid& Secret) const;

private:
	UFUNCTION() void OnRep_Parties();
	void HandleLogout(AGameModeBase* GM, AController* Exiting);
	void Changed();

	FDLParty* FindPartyMutable(const APlayerState* PS);
	FDLParty* FindPartyMutableById(const FGuid& Id);
	FDLAlliance* FindAllianceMutable(const FGuid& Id);
	FDLParty& CreateParty(APlayerState* Leader);
	void RemoveFromParty(APlayerState* PS);
	void RemovePartyFromAlliance(const FGuid& PartyId);
	void CleanupEmpty();
	void NotifyInvite(APlayerState* To, APlayerState* From, bool bAlliance);
	void NotifyInfo(APlayerState* To, const FString& Message);

	struct FPendingInvite
	{
		TWeakObjectPtr<APlayerState> From;
		TWeakObjectPtr<APlayerState> To;
		bool bAlliance = false;
		double ExpireTime = 0.0;
	};
	bool TakeInvite(APlayerState* To, APlayerState* From, bool bAlliance);

	UPROPERTY(ReplicatedUsing = OnRep_Parties) TArray<FDLParty> Parties;
	UPROPERTY(ReplicatedUsing = OnRep_Parties) TArray<FDLAlliance> Alliances;

	TArray<FPendingInvite> PendingInvites; // server only
	TSet<TWeakObjectPtr<APlayerState>> SoloDiscordJoinOpen; // server only: solo players who allow Discord joins
	TMap<FGuid, FGuid> PartyJoinSecrets;                      // server only: PartyId -> Discord join secret
	TMap<TWeakObjectPtr<APlayerState>, FGuid> SoloJoinSecrets; // server only: solo player -> Discord join secret
	FDelegateHandle LogoutHandle;
};
