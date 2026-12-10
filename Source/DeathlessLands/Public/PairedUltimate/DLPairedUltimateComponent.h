// DeathlessLands - paired ultimate: trigger, consent and cooldowns. Lives on the PlayerState next to UDLSkillComponent.
//
// Flow (server-authoritative, nothing fires without the partner's yes):
//   1. Owner presses the slot 12 key (default 9 since R4, was F) with a full meter. UDLSkillComponent::InputPressed calls TryPairedUltimateInput() (patch).
//      If there is an eligible partner and no invite is open, the client sends Server_RequestPaired(PartnerPS).
//      No partner -> returns false and the normal ultimate casts as before.
//   2. Server validates (ValidatePair). Partner has me on Blocked -> silent "unavailable" (looks like a decline).
//      Partner auto-accepts me (list or group option) -> straight to 4. Otherwise Client_ShowInvite on the partner.
//      Inviter sees "Waiting for <name>..." and can press it again to cancel and cast the normal ultimate instead.
//   3. Partner: Accept (Y / D-pad up), Decline (N / D-pad down) or ignore (6 s = decline).
//   4. Server re-validates both heroes, then activates GA_PairedUltimate on the initiator's ASC (server only).
//      That ability spawns ADLPairedScene (replicated) which plays the animation, camera and burst on every machine.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PairedUltimate/DLPairedTypes.h"
#include "ActiveGameplayEffectHandle.h"
#include "DLPairedUltimateComponent.generated.h"

