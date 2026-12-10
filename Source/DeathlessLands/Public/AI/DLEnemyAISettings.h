// Project Settings > Game > DeathlessLands Enemy AI. Saved to Config/DefaultGame.ini.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "AttributeSet.h"
#include "GameplayTagContainer.h"
#include "AI/DLEnemyAITypes.h"
#include "DLEnemyAISettings.generated.h"

class UGameplayEffect;
class UGameplayAbility;
class UStateTree;
class UDataTable;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Enemy AI"))
class DEATHLESSLANDS_API UDLEnemyAISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLEnemyAISettings* Get() { return GetDefault<UDLEnemyAISettings>(); }

	/** DeadTag, or State.Dead when the ini leaves it empty (resolved at use time, not in the CDO). */
	FGameplayTag GetDeadTag() const;
	/** HealthAttribute, or UDLAttributeSet::Health when the ini leaves it empty. */
	FGameplayAttribute GetHealthAttribute() const;
	/** MaxHealthAttribute, or UDLAttributeSet::Life (max life) when the ini leaves it empty. */
	FGameplayAttribute GetMaxHealthAttribute() const;

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---- Tables -------------------------------------------------------------------------------

	/** Composite DataTable of FSA_EnemiesRow: DT_SA_Enemies + all 15 DT_<CODE>_Enemies. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.SA_EnemiesRow"))
	TSoftObjectPtr<UDataTable> EnemiesTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLEnemyAggroProfileRow"))
	TSoftObjectPtr<UDataTable> AggroProfilesTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLEnemyArchetypeRow"))
	TSoftObjectPtr<UDataTable> ArchetypesTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLEnemyAbilityRow"))
	TSoftObjectPtr<UDataTable> AbilitiesTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLEnemyPrefixRow"))
	TSoftObjectPtr<UDataTable> PrefixesTable;

	/** world/DT_WorldRegions (FWorldRegionsRow): gives each region its NightRule. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.WorldRegionsRow"))
	TSoftObjectPtr<UDataTable> RegionsTable;

	/** world/DT_NightModifiers (FNightModifiersRow). */
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.NightModifiersRow"))
	TSoftObjectPtr<UDataTable> NightModifiersTable;

	// ---- Classes ------------------------------------------------------------------------------

	UPROPERTY(Config, EditAnywhere, Category = "Classes")
	TSoftClassPtr<APawn> DefaultPawnClass;

	/** Optional. Empty or missing assets = the native C++ driver runs the same behaviour (enemy_ai_fix); a tree that
	 *  exists is used instead. See AI/DLEnemyBehaviour.h. */
	UPROPERTY(Config, EditAnywhere, Category = "Classes")
	TMap<EDLBehaviourArchetype, TSoftObjectPtr<UStateTree>> DefaultStateTrees;

	/** Generic abilities used when an ability row has no AbilityClass. They read the row from the brain. */
	UPROPERTY(Config, EditAnywhere, Category = "Classes")
	TMap<EDLEnemyAbilityKind, TSoftClassPtr<UGameplayAbility>> FallbackAbilities;

	/** Applied once at spawn. SetByCaller: Data.Enemy.Level, Data.Enemy.HPMult, Data.Enemy.DamageMult. */
	UPROPERTY(Config, EditAnywhere, Category = "Classes")
	TSoftClassPtr<UGameplayEffect> SpawnInitEffect;

	/** Infinite GE applied at night. SetByCaller: Data.Night.DamageMult, Data.Night.HPMult, Data.Night.MoveSpeedMult. */
	UPROPERTY(Config, EditAnywhere, Category = "Classes")
	TSoftClassPtr<UGameplayEffect> NightEmpowerEffect;

	// ---- GAS hooks ----------------------------------------------------------------------------

	UPROPERTY(Config, EditAnywhere, Category = "GAS")
	FGameplayAttribute HealthAttribute;

	UPROPERTY(Config, EditAnywhere, Category = "GAS")
	FGameplayAttribute MaxHealthAttribute;

	/** A GE carrying this asset tag counts as a "hit" for the leash timer and threat. Empty = every GE from a hostile counts. */
	UPROPERTY(Config, EditAnywhere, Category = "GAS")
	FGameplayTag DamageEffectTag;

	/** Optional SetByCaller tag holding the damage amount; used as threat. */
	UPROPERTY(Config, EditAnywhere, Category = "GAS")
	FGameplayTag DamageSetByCallerTag;

	/** Tag that means "this actor is dead" (on enemies and players). */
	UPROPERTY(Config, EditAnywhere, Category = "GAS")
	FGameplayTag DeadTag;

	// ---- Budgets (all server) -----------------------------------------------------------------

	/** No player within this: the enemy goes Dormant. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (Units = "m"))
	float WakeRadius_m = 120.f;

	/** Idle enemies re-check their vision at most this often. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (Units = "s"))
	float PerceptionInterval_s = 0.25f;

	/** Most idle enemies checked per server frame (round robin). */
	UPROPERTY(Config, EditAnywhere, Category = "Budget")
	int32 PerceptionChecksPerFrame = 48;

	/** Object types that block enemy sight (walls, rocks, doors). Pawns never block sight. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget")
	TArray<TEnumAsByte<ECollisionChannel>> SightBlockingObjectTypes = { ECC_WorldStatic, ECC_WorldDynamic };

	/** Most async LOS traces started per frame. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget")
	int32 TracesPerFrame = 24;

	/** Combat bookkeeping (leash, threat, target switch) rate. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (Units = "s"))
	float CombatUpdateInterval_s = 0.25f;

	/** Fighting enemies re-broadcast "help me" this often (allies that walk into view still join). */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (Units = "s"))
	float AssistPulse_s = 1.5f;

	/** Most pawns spawned per frame by all spawners together. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget")
	int32 SpawnsPerFrame = 3;

	/** Safety cap: spawners stop filling slots while this many enemies live on the server (0 = no cap). */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	int32 MaxLiveEnemies = 450;

	/** Safety cap per connected hero: live enemies may not exceed this x players (0 = no cap). A busy spot (camp + named +
	 *  patrol) is about 20-40; the cap only bites when something spawns far more than the world plan intends. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (ClampMin = "0"))
	int32 MaxLiveEnemiesPerPlayer = 120;

	/** No enemy, named monster or animal from a spawner inside a safe town (DT_WorldLocations Kind = Town, its radius +
	 *  TownSafeMargin_m). Sub-levels under a town (Undercroft: a Dungeon/Secret place, TownSubLevelDepth_m under the
	 *  surface) still spawn. Town raids from Breaches do not go through spawners and still reach the town. */
	UPROPERTY(Config, EditAnywhere, Category = "Spawn Rules")
	bool bNoSpawnsInTowns = true;
	UPROPERTY(Config, EditAnywhere, Category = "Spawn Rules", meta = (Units = "m"))
	float TownSafeMargin_m = 30.f;
	UPROPERTY(Config, EditAnywhere, Category = "Spawn Rules", meta = (Units = "m"))
	float TownSubLevelDepth_m = 6.f;
	/** Named monsters and enemies of this level or higher spawn only in their own region: refused where the region map
	 *  says another region whose MinLevel + OutOfRegionLevelSlack is below the enemy's level (0 = off). */
	UPROPERTY(Config, EditAnywhere, Category = "Spawn Rules", meta = (ClampMin = "0"))
	int32 OwnRegionOnlyFromLevel = 50;
	UPROPERTY(Config, EditAnywhere, Category = "Spawn Rules", meta = (ClampMin = "0"))
	int32 OutOfRegionLevelSlack = 15;
	/** Members of one group keep at least this far apart when they spawn (a few tries, then the farthest point). */
	UPROPERTY(Config, EditAnywhere, Category = "Spawn Rules", meta = (Units = "m"))
	float MinMemberSpacing_m = 2.5f;

	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (Units = "m"))
	float SpawnerActivateRadius_m = 180.f;

	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (Units = "m"))
	float SpawnerDeactivateRadius_m = 240.f;

	UPROPERTY(Config, EditAnywhere, Category = "Budget", meta = (Units = "s"))
	float SpawnerDeactivateDelay_s = 30.f;

	// ---- Combat rules -------------------------------------------------------------------------

	/** Melee attackers allowed on one player at once. The rest circle and wait. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat")
	int32 MeleeTokensPerTarget = 2;

	/** Ranged attackers allowed to shoot one player at once. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat")
	int32 RangedTokensPerTarget = 2;

	/** A new target must have this much more threat to steal aggro (1.1 = 10%). */
	UPROPERTY(Config, EditAnywhere, Category = "Combat")
	float TargetSwitchThreatRatio = 1.1f;

	UPROPERTY(Config, EditAnywhere, Category = "Combat", meta = (Units = "s"))
	float LoseSightGrace_s = 3.f;

	UPROPERTY(Config, EditAnywhere, Category = "Combat")
	float EvadeSpeedMult = 1.6f;

	/** Idle walking (wander, patrol, pack follow) runs at this fraction of the mob's MoveSpeed_cms. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat")
	float IdleMoveSpeedFrac = 0.4f;

	/** Same cue to the same player is not resent within this time (big assist pulls). */
	UPROPERTY(Config, EditAnywhere, Category = "Combat", meta = (Units = "s"))
	float CueCooldown_s = 0.75f;

	/** Prefixed normal mobs: OFF (Whitie 4 Dec 2026: normal enemies never get prefixes; bosses use code/boss-affixes instead). */
	UPROPERTY(Config, EditAnywhere, Category = "Combat")
	float PrefixChance = 0.0f;

	/** enemy_ai_fix: an enemy still Evading (running home, immune) after this long is teleported home and healed.
	 *  Safety net for pawns nothing brings home (stuck, or no driver). 0 = off. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat", meta = (Units = "s"))
	float EvadeWatchdog_s = 25.f;

	/** enemy_ai_fix (Whitie: assist = an enemy that SEES an ally fighting joins). True: the fighting ally must be inside
	 *  the helper's vision cone (or the helper has 360 vision) as well as in AssistRadius and line of sight. Members of
	 *  the same spawner (one pack / camp) always hear each other and skip the cone. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat")
	bool bAssistNeedsCone = true;

	/** Respawn when a spawn row has none. Whitie: about 1 minute. */
	UPROPERTY(Config, EditAnywhere, Category = "Combat", meta = (Units = "s"))
	float DefaultRespawn_s = 60.f;
};
