#include "Online/DLEOSSubsystem.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#include "OnlineSessionSettings.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Interfaces/OnlinePresenceInterface.h"
#include "Online/OnlineSessionNames.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "TimerManager.h"
#include "Misc/NetworkVersion.h"
#include "Game/DLPlayerController.h"
#include "CharacterCreator/DLCreatorSave.h"

#if __has_include("OnlineSubsystemEOSTypesPublic.h")
#include "OnlineSubsystemEOSTypesPublic.h" // OSSEOS_BUCKET_ID_ATTRIBUTE_KEY
#endif

DEFINE_LOG_CATEGORY_STATIC(LogDLOnline, Log, All);

// Custom session attributes (advertised via the online service so clients can filter / read them).
static const FName DL_ATTR_KEY(TEXT("DL_KEY"));   // = UDLOnlineSettings::ServerKey
static const FName DL_ATTR_ADDR(TEXT("DL_ADDR")); // public "host:port" clients connect to
static const FName DL_ATTR_VER(TEXT("DL_VER"));   // network version, clients skip servers with another build

static FString GetNetVersionString()
{
	return FString::FromInt(FNetworkVersion::GetLocalNetworkVersion());
}

// ======================================================================================
// Lifetime
// ======================================================================================

void UDLEOSSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (IsRunningDedicatedServer())
	{
		return; // StartServerSession is called by the GameMode once the world is up.
	}

	OnJoinFinished.AddUniqueDynamic(this, &ThisClass::HandleOwnJoinFinished);

	// Started from the launcher with -DLLogin=portal|auto: always sign in, even if the player turned auto login off.
	FString LauncherLogin;
	const bool bLauncherLogin = FParse::Value(FCommandLine::Get(), TEXT("DLLogin="), LauncherLogin) && !LauncherLogin.IsEmpty();
	if (bLauncherLogin || UDLOnlineUserSettings::Get()->bAutoLoginEpic)
	{
		// Defer one tick so the OSS and the local player exist.
		GetGameInstance()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]() { Login(UDLOnlineSettings::Get()->DefaultLoginMethod); }));
	}
}

void UDLEOSSubsystem::Deinitialize()
{
	if (IsRunningDedicatedServer())
	{
		EndServerSession();
	}
	else
	{
		LeaveServer();
	}
	Super::Deinitialize();
}

IOnlineSubsystem* UDLEOSSubsystem::GetOSS() const
{
	return Online::GetSubsystem(GetGameInstance()->GetWorld());
}

IOnlineSessionPtr UDLEOSSubsystem::GetSessions() const
{
	IOnlineSubsystem* OSS = GetOSS();
	return OSS ? OSS->GetSessionInterface() : nullptr;
}

TSharedPtr<const FUniqueNetId> UDLEOSSubsystem::GetLocalUserId() const
{
	IOnlineSubsystem* OSS = GetOSS();
	IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : nullptr;
	return Identity ? Identity->GetUniquePlayerId(0) : nullptr;
}

void UDLEOSSubsystem::SetState(EDLOnlineState NewState)
{
	if (OnlineState == NewState) return;
	OnlineState = NewState;
	OnStateChanged.Broadcast(NewState);
}

// ======================================================================================
// Login
// ======================================================================================

bool UDLEOSSubsystem::IsLoggedIn() const
{
	IOnlineSubsystem* OSS = GetOSS();
	IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : nullptr;
	return Identity && Identity->GetLoginStatus(0) == ELoginStatus::LoggedIn;
}

FString UDLEOSSubsystem::GetDisplayName() const
{
	IOnlineSubsystem* OSS = GetOSS();
	IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : nullptr;
	return Identity ? Identity->GetPlayerNickname(0) : FString();
}

FString UDLEOSSubsystem::GetPlayerIdString() const
{
	TSharedPtr<const FUniqueNetId> Id = GetLocalUserId();
	return Id.IsValid() ? Id->ToString() : FString();
}

