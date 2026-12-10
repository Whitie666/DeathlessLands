#include "Online/DLDiscordPresenceSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Online/DLDiscordBackend.h"
#include "Online/DLOnlineSettings.h"
#include "Online/DLEOSSubsystem.h"
#include "Characters/DLCharacterBase.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "Game/DLMenuGameMode.h"
#include "World/DLWorldSubsystem.h"
#include "Game/DLPlayerController.h"
#include "Social/DLSocialHeroInterface.h"
#include "Audio/DLMusicComponent.h"
#include "Audio/DLAmbienceComponent.h"
#include "Audio/DLAudioTypes.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Breach/DLBreachSettings.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Misc/DateTime.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLDiscord, Log, All);

namespace DLDiscordPresencePrivate
{
	/** "R_Hearthmere" -> "zone_hearthmere"; empty when that key is not in DiscordZoneArtKeys (the logo is shown then). */
	FString DiscordPresenceZoneKey(FName Region)
	{
		FString Id = Region.ToString();
		if (Id.StartsWith(TEXT("R_"), ESearchCase::IgnoreCase)) { Id.RightChopInline(2); }
		const FString Key = (TEXT("zone_") + Id).ToLower();
		for (const FString& Known : UDLOnlineSettings::Get()->DiscordZoneArtKeys)
		{
			if (Known.Equals(Key, ESearchCase::IgnoreCase)) { return Key; }
		}
		return FString();
	}

	/** Same box as UDLWorldEventsPlayerComponent: Breach interiors are built far off the playable map. */
	bool DiscordPresenceInBreachInterior(const FVector& L)
	{
		const FVector O = UDLBreachSettings::Get()->InteriorOrigin;
		return L.Z > O.Z - 50000.f && L.X > O.X - 100000.f && L.Y > O.Y - 100000.f;
	}

	/** Activities PollLocalHero owns. Duel, Raid and Questing are set by their own systems and never overwritten here. */
	bool DiscordPresenceIsPolledActivity(EDLPresenceActivity A)
	{
		switch (A)
		{
		case EDLPresenceActivity::Duel:
		case EDLPresenceActivity::Raid:
		case EDLPresenceActivity::Questing:
			return false;
		default:
			return true;
		}
	}
}

bool UDLDiscordPresenceSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Never on a dedicated server; only the first local player owns Discord.
	if (IsRunningDedicatedServer()) return false;
	const ULocalPlayer* LP = Cast<ULocalPlayer>(Outer);
	return LP && LP->GetControllerId() == 0 && UDLOnlineSettings::Get()->bDiscordEnabled;
}

void UDLDiscordPresenceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	State.ActivityStartUnix = FDateTime::UtcNow().ToUnixTimestamp();

	// Created one tick later so the Discord plugin's own local-player subsystem is initialized first.
	if (UGameInstance* GI = GetLocalPlayer()->GetGameInstance())
	{
		GI->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &ThisClass::CreateBackend));
	}

	// Debounced pump. Uses the GameInstance timer manager so it survives map travel.
	if (UGameInstance* GI = GetLocalPlayer()->GetGameInstance())
	{
		GI->GetTimerManager().SetTimer(FlushTimer, FTimerDelegate::CreateUObject(this, &ThisClass::FlushIfDirty), 1.0f, true);
	}
	MarkDirty();
}

void UDLDiscordPresenceSubsystem::Deinitialize()
{
	if (UGameInstance* GI = GetLocalPlayer() ? GetLocalPlayer()->GetGameInstance() : nullptr)
	{
		GI->GetTimerManager().ClearTimer(FlushTimer);
		GI->GetTimerManager().ClearTimer(RetryTimer);
	}
	if (Backend.IsValid())
	{
		Backend->Clear();
		Backend.Reset();
	}
	Super::Deinitialize();
}

