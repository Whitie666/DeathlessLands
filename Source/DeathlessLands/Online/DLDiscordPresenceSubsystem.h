// DeathlessLands - Discord Rich Presence (zone, level, activity, party size, Join button).
//
// Gameplay only calls the small setters below (SetZone, SetLevel, SetActivity, SetParty). The subsystem builds the
// presence text, debounces updates (Discord rate-limits) and pushes them through DLDiscordBackend.cpp, the ONLY file that
// touches the Discord Social SDK. If the SDK plugin is missing (WITH_DISCORD_SDK=0, e.g. the Server target) every call is a no-op.
//
// What friends see in Discord (example):
//   DeathlessLands
//   Lv 37 · Hearthmere                 <- Details
//   Defending the town (Breach S)      <- State, plus "(2 of 4)" party size
//   [zone art]  [weapon archetype icon]  elapsed 12:31   [Join]
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "DLDiscordPresenceSubsystem.generated.h"

UENUM(BlueprintType)
enum class EDLPresenceActivity : uint8
{
	MainMenu,
	CharacterCreation,
	InTown,
	Exploring,
	Questing,
	Dungeon,      // static dungeon, Extra = dungeon name
	Breach,       // random breach dungeon, Extra = rank (e.g. "S")
	TownDefense,  // breach march / town raid
	Raid,         // weekly raid, Extra = raid name
	BossFight,    // Extra = boss name
	Duel,
	Gliding,
	Swimming,
	Dead,         // waiting for revive
	Fallen        // permadeath: hero is gone
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnDiscordJoinRequested, const FString&, JoinKey);

USTRUCT(BlueprintType)
struct FDLPresenceState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) EDLPresenceActivity Activity = EDLPresenceActivity::MainMenu;
	UPROPERTY(BlueprintReadOnly) FString ActivityExtra;
	UPROPERTY(BlueprintReadOnly) FString ZoneName;
	UPROPERTY(BlueprintReadOnly) FString ZoneImageKey;     // Discord art asset key, lowercase, e.g. "zone_hearthmere"
	UPROPERTY(BlueprintReadOnly) FString WeaponImageKey;   // e.g. "wpn_katana"
	UPROPERTY(BlueprintReadOnly) FString WeaponName;       // tooltip on the small image
	UPROPERTY(BlueprintReadOnly) int32 Level = 0;
	UPROPERTY(BlueprintReadOnly) FString PartyId;   // Discord party id
	UPROPERTY(BlueprintReadOnly) FString JoinKey;   // "P:<party guid>" or "S:<solo host id>"
	UPROPERTY(BlueprintReadOnly) int32 PartySize = 0;
	UPROPERTY(BlueprintReadOnly) int32 PartyMax = 0;
	UPROPERTY(BlueprintReadOnly) bool bInAlliance = false;
	UPROPERTY(BlueprintReadOnly) bool bJoinable = false;    // leader allows Discord joins and there is room
	UPROPERTY(BlueprintReadOnly) int64 ActivityStartUnix = 0;
};

UCLASS()
class DEATHLESSLANDS_API UDLDiscordPresenceSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ---- Gameplay setters (cheap, call as often as you like) ----
	UFUNCTION(BlueprintCallable, Category = "Discord") void SetZone(const FString& ZoneName, const FString& ZoneImageKey);
	UFUNCTION(BlueprintCallable, Category = "Discord") void SetLevel(int32 Level);
	UFUNCTION(BlueprintCallable, Category = "Discord") void SetWeapon(const FString& WeaponName, const FString& WeaponImageKey);
	UFUNCTION(BlueprintCallable, Category = "Discord") void SetActivity(EDLPresenceActivity Activity, const FString& Extra = TEXT(""));
	// JoinKey: "P:<party guid>" for a party, "S:<player id>" for a solo player. Empty = no Join button.
	UFUNCTION(BlueprintCallable, Category = "Discord") void SetParty(const FString& PartyId, const FString& JoinKey, int32 Size, int32 Max, bool bInAlliance);
	UFUNCTION(BlueprintCallable, Category = "Discord") void ClearParty();

	// Re-read UDLOnlineUserSettings (call after the Settings menu is applied).
	UFUNCTION(BlueprintCallable, Category = "Discord") void RefreshFromUserSettings();

	UFUNCTION(BlueprintPure, Category = "Discord") bool IsDiscordAvailable() const { return bBackendReady; }

	// Settings > Social > "Link Discord account" (optional, enables Discord-side invites).
	UFUNCTION(BlueprintCallable, Category = "Discord") void LinkDiscordAccount();
	UFUNCTION(BlueprintPure, Category = "Discord") const FDLPresenceState& GetState() const { return State; }

	// Fired when this player accepted a Discord invite / pressed Join on a friend's profile.
	UPROPERTY(BlueprintAssignable, Category = "Discord") FDLOnDiscordJoinRequested OnJoinRequested;

	// Join secret format: "DL1:" + JoinKey. Only a party id or player id travels through Discord, never an IP address.
	static FString MakeJoinSecret(const FString& JoinKey);
	static bool ParseJoinSecret(const FString& Secret, FString& OutJoinKey);

	// Called by the backend.
	void HandleBackendReady(bool bReady);
	void HandleJoinSecret(const FString& JoinSecret);

private:
	void CreateBackend();
	// Writes one status line to Saved/Logs/DiscordStatus.txt (readable in Shipping, which has no game log).
	void WriteStatus(const FString& Line) const;
	void MarkDirty();
	void FlushIfDirty();
	/** Feeds level, zone and death state from the local hero (1 s timer); the duel and menus set their own activity. */
	void PollLocalHero();
	void BuildText(FString& OutDetails, FString& OutState) const;
	FString ActivityToText() const;
	void MirrorToEpicPresence(const FString& Text) const;

	FDLPresenceState State;
	bool bDirty = false;
	bool bBackendReady = false;
	double LastPushTime = -1000.0;
	FTimerHandle FlushTimer;
	FTimerHandle RetryTimer;
	int32 InitAttempts = 0;
	mutable FString LastStatus; // status file gets a line only when the status changes
	mutable bool bStatusStarted = false;

	// SDK wrapper (plain C++, see DLDiscordBackend.h). TSharedPtr so the type can stay forward-declared here.
	TSharedPtr<class FDLDiscordBackend> Backend;
};
