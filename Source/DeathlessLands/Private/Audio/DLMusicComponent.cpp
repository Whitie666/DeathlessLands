#include "Audio/DLMusicComponent.h"
#include "Audio/DLAmbienceComponent.h"
#include "Audio/DLAudioSettings.h"
#include "Audio/DLAudioSubsystem.h"
#include "Audio/DLAudioUserSettings.h"
#include "Audio/DLSoundLibrary.h"
#include "AI/DLEnemyAITypes.h"
#include "AI/DLEnemyBrainComponent.h"
#include "Characters/DLEnemyCharacter.h"
#include "Characters/DLCharacterBase.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLExplorationComponent.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryRules.h"
#include "Breach/DLWorldEventsComponent.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/AudioComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/DataTable.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameplayTagsManager.h"
#include "Sound/SoundBase.h"

namespace DLAudioMusicPrivate
{
	constexpr float MusTickInterval = 0.5f;
	constexpr float MusRaidRadiusCm = 60000.f;   // 600 m around the raid announcement

	bool MusIsCombatState(EDLMusicState S)
	{
		return S == EDLMusicState::Combat || S == EDLMusicState::CombatElite || S == EDLMusicState::Boss || S == EDLMusicState::Breach;
	}

	EDLMusicState MusFallbackState(EDLMusicState S)
	{
		switch (S)
		{
		case EDLMusicState::Boss:        return EDLMusicState::CombatElite;
		case EDLMusicState::CombatElite: return EDLMusicState::Combat;
		case EDLMusicState::Breach:      return EDLMusicState::CombatElite;
		case EDLMusicState::Dungeon:     return EDLMusicState::Explore;
		case EDLMusicState::Town:        return EDLMusicState::Explore;
		default:                         return EDLMusicState::Silence;
		}
	}

	const TCHAR* MusSeasonName(EDLSeason S)
	{
		switch (S) { case EDLSeason::Spring: return TEXT("Spring"); case EDLSeason::Summer: return TEXT("Summer"); case EDLSeason::Fall: return TEXT("Fall"); default: return TEXT("Winter"); }
	}

	bool MusHasTag(const AActor* Pawn, const TCHAR* TagName)
	{
		const FGameplayTag Tag = UGameplayTagsManager::Get().RequestGameplayTag(FName(TagName), false);
		if (!Tag.IsValid() || !Pawn) { return false; }
		const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
		if (!ASC)
		{
			if (const APawn* P = Cast<APawn>(Pawn)) { ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(P->GetPlayerState()); }
		}
		return ASC && ASC->HasMatchingGameplayTag(Tag);
	}
}
using namespace DLAudioMusicPrivate;

UDLMusicComponent::UDLMusicComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = MusTickInterval;
	SetIsReplicatedByDefault(false);
}

void UDLMusicComponent::BeginPlay()
{
	Super::BeginPlay();
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	bLocal = PC && PC->IsLocalController() && GetNetMode() != NM_DedicatedServer;
	SetComponentTickEnabled(bLocal);
	if (!bLocal) { return; }

	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	for (TObjectPtr<UAudioComponent>* Slot : { &PlayerA, &PlayerB })
	{
		UAudioComponent* C = NewObject<UAudioComponent>(GetOwner(), NAME_None, RF_Transient);
		C->bAutoActivate = false;
		C->bAutoDestroy = false;
		C->bAllowSpatialization = false;
		C->bIsUISound = false;
		C->SoundClassOverride = A ? A->GetBusClass(EDLAudioBus::Music) : nullptr;
		C->RegisterComponent();
		C->OnAudioFinished.AddDynamic(this, &UDLMusicComponent::OnTrackFinished);
		*Slot = C;
	}
	BindWorldEvents();
}

void UDLMusicComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	for (UAudioComponent* C : { PlayerA.Get(), PlayerB.Get(), Heartbeat.Get() })
	{
		if (C) { C->Stop(); C->DestroyComponent(); }
	}
	if (TrackLoad.IsValid()) { TrackLoad->CancelHandle(); TrackLoad.Reset(); }
	if (UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this))
	{
		A->SetMixActive(this, EDLAudioMix::Combat, false);
		A->SetMixActive(this, EDLAudioMix::Downed, false);
	}
	if (UDLWorldEventsComponent* WE = UDLWorldEventsComponent::GetWorldEvents(this))
	{
		WE->OnAnnouncement.RemoveDynamic(this, &UDLMusicComponent::OnAnnouncement);
	}
	UnbindPlayerEvents();
	Super::EndPlay(Reason);
}

void UDLMusicComponent::BindPlayerEvents()
{
	if (!bLocal || bMenuMode) { return; }
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->PlayerState) { return; }
	// Bound on the local player's own components only: the host gets the server broadcast, a client its Client_ RPC broadcast.
	if (!BoundQuests.IsValid())
	{
		if (UDLQuestComponent* Quests = UDLQuestComponent::FindFor(PC))
		{
			Quests->OnQuestCompleted.AddUniqueDynamic(this, &UDLMusicComponent::OnQuestCompletedStinger);
			BoundQuests = Quests;
		}
	}
	if (!BoundExplore.IsValid())
	{
		if (UDLExplorationComponent* Explore = UDLExplorationComponent::FindFor(PC))
		{
			Explore->OnLocationDiscovered.AddUniqueDynamic(this, &UDLMusicComponent::OnLocationDiscoveredStinger);
			BoundExplore = Explore;
		}
	}
	if (!BoundInventory.IsValid())
	{
		// OnItemLooted is broadcast by the owning client's ClientLooted RPC (the host runs it locally).
		if (UDLInventoryComponent* Inventory = UDLInventoryComponent::FindFor(PC))
		{
			Inventory->OnItemLooted.AddUniqueDynamic(this, &UDLMusicComponent::OnItemLootedStinger);
			BoundInventory = Inventory;
		}
	}
}

void UDLMusicComponent::UnbindPlayerEvents()
{
	if (UDLQuestComponent* Quests = BoundQuests.Get())
	{
		Quests->OnQuestCompleted.RemoveDynamic(this, &UDLMusicComponent::OnQuestCompletedStinger);
	}
	if (UDLExplorationComponent* Explore = BoundExplore.Get())
	{
		Explore->OnLocationDiscovered.RemoveDynamic(this, &UDLMusicComponent::OnLocationDiscoveredStinger);
	}
	if (UDLInventoryComponent* Inventory = BoundInventory.Get())
	{
		Inventory->OnItemLooted.RemoveDynamic(this, &UDLMusicComponent::OnItemLootedStinger);
	}
	BoundQuests.Reset();
	BoundExplore.Reset();
	BoundInventory.Reset();
}

void UDLMusicComponent::OnQuestCompletedStinger(FName /*QuestId*/, int64 /*XP*/, int64 /*Gold*/, bool /*bRepeatable*/)
{
	PlayStinger(TEXT("Stinger.QuestComplete"));
}

void UDLMusicComponent::OnLocationDiscoveredStinger(FName /*LocationId*/, FText /*DisplayName*/, int64 /*XP*/, FName /*AchievementId*/)
{
	PlayStinger(TEXT("Stinger.Discover"));
}

void UDLMusicComponent::OnItemLootedStinger(const FDLInventoryEntry& Entry, int32 /*Count*/)
{
	UDLSoundLibrary::PlayLootPickedUp(this, (int32)UDLInventoryRules::GetEntryRarity(Entry)); // g3 (R5): Loot.Pickup.<Rarity>
	if (UDLInventoryRules::GetEntryRarity(Entry) >= EDLRarity::Legendary)
	{
		PlayStinger(TEXT("Stinger.Legendary"));
	}
}