void UDLDiscordPresenceSubsystem::CreateBackend()
{
	const uint64 AppId = FCString::Strtoui64(*UDLOnlineSettings::Get()->DiscordApplicationId, nullptr, 10);
	++InitAttempts;
#if !WITH_DISCORD_SDK
	UE_LOG(LogDLDiscord, Warning, TEXT("Built without the Discord plugin (WITH_DISCORD_SDK=0), presence is off"));
	WriteStatus(TEXT("OFF: game was built without the Discord plugin (WITH_DISCORD_SDK=0)"));
	(void)AppId;
#else
	if (AppId != 0)
	{
		UE_LOG(LogDLDiscord, Log, TEXT("Discord presence init, attempt %d, app %llu"), InitAttempts, AppId);
		TWeakObjectPtr<UDLDiscordPresenceSubsystem> WeakThis(this);
		Backend = MakeShared<FDLDiscordBackend>(GetLocalPlayer(), AppId,
			FDLDiscordBackend::FOnReady::CreateLambda([WeakThis](bool bReady) { if (WeakThis.IsValid()) WeakThis->HandleBackendReady(bReady); }),
			FDLDiscordBackend::FOnJoin::CreateLambda([WeakThis](const FString& Secret) { if (WeakThis.IsValid()) WeakThis->HandleJoinSecret(Secret); }));
	}
	else
	{
		UE_LOG(LogDLDiscord, Warning, TEXT("DiscordApplicationId is empty in DefaultGame.ini, Discord presence is off"));
		WriteStatus(TEXT("OFF: DiscordApplicationId is empty in DefaultGame.ini"));
	}
#endif
}

// ---------------- setters ----------------

void UDLDiscordPresenceSubsystem::SetZone(const FString& ZoneName, const FString& ZoneImageKey)
{
	if (State.ZoneName == ZoneName && State.ZoneImageKey == ZoneImageKey) return;
	State.ZoneName = ZoneName;
	State.ZoneImageKey = ZoneImageKey.ToLower();
	MarkDirty();
}

void UDLDiscordPresenceSubsystem::SetLevel(int32 Level)
{
	if (State.Level == Level) return;
	State.Level = Level;
	MarkDirty();
}

void UDLDiscordPresenceSubsystem::SetWeapon(const FString& WeaponName, const FString& WeaponImageKey)
{
	if (State.WeaponName == WeaponName && State.WeaponImageKey == WeaponImageKey) return;
	State.WeaponName = WeaponName;
	State.WeaponImageKey = WeaponImageKey.ToLower();
	MarkDirty();
}

void UDLDiscordPresenceSubsystem::SetActivity(EDLPresenceActivity Activity, const FString& Extra)
{
	if (State.Activity == Activity && State.ActivityExtra == Extra) return;
	// The elapsed timer restarts only when the kind of activity changes (not when a boss name changes).
	if (State.Activity != Activity)
	{
		State.ActivityStartUnix = FDateTime::UtcNow().ToUnixTimestamp();
	}
	State.Activity = Activity;
	State.ActivityExtra = Extra;
	MarkDirty();
}

void UDLDiscordPresenceSubsystem::SetParty(const FString& PartyId, const FString& JoinKey, int32 Size, int32 Max, bool bInAlliance)
{
	const bool bJoinable = !JoinKey.IsEmpty() && Size < Max;
	if (State.PartyId == PartyId && State.JoinKey == JoinKey && State.PartySize == Size && State.PartyMax == Max
		&& State.bInAlliance == bInAlliance && State.bJoinable == bJoinable) return;
	State.PartyId = PartyId;
	State.JoinKey = JoinKey;
	State.PartySize = Size;
	State.PartyMax = Max;
	State.bInAlliance = bInAlliance;
	State.bJoinable = bJoinable;
	MarkDirty();
}

void UDLDiscordPresenceSubsystem::ClearParty()
{
	SetParty(FString(), FString(), 0, 0, false);
}

void UDLDiscordPresenceSubsystem::LinkDiscordAccount()
{
	if (Backend.IsValid()) Backend->LinkAccount();
}

void UDLDiscordPresenceSubsystem::RefreshFromUserSettings()
{
	MarkDirty();
}

// ---------------- pump ----------------

void UDLDiscordPresenceSubsystem::MarkDirty()
{
	bDirty = true;
}

