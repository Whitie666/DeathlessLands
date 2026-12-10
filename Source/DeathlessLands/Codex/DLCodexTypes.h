// DeathlessLands lore codex: DataTable row structs. Written with the PC off, not compiled yet.
// Drop into Source/DeathlessLands/Codex/. No other pack depends on it.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "DLCodexTypes.generated.h"

UENUM(BlueprintType)
enum class EDLCodexCategory : uint8
{
	Chronicle, Region, Town, Place, Boss, Named, People, Fallen, WorldChange
};

/** What has to happen for a page to unlock. UnlockTarget is the id it happens to. */
UENUM(BlueprintType)
enum class EDLCodexUnlock : uint8
{
	Always,        // unlocked for everyone
	Discover,      // location, megaform, settlement or outskirt id discovered (fog of war)
	EnterRegion,   // first step into a region (R_*)
	See,           // enemy id first targeted, or its boss bar first shown
	Kill,          // enemy id killed (UnlockCount times)
	QuestAccept,   // quest id accepted. A trailing * matches a prefix (Q_R24_*)
	QuestDone,     // quest id completed. A trailing * matches a prefix
	Talk,          // first dialogue with an NPC id
	State,         // a server story state (SS_*) is set. Scope is Server
	Stat,          // a social stat reaches UnlockCount (Acc_HeroesFallen, GraveItemsLooted)
	BreachClosed,  // a Breach of this tier id closed (S, SS)
	HeroLevel,     // hero reaches the level in UnlockTarget
	OwnEcho        // an Echo of the Fallen spawns wearing one of this account's dead heroes
};

UENUM(BlueprintType)
enum class EDLCodexScope : uint8
{
	Account,  // kept across heroes (the codex is the one thing permadeath does not take)
	Server    // unlocked for every player on the server at once
};

/** DT_Codex. One row = one page. Row name = <EntryId>_P<Page>. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLCodexRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName EntryId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Page = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 PageCount = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLCodexCategory Category = EDLCodexCategory::Chronicle;
	/** Sub-heading inside a category (Hollow Lords, World Bosses, Red Omens ...). Empty = none. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Section;
	/** R_* id, empty for entries that belong to no region. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Region;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Title;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Subtitle;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (MultiLine = true)) FText Body;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLCodexUnlock UnlockType = EDLCodexUnlock::Always;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString UnlockTarget;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 UnlockCount = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLCodexScope Scope = EDLCodexScope::Account;
	/** Show "???" in the list until page 1 unlocks (spoilers and secrets). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bHideTitleUntilUnlocked = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 SortOrder = 0;
	/** Other EntryIds to link at the foot of the page, separated by ';'. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Related;
};

/** DT_CodexFallenLines. Sentences the Hall of the Fallen builds an obituary from. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLCodexFallenLineRow : public FTableRowBase
{
	GENERATED_BODY()
	/** Death, Life or Grave. The Hall shows one line per slot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Slot;
	/** Default | KillerId=X | KillerPrefix=X | Level<N | Level>=N | PlayedHours<N | PlayedHours>=N | Kills=0 |
	 *  BossKills>=N | GraveLooted | GraveCrumbled | GraveUntouched | HasBestItem. Checked against FDLFallenRecord. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Match;
	/** Highest matching priority wins; ties are picked by a hash of the hero id, so a hero always reads the same. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Priority = 0;
	/** Tokens: {Hero} {Account} {Level} {Killer} {Place} {Days} {Weapon} {Kills} {Bosses} {BestItem} {Looter}. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Line;
};
