// Social pack: shared types for hero stats, achievements criteria, titles, leaderboards, Hall of the Fallen and duels.
// Written 4 Dec 2026 in the cloud, not compiled yet (UE 5.8.4, module DeathlessLands).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "DLSocialTypes.generated.h"

class APlayerState;

// ============================================================================ stats

UENUM(BlueprintType)
enum class EDLStatKind : uint8
{
	Counter,   // adds
	Max,       // keeps the highest value
	Min,       // keeps the lowest value (unset until first write)
	Unique     // counts distinct keys (animals petted, achievements on the account)
};

UENUM(BlueprintType)
enum class EDLStatFormat : uint8
{
	Number,
	Duration,  // seconds
	Percent,   // stored x100 (5234 = 52.34%)
	Meters,
	Gold
};

/** DT_SocialStats. Row name = stat id (Kills, PlayedSeconds, Acc_HeroesFallen ...). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSocialStatRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLStatKind Kind = EDLStatKind::Counter;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLStatFormat Format = EDLStatFormat::Number;
	/** Shown in Character > This life and the Inspect window. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bShowOnProfile = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
};

/** One stat value. Replicated arrays of these instead of TMap (maps don't replicate). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLStatValue
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, SaveGame) FName Stat;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 Value = 0;

	FDLStatValue() {}
	FDLStatValue(FName InStat, int64 InValue) : Stat(InStat), Value(InValue) {}
};

/** Distinct keys behind a Unique stat (saved, never replicated). */
USTRUCT()
struct DEATHLESSLANDS_API FDLStatUniqueKeys
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) FName Stat;
	UPROPERTY(SaveGame) TArray<FName> Keys;
};

// ============================================================================ achievements

UENUM(BlueprintType)
enum class EDLCriteriaCompare : uint8 { AtLeast, AtMost };

UENUM(BlueprintType)
enum class EDLCriteriaScope : uint8
{
	Life,     // this hero's stats, unlocks on the hero (title stays with the hero, lost on death)
	Account   // the account record, unlocks forever (legacy titles are cosmetic only)
};

/** DT_AchievementCriteria. Row name = achievement id in DT_AllAchievements. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLAchievementCriteriaRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Stat;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLCriteriaCompare Compare = EDLCriteriaCompare::AtLeast;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int64 Threshold = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLCriteriaScope Scope = EDLCriteriaScope::Life;
};

// ============================================================================ titles

UENUM(BlueprintType)
enum class EDLTitleTier : uint8 { Bronze, Silver, Gold, Legendary, Legacy };

UENUM(BlueprintType)
enum class EDLTitleCondition : uint8
{
	Always,
	OutOfCombat,  // no State.InCombat
	InCombat,
	LowLife,      // under LowLifeFraction of max life
	InTown,       // inside an ADLTown radius or State.InTown
	AllyNear      // a party/alliance member within AllyNearRadius_m
};

/** DT_Titles (v2). Row name = TTL_*. Only the equipped title gives its bonus. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLTitleRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Title;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLTitleTier Tier = EDLTitleTier::Bronze;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName AchievementId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Achievement;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Condition;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText EquipBonus;
	/** Filter tab: Exploration, Combat, Breaches, Duels, Legend, Silly, Legacy. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Category;
	/** UDLAttributeSet attribute names, values in the card convention (Data.Attr.<Attr>). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BonusAttr1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BonusValue1 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BonusAttr2;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BonusValue2 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BonusAttr3;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BonusValue3 = 0.f;
	/** Title.Effect.* granted while active (vendor discount, no fall damage ...). The owning system checks it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FGameplayTag BonusTag;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLTitleCondition ActiveWhen = EDLTitleCondition::Always;
	/** Account title: every new hero of the account owns it, cosmetic only (bonus columns are ignored). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bLegacy = false;
	/** Progress bar on locked rows (e.g. 4 / 10 goblins). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ProgressStat;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int64 ProgressTarget = 0;
};

/** One row for the Titles tab. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLTitleView
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName TitleId;
	UPROPERTY(BlueprintReadOnly) FDLTitleRow Row;
	UPROPERTY(BlueprintReadOnly) bool bOwned = false;
	UPROPERTY(BlueprintReadOnly) bool bEquipped = false;
	UPROPERTY(BlueprintReadOnly) int64 Progress = 0;
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLTitleSaveData
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) TArray<FName> Owned;
	UPROPERTY(SaveGame) FName Equipped;
};

// ============================================================================ leaderboards

UENUM(BlueprintType)
enum class EDLBoardScope : uint8
{
	Hero,     // one row per hero life (living and fallen)
	Account,  // one row per account
	Killer    // enemies ranked by heroes they ended (from the Hall of the Fallen)
};

UENUM(BlueprintType)
enum class EDLBoardOrder : uint8 { Desc, Asc };

UENUM(BlueprintType)
enum class EDLBoardPool : uint8 { All, LivingOnly, FallenOnly };

/** DT_Leaderboards. Row name = LB_*. Global, no seasons. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLLeaderboardRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	/** Window tab: Legends, Combat, Breaches, Duels, Exploration, Fallen. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Tab;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Stat;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLBoardScope Scope = EDLBoardScope::Hero;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLBoardOrder Order = EDLBoardOrder::Desc;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLBoardPool Pool = EDLBoardPool::All;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLStatFormat Format = EDLStatFormat::Number;
	/** Breach speed boards: the party size the stat belongs to (info only, the stat already encodes it). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 PartySize = 0;
	/** Optional EOS stat this board is mirrored to (Epic portal). Empty = server only. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString EOSStatName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLLeaderboardEntry
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) int32 Rank = 0;
	UPROPERTY(BlueprintReadOnly) int64 Value = 0;
	/** Hero name, account name (Account boards) or enemy name (Killer boards). */
	UPROPERTY(BlueprintReadOnly) FString Name;
	/** Epic Games or Steam display name of the hero's owner (empty on Killer boards). */
	UPROPERTY(BlueprintReadOnly) FString AccountName;
	/** EOS or Steam (the online subsystem the owner signed in with), None in PIE. Show a small platform icon. */
	UPROPERTY(BlueprintReadOnly) FName AccountPlatform;
	UPROPERTY(BlueprintReadOnly) int32 Level = 0;
	UPROPERTY(BlueprintReadOnly) FName Weapon;
	UPROPERTY(BlueprintReadOnly) FName TitleId;
	UPROPERTY(BlueprintReadOnly) bool bFallen = false;
	UPROPERTY(BlueprintReadOnly) bool bIsMe = false;
	UPROPERTY(BlueprintReadOnly) FGuid HeroId;
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLLeaderboardPage
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName BoardId;
	UPROPERTY(BlueprintReadOnly) int32 Offset = 0;
	UPROPERTY(BlueprintReadOnly) int32 Total = 0;
	UPROPERTY(BlueprintReadOnly) TArray<FDLLeaderboardEntry> Entries;
	/** The asking player's own best row on this board (Rank 0 = not ranked). */
	UPROPERTY(BlueprintReadOnly) FDLLeaderboardEntry Mine;
	/** UTC ticks when the server built this page (main menu shows "as of ..."). */
	UPROPERTY(BlueprintReadOnly) int64 BuiltUtcTicks = 0;
};