void UDLDiscordPresenceSubsystem::PollLocalHero()
{
	ULocalPlayer* LP = GetLocalPlayer();
	UWorld* LPWorld = LP ? LP->GetWorld() : nullptr;
	if (!LPWorld) return;
	const APlayerController* PC = LP->GetPlayerController(LPWorld);
	const ADLPlayerController* DLPC = Cast<ADLPlayerController>(PC);
	if (DLPC && DLPC->IsCreatorOpen())
	{
		SetActivity(EDLPresenceActivity::CharacterCreation);
		return;
	}
	if (Cast<ADLMenuGameMode>(LPWorld->GetAuthGameMode()))
	{
		SetActivity(EDLPresenceActivity::MainMenu);
		return;
	}
	const ADLCharacterBase* Hero = PC ? Cast<ADLCharacterBase>(PC->GetPawn()) : nullptr;
	if (!Hero) return; // between lives: keep what was set last

	SetLevel(Hero->GetCharacterLevel());

	// Small image: main-hand weapon archetype (DiscordArt ships wpn_<type>.png for every EDLWeaponType).
	{
		const UObject* WeaponSource = Hero->Implements<UDLSocialHeroInterface>() ? static_cast<const UObject*>(Hero) : nullptr;
		if (!WeaponSource) { WeaponSource = IDLSocialHeroInterface::FindImplementer(Hero->GetPlayerState()); }
		const FName Weapon = WeaponSource ? IDLSocialHeroInterface::Execute_GetSocialWeapon(WeaponSource) : NAME_None;
		if (Weapon.IsNone()) { SetWeapon(FString(), FString()); }
		else { SetWeapon(Weapon.ToString(), TEXT("wpn_") + Weapon.ToString().ToLower()); }
	}

	if (const UDLWorldSubsystem* WS = UDLWorldSubsystem::Get(Hero))
	{
		const FName Region = WS->GetRegionAt(Hero->GetActorLocation());
		if (!Region.IsNone()) { SetZone(WS->GetRegionDisplayName(Region), DLDiscordPresencePrivate::DiscordPresenceZoneKey(Region)); }
	}
	const UDLDeathComponent* Death = UDLDeathComponent::FindFor(Hero);
	const EDLLifeState Life = Death ? Death->GetLifeState() : EDLLifeState::Alive;
	if (Life == EDLLifeState::Downed) { SetActivity(EDLPresenceActivity::Dead); }
	else if (Life == EDLLifeState::Dead) { SetActivity(EDLPresenceActivity::Fallen); }
	else if (DLDiscordPresencePrivate::DiscordPresenceIsPolledActivity(State.Activity))
	{
		// Alive: derive the activity from the music state (boss, town raid), the ambience zone (town, dungeon),
		// the Breach interior box and the movement mode. Duel / Raid / Questing set themselves and are kept.
		const UDLMusicComponent* Music = PC ? PC->FindComponentByClass<UDLMusicComponent>() : nullptr;
		const EDLMusicState MusicState = Music ? Music->GetState() : EDLMusicState::Silence;
		const UDLAmbienceComponent* Amb = PC ? PC->FindComponentByClass<UDLAmbienceComponent>() : nullptr;
		const FDLAmbienceZoneRow* ZoneRow = Amb ? Amb->GetCurrentRow() : nullptr;
		const UCharacterMovementComponent* Move = Hero->GetCharacterMovement();
		const UDLTraversalMovementComponent* Traversal = Cast<UDLTraversalMovementComponent>(Move);
		const FString ZoneExtra = (ZoneRow && ZoneRow->Zone != TEXT("Region")) ? ZoneRow->Zone : FString();

		if (DLDiscordPresencePrivate::DiscordPresenceInBreachInterior(Hero->GetActorLocation())) { SetActivity(EDLPresenceActivity::Breach); }
		else if (MusicState == EDLMusicState::Boss) { SetActivity(EDLPresenceActivity::BossFight); }
		else if (MusicState == EDLMusicState::Breach) { SetActivity(EDLPresenceActivity::TownDefense, State.ZoneName); }
		else if (Traversal && Traversal->IsGliding()) { SetActivity(EDLPresenceActivity::Gliding); }
		else if (DLMoveIsSwimming(Move)) { SetActivity(EDLPresenceActivity::Swimming); }
		else if ((ZoneRow && ZoneRow->bIsDungeon) || MusicState == EDLMusicState::Dungeon) { SetActivity(EDLPresenceActivity::Dungeon, ZoneExtra); }
		else if ((ZoneRow && ZoneRow->bIsTown) || MusicState == EDLMusicState::Town) { SetActivity(EDLPresenceActivity::InTown); }
		else { SetActivity(EDLPresenceActivity::Exploring); }
	}
}