void UDLEOSSubsystem::Login(EDLLoginMethod Method)
{
	if (IsRunningDedicatedServer() || OnlineState == EDLOnlineState::LoggingIn) return;
	if (IsLoggedIn())
	{
		SetState(EDLOnlineState::LoggedIn);
		OnLoginFinished.Broadcast(true, GetDisplayName());
		return;
	}

	IOnlineSubsystem* OSS = GetOSS();
	IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : nullptr;
	if (!Identity)
	{
		const FString Msg = TEXT("EOS is not available. Check the Online Subsystem EOS plugin and DefaultEngine.ini.");
		SetState(EDLOnlineState::Failed);
		OnLoginFinished.Broadcast(false, Msg);
		if (bJoinAfterLogin)
		{
			// Play Online started this login: the menu waits for OnJoinFinished.
			bJoinAfterLogin = false;
			OnJoinFinished.Broadcast(false, Msg);
		}
		return;
	}

	if (!LoginHandle.IsValid())
	{
		LoginHandle = Identity->AddOnLoginCompleteDelegate_Handle(0, FOnLoginCompleteDelegate::CreateUObject(this, &ThisClass::HandleLoginComplete));
	}
	SetState(EDLOnlineState::LoggingIn);

	// 1) Command line wins: -AUTH_TYPE=developer -AUTH_LOGIN=localhost:6300 -AUTH_PASSWORD=Whitie (or exchangecode from the launcher).
	FString CmdType;
	if (FParse::Value(FCommandLine::Get(), TEXT("AUTH_TYPE="), CmdType))
	{
		CurrentLoginMethod = EDLLoginMethod::AccountPortal; // what we fall back to if it fails
		const int32 Serial = ++LoginAttemptSerial;
		if (!Identity->AutoLogin(0))
		{
			FailLoginAttempt(Serial, TEXT("Epic login could not start"));
		}
		return;
	}
	// 2) Quick developer switch: -DLDevAuth=<credential name in the Dev Auth Tool>
	FString DevName;
	if (FParse::Value(FCommandLine::Get(), TEXT("DLDevAuth="), DevName))
	{
		Method = EDLLoginMethod::Developer;
	}

	// 3) Launcher: -DLLogin=portal (player pressed "Sign in" / "Switch" in the launcher) or -DLLogin=auto.
	FString LauncherLogin;
	if (FParse::Value(FCommandLine::Get(), TEXT("DLLogin="), LauncherLogin) && DevName.IsEmpty())
	{
		if (LauncherLogin.Equals(TEXT("portal"), ESearchCase::IgnoreCase)) Method = EDLLoginMethod::AccountPortal;
		else if (LauncherLogin.Equals(TEXT("auto"), ESearchCase::IgnoreCase)) Method = EDLLoginMethod::Auto;
	}

	const UDLOnlineSettings* S = UDLOnlineSettings::Get();
	CurrentLoginMethod = Method;
	switch (Method)
	{
	case EDLLoginMethod::Developer:
		LoginWith(TEXT("Developer"), S->DevAuthHost, DevName.IsEmpty() ? S->DevAuthCredentialName : DevName);
		break;
	case EDLLoginMethod::AccountPortal:
		LoginWith(TEXT("AccountPortal"), FString(), FString());
		break;
	case EDLLoginMethod::ExchangeCode:
	{
		FString Code;
		FParse::Value(FCommandLine::Get(), TEXT("AUTH_PASSWORD="), Code);
		LoginWith(TEXT("ExchangeCode"), FString(), Code);
		break;
	}
	case EDLLoginMethod::Auto:
	default:
		// Silent login with the refresh token EOS saved last time. On failure we fall back to AccountPortal.
		LoginWith(TEXT("PersistentAuth"), FString(), FString());
		break;
	}
}

void UDLEOSSubsystem::LoginWith(const FString& Type, const FString& Id, const FString& Token)
{
	IOnlineSubsystem* OSS = GetOSS();
	IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : nullptr;
	const int32 Serial = ++LoginAttemptSerial;
	if (!Identity)
	{
		FailLoginAttempt(Serial, TEXT("EOS is not available. Check the Online Subsystem EOS plugin and DefaultEngine.ini."));
		return;
	}
	FOnlineAccountCredentials Creds(Type, Id, Token);
	UE_LOG(LogDLOnline, Log, TEXT("EOS login: %s"), *Type);
	if (!Identity->Login(0, Creds))
	{
		FailLoginAttempt(Serial, FString::Printf(TEXT("Epic login (%s) could not start"), *Type));
	}
}

