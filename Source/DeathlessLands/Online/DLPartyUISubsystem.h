// DeathlessLands - party invite / accept / leave from gameplay, no UMG asset needed.
//
// Binds the local PlayerController's UDLSocialComponent (OnGroupInvite, OnGroupMessage) and shows a small Slate toast:
//   "<Name> invites you to their party   [F6] Join   [F7] Decline"   (30 s countdown, mouse buttons too)
// plus a short line for every party message ("The party is full (4/4).").
// Gameplay keys (Config=Game, [/Script/DeathlessLands.DLPartyUISubsystem]): F6 accept, F7 decline,
// F8 invite the targeted player (or the nearest other player within InviteRange_m).
// Chat: HandleChatCommand("/invite Name") etc. for a chat box; console: DL.Party.* (see DLPartyUISubsystem.cpp).
// Everything calls the existing server RPCs on UDLSocialComponent; the server stays authoritative.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "InputCoreTypes.h"
#include "Containers/Ticker.h"
#include "DLPartyUISubsystem.generated.h"

class APlayerState;
class APlayerController;
class UDLSocialComponent;
class SWidget;
class STextBlock;

UCLASS(Config = Game)
class DEATHLESSLANDS_API UDLPartyUISubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UDLPartyUISubsystem* GetFor(const APlayerController* PC);

	// ---- Callable from a context menu, party frames, chat or the Settings > Social tab (owning client) ----
	UFUNCTION(BlueprintCallable, Category = "Party") bool InviteToParty(APlayerState* Target);
	UFUNCTION(BlueprintCallable, Category = "Party") bool InviteToAlliance(APlayerState* Target);
	/** Name match (case-insensitive, then unique prefix) among the GameState's players. */
	UFUNCTION(BlueprintCallable, Category = "Party") bool InviteByName(const FString& PlayerName, bool bAlliance = false);
	/** F8: the hero's current target if it is a player, else the nearest other player within InviteRange_m. */
	UFUNCTION(BlueprintCallable, Category = "Party") bool InviteNearestOrTarget();
	UFUNCTION(BlueprintCallable, Category = "Party") bool AnswerPendingInvite(bool bAccept);
	UFUNCTION(BlueprintCallable, Category = "Party") bool LeaveParty();
	UFUNCTION(BlueprintCallable, Category = "Party") bool LeaveAlliance();
	UFUNCTION(BlueprintCallable, Category = "Party") bool KickByName(const FString& PlayerName);
	UFUNCTION(BlueprintCallable, Category = "Party") bool PromoteByName(const FString& PlayerName);
	/** Party leader setting, mirrors UDLOnlineUserSettings::bAllowDiscordJoin to the server. */
	UFUNCTION(BlueprintCallable, Category = "Party") bool SetAllowDiscordJoin(bool bAllow);

	UFUNCTION(BlueprintPure, Category = "Party") bool HasPendingInvite() const;
	UFUNCTION(BlueprintPure, Category = "Party") APlayerState* GetPendingInviteFrom() const { return PendingFrom.Get(); }

	/** /invite Name, /ainvite Name, /accept, /decline, /leave, /leavealliance, /kick Name, /promote Name.
	 *  Returns true when the line was a party command (the chat box should then not send it as a message). */
	UFUNCTION(BlueprintCallable, Category = "Party") bool HandleChatCommand(const FString& Line);

	/** Settings > Social "Apply": saves UDLOnlineUserSettings (GameUserSettings.ini) and pushes the new values to Discord
	 *  presence. The "allow Discord join" flag reaches the server by itself (UDLSocialComponent polls it). */
	UFUNCTION(BlueprintCallable, Category = "Party|Settings") void ApplySocialSettings();
	/** Settings > Social "Link Discord account" (no-op without the Discord SDK). */
	UFUNCTION(BlueprintCallable, Category = "Party|Settings") void LinkDiscordAccount();
	/** Show the "Link Discord account" row only when this is true. */
	UFUNCTION(BlueprintPure, Category = "Party|Settings") bool IsDiscordAvailable() const;

	/** Shows a one-line notice under the invite toast for NoticeSeconds. */
	UFUNCTION(BlueprintCallable, Category = "Party") void ShowNotice(const FString& Message);

	// Keys (free in the DeathlessLands key map). Override in DefaultGame.ini.
	UPROPERTY(Config) FKey AcceptInviteKey = EKeys::F6;   // R6: F2-F4 are party-member targeting in the settings pack, F5 the 4th weapon spell
	UPROPERTY(Config) FKey DeclineInviteKey = EKeys::F7;
	UPROPERTY(Config) FKey InviteNearestKey = EKeys::F8;
	UPROPERTY(Config) float InviteRange_m = 20.f;
	UPROPERTY(Config) float NoticeSeconds = 4.f;
	/** Off = no Slate toast (a WBP_RequestToast bound to OnGroupInvite takes over); keys, chat and console still work. */
	UPROPERTY(Config) bool bShowSlateToast = true;

private:
	bool Tick(float DeltaTime);
	void EnsureBound();
	UDLSocialComponent* GetSocial() const;
	APlayerController* GetPC() const;
	APlayerState* FindPlayerByName(const FString& PlayerName) const;
	void RefreshToast();
	void RemoveToast();

	UFUNCTION() void HandleGroupInvite(APlayerState* From, bool bAlliance, float TimeoutSeconds);
	UFUNCTION() void HandleGroupMessage(const FString& Message);

	FTSTicker::FDelegateHandle TickHandle;
	TWeakObjectPtr<UDLSocialComponent> BoundSocial;

	TWeakObjectPtr<APlayerState> PendingFrom;
	bool bPendingAlliance = false;
	double PendingExpireTime = 0.0;   // FPlatformTime::Seconds
	FString Notice;
	double NoticeExpireTime = 0.0;

	TSharedPtr<SWidget> ToastRoot;
	TSharedPtr<STextBlock> ToastTitle;
	TSharedPtr<STextBlock> ToastNotice;
	TSharedPtr<SWidget> ToastButtons;
	FString LastToastTitle;
	FString LastToastNotice;
};