void UDLMusicComponent::UpdateHeroFeedback()
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const ADLCharacterBase* HeroChar = Cast<ADLCharacterBase>(PC ? PC->GetPawn() : nullptr);
	if (!HeroChar || bMenuMode)
	{
		if (Heartbeat) { SetHealthFraction(1.f); }
		LevelWatchPawn.Reset();
		return;
	}

	// Low-HP heartbeat (below 25%); Fraction 0 (dead) stops it.
	SetHealthFraction(HeroChar->IsDead() ? 0.f : HeroChar->GetHealth() / FMath::Max(1.f, HeroChar->GetMaxHealth()));

	// Level-up stinger from the replicated level. A new pawn (respawn, new hero, late replication of a loaded
	// hero's level) is watched for a few seconds first so it does not count as a level up.
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const int32 HeroLevelNow = HeroChar->GetCharacterLevel();
	if (LevelWatchPawn.Get() != HeroChar)
	{
		LevelWatchPawn = HeroChar;
		LastSeenHeroLevel = HeroLevelNow;
		LevelWatchStart = Now;
		return;
	}
	if (HeroLevelNow > LastSeenHeroLevel && Now - LevelWatchStart > 3.0)
	{
		PlayStinger(TEXT("Stinger.LevelUp"));
		UDLSoundLibrary::PlayUISound(this, TEXT("UI.LevelUp")); // g3 (R5): HUD level-up sound
	}
	LastSeenHeroLevel = HeroLevelNow;
}

void UDLMusicComponent::BindWorldEvents()
{
	if (bWorldEventsBound) { return; }
	if (UDLWorldEventsComponent* WE = UDLWorldEventsComponent::GetWorldEvents(this))   // GameState may arrive late on clients
	{
		WE->OnAnnouncement.AddUniqueDynamic(this, &UDLMusicComponent::OnAnnouncement);
		bWorldEventsBound = true;
	}
}

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------
void UDLMusicComponent::ScanEnemies(bool& bCombat, bool& bElite, bool& bBoss) const
{
	bCombat = bElite = bBoss = false;
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const APawn* Me = PC ? PC->GetPawn() : nullptr;
	if (!Me) { return; }
	const UDLAudioSettings* S = UDLAudioSettings::Get();
	const FVector Loc = Me->GetActorLocation();

	TArray<FOverlapResult> Hits;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLMusicScan), false, Me);
	GetWorld()->OverlapMultiByObjectType(Hits, Loc, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeSphere(FMath::Max(S->BossScanRadius, S->CombatScanRadius)), Params);

	TSet<const AActor*> Seen;
	for (const FOverlapResult& H : Hits)
	{
		const AActor* Actor = H.GetActor();
		if (!Actor || Seen.Contains(Actor)) { continue; }
		Seen.Add(Actor);
		EDLEnemyRank ScanRank = EDLEnemyRank::Normal;
		if (const UDLEnemyBrainComponent* Brain = Actor->FindComponentByClass<UDLEnemyBrainComponent>())
		{
			if (Brain->GetAIState() != EDLEnemyAIState::Combat) { continue; }
			// Only fights against players (you or someone next to you), not enemy-vs-pet skirmishes far away.
			const APawn* Target = Cast<APawn>(Brain->GetCurrentTarget());
			if (!Target || !Target->GetPlayerState()) { continue; }
			ScanRank = Brain->GetRank();
		}
		else if (const ADLEnemyCharacter* ProtoEnemy = Cast<ADLEnemyCharacter>(Actor))
		{
			// Prototype enemies (no pack brain): bAggroed and Rank replicate; they only ever fight heroes.
			if (!ProtoEnemy->IsAggroed() || ProtoEnemy->IsDead()) { continue; }
			ScanRank = ProtoEnemy->GetRank();
		}
		else
		{
			continue;
		}
		if (ScanRank == EDLEnemyRank::Critter) { continue; }

		const float Dist = FVector::Dist(Loc, Actor->GetActorLocation());
		if (ScanRank == EDLEnemyRank::Boss && Dist <= S->BossScanRadius) { bBoss = true; }
		if (Dist <= S->CombatScanRadius)
		{
			bCombat = true;
			if (ScanRank == EDLEnemyRank::Elite || ScanRank == EDLEnemyRank::Named) { bElite = true; }
		}
	}
}

