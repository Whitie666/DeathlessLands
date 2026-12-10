#include "CoreSystems/DLHeroSaveSubsystem.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "CoreSystems/DLCoreTypes.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "Characters/DLHeroCharacter.h"
#include "Inventory/DLInventoryComponent.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLRelicBarComponent.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLExplorationComponent.h"
#include "Social/DLHeroStatsComponent.h"
#include "Social/DLTitleComponent.h"
#include "Crafting/DLDungeonLockoutComponent.h"
#include "Traversal/DLGliderComponent.h"

#include "Async/Async.h"
#include "Engine/GameInstance.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/SecureHash.h"

namespace DLHeroSavePrivate
{
	/** A save asked for by a level-up / quest completion waits this long so bursts become one write. */
	constexpr double HeroSaveRequestDelaySeconds = 2.0;
	const TCHAR* const HeroSaveSlotUrlOption = TEXT("DLHeroSlot");

	int64 HeroSaveNowUtcTicks() { return FDateTime::UtcNow().GetTicks(); }

	/** -DLNoHeroSave, and the unattended test / screenshot runs (they expect a fresh hero every run). */
	bool HeroSaveDisabledByCommandLine()
	{
		static const bool bDisabled = []()
		{
			const TCHAR* Flags[] = { TEXT("DLNoHeroSave"), TEXT("DLAutoTest"), TEXT("DLAutoHero"), TEXT("DLArena"), TEXT("DLGallery"),
				TEXT("DLEnemyGallery"), TEXT("DLMoveTest"), TEXT("DLSwimTest"), TEXT("DLMannyTest"), TEXT("DLShots"), TEXT("DLWorldShots"),
				TEXT("DLSpawnShot"), TEXT("DLMenuShots"), TEXT("DLCreatorShots"), TEXT("DLMirrorShots") };
			for (const TCHAR* Flag : Flags)
			{
				if (FParse::Param(FCommandLine::Get(), Flag)) { return true; }
			}
			return false;
		}();
		return bDisabled;
	}
}

// ============================================================================ access / keys

UDLHeroSaveSubsystem* UDLHeroSaveSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_Client) { return nullptr; } // clients never write hero data
	if (!UDLCoreSystemsSettings::Get()->bHeroSaveEnabled || DLHeroSavePrivate::HeroSaveDisabledByCommandLine()) { return nullptr; }
	const UGameInstance* GI = World->GetGameInstance();
	return GI ? GI->GetSubsystem<UDLHeroSaveSubsystem>() : nullptr;
}

FString UDLHeroSaveSubsystem::AccountKeyOf(const APlayerState* PS)
{
	if (!PS) { return FString(); }
	const FUniqueNetIdRepl& Id = PS->GetUniqueId();
	if (Id.IsValid())
	{
		const FString IdString = Id.ToString();
		// OSS EOS: "EpicAccountId|ProductUserId". The ProductUserId is the stable EOS id of the player.
		FString EpicPart, ProductUserId;
		if (IdString.Split(TEXT("|"), &EpicPart, &ProductUserId, ESearchCase::CaseSensitive, ESearchDir::FromEnd) && !ProductUserId.IsEmpty())
		{
			return FString(TEXT("puid:")) + ProductUserId;
		}
		if (!IdString.IsEmpty())
		{
			// PIE / LAN / NULL or another online subsystem: the UniqueNetId string.
			return FString(TEXT("net:")) + IdString;
		}
	}
	return FString(TEXT("local:")) + PS->GetPlayerName();
}