// ============================================================================ Hall of the Fallen

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLFallenRecord
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, SaveGame) FGuid HeroId;
	UPROPERTY(BlueprintReadOnly, SaveGame) FString HeroName;
	UPROPERTY(BlueprintReadOnly, SaveGame) FString AccountId;
	UPROPERTY(BlueprintReadOnly, SaveGame) FString AccountName;
	UPROPERTY(BlueprintReadOnly, SaveGame) FName AccountPlatform;
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 Level = 1;
	UPROPERTY(BlueprintReadOnly, SaveGame) FName Weapon;
	UPROPERTY(BlueprintReadOnly, SaveGame) FName TitleId;
	/** "Gravemaw the Hungering", "The Fall", "The Cold", a duel can never kill. */
	UPROPERTY(BlueprintReadOnly, SaveGame) FString KillerName;
	/** Stable key for the Reaper's Ledger (enemy id, or Fall/Cold/Heat/Unknown). */
	UPROPERTY(BlueprintReadOnly, SaveGame) FName KillerId;
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 KillerLevel = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) FName RegionId;
	UPROPERTY(BlueprintReadOnly, SaveGame) FString PlaceName;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 CreatedUtcTicks = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 DiedUtcTicks = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 PlayedSeconds = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 Kills = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 BossKills = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 BreachesClosed = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) int64 DuelsWon = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 Achievements = 0;
	/** Best item carried at death ("Ember of Ruin, Legendary Katana +12"). Filled by the hero interface. */
	UPROPERTY(BlueprintReadOnly, SaveGame) FString BestItem;
	UPROPERTY(BlueprintReadOnly, SaveGame) FName BestItemRarity;
	/** Optional last words typed on the death screen (60 chars, filtered). */
	UPROPERTY(BlueprintReadOnly, SaveGame) FString Epitaph;
	/** Who claimed the grave first (empty = nobody before it crumbled). */
	UPROPERTY(BlueprintReadOnly, SaveGame) FString GraveLootedBy;
	UPROPERTY(BlueprintReadOnly, SaveGame) bool bGraveCrumbled = false;
};

