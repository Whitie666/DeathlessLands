#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Bosses/DLBossAffixTypes.h"
#include "DLBossAffixLibrary.generated.h"

/** Project Settings > Game > DeathlessLands Boss Affixes. Point these at the imported tables. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Boss Affixes"))
class DEATHLESSLANDS_API UDLBossAffixSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> PrefixesTable;   // DT_BossPrefixes
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> SuffixesTable;   // DT_BossSuffixes
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> TiersTable;      // DT_BossAffixTiers
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> ContextsTable;   // DT_BossAffixContexts
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> NamePoolsTable;  // DT_BossNamePools
	/** Name layout. {P} prefix, {N} name, {S} suffix. */
	UPROPERTY(Config, EditAnywhere, Category = "Display") FString NameFormat = TEXT("{P} {N} {S}");
};

UCLASS()
class DEATHLESSLANDS_API UDLBossAffixLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	/**
	 * Server only. Rolls the affixes for one boss.
	 * Context: DT_BossAffixContexts.Context (BreachWarden, BreachParagon, BreachRoomBoss, RareBoss, TownRaidBoss, ...).
	 * Tier: "I".."V", "S", "SS" (ignored when the context uses a fixed tier).
	 * Theme: DT_BreachThemes row (TH_*) for the name pool; NAME_None = generic.
	 * Seed: same seed = same boss. Spawn: any random int. Daily lockout: hash(BossId, day). Weekly: hash(BossId, week).
	 * Returns bRolled = false for disabled contexts (normal, elite, named never roll).
	 */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Boss Affixes")
	static FDLBossAffixRoll RollBossAffixes(FName Context, FName Tier, FName Theme, const FText& BaseName, const FText& BaseEnemyName, int32 Seed);

	/** Tier string to index (I=0 .. SS=6), -1 if unknown. */
	UFUNCTION(BlueprintPure, Category = "DeathlessLands|Boss Affixes")
	static int32 TierToIndex(FName Tier);

	/** Rebuild a roll from saved ids (for the SS march save, lockout bosses, announcements after reload). */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Boss Affixes")
	static FDLBossAffixRoll RebuildRoll(FName PrefixId, FName SuffixId, const FText& GivenName, const FText& BaseName, const FText& BaseEnemyName, FName Tier);
};