int32 UDLHeroSaveSubsystem::HeroSlotOf(const AController* Controller) const
{
	const int32 MaxSlots = FMath::Max(1, UDLCoreSystemsSettings::Get()->HeroSlotsPerAccount);
	if (MaxSlots <= 1) { return 0; }
	const APlayerController* PC = Cast<APlayerController>(Controller);
	if (!PC) { return 0; }
	const FString Key = FString::Printf(TEXT("%s="), DLHeroSavePrivate::HeroSaveSlotUrlOption);
	FString Value;
	if (const UNetConnection* Connection = PC->GetNetConnection())
	{
		// Remote player: the option arrived in the login URL (same place as ?DLHero).
		const FURL Url(nullptr, *Connection->RequestURL, TRAVEL_Absolute);
		Value = Url.GetOption(*Key, TEXT(""));
	}
	else if (const UWorld* World = PC->GetWorld())
	{
		Value = World->URL.GetOption(*Key, TEXT(""));
	}
	return Value.IsEmpty() ? 0 : FMath::Clamp(FCString::Atoi(*Value), 0, MaxSlots - 1);
}

FString UDLHeroSaveSubsystem::SlotNameFor(const FString& AccountKey, int32 HeroSlot) const
{
	FString Mode;
	if (const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr)
	{
		// Editor tests and Play Solo keep their own heroes: they never load or overwrite the server's.
		if (World->WorldType == EWorldType::PIE) { Mode += TEXT("PIE"); }
		if (World->GetNetMode() == NM_Standalone) { Mode += TEXT("Solo"); }
	}
	return FString::Printf(TEXT("%s%s_%s_%d"), *UDLCoreSystemsSettings::Get()->HeroSaveSlotPrefix, *Mode,
		*FMD5::HashAnsiString(*AccountKey), HeroSlot);
}

bool UDLHeroSaveSubsystem::IsServer() const
{
	const UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	return World && World->GetNetMode() != NM_Client;
}

TSharedPtr<UDLHeroSaveSubsystem::FEntry> UDLHeroSaveSubsystem::FindEntry(const ADLHeroCharacter* Hero, FString* OutSlot) const
{
	if (!Hero) { return nullptr; }
	for (const TPair<FString, TSharedPtr<FEntry>>& It : Entries)
	{
		if (It.Value.IsValid() && It.Value->Hero.Get() == Hero)
		{
			if (OutSlot) { *OutSlot = It.Key; }
			return It.Value;
		}
	}
	return nullptr;
}

// ============================================================================ lifecycle

void UDLHeroSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TearDownHandle = FWorldDelegates::OnWorldBeginTearDown.AddUObject(this, &UDLHeroSaveSubsystem::HandleWorldBeginTearDown);
}

void UDLHeroSaveSubsystem::HandleWorldBeginTearDown(UWorld* InWorld)
{
	// Shutdown or map change: the pawns and PlayerStates still exist here (they are gone by Deinitialize).
	const UWorld* MyWorld = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!InWorld || InWorld != MyWorld || InWorld->GetNetMode() == NM_Client || Entries.Num() == 0)
	{
		return;
	}
	const int32 Saved = SaveAll(false);
	bTearDownSaved = true;
	UE_LOG(LogDLCore, Log, TEXT("Hero saves: %d hero(es) saved on world teardown."), Saved);
}

void UDLHeroSaveSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldBeginTearDown.Remove(TearDownHandle);
	TearDownHandle.Reset();
	if (!bTearDownSaved && IsServer())
	{
		SaveAll(false); // only heroes whose pawn still exists; the teardown hook normally did this already
	}
	for (TPair<FString, TSharedPtr<FEntry>>& It : Entries)
	{
		if (It.Value.IsValid()) { FlushEntry(*It.Value, It.Key); } // finish every write in flight before exit
	}
	Entries.Reset();
	LastLoaded = nullptr;
	Super::Deinitialize();
}

// ============================================================================ load

