// DeathlessLands - online settings (Discord + EOS).
// Project-wide values live in DefaultGame.ini (UDLOnlineSettings, editable in Project Settings > Game > Deathless Online).
// Per-player toggles live in GameUserSettings.ini (UDLOnlineUserSettings) and are shown in the in-game Settings menu.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLOnlineSettings.generated.h"

UENUM(BlueprintType)
enum class EDLLoginMethod : uint8
{
	// Silent login with the refresh token saved from the last AccountPortal login. Falls back to AccountPortal.
	Auto,
	// Epic overlay / browser sign-in. Normal path for players.
	AccountPortal,
	// Developer Authentication Tool (localhost:<port> + credential name). Use while developing.
	Developer,
	// Exchange code passed by the Epic Games Launcher (-AUTH_PASSWORD). Only if the game ships on EGS.
	ExchangeCode
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Deathless Online"))
class DEATHLESSLANDS_API UDLOnlineSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---------- Discord ----------
	// Application ID from discord.com/developers/applications (General Information). Stored as text because it is a 64-bit number.
	UPROPERTY(Config, EditAnywhere, Category = "Discord")
	FString DiscordApplicationId;

	UPROPERTY(Config, EditAnywhere, Category = "Discord")
	bool bDiscordEnabled = true;

	// Art asset key uploaded under Rich Presence > Art Assets, used when the zone has no own image. Keys are lowercase.
	UPROPERTY(Config, EditAnywhere, Category = "Discord")
	FString DefaultLargeImageKey = TEXT("logo");

	// Zone art keys actually uploaded to Discord (zone_<region id without R_, lowercase>). A zone not in this list
	// shows DefaultLargeImageKey instead of a broken image. Add a line here after uploading new zone art.
	UPROPERTY(Config, EditAnywhere, Category = "Discord")
	TArray<FString> DiscordZoneArtKeys;

	// Seconds between rich presence pushes. Discord rate-limits updates, 4-5 s is safe.
	UPROPERTY(Config, EditAnywhere, Category = "Discord", meta = (ClampMin = "2.0"))
	float DiscordMinUpdateInterval = 4.f;

	// ---------- EOS / server ----------
	// Every DeathlessLands server advertises this value. Clients search for it, so other games in the same sandbox are ignored.
	UPROPERTY(Config, EditAnywhere, Category = "EOS")
	FString ServerKey = TEXT("DeathlessLands");

	// EOS bucket (top-level session filter). Format "Game:Region:World".
	UPROPERTY(Config, EditAnywhere, Category = "EOS")
	FString BucketId = TEXT("DL:EU:Main");

	// Max players on the owner's world (alliance size).
	UPROPERTY(Config, EditAnywhere, Category = "EOS", meta = (ClampMin = "1", ClampMax = "64"))
	int32 MaxServerPlayers = 16;

	// Default game port of the dedicated server.
	UPROPERTY(Config, EditAnywhere, Category = "EOS")
	int32 ServerPort = 7777;

	// Address clients connect to (public IP or DNS name, e.g. a DuckDNS name). Overridden on the server's command line
	// with -DLPublicAddr=host. Empty = let EOS report the server's own address (only correct on the same LAN).
	UPROPERTY(Config, EditAnywhere, Category = "EOS")
	FString PublicAddress;

	UPROPERTY(Config, EditAnywhere, Category = "EOS")
	EDLLoginMethod DefaultLoginMethod = EDLLoginMethod::Auto;

	// Dev Auth Tool values used when DefaultLoginMethod = Developer (or -DLDevAuth=name on the command line).
	UPROPERTY(Config, EditAnywhere, Category = "EOS|Developer")
	FString DevAuthHost = TEXT("localhost:6300");

	UPROPERTY(Config, EditAnywhere, Category = "EOS|Developer")
	FString DevAuthCredentialName = TEXT("Whitie");

	// ---------- Parties ----------
	UPROPERTY(Config, EditAnywhere, Category = "Party")
	int32 MaxPartySize = 4;

	UPROPERTY(Config, EditAnywhere, Category = "Party")
	int32 MaxPartiesPerAlliance = 4; // 4 x 4 = 16

	UPROPERTY(Config, EditAnywhere, Category = "Party")
	float InviteTimeoutSeconds = 30.f;

	static const UDLOnlineSettings* Get() { return GetDefault<UDLOnlineSettings>(); }
};

// Per-player toggles saved to Saved/Config/<Platform>/GameUserSettings.ini. Bind these to the Settings > Social tab.
UCLASS(Config = GameUserSettings)
class DEATHLESSLANDS_API UDLOnlineUserSettings : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, BlueprintReadWrite, Category = "Social")
	bool bShowDiscordActivity = true;

	// Shows zone and level. Off = only "Playing DeathlessLands".
	UPROPERTY(Config, BlueprintReadWrite, Category = "Social")
	bool bShowDiscordDetails = true;

	// Party leader setting: Discord friends may press Join and drop into your party if there is room.
	UPROPERTY(Config, BlueprintReadWrite, Category = "Social")
	bool bAllowDiscordJoin = true;

	UPROPERTY(Config, BlueprintReadWrite, Category = "Social")
	bool bAutoLoginEpic = true;

	static UDLOnlineUserSettings* Get() { return GetMutableDefault<UDLOnlineUserSettings>(); }
	void Save() { SaveConfig(); }
};