class UAbilitySystemComponent;
class UDLSkillComponent;
class ADLPairedScene;
class UUserWidget;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnPairedInvite, const FDLPairedInviteView&, Invite);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnPairedReply, APlayerState*, Partner, EDLPairedReply, Reply);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnPairedWaiting, APlayerState*, Partner);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnPairedCandidateChanged);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLPairedUltimateComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLPairedUltimateComponent();

	UFUNCTION(BlueprintPure, Category = "Paired") static UDLPairedUltimateComponent* FindFor(const AActor* Actor);
	/** "<UniqueNetId>|<HeroName>" - stable key for the block / auto-accept lists. */
	UFUNCTION(BlueprintPure, Category = "Paired") static FString HeroKey(const APlayerState* PS);

	// ================================================================== owning client
	/** Called from UDLSkillComponent::InputPressed(12). True = handled (invite sent or cancelled), don't cast. */
	bool TryPairedUltimateInput();
	/** Same, from a key whose own ability should cast when the paired request is refused (hero R = prototype slot). */
	bool TryPairedUltimateInputFrom(int32 SoloInputId);
	/** HUD: the eligible partner right now (F slot shows the paired icon + partner name). Client-side prediction. */
	UFUNCTION(BlueprintPure, Category = "Paired") APawn* GetCandidate() const { return Candidate.Get(); }
	UFUNCTION(BlueprintPure, Category = "Paired") bool IsWaitingForReply() const { return PendingOutgoing.IsValid(); }
	UFUNCTION(BlueprintPure, Category = "Paired") bool HasIncomingInvite() const { return Incoming.InviteId != 0; }
	UFUNCTION(BlueprintPure, Category = "Paired") const FDLPairedInviteView& GetIncomingInvite() const { return Incoming; }
	/** Remaining hero cooldown (replicated end time). */
	UFUNCTION(BlueprintPure, Category = "Paired") float GetCooldownRemaining() const;

	/** Owning client: a UMG invite prompt listens to OnInviteReceived (otherwise the canvas HUD draws its fallback prompt). */
	bool HasInvitePromptWidget() const { return OnInviteReceived.IsBound(); }
	/** Partner answers the prompt. bAlways = also add the inviter to AutoAccept; bBlock = add to Blocked (decline). */
	UFUNCTION(BlueprintCallable, Category = "Paired") void AnswerInvite(bool bAccept, bool bAlways = false, bool bBlock = false);

	/** Gameplay settings. Saved per player in GameUserSettings.ini [DeathlessLands.Paired]; sent on login. */
	UFUNCTION(BlueprintCallable, Category = "Paired") void SetPrefs(const FDLPairedPrefs& NewPrefs);
	UFUNCTION(BlueprintPure, Category = "Paired") const FDLPairedPrefs& GetPrefs() const { return Prefs; }
	UFUNCTION(BlueprintCallable, Category = "Paired") void Unblock(const FString& Key);
	/** Local-only cosmetic options (never sent). */
	UFUNCTION(BlueprintCallable, Category = "Paired") void SetLocalViewOptions(EDLPairedCameraMode Camera, EDLPairedSpectatorMode Spectator);
	UFUNCTION(BlueprintPure, Category = "Paired") EDLPairedCameraMode GetCameraMode() const { return CameraMode; }
	UFUNCTION(BlueprintPure, Category = "Paired") EDLPairedSpectatorMode GetSpectatorMode() const { return SpectatorMode; }

	// ================================================================== server
	/** Full eligibility check (both directions). OutWhy = short reason for logs / tests. */
	bool ValidatePair(const APlayerState* Partner, bool bCheckMeter, FString* OutWhy = nullptr) const;
	/** Scene ended (or aborted before the burst). Sets cooldowns, refunds meter on abort. */
	void NotifySceneFinished(APlayerState* Partner, bool bReachedBurst);
	/** The partner the server accepted for the ability that is starting (read by GA_PairedUltimate). */
	APlayerState* GetAcceptedPartner() const { return AcceptedPartner.Get(); }
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Paired") void SetHeroCooldown(float Seconds);
	/** Server, on the initiator: Heartbound link for Duration (extra DR on both + tether cue while within LinkRangeCm). */
	void StartHeartLink(APlayerState* Partner, float Duration);
	/** Permadeath: clear cooldowns and pair history (lists are per player, they stay). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Paired") void ResetForNewLife();

	// ================================================================== events (UI)
	UPROPERTY(BlueprintAssignable) FDLOnPairedInvite OnInviteReceived;     // partner: show WBP_PairedInvite
	UPROPERTY(BlueprintAssignable) FDLOnPairedInvite OnInviteClosed;       // partner: hide it (answered/expired/cancelled)
	UPROPERTY(BlueprintAssignable) FDLOnPairedWaiting OnWaitingForReply;   // inviter: "Waiting for <name>..."
	UPROPERTY(BlueprintAssignable) FDLOnPairedReply OnReply;               // inviter: accepted / not available
	UPROPERTY(BlueprintAssignable) FDLOnPairedCandidateChanged OnCandidateChanged; // HUD: F slot glow

	// ================================================================== RPCs
	UFUNCTION(Server, Reliable) void Server_RequestPaired(APlayerState* Partner);
	UFUNCTION(Server, Reliable) void Server_CancelRequest(bool bCastSoloInstead);
	UFUNCTION(Server, Reliable) void Server_AnswerInvite(int32 InviteId, bool bAccept, bool bAlways, bool bBlock);
	UFUNCTION(Server, Reliable) void Server_SetPrefs(const FDLPairedPrefs& NewPrefs);
	UFUNCTION(Client, Reliable) void Client_ShowInvite(const FDLPairedInviteView& Invite);
	UFUNCTION(Client, Reliable) void Client_CloseInvite(int32 InviteId);
	UFUNCTION(Client, Reliable) void Client_InviteSent(APlayerState* Partner);
	UFUNCTION(Client, Reliable) void Client_InviteResult(APlayerState* Partner, EDLPairedReply Reply);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;

private:
	struct FOutgoing
	{
		int32 InviteId = 0;
		TWeakObjectPtr<APlayerState> Partner;
		float Expires = 0.f;
		bool IsValid() const { return InviteId != 0; }
	};
	struct FPairHistory
	{
		float PairCooldownEnd = 0.f;
		float ReaskBlockedUntil = 0.f;
		int32 Refusals = 0;
		bool bMuted = false;
	};

	UAbilitySystemComponent* GetASC() const;
	UDLSkillComponent* GetSkills() const;
	APlayerState* GetPS() const;
	APawn* GetPawn() const;
	float ServerNow() const;

	APawn* FindCandidate() const;           // client + server, uses the same rules as ValidatePair
	void DLPairedLocalSetup();              // owning client: prefs + candidate timer (retries until the PC is known)
	static void DLPairedCollectIgnored(const UWorld* World, TArray<const AActor*>& Out); // heroes + attached gear
	int32 LocalSetupRetries = 0;
	int32 SoloFallbackInput = 12;           // UDLSkillComponent::UltimateInput, or the hero's R slot (TryPairedUltimateInputFrom)
	void CandidateTick();                   // owning client, 4 Hz
	void ExpireTick();                      // server, 4 Hz while an invite is open
	void ResolveInvite(EDLPairedReply Reply, bool bAlways, bool bBlock);
	void StartPaired(APlayerState* Partner);
	bool CastSoloUltimate();
	FPairHistory& History(const APlayerState* Partner);
	EDLTouchLevel AllowedTouch(const UDLPairedUltimateComponent* Partner) const;
	void SaveLocalPrefs() const;
	void LoadLocalPrefs();

	// server
	FOutgoing PendingOutgoing;              // also mirrored on the owning client (InviteSent)
	bool bAwaitingInviteAck = false;        // owning client: F sent a request, no Client_InviteSent yet
	TWeakObjectPtr<APlayerState> PendingIncomingFrom;
	int32 PendingIncomingId = 0;
	TWeakObjectPtr<APlayerState> AcceptedPartner;
	TMap<FString, FPairHistory> Pairs;      // key = partner HeroKey
	int32 NextInviteId = 1;

	UPROPERTY(Replicated) float HeroCooldownEnd = 0.f;  // server time
	UPROPERTY() FDLPairedPrefs Prefs;                  // server copy + owning client copy (not replicated to others)

	// owning client
	FDLPairedInviteView Incoming;
	void EnsureInviteWidget();              // creates UDLPairedSettings::InviteWidgetClass when nothing listens yet
	UPROPERTY(Transient) TObjectPtr<UUserWidget> InviteWidget;
	bool bInviteWidgetTried = false;        // load the class once (the WBP may not exist yet)
	TWeakObjectPtr<APawn> Candidate;
	EDLPairedCameraMode CameraMode = EDLPairedCameraMode::Cinematic;
	EDLPairedSpectatorMode SpectatorMode = EDLPairedSpectatorMode::Full;

	// Heartbound link (server, initiator side)
	void HeartLinkTick();
	void SetLinkActive(bool bOn);
	TWeakObjectPtr<APlayerState> LinkPartner;
	float LinkEnd = 0.f;
	bool bLinkActive = false;
	TMap<TWeakObjectPtr<UAbilitySystemComponent>, FActiveGameplayEffectHandle> LinkHandles;
	FTimerHandle LinkTimer;

	FTimerHandle CandidateTimer;
	FTimerHandle ExpireTimer;
};
