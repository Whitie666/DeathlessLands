// DeathlessLands - Discord Social SDK calls. Written against the Unreal plugin as documented for SDK 1.11 (Nov 2026).
// The Unreal plugin wraps discordpp:: classes as UDiscord* objects with the same setter names. Calls marked
// "VERIFY" are named after the C++ SDK docs because the Unreal guide does not show them; if one fails to compile,
// open the plugin's generated header (search the plugin Source folder for "class UDiscordActivity") and fix the
// name here. Nothing else in the game touches the SDK.
#include "Online/DLDiscordBackend.h"
#include "Engine/LocalPlayer.h"
#include "Misc/ConfigCacheIni.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLDiscordSDK, Log, All);

#ifndef WITH_DISCORD_SDK
#define WITH_DISCORD_SDK 0
#endif

#if WITH_DISCORD_SDK
#include "DiscordLocalPlayerSubsystem.h"

static const TCHAR* GTokenSection = TEXT("DeathlessLands.Discord");

FDLDiscordBackend::FDLDiscordBackend(ULocalPlayer* InLocalPlayer, uint64 InAppId, FOnReady InOnReady, FOnJoin InOnJoin)
	: LocalPlayer(InLocalPlayer), AppId(InAppId), OnReady(MoveTemp(InOnReady)), OnJoin(MoveTemp(InOnJoin))
{
	Init();
}

FDLDiscordBackend::~FDLDiscordBackend()
{
	*bAlive = false;
}

void FDLDiscordBackend::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(DiscordSubsystem);
	Collector.AddReferencedObject(CodeVerifier);
	Collector.AddReferencedObject(PendingActivity);
}

static UDiscordClient* GetClient(UObject* Sub)
{
	UDiscordLocalPlayerSubsystem* D = Cast<UDiscordLocalPlayerSubsystem>(Sub);
	return D ? D->Client : nullptr;
}

void FDLDiscordBackend::Init()
{
	ULocalPlayer* LP = LocalPlayer.Get();
	UDiscordLocalPlayerSubsystem* D = LP ? ULocalPlayer::GetSubsystem<UDiscordLocalPlayerSubsystem>(LP) : nullptr;
	if (!D || !D->Client)
	{
		UE_LOG(LogDLDiscordSDK, Warning, TEXT("Discord plugin client not ready yet (subsystem %s)"), D ? TEXT("found, no Client") : TEXT("missing"));
		OnReady.ExecuteIfBound(false);
		return;
	}
	DiscordSubsystem = D;
	UDiscordClient* Client = D->Client;

	Client->AddLogCallback(FDiscordClientLogCallback::CreateLambda([](FString Message, EDiscordLoggingSeverity Severity)
	{
		UE_LOG(LogDLDiscordSDK, Log, TEXT("%s"), *Message);
	}), EDiscordLoggingSeverity::Warning);

	// Rich presence without login: only the application id is needed (Discord desktop app must be running).
	Client->SetApplicationId(AppId); // verified (DiscordPartnerSDK 1.11.24259): takes FDiscordUniqueID, built from uint64

	// So "Join" can cold-launch the game. In a packaged build this is the shipping exe; skipped in the editor.
	// Started from the launcher (-DLLauncher="...\\DeathlessLands Launcher.exe"): register the launcher instead, so a
	// Join from Discord first checks for updates, then starts the game (Discord holds the join for 180 s).
#if !WITH_EDITOR
	FString Exe = FString::Printf(TEXT("\"%s\""), *FPaths::ConvertRelativePathToFull(FPlatformProcess::ExecutablePath()));
	FString LauncherExe;
	if (FParse::Value(FCommandLine::Get(), TEXT("DLLauncher="), LauncherExe) && LauncherExe.EndsWith(TEXT(".exe")) && FPaths::FileExists(LauncherExe))
	{
		Exe = FString::Printf(TEXT("\"%s\" --discord"), *FPaths::ConvertRelativePathToFull(LauncherExe));
	}
	Client->RegisterLaunchCommand(AppId, Exe); // verified 1.11.24259: (FDiscordUniqueID, FString const&) -> bool
#endif

	// Fired when this player presses Join on a friend's profile or accepts an invite. Discord holds the join for
	// 180 s if the game had to be launched first, so this also fires right after a cold start.
	TWeakPtr<bool> Alive = bAlive.ToWeakPtr();
	Client->SetActivityJoinCallback(FDiscordClientActivityJoinCallback::CreateLambda([this, Alive](FString JoinSecret) // verified 1.11.24259: FDiscordClientActivityJoinCallback(FString)
	{
		if (Alive.IsValid() && *Alive.Pin()) OnJoin.ExecuteIfBound(JoinSecret);
	}));

	TryResumeSavedToken();
	OnReady.ExecuteIfBound(true);
}

