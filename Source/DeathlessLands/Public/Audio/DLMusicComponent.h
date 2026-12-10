// Adaptive music for the local player. Add to the PlayerController BP next to UDLAmbienceComponent.
// Every 0.5 s it picks a state (Explore, Town, Dungeon, Combat, CombatElite, Breach, Boss, Downed, Dead) and a
// region key, finds the DT_RegionMusic row, and crossfades between two music players. Explore/Town tracks play
// with silent gaps between them. Stingers (level up, discovery, legendary drop, victory) duck the music briefly.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Audio/DLAudioTypes.h"
#include "Breach/DLBreachTypes.h"   // EDLWorldAnnouncement (breaches pack)
#include "Inventory/DLInventoryTypes.h" // FDLInventoryEntry (legendary loot stinger)
#include "DLMusicComponent.generated.h"

class UAudioComponent;
class UDLAmbienceComponent;
class UDLQuestComponent;
class UDLExplorationComponent;
class UDLInventoryComponent;
class APawn;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnMusicStateChanged, EDLMusicState, OldState, EDLMusicState, NewState);

UCLASS(ClassGroup = (Audio), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLMusicComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLMusicComponent();

	/** Stinger.LevelUp, Stinger.Discover, Stinger.QuestComplete, Stinger.Legendary, Stinger.Victory ... (DT_SoundSlots). */
	UFUNCTION(BlueprintCallable, Category = "Music")
	void PlayStinger(FName Slot, float DuckTo = 0.35f);

	/** Called by the HUD with the hero's health fraction; drives the low-HP heartbeat (below 25%). */
	UFUNCTION(BlueprintCallable, Category = "Music")
	void SetHealthFraction(float Fraction);

	/** Main menu / character creator: plays the R_Any Menu row (Ashes of Hearthmere). */
	UFUNCTION(BlueprintCallable, Category = "Music")
	void SetMenuMode(bool bMenu);

	/** Force a state for testing (DL.Audio.MusicState). Silence = automatic again. */
	UFUNCTION(BlueprintCallable, Category = "Music")
	void ForceState(EDLMusicState NewState) { ForcedState = NewState; }

	UFUNCTION(BlueprintPure, Category = "Music") EDLMusicState GetState() const { return State; }
	UFUNCTION(BlueprintPure, Category = "Music") FName GetCurrentRowName() const { return CurrentRowName; }

	UPROPERTY(BlueprintAssignable, Category = "Music") FDLOnMusicStateChanged OnMusicStateChanged;

	FString GetDebugString() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION() void OnTrackFinished();
	UFUNCTION() void OnAnnouncement(EDLWorldAnnouncement Kind, const FText& Text, FVector Location);
	UFUNCTION() void OnQuestCompletedStinger(FName QuestId, int64 XP, int64 Gold, bool bRepeatable);
	UFUNCTION() void OnLocationDiscoveredStinger(FName LocationId, FText DisplayName, int64 XP, FName AchievementId);
	UFUNCTION() void OnItemLootedStinger(const FDLInventoryEntry& Entry, int32 Count);

private:
	EDLMusicState EvaluateState(FName& OutRegionKey);
	const FDLMusicRow* FindRow(FName RegionKey, EDLMusicState InState, bool bNight, FName Season, FName& OutRowName) const;
	void SwitchTo(const FDLMusicRow* Row, FName RowName);
	void StartTrack(const FDLMusicRow* Row);
	void PlayLoaded(USoundBase* Sound, const FDLMusicRow* Row);
	void ScanEnemies(bool& bCombat, bool& bElite, bool& bBoss) const;
	void BindWorldEvents();
	/** Local player's quest/exploration components (PlayerState arrives late on clients). */
	void BindPlayerEvents();
	void UnbindPlayerEvents();
	/** Heartbeat from the hero's health, level-up stinger from its replicated level. */
	void UpdateHeroFeedback();

	UPROPERTY() TObjectPtr<UAudioComponent> PlayerA;
	UPROPERTY() TObjectPtr<UAudioComponent> PlayerB;
	UPROPERTY() TObjectPtr<UAudioComponent> Heartbeat;
	bool bAIsActive = true;

	EDLMusicState State = EDLMusicState::Silence;
	EDLMusicState ForcedState = EDLMusicState::Silence;
	FName CurrentRowName;
	const FDLMusicRow* CurrentRow = nullptr;
	int32 LastTrackIndex = INDEX_NONE;
	float GapLeft = -1.f;           // >0 = waiting in a silent gap
	double LastCombatTime = -1000.0;
	double LastEliteTime = -1000.0;
	FString LastKey;
	double DuckUntil = 0.0;
	float CurrentVolume = 1.f;
	bool bMenuMode = false;
	bool bCombatMixOn = false;
	bool bDownedMixOn = false;
	bool bLocal = false;
	bool bBossWasActive = false;
	bool bWorldEventsBound = false;
	TWeakObjectPtr<UDLQuestComponent> BoundQuests;
	TWeakObjectPtr<UDLExplorationComponent> BoundExplore;
	TWeakObjectPtr<UDLInventoryComponent> BoundInventory;
	TWeakObjectPtr<const APawn> LevelWatchPawn;
	int32 LastSeenHeroLevel = 0;
	double LevelWatchStart = 0.0;
	FVector RaidLocation = FVector::ZeroVector;
	bool bRaidActive = false;
	float HealthFraction = 1.f;
	TSharedPtr<FStreamableHandle> TrackLoad;
};