EDLMusicState UDLMusicComponent::EvaluateState(FName& OutRegionKey)
{
	OutRegionKey = TEXT("R_Any");
	if (bMenuMode) { return EDLMusicState::Menu; }

	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const APawn* Me = PC ? PC->GetPawn() : nullptr;
	const UDLAmbienceComponent* Amb = GetOwner()->FindComponentByClass<UDLAmbienceComponent>();
	const FDLAmbienceZoneRow* Zone = Amb ? Amb->GetCurrentRow() : nullptr;

	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	if (Env && (Me || (PC && PC->PlayerCameraManager)))
	{
		OutRegionKey = Env->GetRegionAt(Me ? Me->GetActorLocation() : PC->PlayerCameraManager->GetCameraLocation());
	}
	if (Zone && !Zone->MusicRegion.IsNone()) { OutRegionKey = Zone->MusicRegion; }

	if (ForcedState != EDLMusicState::Silence) { return ForcedState; }
	if (!Me) { return EDLMusicState::Silence; }
	if (MusHasTag(Me, TEXT("State.Dead"))) { return EDLMusicState::Dead; }
	if (MusHasTag(Me, TEXT("State.Downed"))) { return EDLMusicState::Downed; }

	bool bCombat = false, bElite = false, bBoss = false;
	ScanEnemies(bCombat, bElite, bBoss);
	bCombat |= MusHasTag(Me, TEXT("State.InCombat"));

	const double Now = GetWorld()->GetTimeSeconds();
	const float Hang = UDLAudioSettings::Get()->CombatHangTime;
	if (bCombat || bBoss) { LastCombatTime = Now; }
	if (bElite) { LastEliteTime = Now; }

	const UDLAudioUserSettings* U = UDLAudioUserSettings::GetAudioUserSettings();
	const bool bCombatMusic = !U || U->bCombatMusic;
	// Raid music from the replicated world-event markers: covers several raids at once and players who joined after
	// the horn (the announcements are one-off multicasts). The announced location is the fallback without markers.
	bool bRaidHere = false;
	if (const UDLWorldEventsComponent* RaidEvents = UDLWorldEventsComponent::GetWorldEvents(this))
	{
		for (const FDLWorldEventMarker& RaidMarker : RaidEvents->GetMarkers())
		{
			const EDLRaidPhase RaidPhase = static_cast<EDLRaidPhase>(RaidMarker.Phase);
			if (RaidMarker.Kind == EDLWorldEventKind::TownRaid && (RaidPhase == EDLRaidPhase::Warning || RaidPhase == EDLRaidPhase::Waves)
				&& FVector::Dist(Me->GetActorLocation(), FVector(RaidMarker.Location)) < MusRaidRadiusCm)
			{
				bRaidHere = true;
				break;
			}
		}
	}
	else
	{
		bRaidHere = bRaidActive && FVector::Dist(Me->GetActorLocation(), RaidLocation) < MusRaidRadiusCm;
	}

	if (bCombatMusic)
	{
		if (bBoss) { return EDLMusicState::Boss; }
		if (bRaidHere) { return EDLMusicState::Breach; }
		if (Now - LastEliteTime < Hang) { return EDLMusicState::CombatElite; }
		if (Now - LastCombatTime < Hang) { return EDLMusicState::Combat; }
	}
	if (Zone && Zone->bIsDungeon) { return EDLMusicState::Dungeon; }
	if (Zone && Zone->bIsTown) { return EDLMusicState::Town; }
	return EDLMusicState::Explore;
}