UENUM(BlueprintType)
enum class EDLFallenSort : uint8 { Newest, HighestLevel, LongestLife };

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLFallenPage
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) int32 Offset = 0;
	UPROPERTY(BlueprintReadOnly) int32 Total = 0;
	UPROPERTY(BlueprintReadOnly) EDLFallenSort Sort = EDLFallenSort::Newest;
	UPROPERTY(BlueprintReadOnly) TArray<FDLFallenRecord> Records;
	UPROPERTY(BlueprintReadOnly) int64 BuiltUtcTicks = 0;
};

// ============================================================================ server records

/** One hero life on the server. Living heroes are refreshed every 30 s and on save. */
USTRUCT()
struct DEATHLESSLANDS_API FDLHeroRecord
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) FGuid HeroId;
	UPROPERTY(SaveGame) FString HeroName;
	UPROPERTY(SaveGame) FString AccountId;
	UPROPERTY(SaveGame) int32 Level = 1;
	UPROPERTY(SaveGame) FName Weapon;
	UPROPERTY(SaveGame) FName TitleId;
	UPROPERTY(SaveGame) bool bFallen = false;
	UPROPERTY(SaveGame) int64 CreatedUtcTicks = 0;
	UPROPERTY(SaveGame) TArray<FDLStatValue> Stats;

	int64 Get(FName Stat, bool& bFound) const
	{
		for (const FDLStatValue& V : Stats) { if (V.Stat == Stat) { bFound = true; return V.Value; } }
		bFound = false;
		return 0;
	}
};

USTRUCT()
struct DEATHLESSLANDS_API FDLAccountAchievement
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) FName AchievementId;
	UPROPERTY(SaveGame) int64 FirstUtcTicks = 0;
	UPROPERTY(SaveGame) FString FirstHeroName;
	UPROPERTY(SaveGame) int32 TimesEarned = 0;
};

USTRUCT()
struct DEATHLESSLANDS_API FDLAccountRecord
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) FString AccountId;
	/** Epic Games or Steam display name, refreshed each login (a renamed account shows its new name everywhere). */
	UPROPERTY(SaveGame) FString DisplayName;
	UPROPERTY(SaveGame) FName Platform;
	UPROPERTY(SaveGame) TArray<FDLStatValue> Stats;
	UPROPERTY(SaveGame) TArray<FDLAccountAchievement> Achievements;
	UPROPERTY(SaveGame) FGuid CurrentHeroId;
};

// ============================================================================ duels

UENUM(BlueprintType)
enum class EDLDuelPhase : uint8 { None, Countdown, Fighting, Ended };

UENUM(BlueprintType)
enum class EDLDuelEndReason : uint8
{
	Yield,          // dropped to 1 HP
	Forfeit,        // /yield or the Forfeit button
	LeftArena,      // outside the circle longer than the grace time
	Disconnected,
	TimeUp,         // draw
	Interrupted     // a third party (enemy, fall, weather) hurt a duelist: no result
};

UENUM(BlueprintType)
enum class EDLDuelRequestResult : uint8
{
	Sent,
	Accepted,
	Declined,
	Expired,
	TooFar,
	InCombat,
	BlockedHere,     // dungeon, raid, Breach, town under attack, mounted ...
	AlreadyDueling,
	TargetBusy,      // pending request or duel
	AutoDeclined,
	NotAlive,
	Cooldown,
	Invalid
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLDuelResult
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> Winner = nullptr;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> Loser = nullptr;
	UPROPERTY(BlueprintReadOnly) FString WinnerName;
	UPROPERTY(BlueprintReadOnly) FString LoserName;
	UPROPERTY(BlueprintReadOnly) EDLDuelEndReason Reason = EDLDuelEndReason::Yield;
	/** TimeUp / Interrupted: nobody won. */
	UPROPERTY(BlueprintReadOnly) bool bDraw = false;
	UPROPERTY(BlueprintReadOnly) float DurationSeconds = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 WinnerStreak = 0;
};

// ============================================================================ helpers

namespace DLSocial
{
	inline int64 NowUtcTicks() { return FDateTime::UtcNow().GetTicks(); }
	/** Stable account key: the Epic account (UniqueId) or, in PIE / offline, the player name. */
	DEATHLESSLANDS_API FString AccountIdOf(const APlayerState* PS);
	/** Epic Games / Steam display name the owning client reported at login (UDLHeroStatsComponent), else the player name. */
	DEATHLESSLANDS_API FString AccountNameOf(const APlayerState* PS);
	/** EOS, Steam ... (see AccountNameOf), None when unknown. */
	DEATHLESSLANDS_API FName AccountPlatformOf(const APlayerState* PS);
	/** Trim, drop control characters, cap at 32 characters. */
	DEATHLESSLANDS_API FString CleanAccountName(const FString& In);
	DEATHLESSLANDS_API FText FormatValue(EDLStatFormat Format, int64 Value);
	DEATHLESSLANDS_API FLinearColor TierColor(EDLTitleTier Tier);
}