const UDLHeroSave* UDLHeroSaveSubsystem::BeginHero(ADLHeroCharacter* Hero)
{
	APlayerState* PS = Hero ? Hero->GetPlayerState() : nullptr;
	if (!PS || !Hero->HasAuthority() || !IsServer())
	{
		return nullptr;
	}
	const FString Key = AccountKeyOf(PS);
	const int32 HeroSlot = HeroSlotOf(Hero->GetController());
	const FString Slot = SlotNameFor(Key, HeroSlot);

	TSharedPtr<FEntry>& Ref = Entries.FindOrAdd(Slot);
	if (!Ref.IsValid()) { Ref = MakeShared<FEntry>(); }
	FEntry& E = *Ref;
	if (E.Hero.IsValid() && E.Hero.Get() != Hero && !E.Hero->IsDead())
	{
		UE_LOG(LogDLCore, Warning, TEXT("Hero save %s: account %s is already playing this hero slot; the newer pawn %s takes over the save."),
			*Slot, *Key, *GetNameSafe(Hero));
	}
	// A quick relog: the logout write may still be running. Finish it so the load reads the newest file.
	FlushEntry(E, Slot);

	E.Hero = Hero;
	E.AccountKey = Key;
	E.HeroSlot = HeroSlot;
	E.bLoadFailed = false;
	E.bDeleted = false;
	E.bSaveRequested = false;
	E.CreatedUtcTicks = DLHeroSavePrivate::HeroSaveNowUtcTicks();
	E.SaveCount = 0;
	bTearDownSaved = false;
	if (LastAutoSaveTime <= 0.0) { LastAutoSaveTime = FPlatformTime::Seconds(); }
	LastLoaded = nullptr;

	if (!UGameplayStatics::DoesSaveGameExist(Slot, 0))
	{
		UE_LOG(LogDLCore, Log, TEXT("Hero save %s: no record for %s (slot %d): new hero."), *Slot, *Key, HeroSlot);
		return nullptr;
	}
	UDLHeroSave* Save = Cast<UDLHeroSave>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
	if (!Save || Save->Version < 1 || Save->Version > CurrentSaveVersion)
	{
		E.bLoadFailed = true; // never write over a file we could not read
		UE_LOG(LogDLCore, Error, TEXT("Hero save %s (%s) could not be read (version %d, this build %d). It is NOT overwritten this session: fix or rename the file. The player gets an unsaved hero."),
			*Slot, *Key, Save ? Save->Version : -1, CurrentSaveVersion);
		Hero->Client_Log(TEXT("Your hero's save could not be read. This session is not saved."), FLinearColor(1.f, 0.3f, 0.3f));
		return nullptr;
	}
	// Migrations go here when CurrentSaveVersion grows (Save->Version is the file's format).
	E.CreatedUtcTicks = Save->CreatedUtcTicks > 0 ? Save->CreatedUtcTicks : E.CreatedUtcTicks;
	E.SaveCount = Save->SaveCount;
	LastLoaded = Save; // kept alive while InitializeHero applies it
	UE_LOG(LogDLCore, Log, TEXT("Hero save %s: loaded %s, level %d (save #%d)."), *Slot, *Save->Core.HeroName, Save->Core.Level, Save->SaveCount);
	return Save;
}

void UDLHeroSaveSubsystem::ApplyLoadedHero(ADLHeroCharacter* Hero, const UDLHeroSave& Save)
{
	APlayerState* PS = Hero ? Hero->GetPlayerState() : nullptr;
	if (!PS || !Hero->HasAuthority())
	{
		return;
	}
	// Order matters: the skill import wipes item spells, so it runs before the relic bar and the inventory (whose
	// equipment refresh grants weapon / set spells again). Titles before stats (the leaderboard record reads the title).
	if (Save.bHasSkills)
	{
		if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(PS)) { Skills->ImportSave(Save.Skills); }
	}
	if (Save.bHasRelics)
	{
		if (UDLRelicBarComponent* Relics = UDLRelicBarComponent::FindFor(PS)) { Relics->ImportSave(Save.Relics); }
	}
	if (Save.bHasInventory)
	{
		if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(PS)) { Inv->ImportSave(Save.Inventory); }
	}
	if (Save.bHasLockouts)
	{
		if (UDLDungeonLockoutComponent* Lockouts = PS->FindComponentByClass<UDLDungeonLockoutComponent>()) { Lockouts->SetEntries(Save.Lockouts); }
	}
	if (UDLExplorationComponent* Explore = UDLExplorationComponent::FindFor(PS))
	{
		if (Save.bHasExploration) { Explore->ImportSave(Save.Exploration); }
		else { Explore->InitNewHero(); }
	}
	if (UDLQuestComponent* Quests = UDLQuestComponent::FindFor(PS))
	{
		if (Save.bHasQuests) { Quests->ImportSave(Save.Quests); } // also re-checks the level (pools, ReachLevel)
		else { Quests->NotifyLevelChanged(FMath::Max(1, Save.Core.Level)); }
	}
	if (Save.bHasTitles)
	{
		if (UDLTitleComponent* Titles = UDLTitleComponent::FindFor(PS)) { Titles->ImportSave(Save.Titles); }
	}
	if (UDLHeroStatsComponent* Stats = UDLHeroStatsComponent::FindFor(PS))
	{
		if (Save.bHasStats) { Stats->ImportSave(Save.Stats); } // same HeroId: the hero keeps its leaderboard rows
		else { Stats->InitNewHero(); }
	}
	if (Save.bHasFreeRevives)
	{
		if (UDLDeathComponent* Death = UDLDeathComponent::FindFor(Hero)) { Death->SetFreeRevives(Save.FreeRevivesRemaining); }
	}
	if (Save.bHasGlider)
	{
		if (UDLGliderComponent* Glider = UDLGliderComponent::FindFor(Hero)) { Glider->LoadSaveData(Save.Glider); }
	}
}

