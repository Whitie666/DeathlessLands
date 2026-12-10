// DeathlessLands - thin wrapper over the Discord Social SDK Unreal plugin.
// Plain C++ (no UCLASS) so Unreal Header Tool never sees SDK types, and the game compiles without the plugin
// (WITH_DISCORD_SDK=0, e.g. the dedicated Server target). DLDiscordBackend.cpp is the ONLY file that includes SDK headers.
#pragma once

#include "CoreMinimal.h"
#include "UObject/GCObject.h"

class ULocalPlayer;

struct FDLDiscordActivityData
{
	FString Details;
	FString State;
	int64 StartUnix = 0;
	FString LargeImageKey, LargeImageText;
	FString SmallImageKey, SmallImageText;
	FString PartyId;
	int32 PartySize = 0;
	int32 PartyMax = 0;
	FString JoinSecret; // empty = no Join button
};

class FDLDiscordBackend : public FGCObject
{
public:
	DECLARE_DELEGATE_OneParam(FOnReady, bool /*bReady*/);
	DECLARE_DELEGATE_OneParam(FOnJoin, const FString& /*JoinSecret*/);

	FDLDiscordBackend(ULocalPlayer* InLocalPlayer, uint64 InAppId, FOnReady InOnReady, FOnJoin InOnJoin);
	virtual ~FDLDiscordBackend() override;

	void Push(const FDLDiscordActivityData& Data);
	void Clear();

	// Optional account link (OAuth popup in the Discord client). Rich presence and the profile Join button work
	// without it while the Discord desktop app runs; linking adds Discord-side invites ("Invite to DeathlessLands").
	void LinkAccount();
	bool IsLinked() const { return bLinked; }

	// FGCObject
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FDLDiscordBackend"); }

private:
	void Init();
	void TryResumeSavedToken();
	void ConnectWithToken(int32 TokenType, const FString& AccessToken);

	TWeakObjectPtr<ULocalPlayer> LocalPlayer;
	uint64 AppId = 0;
	FOnReady OnReady;
	FOnJoin OnJoin;
	bool bLinked = false;
	int32 ConsecutiveFailures = 0;

	// Held as UObject* so this header stays SDK-free; cast in the .cpp.
	TObjectPtr<UObject> DiscordSubsystem = nullptr; // UDiscordLocalPlayerSubsystem
	TObjectPtr<UObject> CodeVerifier = nullptr;     // UDiscordAuthorizationCodeVerifier
	TObjectPtr<UObject> PendingActivity = nullptr;  // keeps the last UDiscordActivity alive until the callback

	// Shared flag so SDK callbacks that arrive after destruction do nothing.
	TSharedRef<bool> bAlive = MakeShared<bool>(true);
};