void UDLEOSSubsystem::FailLoginAttempt(int32 Serial, const FString& Error)
{
	// The OSS may have fired the login delegate already (synchronously) before returning false: report once.
	if (LastHandledLoginSerial >= Serial) return;
	LastHandledLoginSerial = Serial;
	HandleLoginResult(false, Error);
}

void UDLEOSSubsystem::HandleLoginComplete(int32 LocalUserNum, bool bOk, const FUniqueNetId& UserId, const FString& Error)
{
	LastHandledLoginSerial = LoginAttemptSerial;
	HandleLoginResult(bOk, Error);
}

void UDLEOSSubsystem::HandleLoginResult(bool bOk, const FString& Error)
{
	if (!bOk && CurrentLoginMethod == EDLLoginMethod::Auto)
	{
		// No saved token yet (first launch) or it expired: show the Epic sign-in.
		UE_LOG(LogDLOnline, Log, TEXT("Persistent login failed (%s), opening Epic sign-in"), *Error);
		CurrentLoginMethod = EDLLoginMethod::AccountPortal;
		LoginWith(TEXT("AccountPortal"), FString(), FString());
		return;
	}

	if (!bOk)
	{
		UE_LOG(LogDLOnline, Warning, TEXT("EOS login failed: %s"), *Error);
		const bool bWasJoin = bJoinAfterLogin;
		bJoinAfterLogin = false;
		SetState(EDLOnlineState::Failed);
		OnLoginFinished.Broadcast(false, Error);
		if (bWasJoin)
		{
			// Play Online started this login: the menu waits for OnJoinFinished.
			OnJoinFinished.Broadcast(false, Error.IsEmpty() ? FString(TEXT("Epic login failed")) : Error);
		}
		return;
	}

	UE_LOG(LogDLOnline, Log, TEXT("EOS login OK: %s"), *GetDisplayName());
	SetState(EDLOnlineState::LoggedIn);
	// Launcher hook: the launcher shows who is signed in (name only, no ids or tokens).
	if (GConfig && !GGameUserSettingsIni.IsEmpty())
	{
		GConfig->SetString(TEXT("DeathlessLands.Account"), TEXT("EpicName"), *GetDisplayName(), GGameUserSettingsIni);
		GConfig->SetString(TEXT("DeathlessLands.Account"), TEXT("LastLoginUtc"), *FDateTime::UtcNow().ToIso8601(), GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
	OnLoginFinished.Broadcast(true, GetDisplayName());
	if (!LastPresenceText.IsEmpty())
	{
		const FString Text = LastPresenceText;
		LastPresenceText.Reset();
		SetRichPresenceText(Text);
	}

	if (bJoinAfterLogin)
	{
		bJoinAfterLogin = false;
		FindAndJoinOwnerServer();
	}
}

void UDLEOSSubsystem::Logout()
{
	LeaveServer();
	IOnlineSubsystem* OSS = GetOSS();
	if (IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : nullptr)
	{
		Identity->Logout(0);
	}
	SetState(EDLOnlineState::Offline);
}

// ======================================================================================
// Find + join the owner's server
// ======================================================================================

void UDLEOSSubsystem::FindAndJoinOwnerServer()
{
	if (OnlineState == EDLOnlineState::Searching || OnlineState == EDLOnlineState::Joining) return;
	if (!IsLoggedIn())
	{
		bJoinAfterLogin = true;
		Login(EDLLoginMethod::Auto);
		return;
	}

	IOnlineSessionPtr Sessions = GetSessions();
	TSharedPtr<const FUniqueNetId> UserId = GetLocalUserId();
	if (!Sessions || !UserId)
	{
		OnJoinFinished.Broadcast(false, TEXT("Online sessions not available"));
		return;
	}

	Search = MakeShared<FOnlineSessionSearch>();
	Search->bIsLanQuery = false;
	Search->MaxSearchResults = 20;
	Search->QuerySettings.Set(DL_ATTR_KEY, UDLOnlineSettings::Get()->ServerKey, EOnlineComparisonOp::Equals);
#ifdef OSSEOS_BUCKET_ID_ATTRIBUTE_KEY
	Search->QuerySettings.Set(OSSEOS_BUCKET_ID_ATTRIBUTE_KEY, UDLOnlineSettings::Get()->BucketId, EOnlineComparisonOp::Equals);
#endif

	Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);
	FindHandle = Sessions->AddOnFindSessionsCompleteDelegate_Handle(FOnFindSessionsCompleteDelegate::CreateUObject(this, &ThisClass::HandleFindComplete));
	SetState(EDLOnlineState::Searching);
	if (!Sessions->FindSessions(*UserId, Search.ToSharedRef()))
	{
		HandleFindComplete(false);
	}
}

void UDLEOSSubsystem::HandleFindComplete(bool bOk)
{
	IOnlineSessionPtr Sessions = GetSessions();
	if (Sessions) Sessions->ClearOnFindSessionsCompleteDelegate_Handle(FindHandle);

	const FOnlineSessionSearchResult* Best = nullptr;
	if (bOk && Search.IsValid())
	{
		const FString MyVersion = GetNetVersionString();
		for (const FOnlineSessionSearchResult& R : Search->SearchResults)
		{
			FString Ver;
			R.Session.SessionSettings.Get(DL_ATTR_VER, Ver);
			if (!Ver.IsEmpty() && Ver != MyVersion) continue; // other build
			if (R.Session.NumOpenPublicConnections <= 0) continue;
			Best = &R;
			break;
		}
	}

	if (!Best)
	{
		SetState(EDLOnlineState::LoggedIn);
		OnJoinFinished.Broadcast(false, TEXT("The Deathless Lands server is offline. Try again when Whitie's server is up."));
		return;
	}

	const int32 BestIndex = static_cast<int32>(Best - Search->SearchResults.GetData());
	SetState(EDLOnlineState::Joining);
	// A stale session from a previous visit blocks JoinSession: destroy it first (async) and join when it is gone.
	if (Sessions->GetNamedSession(NAME_GameSession))
	{
		PendingJoinIndex = BestIndex;
		const bool bStarted = Sessions->DestroySession(NAME_GameSession,
			FOnDestroySessionCompleteDelegate::CreateUObject(this, &ThisClass::HandleStaleSessionDestroyed));
		if (!bStarted && PendingJoinIndex != INDEX_NONE)
		{
			HandleStaleSessionDestroyed(NAME_GameSession, false);
		}
		return;
	}
	JoinFoundSession(BestIndex);
}

void UDLEOSSubsystem::HandleStaleSessionDestroyed(FName SessionName, bool bOk)
{
	const int32 Index = PendingJoinIndex;
	if (Index == INDEX_NONE) return; // already handled (callback and a false return both reported it)
	PendingJoinIndex = INDEX_NONE;
	IOnlineSessionPtr Sessions = GetSessions();
	if (!Sessions || Sessions->GetNamedSession(NAME_GameSession))
	{
		UE_LOG(LogDLOnline, Warning, TEXT("Could not leave the previous session before joining"));
		SetState(EDLOnlineState::LoggedIn);
		OnJoinFinished.Broadcast(false, TEXT("Could not leave the previous session. Try again."));
		return;
	}
	JoinFoundSession(Index);
}

void UDLEOSSubsystem::JoinFoundSession(int32 ResultIndex)
{
	IOnlineSessionPtr Sessions = GetSessions();
	TSharedPtr<const FUniqueNetId> UserId = GetLocalUserId();
	if (!Sessions || !UserId || !Search.IsValid() || !Search->SearchResults.IsValidIndex(ResultIndex))
	{
		SetState(EDLOnlineState::LoggedIn);
		OnJoinFinished.Broadcast(false, TEXT("Online sessions not available"));
		return;
	}
	Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);
	JoinHandle = Sessions->AddOnJoinSessionCompleteDelegate_Handle(FOnJoinSessionCompleteDelegate::CreateUObject(this, &ThisClass::HandleJoinComplete));
	SetState(EDLOnlineState::Joining);
	// HandleJoinComplete clears JoinHandle: if the OSS already reported (synchronously), don't report twice.
	if (!Sessions->JoinSession(*UserId, NAME_GameSession, Search->SearchResults[ResultIndex]) && JoinHandle.IsValid())
	{
		HandleJoinComplete(NAME_GameSession, EOnJoinSessionCompleteResult::UnknownError);
	}
}

