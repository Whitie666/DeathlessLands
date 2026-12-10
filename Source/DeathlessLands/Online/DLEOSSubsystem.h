// DeathlessLands - Epic Online Services through the Online Subsystem EOS plugin (OSS v1).
//
// Client: Epic login (silent with saved refresh token, else Epic overlay/browser), find the owner's dedicated server
//         by its EOS session, join it, mirror presence text to Epic friends, Discord join hand-over.
// Server: advertises the dedicated server as an EOS session so "Play Online" needs no IP typing.
//
// Parties of 4 and alliances of 16 are NOT EOS lobbies: everyone plays on the owner's one server, so they are
// server-authoritative gameplay data (UDLPartyComponent). EOS lobbies cannot be owned by a dedicated server anyway.
// The old "Join Server.bat" IP path keeps working as a fallback (open <ip>:7777).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "Online/DLOnlineSettings.h"
#include "DLEOSSubsystem.generated.h"

class FOnlineSessionSearch;
class IOnlineSubsystem;

UENUM(BlueprintType)
enum class EDLOnlineState : uint8
{
	Offline,
	LoggingIn,
	LoggedIn,
	Searching,
	Joining,
	OnServer,
	Failed
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnOnlineResult, bool, bSuccess, const FString&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnOnlineStateChanged, EDLOnlineState, NewState);

UCLASS()
class DEATHLESSLANDS_API UDLEOSSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ---------- Client ----------
	UFUNCTION(BlueprintCallable, Category = "Online") void Login(EDLLoginMethod Method = EDLLoginMethod::Auto);
	UFUNCTION(BlueprintCallable, Category = "Online") void Logout();
	UFUNCTION(BlueprintPure, Category = "Online") bool IsLoggedIn() const;
	UFUNCTION(BlueprintPure, Category = "Online") FString GetDisplayName() const;
	// Stable account id string (EOS "EpicAccountId|ProductUserId"). Use it as the save key for a player's heroes.
	UFUNCTION(BlueprintPure, Category = "Online") FString GetPlayerIdString() const;
	UFUNCTION(BlueprintPure, Category = "Online") EDLOnlineState GetOnlineState() const { return OnlineState; }
	// Last OnJoinFinished message (empty after a successful join). Read by the Slate main menu's status line.
	UFUNCTION(BlueprintPure, Category = "Online") FString GetLastJoinMessage() const { return LastJoinMessage; }

	// Main menu "Play Online": logs in if needed, finds the owner's server and travels there.
	UFUNCTION(BlueprintCallable, Category = "Online") void FindAndJoinOwnerServer();
	// Back to menu: leaves the EOS session (the caller does the map travel).
	UFUNCTION(BlueprintCallable, Category = "Online") void LeaveServer();

	// From Discord Join: remembers the party, gets the player onto the server, then UDLSocialComponent asks to join.
	void JoinPartyFromInvite(const FString& JoinKey);
	bool ConsumePendingPartyJoin(FString& OutJoinKey);

	// Text Epic friends see (mirrors the Discord line). Throttled by the caller.
	void SetRichPresenceText(const FString& Text);

	UPROPERTY(BlueprintAssignable, Category = "Online") FDLOnOnlineResult OnLoginFinished;
	UPROPERTY(BlueprintAssignable, Category = "Online") FDLOnOnlineResult OnJoinFinished;
	UPROPERTY(BlueprintAssignable, Category = "Online") FDLOnOnlineStateChanged OnStateChanged;

	// ---------- Dedicated server ----------
	// Call from your GameMode's BeginPlay (dedicated server only). Safe to call on clients: does nothing.
	UFUNCTION(BlueprintCallable, Category = "Online") void StartServerSession();
	void EndServerSession();

private:
	IOnlineSubsystem* GetOSS() const;
	IOnlineSessionPtr GetSessions() const;
	TSharedPtr<const FUniqueNetId> GetLocalUserId() const;
	void SetState(EDLOnlineState NewState);

	void LoginWith(const FString& Type, const FString& Id, const FString& Token);
	void HandleLoginComplete(int32 LocalUserNum, bool bOk, const FUniqueNetId& UserId, const FString& Error);
	void HandleLoginResult(bool bOk, const FString& Error);
	/** Login could not even start (no identity interface, Login/AutoLogin returned false without a callback). */
	void FailLoginAttempt(int32 Serial, const FString& Error);
	void HandleFindComplete(bool bOk);
	void HandleJoinComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result);
	/** JoinSession on Search->SearchResults[ResultIndex] (after a stale session from a previous visit is gone). */
	void JoinFoundSession(int32 ResultIndex);
	void HandleStaleSessionDestroyed(FName SessionName, bool bOk);
	void HandleCreateComplete(FName SessionName, bool bOk);
	void TravelTo(const FString& Url);
	UFUNCTION() void HandleOwnJoinFinished(bool bSuccess, const FString& Message);
	FString GetServerPublicAddress() const;

	EDLOnlineState OnlineState = EDLOnlineState::Offline;
	EDLLoginMethod CurrentLoginMethod = EDLLoginMethod::Auto;
	bool bJoinAfterLogin = false;
	bool bHasPendingParty = false;
	FString PendingJoinKey;
	FString LastPresenceText;
	FString LastJoinMessage;
	int32 ServerCreateRetries = 0;
	/** Each LoginWith / AutoLogin call; HandleLoginComplete records the latest one it saw (no second failure report). */
	int32 LoginAttemptSerial = 0;
	int32 LastHandledLoginSerial = 0;
	/** Search result to join once the stale NAME_GameSession is destroyed (INDEX_NONE: not waiting). */
	int32 PendingJoinIndex = INDEX_NONE;

	TSharedPtr<FOnlineSessionSearch> Search;
	FDelegateHandle LoginHandle, FindHandle, JoinHandle, CreateHandle;
};