const FDLMusicRow* UDLMusicComponent::FindRow(FName RegionKey, EDLMusicState InState, bool bNight, FName Season, FName& OutRowName) const
{
	const UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	const UDataTable* T = A ? A->GetRegionMusic() : nullptr;
	if (!T) { return nullptr; }

	for (EDLMusicState S = InState; S != EDLMusicState::Silence; S = MusFallbackState(S))
	{
		const FDLMusicRow* Best = nullptr;
		int32 BestScore = -1;
		T->ForeachRow<FDLMusicRow>(TEXT("Music"), [&](const FName& Name, const FDLMusicRow& Row)
		{
			if (Row.State != S || Row.Tracks.Num() == 0) { return; }
			int32 Score = 0;
			if (Row.Region == RegionKey) { Score += 100; } else if (Row.Region != TEXT("R_Any")) { return; }
			if (Row.TimeOfDay == (bNight ? TEXT("Night") : TEXT("Day"))) { Score += 10; } else if (Row.TimeOfDay != TEXT("Any")) { return; }
			if (Row.Season == Season) { Score += 5; } else if (Row.Season != TEXT("Any")) { return; }
			if (Score > BestScore) { Best = &Row; BestScore = Score; OutRowName = Name; }
		});
		if (Best) { return Best; }
		if (S == EDLMusicState::Downed || S == EDLMusicState::Dead || S == EDLMusicState::Menu) { break; }
	}
	OutRowName = NAME_None;
	return nullptr;
}

// ---------------------------------------------------------------------------
// Playback
// ---------------------------------------------------------------------------
void UDLMusicComponent::SwitchTo(const FDLMusicRow* Row, FName RowName)
{
	if (RowName == CurrentRowName) { return; }
	UAudioComponent* Active = bAIsActive ? PlayerA : PlayerB;
	const float FadeOut = CurrentRow ? CurrentRow->FadeOut : 2.f;
	// Coming out of combat fades faster into a short silence, which feels like the fight "ending".
	if (Active && Active->IsPlaying()) { Active->FadeOut(FadeOut, 0.f); }
	if (TrackLoad.IsValid()) { TrackLoad->CancelHandle(); TrackLoad.Reset(); }

	CurrentRow = Row;
	CurrentRowName = RowName;
	LastTrackIndex = INDEX_NONE;
	GapLeft = -1.f;
	if (!Row) { return; }

	// Back to exploring after a fight: let the silence breathe first.
	if (!MusIsCombatState(State) && Row->GapMax > 0.f && Row->State == EDLMusicState::Explore)
	{
		GapLeft = FMath::FRandRange(3.f, 8.f);
		return;
	}
	StartTrack(Row);
}

void UDLMusicComponent::StartTrack(const FDLMusicRow* Row)
{
	if (!Row || Row->Tracks.Num() == 0) { return; }
	int32 Idx = FMath::RandRange(0, Row->Tracks.Num() - 1);
	if (Row->Tracks.Num() > 1 && Idx == LastTrackIndex) { Idx = (Idx + 1) % Row->Tracks.Num(); }
	LastTrackIndex = Idx;

	const TSoftObjectPtr<USoundBase>& Track = Row->Tracks[Idx];
	if (USoundBase* Loaded = Track.Get()) { PlayLoaded(Loaded, Row); return; }

	const FName WantRow = CurrentRowName;
	TWeakObjectPtr<UDLMusicComponent> WeakThis(this);
	const FSoftObjectPath Path = Track.ToSoftObjectPath();
	TrackLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(Path, FStreamableDelegate::CreateLambda([WeakThis, WantRow, Path]()
	{
		UDLMusicComponent* Self = WeakThis.Get();
		if (!Self || Self->CurrentRowName != WantRow) { return; }
		if (USoundBase* S = Cast<USoundBase>(Path.ResolveObject())) { Self->PlayLoaded(S, Self->CurrentRow); }
	}));
}

void UDLMusicComponent::PlayLoaded(USoundBase* Sound, const FDLMusicRow* Row)
{
	if (!Sound || !Row) { return; }
	bAIsActive = !bAIsActive;
	UAudioComponent* C = bAIsActive ? PlayerA : PlayerB;
	if (!C) { return; }
	C->Stop();
	C->SetSound(Sound);
	C->SetVolumeMultiplier(Row->Volume);
	const float Duration = Sound->GetDuration();
	const float Start = (Row->bRandomStart && Duration > 0.f && Duration < INDEFINITELY_LOOPING_DURATION) ? FMath::FRandRange(0.f, Duration * 0.6f) : 0.f;
	C->FadeIn(Row->FadeIn, FPlatformTime::Seconds() < DuckUntil ? 0.35f : 1.f, Start);
}