// ============================================================================ save

UDLHeroSave* UDLHeroSaveSubsystem::BuildSave(const ADLHeroCharacter* Hero, FEntry& Entry) const
{
	APlayerState* PS = Hero ? Hero->GetPlayerState() : nullptr;
	if (!PS)
	{
		return nullptr; // without the PlayerState the components are unreachable: never write a hero without its bags
	}
	UDLHeroSave* Save = NewObject<UDLHeroSave>(const_cast<UDLHeroSaveSubsystem*>(this));
	Save->Version = CurrentSaveVersion;
	Save->AccountKey = Entry.AccountKey;
	Save->HeroSlot = Entry.HeroSlot;
	Save->CreatedUtcTicks = Entry.CreatedUtcTicks;
	Save->SavedUtcTicks = DLHeroSavePrivate::HeroSaveNowUtcTicks();
	Save->SaveCount = Entry.SaveCount + 1;

	Hero->WriteHeroSaveCore(Save->Core);

	if (const UDLDeathComponent* Death = UDLDeathComponent::FindFor(Hero))
	{
		Save->bHasFreeRevives = true;
		Save->FreeRevivesRemaining = Death->GetFreeRevives();
	}
	if (const UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(PS))
	{
		Save->bHasInventory = true;
		Save->Inventory = Inv->ExportSave();
	}
	if (const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(PS))
	{
		Save->bHasSkills = true;
		Save->Skills = Skills->ExportSave();
	}
	if (const UDLRelicBarComponent* Relics = UDLRelicBarComponent::FindFor(PS))
	{
		Save->bHasRelics = true;
		Save->Relics = Relics->ExportSave();
	}
	if (const UDLQuestComponent* Quests = UDLQuestComponent::FindFor(PS))
	{
		Save->bHasQuests = true;
		Save->Quests = Quests->ExportSave();
	}
	if (const UDLExplorationComponent* Explore = UDLExplorationComponent::FindFor(PS))
	{
		Save->bHasExploration = true;
		Save->Exploration = Explore->ExportSave();
	}
	if (const UDLHeroStatsComponent* Stats = UDLHeroStatsComponent::FindFor(PS))
	{
		Save->bHasStats = true;
		Save->Stats = Stats->ExportSave();
	}
	if (const UDLTitleComponent* Titles = UDLTitleComponent::FindFor(PS))
	{
		Save->bHasTitles = true;
		Save->Titles = Titles->ExportSave();
	}
	if (const UDLDungeonLockoutComponent* Lockouts = PS->FindComponentByClass<UDLDungeonLockoutComponent>())
	{
		Save->bHasLockouts = true;
		Save->Lockouts = Lockouts->GetEntries();
	}
	if (const UDLGliderComponent* Glider = UDLGliderComponent::FindFor(Hero))
	{
		Save->bHasGlider = true;
		Save->Glider = Glider->GetSaveData();
	}
	return Save;
}

