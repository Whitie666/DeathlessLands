// Server-only hero save (Whitie 4 Dec, decision 2): one save file per Epic account + hero slot, written ONLY by the
// server process (dedicated server, listen host or Play Solo). Clients never write or send hero data; the client keeps
// only its character-creator look (DLCreatorSave), which the hero travels with (?DLHero) and which is stored here too.
//
// Key: the EOS ProductUserId from the player's UniqueNetId ("EpicAccountId|ProductUserId" -> the part after '|'),
// else the whole UniqueNetId string (PIE / LAN / NULL subsystem), else "local:<player name>". Slot file name:
// <HeroSaveSlotPrefix>[PIE|Solo]_<MD5 of the key>_<hero slot>, so Play Solo and PIE never touch the server's heroes.
//
// What is saved: level / XP, creator look + name, the prototype kit and gear, the pack PlayerState components
// (inventory + equipment + gold, skills/cards, relic bar, quest log, fog/discoveries/waystones (Return Spell towns)/
// achievements, hero stats + titles, dungeon lockouts), the glider and the free revive count.
// When: on hero init it loads (ADLHeroCharacter::InitializeHero, after the PlayerState wipe), then saves every
// HeroAutoSaveIntervalSeconds, ~2 s after a level-up or quest completion, on logout (PawnLeavingGame) and
// synchronously on world teardown / shutdown. One write per slot in flight; later snapshots queue behind it.
// Permadeath (also logout while downed) deletes the record, so nothing carries over. Leaderboards and the Hall of the
// Fallen (DLSocialRecords) are not touched.
// An existing file that cannot be read (or is from a newer build) is never overwritten this session (bLoadFailed).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "Async/Future.h"
#include "Core/DLTypes.h"
#include "Inventory/DLInventoryTypes.h"
#include "Abilities/DLAbilityTypes.h"
#include "Abilities/DLRelicBarComponent.h"
#include "Quests/DLQuestSystemTypes.h"
#include "Social/DLSocialTypes.h"
#include "Social/DLHeroStatsComponent.h"
#include "Crafting/DLDungeonLockoutComponent.h"
#include "Traversal/DLGliderComponent.h"
#include "DLHeroSaveSubsystem.generated.h"

class ADLHeroCharacter;
class AController;
class APlayerState;

/** The prototype hero part (lives on ADLHeroCharacter): look, level, kit and gear. */
USTRUCT()
struct FDLHeroSaveCore
{
	GENERATED_BODY()

	UPROPERTY() FString HeroName;
	/** FDLAppearance::Encode() of the creator look this hero was made with (the ?DLHero option). */
	UPROPERTY() FString AppearanceEncoded;
	UPROPERTY() bool bFemaleBody = false;
	UPROPERTY() EDLWeaponType StartArchetype = EDLWeaponType::None;
	UPROPERTY() int32 Level = 1;
	/** XP into the current level (DLBalance curve). Restored as is: not a grant, so no second XP path. */
	UPROPERTY() int32 XP = 0;
	UPROPERTY() TArray<FName> PersonalSkillKit;
	UPROPERTY() FName UltimateSkill;
	UPROPERTY() TArray<FDLItem> Equipped;
	UPROPERTY() TArray<FDLItem> Inventory;
	/** Life / mana fraction at save time (offline nothing heals). */
	UPROPERTY() float HealthFraction = 1.f;
	UPROPERTY() float ManaFraction = 1.f;
};

UCLASS()
class DEATHLESSLANDS_API UDLHeroSave : public USaveGame
{
	GENERATED_BODY()
public:
	/** Bump UDLHeroSaveSubsystem::CurrentSaveVersion and migrate in the loader when the layout changes. */
	UPROPERTY() int32 Version = 1;
	UPROPERTY() FString AccountKey;
	UPROPERTY() int32 HeroSlot = 0;
	UPROPERTY() int64 CreatedUtcTicks = 0;
	UPROPERTY() int64 SavedUtcTicks = 0;
	UPROPERTY() int32 SaveCount = 0;

	UPROPERTY() FDLHeroSaveCore Core;

	UPROPERTY() bool bHasFreeRevives = false;
	/** Free revives left this life (0 = the free revive was used). */
	UPROPERTY() int32 FreeRevivesRemaining = 1;

