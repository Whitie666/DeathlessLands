// Spawns one enemy for a Breach room, a raid wave, an SS march or a rare boss.
// Same steps as ADLEnemySpawner::SpawnSlot (enemy-ai pack) but without a spawner: the brain gets
// Spawner = nullptr, so assist works by family/assist group and the pawn never respawns.
#pragma once

#include "CoreMinimal.h"
#include "Breach/DLBreachTypes.h"
#include "AI/DLEnemyAITypes.h"
#include "Bosses/DLBossAffixTypes.h"   // code/boss-affixes pack

class APawn;
class UGameplayEffect;
class UStateTree;
class UWorld;

struct DEATHLESSLANDS_API FDLBreachSpawnRequest
{
	FName EnemyId;
	/** Region it spawns in: the row comes from that region's DT_<CODE>_Enemies first (shared ids differ per region),
	 *  then DT_AllEnemies. None = composite only. */
	FName RegionId;
	int32 Level = 1;
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	/** Replaces the row's aggro profile (raiders: AP_Raider, no leash home). */
	FName AggroProfileOverride;
	/** Replaces the archetype's StateTree (raiders: ST_Enemy_Raider). */
	UStateTree* StateTreeOverride = nullptr;
	float HPMult = 1.f;
	float DamageMult = 1.f;
	float Scale = 1.f;
	int32 StarsOverride = -1;
	EDLEnemyRank RankOverride = EDLEnemyRank::Critter;
	bool bOverrideRank = false;
	FString DisplayPrefix;
	FLinearColor NameColour = FLinearColor::White;
	bool bOverrideNameColour = false;
	EDLIdleMode IdleMode = EDLIdleMode::Guard;
	float WanderRadius_m = 4.f;
	/** Loot source for the kill (DT_LootSources). Empty = the row's own. */
	FName LootTableOverride;
	/** Extra infinite GEs (Breach modifiers). */
	TArray<TSubclassOf<UGameplayEffect>> ExtraEffects;
	/** Keep World Partition cells loaded around it on the server (SS march boss). */
	bool bStreamingSource = false;
	/** Skip the per-frame spawn budget (used for single bosses). */
	bool bIgnoreSpawnBudget = false;
	/** Bosses only: rolled prefix / postfix (DLBreachSpawn::RollBoss). When bRolled, it replaces the name and colour,
	 *  multiplies HP / damage / speed / scale, applies the affix GEs and adds UDLBossAffixComponent. Leave empty for everything else. */
	FDLBossAffixRoll BossAffix;
	FName BossAffixContext;
	FName BossAffixTier;
	int32 BossAffixSeed = 0;
};

namespace DLBreachSpawn
{
	/** Server only. Returns nullptr if the row is missing or the spawn budget for this frame is used up
	 *  (callers retry next tick). Binds nothing: callers subscribe to the brain's OnDied themselves. */
	DEATHLESSLANDS_API APawn* SpawnEnemy(UWorld* World, const FDLBreachSpawnRequest& Request, AActor* Owner);

	/** Snap a point to the navmesh (or the ground) within MaxRadius_cm. bOutFound (optional) = false when neither
	 *  navmesh nor ground was found and the point itself is returned (do not teleport a player there). */
	DEATHLESSLANDS_API FVector ProjectToGround(UWorld* World, const FVector& Point, float MaxRadius_cm, float HalfHeight, bool* bOutFound = nullptr);

	/** Random reachable point near Origin, else Origin itself. */
	DEATHLESSLANDS_API FVector RandomPointNear(UWorld* World, const FVector& Origin, float Radius_cm);

	DEATHLESSLANDS_API bool IsPawnDead(const APawn* Pawn);

	/** Server, between SpawnActorDeferred and FinishSpawning: a prototype ADLEnemyCharacter pawn gets the pack's rank,
	 *  level and name (its BeginPlay -> ApplyStats then scales to them instead of level 1 Normal). No-op for other pawns. */
	DEATHLESSLANDS_API void ApplyPrototypeEnemyInit(APawn* Pawn, const FDLEnemySpawnInit& Init);

	/** True if the enemy id is in the enemy director's DT_AllEnemies (so a null spawn means "budget, retry"). */
	DEATHLESSLANDS_API bool RowExists(UWorld* World, FName EnemyId);

	/** Bosses only. Rolls prefix / postfix / given name with the shared roller (UDLBossAffixLibrary::RollBossAffixes)
	 *  and fills Req.BossAffix*. Context: BreachWarden, BreachRoomBoss, BreachParagon, TownRaidBoss, RareBoss, WorldBoss.
	 *  Disabled contexts (DT_BossAffixContexts) leave the request untouched. Returns the roll. */
	DEATHLESSLANDS_API FDLBossAffixRoll RollBoss(UWorld* World, FDLBreachSpawnRequest& Req, FName Context, FName Tier, FName Theme, int32 Seed);

	/** Same, but rebuilds a saved roll (SS march after a restart): re-rolls the seed and checks the ids still match;
	 *  if the tables changed, falls back to RebuildRoll with the saved ids. */
	DEATHLESSLANDS_API FDLBossAffixRoll RestoreBoss(UWorld* World, FDLBreachSpawnRequest& Req, FName Context, FName Tier, FName Theme, int32 Seed,
		FName PrefixId, FName SuffixId, const FText& GivenName);
}