bool UDLHeroSaveSubsystem::SaveEntry(const FString& Slot, FEntry& Entry, bool bAsync)
{
	const ADLHeroCharacter* Hero = Entry.Hero.Get();
	if (!Hero || Entry.bLoadFailed || Entry.bDeleted || Hero->IsDead() || !IsServer())
	{
		if (Entry.bLoadFailed && !bAsync)
		{
			UE_LOG(LogDLCore, Warning, TEXT("Hero save %s was not written: the file could not be read at load. Fix or rename it."), *Slot);
		}
		Entry.bSaveRequested = false;
		return false;
	}
	UDLHeroSave* Save = BuildSave(Hero, Entry);
	if (!Save)
	{
		return false;
	}
	TArray<uint8> Bytes;
	if (!UGameplayStatics::SaveGameToMemory(Save, Bytes))
	{
		UE_LOG(LogDLCore, Error, TEXT("Hero save %s: could not serialize."), *Slot);
		return false;
	}
	Entry.bSaveRequested = false;
	Entry.LastSaveTime = FPlatformTime::Seconds();
	Entry.SaveCount = Save->SaveCount;

	if (!bAsync)
	{
		// Shutdown / admin: wait for the write in flight, drop the older queued snapshot, write this one now.
		if (Entry.InFlight.IsValid()) { Entry.InFlight.Wait(); Entry.InFlight = TFuture<bool>(); }
		Entry.PendingBytes.Reset();
		Entry.bHasPending = false;
		const bool bOk = UGameplayStatics::SaveDataToSlot(Bytes, Slot, 0);
		if (!bOk) { UE_LOG(LogDLCore, Error, TEXT("Hero save %s failed (sync)."), *Slot); }
		return bOk;
	}
	if (Entry.InFlight.IsValid() && !Entry.InFlight.IsReady())
	{
		// One write per slot: the newest snapshot waits for the running one (older queued ones are dropped).
		Entry.PendingBytes = MoveTemp(Bytes);
		Entry.bHasPending = true;
		return true;
	}
	LaunchWrite(Entry, Slot, MoveTemp(Bytes));
	return true;
}

void UDLHeroSaveSubsystem::LaunchWrite(FEntry& Entry, const FString& Slot, TArray<uint8>&& Bytes)
{
	// Same work as UGameplayStatics::AsyncSaveGameToSlot (serialize on the game thread, write on a worker), but the
	// future lets shutdown and permadeath wait for it.
	Entry.PendingBytes.Reset();
	Entry.bHasPending = false;
	Entry.InFlight = Async(EAsyncExecution::ThreadPool, [Slot, Data = MoveTemp(Bytes)]()
	{
		return UGameplayStatics::SaveDataToSlot(Data, Slot, 0);
	});
}

void UDLHeroSaveSubsystem::FlushEntry(FEntry& Entry, const FString& Slot)
{
	if (Entry.InFlight.IsValid())
	{
		Entry.InFlight.Wait();
		if (!Entry.InFlight.Get()) { UE_LOG(LogDLCore, Error, TEXT("Hero save %s: a background write failed."), *Slot); }
		Entry.InFlight = TFuture<bool>();
	}
	if (Entry.bHasPending)
	{
		if (!Entry.bDeleted && !Entry.bLoadFailed && !UGameplayStatics::SaveDataToSlot(Entry.PendingBytes, Slot, 0))
		{
			UE_LOG(LogDLCore, Error, TEXT("Hero save %s failed (queued snapshot)."), *Slot);
		}
		Entry.PendingBytes.Reset();
		Entry.bHasPending = false;
	}
}

void UDLHeroSaveSubsystem::RequestSave(const ADLHeroCharacter* Hero)
{
	if (TSharedPtr<FEntry> E = FindEntry(Hero))
	{
		if (!E->bSaveRequested)
		{
			E->bSaveRequested = true;
			E->SaveRequestedAt = FPlatformTime::Seconds();
		}
	}
}