	UPROPERTY() bool bHasInventory = false;
	UPROPERTY() FDLInventorySaveData Inventory;     // bags, equipment, gold
	UPROPERTY() bool bHasSkills = false;
	UPROPERTY() FDLSkillSaveData Skills;            // learned skills, card picks, pending drafts
	UPROPERTY() bool bHasRelics = false;
	UPROPERTY() TArray<FDLRelicSlot> Relics;
	UPROPERTY() bool bHasQuests = false;
	UPROPERTY() FDLQuestSaveData Quests;
	UPROPERTY() bool bHasExploration = false;
	UPROPERTY() FDLExplorationSaveData Exploration; // fog, discoveries, waystones (Return Spell), achievements
	UPROPERTY() bool bHasStats = false;
	UPROPERTY() FDLHeroStatsSaveData Stats;         // HeroId (leaderboards), per-hero stats
	UPROPERTY() bool bHasTitles = false;
	UPROPERTY() FDLTitleSaveData Titles;
	UPROPERTY() bool bHasLockouts = false;
	UPROPERTY() TArray<FDLLockoutEntry> Lockouts;
	UPROPERTY() bool bHasGlider = false;
	UPROPERTY() FDLGliderSaveData Glider;
};

UCLASS()
class DEATHLESSLANDS_API UDLHeroSaveSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	static constexpr int32 CurrentSaveVersion = 1;

	/** nullptr on clients (never a client-side write) and when hero saves are turned off. */
	static UDLHeroSaveSubsystem* Get(const UObject* WorldContext);
	/** Epic ProductUserId, else the UniqueNetId string, else "local:<player name>". */
	static FString AccountKeyOf(const APlayerState* PS);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject: finished writes, delayed saves, autosave.
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLHeroSaveSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return Entries.Num() > 0; }
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }

	/** Hero slot the player asked for (?DLHeroSlot=N on the join URL), clamped to HeroSlotsPerAccount. */
	int32 HeroSlotOf(const AController* Controller) const;
	FString SlotNameFor(const FString& AccountKey, int32 HeroSlot) const;

	/**
	 * Server, ADLHeroCharacter::InitializeHero: registers the hero and loads its record. Returns the saved hero, or
	 * nullptr for a new hero (no record) or an unreadable record (which is then never overwritten this session).
	 * The returned object is only valid during the call that asked for it.
	 */
	const UDLHeroSave* BeginHero(ADLHeroCharacter* Hero);
	/** Server, after the PlayerState wipe: imports the pack components, free revives and the glider. */
	void ApplyLoadedHero(ADLHeroCharacter* Hero, const UDLHeroSave& Save);

	/** Save this hero in ~2 s (coalesced): level-up, quest completed, new hero. */
	void RequestSave(const ADLHeroCharacter* Hero);
	/** Save now. Async writes one file per slot at a time; sync waits for that write first. */
	bool SaveHero(const ADLHeroCharacter* Hero, bool bAsync);
	/** Logout (ADLPlayerController::PawnLeavingGame): final save, then the hero is no longer tracked. */
	void HeroLeaving(const ADLHeroCharacter* Hero);
	/** Permadeath: deletes the record (nothing carries over). */
	void HeroPermadeath(const ADLHeroCharacter* Hero);
	/** Saves every tracked living hero. Returns how many snapshots were written or queued. */
	int32 SaveAll(bool bAsync);
	/** DL.HeroSave.Info */
	void DumpInfo() const;

private:
	struct FEntry
	{
		TWeakObjectPtr<ADLHeroCharacter> Hero;
		FString AccountKey;
		int32 HeroSlot = 0;
		/** The file exists but could not be read: never write over it this session. */
		bool bLoadFailed = false;
		/** Permadeath deleted the record: no more writes until a new hero begins on this slot. */
		bool bDeleted = false;
		bool bSaveRequested = false;
		double SaveRequestedAt = 0.0;
		double LastSaveTime = 0.0;
		int64 CreatedUtcTicks = 0;
		int32 SaveCount = 0;
		TFuture<bool> InFlight;
		TArray<uint8> PendingBytes;
		bool bHasPending = false;
	};

	bool IsServer() const;
	TSharedPtr<FEntry> FindEntry(const ADLHeroCharacter* Hero, FString* OutSlot = nullptr) const;
	UDLHeroSave* BuildSave(const ADLHeroCharacter* Hero, FEntry& Entry) const;
	bool SaveEntry(const FString& Slot, FEntry& Entry, bool bAsync);
	void LaunchWrite(FEntry& Entry, const FString& Slot, TArray<uint8>&& Bytes);
	/** Waits for the write in flight and writes the queued snapshot synchronously. */
	void FlushEntry(FEntry& Entry, const FString& Slot);
	void HandleWorldBeginTearDown(UWorld* InWorld);

	TMap<FString, TSharedPtr<FEntry>> Entries;   // by slot name
	UPROPERTY(Transient) TObjectPtr<UDLHeroSave> LastLoaded;
	FDelegateHandle TearDownHandle;
	double LastAutoSaveTime = 0.0;
	bool bTearDownSaved = false;
};