void UDLMusicComponent::OnTrackFinished()
{
	UAudioComponent* Active = bAIsActive ? PlayerA : PlayerB;
	if (!CurrentRow || (Active && Active->IsPlaying())) { return; }   // the faded-out old player finishing is not our cue
	// A gap is already running (e.g. the short 3-8 s after combat) or the next track is loading: a finish event from
	// a player that was faded out must not replace that gap or start a second track.
	if (GapLeft > 0.f || (TrackLoad.IsValid() && TrackLoad->IsLoadingInProgress())) { return; }
	GapLeft = (CurrentRow->GapMax > 0.f) ? FMath::FRandRange(CurrentRow->GapMin, CurrentRow->GapMax) : 0.f;
	if (GapLeft <= 0.f) { GapLeft = -1.f; StartTrack(CurrentRow); }
}

void UDLMusicComponent::PlayStinger(FName Slot, float DuckTo)
{
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	if (!A) { return; }
	UAudioComponent* S = A->SpawnSlot2D(this, Slot);
	if (!S || !S->Sound) { return; }
	const float Dur = FMath::Min(S->Sound->GetDuration(), 12.f);
	DuckUntil = FPlatformTime::Seconds() + Dur;
	for (UAudioComponent* C : { PlayerA.Get(), PlayerB.Get() }) { if (C && C->IsPlaying()) { C->AdjustVolume(0.3f, DuckTo); } }
}

void UDLMusicComponent::SetHealthFraction(float Fraction)
{
	HealthFraction = Fraction;
	const UDLAudioUserSettings* U = UDLAudioUserSettings::GetAudioUserSettings();
	const bool bWant = U && U->bLowHealthHeartbeat && Fraction > 0.f && Fraction < 0.25f && State != EDLMusicState::Dead;
	if (bWant && !Heartbeat)
	{
		if (UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this)) { Heartbeat = A->SpawnSlot2D(this, TEXT("Hero.Heartbeat"), 1.f, 0.5f); }
	}
	if (Heartbeat)
	{
		if (!bWant) { Heartbeat->bAutoDestroy = true; Heartbeat->FadeOut(1.f, 0.f); Heartbeat = nullptr; }
		else { Heartbeat->SetVolumeMultiplier(FMath::GetMappedRangeValueClamped(FVector2D(0.25f, 0.05f), FVector2D(0.3f, 1.f), Fraction)); }
	}
}

void UDLMusicComponent::SetMenuMode(bool bMenu)
{
	bMenuMode = bMenu;
	LastKey.Reset();
}

void UDLMusicComponent::OnAnnouncement(EDLWorldAnnouncement Kind, const FText& Text, FVector Location)
{
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	switch (Kind)
	{
	case EDLWorldAnnouncement::RaidHorn:
		bRaidActive = true; RaidLocation = Location;
		if (A) { A->PlaySlot2D(this, TEXT("World.Horn.Raid")); }
		break;
	case EDLWorldAnnouncement::MarchArrived:
	case EDLWorldAnnouncement::WaveIncoming:
		bRaidActive = true; RaidLocation = Location; break;
	case EDLWorldAnnouncement::MarchBegun:        if (A) { A->PlaySlot2D(this, TEXT("World.Horn.March")); } break;
	case EDLWorldAnnouncement::RaidVictory:       bRaidActive = false; PlayStinger(TEXT("Stinger.Victory")); break;
	case EDLWorldAnnouncement::RaidDefeat:        bRaidActive = false; PlayStinger(TEXT("Stinger.Defeat")); break;
	case EDLWorldAnnouncement::TownRestored:      bRaidActive = false; break;
	case EDLWorldAnnouncement::BreachOpened:      PlayStinger(TEXT("Stinger.Breach.Opened"), 0.6f); break;
	case EDLWorldAnnouncement::RankedBreachOpened: PlayStinger(TEXT("Stinger.Breach.Ranked")); break;
	case EDLWorldAnnouncement::BreachCleared:     PlayStinger(TEXT("Stinger.Breach.Cleared")); break;
	case EDLWorldAnnouncement::RareBossAppeared:  PlayStinger(TEXT("Stinger.RareBoss")); break;
	case EDLWorldAnnouncement::WorldBossWarning:  PlayStinger(TEXT("Stinger.WorldBoss.Warning")); break;
	case EDLWorldAnnouncement::WorldBossAppeared: PlayStinger(TEXT("Stinger.WorldBoss")); break;
	case EDLWorldAnnouncement::BuildingRuined:    if (A) { A->PlaySlotAtLocation(this, TEXT("World.Building.Collapse"), Location); } break;
	default: break;
	}
}

void UDLMusicComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	BindWorldEvents();
	BindPlayerEvents();
	UpdateHeroFeedback();
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	if (!A) { return; }

	FName RegionKey;
	const EDLMusicState NewState = EvaluateState(RegionKey);
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	const bool bNight = Env && Env->IsNight();
	const FName Season = Env ? FName(MusSeasonName(Env->GetSeason())) : FName(TEXT("Any"));

	if (NewState != State)
	{
		const EDLMusicState Old = State;
		State = NewState;
		if (Old == EDLMusicState::Boss && NewState != EDLMusicState::Dead && NewState != EDLMusicState::Downed) { PlayStinger(TEXT("Stinger.Victory")); }
		if (NewState == EDLMusicState::Dead) { PlayStinger(TEXT("Stinger.Death"), 0.f); }
		if (NewState == EDLMusicState::Downed) { PlayStinger(TEXT("Stinger.Downed"), 0.2f); }
		if (NewState == EDLMusicState::Boss) { A->PlaySlot2D(this, TEXT("Stinger.Boss.Engage")); }

		const bool bCombatNow = MusIsCombatState(NewState);
		if (bCombatNow != bCombatMixOn) { A->SetMixActive(this, EDLAudioMix::Combat, bCombatNow); bCombatMixOn = bCombatNow; }
		const bool bDownedNow = NewState == EDLMusicState::Downed;
		if (bDownedNow != bDownedMixOn) { A->SetMixActive(this, EDLAudioMix::Downed, bDownedNow); bDownedMixOn = bDownedNow; }
		OnMusicStateChanged.Broadcast(Old, NewState);
	}

	// Re-pick the row only when something that selects it changed.
	const FString Key = FString::Printf(TEXT("%s|%d|%d|%s"), *RegionKey.ToString(), static_cast<int32>(State), bNight ? 1 : 0, *Season.ToString());
	if (Key != LastKey)
	{
		LastKey = Key;
		FName RowName;
		const FDLMusicRow* Row = FindRow(RegionKey, State, bNight, Season, RowName);
		SwitchTo(Row, RowName);
	}

	// Silent gap between exploration tracks.
	if (GapLeft > 0.f)
	{
		GapLeft -= DeltaTime;
		if (GapLeft <= 0.f) { GapLeft = -1.f; StartTrack(CurrentRow); }
	}

	// Un-duck after a stinger.
	if (DuckUntil > 0.0 && FPlatformTime::Seconds() >= DuckUntil)
	{
		DuckUntil = 0.0;
		for (UAudioComponent* C : { PlayerA.Get(), PlayerB.Get() }) { if (C && C->IsPlaying() && C == (bAIsActive ? PlayerA : PlayerB)) { C->AdjustVolume(1.5f, 1.f); } }
	}
}

FString UDLMusicComponent::GetDebugString() const
{
	const UAudioComponent* Active = bAIsActive ? PlayerA.Get() : PlayerB.Get();
	return FString::Printf(TEXT("Music %s | Row %s | Track %s | Gap %.1f | Raid %d"),
		*StaticEnum<EDLMusicState>()->GetNameStringByValue(static_cast<int64>(State)), *CurrentRowName.ToString(),
		Active && Active->Sound ? *Active->Sound->GetName() : TEXT("-"), GapLeft, bRaidActive ? 1 : 0);
}