bool UDLHeroSaveSubsystem::SaveHero(const ADLHeroCharacter* Hero, bool bAsync)
{
	FString Slot;
	TSharedPtr<FEntry> E = FindEntry(Hero, &Slot);
	return E.IsValid() && SaveEntry(Slot, *E, bAsync);
}

void UDLHeroSaveSubsystem::HeroLeaving(const ADLHeroCharacter* Hero)
{
	FString Slot;
	TSharedPtr<FEntry> E = FindEntry(Hero, &Slot);
	if (!E.IsValid())
	{
		return;
	}
	if (SaveEntry(Slot, *E, true))
	{
		UE_LOG(LogDLCore, Log, TEXT("Hero save %s: saved on logout."), *Slot);
	}
	E->Hero.Reset(); // the entry stays until its write is done (Tick), so a quick relog waits for it
}

void UDLHeroSaveSubsystem::HeroPermadeath(const ADLHeroCharacter* Hero)
{
	FString Slot;
	TSharedPtr<FEntry> E = FindEntry(Hero, &Slot);
	if (!E.IsValid() || E->bDeleted)
	{
		return;
	}
	E->bDeleted = true;
	E->bSaveRequested = false;
	E->PendingBytes.Reset();
	E->bHasPending = false;
	if (E->InFlight.IsValid()) { E->InFlight.Wait(); E->InFlight = TFuture<bool>(); } // never let a late write resurrect it
	if (E->bLoadFailed)
	{
		UE_LOG(LogDLCore, Warning, TEXT("Hero save %s: permadeath of an unsaved session hero; the unreadable file is left as it is."), *Slot);
	}
	else if (UGameplayStatics::DoesSaveGameExist(Slot, 0) && !UGameplayStatics::DeleteGameInSlot(Slot, 0))
	{
		UE_LOG(LogDLCore, Error, TEXT("Hero save %s: permadeath but the record could not be deleted."), *Slot);
	}
	else
	{
		UE_LOG(LogDLCore, Log, TEXT("Hero save %s: permadeath, record deleted (nothing carries over)."), *Slot);
	}
	E->Hero.Reset();
}

int32 UDLHeroSaveSubsystem::SaveAll(bool bAsync)
{
	int32 Count = 0;
	for (TPair<FString, TSharedPtr<FEntry>>& It : Entries)
	{
		if (It.Value.IsValid() && It.Value->Hero.IsValid() && SaveEntry(It.Key, *It.Value, bAsync))
		{
			++Count;
		}
	}
	return Count;
}

void UDLHeroSaveSubsystem::Tick(float DeltaTime)
{
	if (!IsServer())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	for (auto It = Entries.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsValid()) { It.RemoveCurrent(); continue; }
		FEntry& E = *It.Value();
		if (E.InFlight.IsValid() && E.InFlight.IsReady())
		{
			const bool bOk = E.InFlight.Get();
			E.InFlight = TFuture<bool>();
			if (!bOk)
			{
				UE_LOG(LogDLCore, Warning, TEXT("Hero save %s: background write failed, retrying."), *It.Key());
				if (E.Hero.IsValid() && !E.bHasPending) { E.bSaveRequested = true; E.SaveRequestedAt = Now; }
			}
		}
		if (E.bHasPending && !E.InFlight.IsValid())
		{
			if (E.bDeleted || E.bLoadFailed) { E.PendingBytes.Reset(); E.bHasPending = false; }
			else { TArray<uint8> Bytes = MoveTemp(E.PendingBytes); LaunchWrite(E, It.Key(), MoveTemp(Bytes)); }
		}
		if (E.bSaveRequested && Now - E.SaveRequestedAt >= DLHeroSavePrivate::HeroSaveRequestDelaySeconds)
		{
			SaveEntry(It.Key(), E, true);
		}
		if (!E.Hero.IsValid() && !E.InFlight.IsValid() && !E.bHasPending)
		{
			It.RemoveCurrent(); // logged out / fell, and its last write is on disk
		}
	}
	if (Now - LastAutoSaveTime >= FMath::Max(15.f, UDLCoreSystemsSettings::Get()->HeroAutoSaveIntervalSeconds))
	{
		LastAutoSaveTime = Now;
		SaveAll(true);
	}
}