void UDLEOSSubsystem::HandleJoinComplete(FName SessionName, EOnJoinSessionCompleteResult::Type Result)
{
	IOnlineSessionPtr Sessions = GetSessions();
	if (Sessions) Sessions->ClearOnJoinSessionCompleteDelegate_Handle(JoinHandle);

	if (Result != EOnJoinSessionCompleteResult::Success && Result != EOnJoinSessionCompleteResult::AlreadyInSession)
	{
		SetState(EDLOnlineState::LoggedIn);
		OnJoinFinished.Broadcast(false, FString::Printf(TEXT("Could not join the server (error %d)"), static_cast<int32>(Result)));
		return;
	}

	// Prefer the public address the server advertised; EOS' own host address is the server's LAN address.
	FString Url;
	if (FNamedOnlineSession* Named = Sessions->GetNamedSession(SessionName))
	{
		Named->SessionSettings.Get(DL_ATTR_ADDR, Url);
	}
	if (Url.IsEmpty() && !Sessions->GetResolvedConnectString(SessionName, Url))
	{
		SetState(EDLOnlineState::LoggedIn);
		OnJoinFinished.Broadcast(false, TEXT("Server address missing"));
		return;
	}
	TravelTo(Url);
}

void UDLEOSSubsystem::TravelTo(const FString& Url)
{
	UE_LOG(LogDLOnline, Log, TEXT("Travelling to server"));
	APlayerController* PC = GetGameInstance()->GetFirstLocalPlayerController();
	if (!PC)
	{
		OnJoinFinished.Broadcast(false, TEXT("No local player"));
		return;
	}
	SetState(EDLOnlineState::OnServer);
	OnJoinFinished.Broadcast(true, FString());
	// Go through the prototype's join path: it makes sure a hero exists (opens the creator otherwise and re-joins
	// afterwards) and adds the "?DLHero=" option the server reads in DLCreator::TakeChoiceForController.
	if (ADLPlayerController* DLPC = Cast<ADLPlayerController>(PC))
	{
		DLPC->JoinServer(Url);
	}
	else
	{
		PC->ClientTravel(Url + DLCreator::GetTravelOption(), TRAVEL_Absolute);
	}
}