void UDLDiscordPresenceSubsystem::FlushIfDirty()
{
	PollLocalHero();
	if (!bDirty) return;
	FDLDiscordBackend* B = Backend.Get();
	const bool bDiscordReady = B && bBackendReady;

	const double Now = FPlatformTime::Seconds();
	if (Now - LastPushTime < UDLOnlineSettings::Get()->DiscordMinUpdateInterval) return;
	LastPushTime = Now;

	const UDLOnlineUserSettings* User = UDLOnlineUserSettings::Get();
	if (!User->bShowDiscordActivity)
	{
		if (bDiscordReady)
		{
			bDirty = false;
			B->Clear();
		}
		return;
	}

	FDLDiscordActivityData Data;
	BuildText(Data.Details, Data.State);
	Data.StartUnix = State.ActivityStartUnix;
	Data.LargeImageKey = (User->bShowDiscordDetails && !State.ZoneImageKey.IsEmpty()) ? State.ZoneImageKey : UDLOnlineSettings::Get()->DefaultLargeImageKey;
	Data.LargeImageText = User->bShowDiscordDetails ? State.ZoneName : FString();
	Data.SmallImageKey = User->bShowDiscordDetails ? State.WeaponImageKey : FString();
	Data.SmallImageText = State.WeaponName;

	if (!State.PartyId.IsEmpty() && State.PartyMax > 0)
	{
		Data.PartyId = State.PartyId;
		Data.PartySize = State.PartySize;
		Data.PartyMax = State.PartyMax;
		if (State.bJoinable && User->bAllowDiscordJoin)
		{
			Data.JoinSecret = MakeJoinSecret(State.JoinKey);
		}
	}

	// Epic friends see the same line with or without the Discord SDK (SetRichPresenceText skips unchanged text).
	MirrorToEpicPresence(Data.State.IsEmpty() ? Data.Details : Data.Details + TEXT(" - ") + Data.State);
	if (!bDiscordReady) return; // stays dirty: Discord gets it once the backend is ready
	bDirty = false;
	B->Push(Data);
}

void UDLDiscordPresenceSubsystem::BuildText(FString& OutDetails, FString& OutState) const
{
	const bool bDetails = UDLOnlineUserSettings::Get()->bShowDiscordDetails;
	const bool bMenu = State.Activity == EDLPresenceActivity::MainMenu || State.Activity == EDLPresenceActivity::CharacterCreation;

	if (!bDetails || bMenu || State.Level <= 0)
	{
		OutDetails = bMenu ? ActivityToText() : FString();
		OutState = bMenu ? FString() : ActivityToText();
		return;
	}

	OutDetails = State.ZoneName.IsEmpty()
		? FString::Printf(TEXT("Lv %d"), State.Level)
		: FString::Printf(TEXT("Lv %d · %s"), State.Level, *State.ZoneName);
	OutState = ActivityToText();
	if (State.bInAlliance) OutState += TEXT(" · Alliance");
	else if (State.PartySize > 1) OutState += TEXT(" · Party");
	// Discord itself appends "(2 of 4)" when party size is set.
}

FString UDLDiscordPresenceSubsystem::ActivityToText() const
{
	const FString& X = State.ActivityExtra;
	auto With = [&X](const TCHAR* Base) { return X.IsEmpty() ? FString(Base) : FString::Printf(TEXT("%s: %s"), Base, *X); };

	switch (State.Activity)
	{
	case EDLPresenceActivity::MainMenu:          return TEXT("In the main menu");
	case EDLPresenceActivity::CharacterCreation: return TEXT("Creating a hero");
	case EDLPresenceActivity::InTown:            return TEXT("Resting in town");
	case EDLPresenceActivity::Exploring:         return TEXT("Exploring");
	case EDLPresenceActivity::Questing:          return With(TEXT("Questing"));
	case EDLPresenceActivity::Dungeon:           return With(TEXT("Dungeon"));
	case EDLPresenceActivity::Breach:            return X.IsEmpty() ? FString(TEXT("Clearing a Breach")) : FString::Printf(TEXT("Clearing a %s-rank Breach"), *X);
	case EDLPresenceActivity::TownDefense:       return With(TEXT("Defending the town"));
	case EDLPresenceActivity::Raid:              return With(TEXT("Raid"));
	case EDLPresenceActivity::BossFight:         return With(TEXT("Fighting"));
	case EDLPresenceActivity::Duel:              return TEXT("Duelling");
	case EDLPresenceActivity::Gliding:           return TEXT("Gliding");
	case EDLPresenceActivity::Swimming:          return TEXT("Swimming");
	case EDLPresenceActivity::Dead:              return TEXT("Fallen, waiting for a revive");
	case EDLPresenceActivity::Fallen:            return TEXT("Mourning a fallen hero");
	}
	return TEXT("Playing");
}