void UDLHeroSaveSubsystem::DumpInfo() const
{
	const double Now = FPlatformTime::Seconds();
	UE_LOG(LogDLCore, Display, TEXT("Hero saves: %d tracked slot(s), autosave every %.0f s, format v%d, %d hero slot(s) per account."),
		Entries.Num(), UDLCoreSystemsSettings::Get()->HeroAutoSaveIntervalSeconds, CurrentSaveVersion, FMath::Max(1, UDLCoreSystemsSettings::Get()->HeroSlotsPerAccount));
	for (const TPair<FString, TSharedPtr<FEntry>>& It : Entries)
	{
		if (!It.Value.IsValid()) { continue; }
		const FEntry& E = *It.Value;
		const ADLHeroCharacter* Hero = E.Hero.Get();
		const FString State = E.bLoadFailed ? TEXT("LOAD FAILED (not saving)") : E.bDeleted ? TEXT("deleted (permadeath)") : Hero ? TEXT("online") : TEXT("logged out");
		UE_LOG(LogDLCore, Display, TEXT("  %s  key=%s slot=%d  %s  hero=%s lvl %d  saves=%d  last=%s  writing=%d queued=%d requested=%d  file=%d"),
			*It.Key, *E.AccountKey, E.HeroSlot, *State,
			Hero ? *Hero->GetDisplayName() : TEXT("-"), Hero ? Hero->GetCharacterLevel() : 0, E.SaveCount,
			E.LastSaveTime > 0.0 ? *FString::Printf(TEXT("%.0f s ago"), Now - E.LastSaveTime) : TEXT("never"),
			E.InFlight.IsValid() ? 1 : 0, E.bHasPending ? 1 : 0, E.bSaveRequested ? 1 : 0,
			UGameplayStatics::DoesSaveGameExist(It.Key, 0) ? 1 : 0);
	}
}

// ============================================================================ console (server: listen/standalone, or ServerExec)

static FAutoConsoleCommandWithWorldAndArgs GDLHeroSaveSaveCmd(
	TEXT("DL.HeroSave.Save"),
	TEXT("DL.HeroSave.Save [PlayerIndex]: write the server hero save of every online hero (or one player) now, synchronously"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLHeroSaveSubsystem* Saves = UDLHeroSaveSubsystem::Get(World);
		if (!Saves)
		{
			UE_LOG(LogDLCore, Warning, TEXT("DL.HeroSave.Save: no hero save here (client, or bHeroSaveEnabled is off)."));
			return;
		}
		if (Args.Num() > 0)
		{
			const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
			const int32 Index = FCString::Atoi(*Args[0]);
			const APlayerState* PS = GS && GS->PlayerArray.IsValidIndex(Index) ? GS->PlayerArray[Index].Get() : nullptr;
			const ADLHeroCharacter* Hero = PS ? Cast<ADLHeroCharacter>(PS->GetPawn()) : nullptr;
			const bool bOk = Saves->SaveHero(Hero, false);
			UE_LOG(LogDLCore, Display, TEXT("DL.HeroSave.Save %d: %s"), Index, bOk ? TEXT("saved") : TEXT("not saved (no tracked living hero)"));
			return;
		}
		UE_LOG(LogDLCore, Display, TEXT("DL.HeroSave.Save: %d hero(es) saved."), Saves->SaveAll(false));
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLHeroSaveInfoCmd(
	TEXT("DL.HeroSave.Info"),
	TEXT("DL.HeroSave.Info: list tracked hero saves (slot file, account key, state, last save)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (const UDLHeroSaveSubsystem* Saves = UDLHeroSaveSubsystem::Get(World)) { Saves->DumpInfo(); }
		else { UE_LOG(LogDLCore, Warning, TEXT("DL.HeroSave.Info: no hero save here (client, or bHeroSaveEnabled is off).")); }
	}));