void FDLDiscordBackend::Push(const FDLDiscordActivityData& Data)
{
	UDiscordClient* Client = GetClient(DiscordSubsystem);
	if (!Client) return;

	UDiscordActivity* Activity = NewObject<UDiscordActivity>();
	Activity->Init();
	Activity->SetType(EDiscordActivityTypes::Playing);
	if (!Data.Details.IsEmpty()) Activity->SetDetails(Data.Details);
	if (!Data.State.IsEmpty()) Activity->SetState(Data.State);

	// Verified against DiscordPartnerSDK 1.11.24259 (DiscordUnreal.h): UDiscordActivityTimestamps/Assets/Party/Secrets
	// with Init() + Set*(); timestamps take FDiscordUniqueID in milliseconds since the Unix epoch.
	UDiscordActivityTimestamps* Times = NewObject<UDiscordActivityTimestamps>();
	Times->Init();
	Times->SetStart(static_cast<uint64>(Data.StartUnix) * 1000ull); // ms since epoch, counts up
	Activity->SetTimestamps(Times);

	UDiscordActivityAssets* Assets = NewObject<UDiscordActivityAssets>();
	Assets->Init();
	Assets->SetLargeImage(Data.LargeImageKey);
	if (!Data.LargeImageText.IsEmpty()) Assets->SetLargeText(Data.LargeImageText);
	if (!Data.SmallImageKey.IsEmpty())
	{
		Assets->SetSmallImage(Data.SmallImageKey);
		Assets->SetSmallText(Data.SmallImageText);
	}
	Activity->SetAssets(Assets);

	if (!Data.PartyId.IsEmpty() && Data.PartyMax > 0)
	{
		UDiscordActivityParty* Party = NewObject<UDiscordActivityParty>();
		Party->Init();
		Party->SetId(Data.PartyId);
		Party->SetCurrentSize(Data.PartySize);
		Party->SetMaxSize(Data.PartyMax);
		Activity->SetParty(Party);

		// Join button needs all three: party, join secret and supported platforms.
		if (!Data.JoinSecret.IsEmpty())
		{
			UDiscordActivitySecrets* Secrets = NewObject<UDiscordActivitySecrets>();
			Secrets->Init();
			Secrets->SetJoin(Data.JoinSecret);
			Activity->SetSecrets(Secrets);
			Activity->SetSupportedPlatforms(EDiscordActivityGamePlatforms::Desktop);
		}
	}

	PendingActivity = Activity;
	TWeakPtr<bool> Alive = bAlive.ToWeakPtr();
	Client->UpdateRichPresence(Activity, FDiscordClientUpdateRichPresenceCallback::CreateLambda([this, Alive](UDiscordClientResult* Result)
	{
		if (!Alive.IsValid() || !*Alive.Pin()) return;
		PendingActivity = nullptr;
		if (Result && !Result->Successful())
		{
			UE_LOG(LogDLDiscordSDK, Warning, TEXT("UpdateRichPresence failed: %s"), *Result->Error());
			OnReady.ExecuteIfBound(false); // subsystem retries later
		}
		else if (Result)
		{
			UE_LOG(LogDLDiscordSDK, Log, TEXT("UpdateRichPresence OK"));
		}
	}));
}

void FDLDiscordBackend::Clear()
{
	if (UDiscordClient* Client = GetClient(DiscordSubsystem))
	{
		Client->ClearRichPresence(); // verified 1.11.24259
	}
}

// ---------------- optional account link ----------------