void UDLDiscordPresenceSubsystem::MirrorToEpicPresence(const FString& Text) const
{
	if (UGameInstance* GI = GetLocalPlayer()->GetGameInstance())
	{
		if (UDLEOSSubsystem* EOS = GI->GetSubsystem<UDLEOSSubsystem>())
		{
			EOS->SetRichPresenceText(Text);
		}
	}
}

// ---------------- join ----------------

FString UDLDiscordPresenceSubsystem::MakeJoinSecret(const FString& JoinKey)
{
	return TEXT("DL1:") + JoinKey;
}

bool UDLDiscordPresenceSubsystem::ParseJoinSecret(const FString& Secret, FString& OutJoinKey)
{
	if (!Secret.StartsWith(TEXT("DL1:"))) return false;
	OutJoinKey = Secret.Mid(4);
	return OutJoinKey.StartsWith(TEXT("P:")) || OutJoinKey.StartsWith(TEXT("S:"));
}

void UDLDiscordPresenceSubsystem::HandleBackendReady(bool bReady)
{
	if (bReady)
	{
		if (!bBackendReady) { WriteStatus(TEXT("READY: Discord client found, pushing presence")); }
		bBackendReady = true;
		MarkDirty();
		return;
	}
	if (!bBackendReady)
	{
		// Init failed (the Discord plugin's local-player client was not there yet). Before this fix the backend gave
		// up for the whole session, so presence never showed. Try again every 5 s for 5 minutes.
		UE_LOG(LogDLDiscord, Warning, TEXT("Discord init failed (attempt %d), retrying in 5 s"), InitAttempts);
		WriteStatus(FString::Printf(TEXT("WAIT: Discord plugin client not found, attempt %d"), InitAttempts));
		UGameInstance* GI = GetLocalPlayer() ? GetLocalPlayer()->GetGameInstance() : nullptr;
		if (GI && InitAttempts < 60)
		{
			GI->GetTimerManager().SetTimer(RetryTimer, FTimerDelegate::CreateUObject(this, &ThisClass::CreateBackend), 5.0f, false);
		}
		else
		{
			WriteStatus(TEXT("OFF: Discord plugin client never appeared, gave up after 5 minutes"));
		}
		return;
	}
	// A push failed (usually the Discord app is closed). Keep the state and retry about 30 s later.
	UE_LOG(LogDLDiscord, Log, TEXT("Discord presence update failed, retrying in 30 s"));
	WriteStatus(TEXT("RETRY: UpdateRichPresence failed (is the Discord desktop app running?)"));
	bDirty = true;
	LastPushTime = FPlatformTime::Seconds() + 30.0;
}

void UDLDiscordPresenceSubsystem::HandleJoinSecret(const FString& JoinSecret)
{
	FString JoinKey;
	if (!ParseJoinSecret(JoinSecret, JoinKey))
	{
		UE_LOG(LogDLDiscord, Warning, TEXT("Ignoring unknown Discord join secret"));
		return;
	}
	UE_LOG(LogDLDiscord, Log, TEXT("Discord join requested"));
	OnJoinRequested.Broadcast(JoinKey);

	// Hand over to EOS: log in if needed, find the owner's server, travel, then ask to join the party on arrival.
	if (UGameInstance* GI = GetLocalPlayer()->GetGameInstance())
	{
		if (UDLEOSSubsystem* EOS = GI->GetSubsystem<UDLEOSSubsystem>())
		{
			EOS->JoinPartyFromInvite(JoinKey);
		}
	}
}

void UDLDiscordPresenceSubsystem::WriteStatus(const FString& Line) const
{
	if (Line == LastStatus) return;
	LastStatus = Line;
	const FString Path = FPaths::ProjectSavedDir() / TEXT("Logs") / TEXT("DiscordStatus.txt");
	const FString Text = FString::Printf(TEXT("%s  %s\r\n"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S")), *Line);
	// New file each game session, then one line per status change.
	FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), bStatusStarted ? FILEWRITE_Append : FILEWRITE_None);
	bStatusStarted = true;
}