void UDLEOSSubsystem::HandleOwnJoinFinished(bool bSuccess, const FString& Message)
{
	LastJoinMessage = bSuccess ? FString() : Message;
}

void UDLEOSSubsystem::LeaveServer()
{
	IOnlineSessionPtr Sessions = GetSessions();
	if (Sessions && Sessions->GetNamedSession(NAME_GameSession))
	{
		Sessions->DestroySession(NAME_GameSession);
	}
	if (OnlineState == EDLOnlineState::OnServer)
	{
		SetState(IsLoggedIn() ? EDLOnlineState::LoggedIn : EDLOnlineState::Offline);
	}
}

// ======================================================================================
// Discord join hand-over + presence
// ======================================================================================

void UDLEOSSubsystem::JoinPartyFromInvite(const FString& JoinKey)
{
	PendingJoinKey = JoinKey;
	bHasPendingParty = true;

	// Already on the server? UDLSocialComponent polls ConsumePendingPartyJoin every few seconds and sends the request.
	UWorld* World = GetGameInstance()->GetWorld();
	if (World && World->GetNetMode() == NM_Client)
	{
		return;
	}
	FindAndJoinOwnerServer();
}

bool UDLEOSSubsystem::ConsumePendingPartyJoin(FString& OutJoinKey)
{
	if (!bHasPendingParty) return false;
	bHasPendingParty = false;
	OutJoinKey = PendingJoinKey;
	return true;
}

void UDLEOSSubsystem::SetRichPresenceText(const FString& Text)
{
	if (Text == LastPresenceText) return;
	LastPresenceText = Text;

	IOnlineSubsystem* OSS = GetOSS();
	IOnlinePresencePtr Presence = OSS ? OSS->GetPresenceInterface() : nullptr;
	TSharedPtr<const FUniqueNetId> UserId = GetLocalUserId();
	if (!Presence || !UserId || !IsLoggedIn()) return; // re-sent after login

	FOnlineUserPresenceStatus Status;
	Status.State = EOnlinePresenceState::Online;
	Status.StatusStr = Text;
	Presence->SetPresence(*UserId, Status);
}

// ======================================================================================
// Dedicated server: advertise the world
// ======================================================================================

