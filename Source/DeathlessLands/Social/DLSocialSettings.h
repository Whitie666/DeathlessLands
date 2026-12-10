// Project Settings > Game > DeathlessLands Social. Stored in DefaultGame.ini under [/Script/DeathlessLands.DLSocialSettings].
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GameplayTagContainer.h"
#include "DLSocialSettings.generated.h"

class UDataTable;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Social"))
class DEATHLESSLANDS_API UDLSocialSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLSocialSettings* Get() { return GetDefault<UDLSocialSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---------------- Data ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Data") TSoftObjectPtr<UDataTable> StatsTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Social/DT_SocialStats.DT_SocialStats")));
	UPROPERTY(Config, EditAnywhere, Category = "Data") TSoftObjectPtr<UDataTable> LeaderboardTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Social/DT_Leaderboards.DT_Leaderboards")));
	UPROPERTY(Config, EditAnywhere, Category = "Data") TSoftObjectPtr<UDataTable> CriteriaTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Social/DT_AchievementCriteria.DT_AchievementCriteria")));
	UPROPERTY(Config, EditAnywhere, Category = "Data") TSoftObjectPtr<UDataTable> TitlesTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Social/DT_Titles.DT_Titles")));

	// ---------------- Stats ----------------
	/** Under this fraction of max life counts as "at 1 HP" (Still Breathing). */
	UPROPERTY(Config, EditAnywhere, Category = "Stats") float OneHPFraction = 0.02f;
	/** ... and the hero must stay up this long afterwards. */
	UPROPERTY(Config, EditAnywhere, Category = "Stats") float OneHPSurviveSeconds = 10.f;
	/** Group kill credit: party members within this range of the kill also count Kills/BossKills. */
	UPROPERTY(Config, EditAnywhere, Category = "Stats", meta = (Units = "m")) float GroupCreditRange_m = 60.f;
	/** Overkill: one hit of at least this many times the enemy's max life. */
	UPROPERTY(Config, EditAnywhere, Category = "Stats") float OverkillMultiple = 10.f;
	/** Last hit older than this when the hero dies = killer "Unknown". */
	UPROPERTY(Config, EditAnywhere, Category = "Stats") float KillerMemorySeconds = 30.f;
	/** Actor tags / ASC tags that mark special enemies. */
	UPROPERTY(Config, EditAnywhere, Category = "Stats") FName WorldBossActorTag = TEXT("WorldBoss");
	UPROPERTY(Config, EditAnywhere, Category = "Stats") FName LootGoblinActorTag = TEXT("LootGoblin");
	/** Enemy ids that count as loot goblins even without the actor tag. */
	UPROPERTY(Config, EditAnywhere, Category = "Stats") TArray<FName> LootGoblinEnemyIds;

	// ---------------- Titles ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Titles") float TitleSwapCooldownSeconds = 5.f;
	UPROPERTY(Config, EditAnywhere, Category = "Titles") float LowLifeFraction = 0.2f;
	UPROPERTY(Config, EditAnywhere, Category = "Titles", meta = (Units = "m")) float AllyNearRadius_m = 12.f;
	/** Leave empty to use the abilities pack UDLGE_CardAttributes (Data.Attr.<Attribute> SetByCaller). */
	UPROPERTY(Config, EditAnywhere, Category = "Titles") TSoftClassPtr<class UGameplayEffect> TitleBonusEffect;

	// ---------------- Leaderboards ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Leaderboards") int32 MaxPageSize = 50;
	/** Sorted boards are rebuilt at most this often (seconds) while records change. */
	UPROPERTY(Config, EditAnywhere, Category = "Leaderboards") float BoardRebuildSeconds = 15.f;
	/** Living heroes push their stats to the records this often. */
	UPROPERTY(Config, EditAnywhere, Category = "Leaderboards") float HeroSnapshotSeconds = 30.f;
	UPROPERTY(Config, EditAnywhere, Category = "Leaderboards") float RecordsAutosaveSeconds = 60.f;
	UPROPERTY(Config, EditAnywhere, Category = "Leaderboards") FString RecordsSaveSlot = TEXT("DLSocialRecords");
	/** Oldest fallen beyond this are dropped from the Hall (their board rows stay in the totals). 0 = keep all. */
	UPROPERTY(Config, EditAnywhere, Category = "Leaderboards") int32 MaxFallenRecords = 50000;
	/** Client: rate limit for board requests. */
	UPROPERTY(Config, EditAnywhere, Category = "Leaderboards") float ClientRequestCooldown = 0.5f;
	/** Mirror the boards that have EOSStatName to Epic (Stats + Leaderboards in the portal, see README C). */
	UPROPERTY(Config, EditAnywhere, Category = "Leaderboards") bool bMirrorToEOS = false;

	// ---------------- Duels ----------------
	/** Max distance to send a request. */
	UPROPERTY(Config, EditAnywhere, Category = "Duels", meta = (Units = "m")) float RequestRange_m = 20.f;
	/** Circle radius around the midpoint (Whitie's spec: a 40 m circle = 20 m radius). */
	UPROPERTY(Config, EditAnywhere, Category = "Duels", meta = (Units = "m")) float ArenaRadius_m = 20.f;
	UPROPERTY(Config, EditAnywhere, Category = "Duels") float RequestTimeoutSeconds = 30.f;
	UPROPERTY(Config, EditAnywhere, Category = "Duels") float CountdownSeconds = 3.f;
	UPROPERTY(Config, EditAnywhere, Category = "Duels") float MaxDuelSeconds = 180.f;
	/** Outside the circle longer than this = forfeit. */
	UPROPERTY(Config, EditAnywhere, Category = "Duels") float OutOfBoundsGraceSeconds = 3.f;
	/** After a decline, the same sender can't ask the same target again for this long. */
	UPROPERTY(Config, EditAnywhere, Category = "Duels") float DeclineCooldownSeconds = 20.f;
	/** Nothing is lost: put life and mana back to what they were before the duel. */
	UPROPERTY(Config, EditAnywhere, Category = "Duels") bool bRestoreAfterDuel = true;
	UPROPERTY(Config, EditAnywhere, Category = "Duels") float RestoreDelaySeconds = 2.f;
	/** Heals/shields from anyone else on a duelist are ignored. */
	UPROPERTY(Config, EditAnywhere, Category = "Duels") bool bBlockOutsideHelp = true;
	/** Either hero having one of these tags blocks a duel (dungeon/raid/Breach instances, mounted, drafting ...). */
	UPROPERTY(Config, EditAnywhere, Category = "Duels") FGameplayTagContainer DuelBlockedTags;
	/** Gameplay tags added to both duelists. */
	UPROPERTY(Config, EditAnywhere, Category = "Duels") FGameplayTag DuelingTag; // empty = State.Dueling
	UPROPERTY(Config, EditAnywhere, Category = "Duels") FGameplayTag CountdownTag; // empty = State.DuelCountdown
	/** Spawned at the midpoint. BP child draws the ring (NS_DuelRing) and banners. */
	UPROPERTY(Config, EditAnywhere, Category = "Duels") TSoftClassPtr<class ADLDuelArena> ArenaClass;
	/** Heroes within this range of the arena see the "X defeats Y" line in chat. */
	UPROPERTY(Config, EditAnywhere, Category = "Duels", meta = (Units = "m")) float AnnounceRange_m = 80.f;
};