void FDLDiscordBackend::LinkAccount()
{
	UDiscordClient* Client = GetClient(DiscordSubsystem);
	if (!Client) return;

	UDiscordAuthorizationCodeVerifier* Verifier = Client->CreateAuthorizationCodeVerifier();
	CodeVerifier = Verifier;

	UDiscordAuthorizationArgs* Args = NewObject<UDiscordAuthorizationArgs>();
	Args->Init();
	Args->SetClientId(AppId);
	Args->SetScopes(UDiscordClient::GetDefaultPresenceScopes());
	Args->SetCodeChallenge(Verifier->Challenge());

	TWeakPtr<bool> Alive = bAlive.ToWeakPtr();
	Client->Authorize(Args, FDiscordClientAuthorizationCallback::CreateLambda([this, Alive](UDiscordClientResult* Result, FString Code, FString RedirectUri)
	{
		if (!Alive.IsValid() || !*Alive.Pin()) return;
		UDiscordClient* C = GetClient(DiscordSubsystem);
		UDiscordAuthorizationCodeVerifier* V = Cast<UDiscordAuthorizationCodeVerifier>(CodeVerifier);
		if (!C || !V || !Result || !Result->Successful())
		{
			UE_LOG(LogDLDiscordSDK, Warning, TEXT("Discord authorize failed: %s"), Result ? *Result->Error() : TEXT("no client"));
			return;
		}
		C->GetToken(AppId, Code, V->Verifier(), RedirectUri, FDiscordClientTokenExchangeCallback::CreateLambda(
			[this, Alive](UDiscordClientResult* R, FString AccessToken, FString RefreshToken, EDiscordAuthorizationTokenType TokenType, int32 ExpiresIn, FString Scope)
		{
			if (!Alive.IsValid() || !*Alive.Pin()) return;
			if (!R || !R->Successful())
			{
				UE_LOG(LogDLDiscordSDK, Warning, TEXT("Discord token exchange failed"));
				return;
			}
			// Stored only on this PC (Saved/Config/.../GameUserSettings.ini). Expires after ExpiresIn seconds; then the
			// player presses "Link Discord" again. Refresh-token support can be added later.
			GConfig->SetString(GTokenSection, TEXT("AccessToken"), *AccessToken, GGameUserSettingsIni);
			GConfig->SetInt(GTokenSection, TEXT("TokenType"), static_cast<int32>(TokenType), GGameUserSettingsIni);
			GConfig->SetInt(GTokenSection, TEXT("ExpiresUnix"), static_cast<int32>(FDateTime::UtcNow().ToUnixTimestamp() + ExpiresIn), GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
			ConnectWithToken(static_cast<int32>(TokenType), AccessToken);
		}));
	}));
}

void FDLDiscordBackend::TryResumeSavedToken()
{
	FString Token;
	int32 Type = 0, Expires = 0;
	if (!GConfig->GetString(GTokenSection, TEXT("AccessToken"), Token, GGameUserSettingsIni) || Token.IsEmpty()) return;
	GConfig->GetInt(GTokenSection, TEXT("TokenType"), Type, GGameUserSettingsIni);
	GConfig->GetInt(GTokenSection, TEXT("ExpiresUnix"), Expires, GGameUserSettingsIni);
	if (Expires <= FDateTime::UtcNow().ToUnixTimestamp() + 60)
	{
		GConfig->RemoveKey(GTokenSection, TEXT("AccessToken"), GGameUserSettingsIni);
		return;
	}
	ConnectWithToken(Type, Token);
}

void FDLDiscordBackend::ConnectWithToken(int32 TokenType, const FString& AccessToken)
{
	UDiscordClient* Client = GetClient(DiscordSubsystem);
	if (!Client) return;
	TWeakPtr<bool> Alive = bAlive.ToWeakPtr();
	Client->UpdateToken(static_cast<EDiscordAuthorizationTokenType>(TokenType), AccessToken,
		FDiscordClientUpdateTokenCallback::CreateLambda([this, Alive](UDiscordClientResult* Result)
	{
		if (!Alive.IsValid() || !*Alive.Pin()) return;
		if (UDiscordClient* C = GetClient(DiscordSubsystem))
		{
			C->Connect();
			bLinked = true;
		}
	}));
}

#else // WITH_DISCORD_SDK == 0  ->  everything is a no-op

FDLDiscordBackend::FDLDiscordBackend(ULocalPlayer* InLocalPlayer, uint64 InAppId, FOnReady InOnReady, FOnJoin InOnJoin)
	: LocalPlayer(InLocalPlayer), AppId(InAppId)
{
	UE_LOG(LogDLDiscordSDK, Log, TEXT("Built without the Discord Social SDK plugin, presence disabled"));
}
FDLDiscordBackend::~FDLDiscordBackend() { *bAlive = false; }
void FDLDiscordBackend::AddReferencedObjects(FReferenceCollector& Collector) {}
void FDLDiscordBackend::Init() {}
void FDLDiscordBackend::Push(const FDLDiscordActivityData& Data) {}
void FDLDiscordBackend::Clear() {}
void FDLDiscordBackend::LinkAccount() {}
void FDLDiscordBackend::TryResumeSavedToken() {}
void FDLDiscordBackend::ConnectWithToken(int32, const FString&) {}

#endif