FString UDLEOSSubsystem::GetServerPublicAddress() const
{
	FString Host;
	if (!FParse::Value(FCommandLine::Get(), TEXT("DLPublicAddr="), Host))
	{
		Host = UDLOnlineSettings::Get()->PublicAddress;
	}
	if (Host.IsEmpty()) return FString();
	if (Host.Contains(TEXT(":"))) return Host; // already has a port

	int32 Port = UDLOnlineSettings::Get()->ServerPort;
	if (UWorld* World = GetGameInstance()->GetWorld())
	{
		Port = World->URL.Port;
	}
	return FString::Printf(TEXT("%s:%d"), *Host, Port);
}

void UDLEOSSubsystem::StartServerSession()
{
	if (!IsRunningDedicatedServer()) return;
	IOnlineSessionPtr Sessions = GetSessions();
	if (!Sessions)
	{
		UE_LOG(LogDLOnline, Warning, TEXT("No session interface: server will only be reachable by IP (Join Server.bat)"));
		return;
	}
	if (Sessions->GetNamedSession(NAME_GameSession)) return; // already advertised (seamless travel)

	const UDLOnlineSettings* S = UDLOnlineSettings::Get();
	FOnlineSessionSettings Settings;
	Settings.NumPublicConnections = S->MaxServerPlayers;
	Settings.NumPrivateConnections = 0;
	Settings.bIsDedicated = true;
	Settings.bIsLANMatch = false;
	Settings.bShouldAdvertise = true;
	Settings.bAllowJoinInProgress = true;
	Settings.bUsesPresence = false;          // dedicated servers have no presence
	Settings.bAllowJoinViaPresence = false;
	Settings.bUseLobbiesIfAvailable = false; // EOS lobbies need a player owner
	Settings.bUsesStats = false;
	Settings.Set(DL_ATTR_KEY, S->ServerKey, EOnlineDataAdvertisementType::ViaOnlineService);
	Settings.Set(DL_ATTR_VER, GetNetVersionString(), EOnlineDataAdvertisementType::ViaOnlineService);
	const FString Addr = GetServerPublicAddress();
	if (!Addr.IsEmpty())
	{
		Settings.Set(DL_ATTR_ADDR, Addr, EOnlineDataAdvertisementType::ViaOnlineService);
	}
#ifdef OSSEOS_BUCKET_ID_ATTRIBUTE_KEY
	Settings.Settings.Add(OSSEOS_BUCKET_ID_ATTRIBUTE_KEY, FOnlineSessionSetting(S->BucketId, EOnlineDataAdvertisementType::ViaOnlineService));
#endif

	Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);
	CreateHandle = Sessions->AddOnCreateSessionCompleteDelegate_Handle(FOnCreateSessionCompleteDelegate::CreateUObject(this, &ThisClass::HandleCreateComplete));
	UE_LOG(LogDLOnline, Log, TEXT("Advertising server session (max %d, addr %s)"), S->MaxServerPlayers, Addr.IsEmpty() ? TEXT("<EOS default>") : *Addr);
	if (!Sessions->CreateSession(0, NAME_GameSession, Settings))
	{
		HandleCreateComplete(NAME_GameSession, false);
	}
}

void UDLEOSSubsystem::HandleCreateComplete(FName SessionName, bool bOk)
{
	IOnlineSessionPtr Sessions = GetSessions();
	if (Sessions) Sessions->ClearOnCreateSessionCompleteDelegate_Handle(CreateHandle);

	if (bOk)
	{
		ServerCreateRetries = 0;
		Sessions->StartSession(SessionName);
		UE_LOG(LogDLOnline, Log, TEXT("Server session is live on EOS"));
		return;
	}

	// EOS can be briefly unreachable at boot; retry with back-off (30 s, 60 s, 120 s ... max 10 min).
	const float Delay = FMath::Min(30.f * FMath::Pow(2.f, static_cast<float>(ServerCreateRetries++)), 600.f);
	UE_LOG(LogDLOnline, Warning, TEXT("Creating the EOS server session failed, retrying in %.0f s"), Delay);
	FTimerHandle Retry;
	GetGameInstance()->GetTimerManager().SetTimer(Retry, FTimerDelegate::CreateUObject(this, &ThisClass::StartServerSession), Delay, false);
}

void UDLEOSSubsystem::EndServerSession()
{
	IOnlineSessionPtr Sessions = GetSessions();
	if (Sessions && Sessions->GetNamedSession(NAME_GameSession))
	{
		Sessions->DestroySession(NAME_GameSession);
	}
}
