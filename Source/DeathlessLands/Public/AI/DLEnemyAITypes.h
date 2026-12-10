// DeathlessLands enemy AI: shared enums and DataTable row structs.
// Tables: code/enemy-ai/datatables/DT_EnemyAggroProfiles, DT_EnemyArchetypes, DT_EnemyAbilities, DT_EnemyPrefixes.
// All behaviour runs on the server. Clients only see the replicated visuals on UDLEnemyBrainComponent.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "DLEnemyAITypes.generated.h"

class UStateTree;
class UGameplayAbility;
class UAnimMontage;

/** Server-side brain state. Replicated so the health bar and target frame can react. */
UENUM(BlueprintType)
enum class EDLEnemyAIState : uint8
{
	Dormant,  // no player near: no perception, StateTree paused, movement tick off
	Idle,     // guarding / wandering / patrolling, perception on
	Alert,    // just noticed a player, short "!" beat before combat
	Combat,
	Evading,  // leash broke: running home, immune, heals to full on arrival
	Dead
};

/** Health bar colour. Hostile = red bar (aggressive). Neutral and Passive = yellow bar. */
UENUM(BlueprintType)
enum class EDLEnemyDisposition : uint8
{
	Hostile,  // aggros on sight
	Neutral,  // ignores you until hit, then fights (and may call for help)
	Passive   // never aggros, fights back only when hit, never assists
};

UENUM(BlueprintType)
enum class EDLEnemyRank : uint8
{
	Critter,
	Normal,
	Elite,
	Named,
	Boss
};

UENUM(BlueprintType)
enum class EDLAggroReason : uint8
{
	Sight,
	CloseSense,  // bumped into it from behind
	Damaged,
	Assist,      // an ally it could see was fighting you
	Alarm,       // a sentry rang the bell
	Forced       // scripted (quest, Breach raid, boss arena)
};

/** One-shot cues sent to a single player's client (warning icon, sound, ring flash). */
UENUM(BlueprintType)
enum class EDLEnemyCue : uint8
{
	Noticed,        // this enemy spotted you (alert sound + "!" over its head)
	AssistJoining,  // an enemy outside your view is joining the fight (edge-of-screen warning)
	AlarmRaised,    // a sentry raised the alarm
	Enraged,        // night rage started on an enemy that targets you
	LeashBroken,    // it gave up on you and is running home
	NamedSighted    // a named monster noticed you (name banner)
};

UENUM(BlueprintType)
enum class EDLBehaviourArchetype : uint8
{
	Brute,       // walks up and hits hard, slow telegraphs
	Pack,        // circles and flanks, one lunges while the others wait (attack tokens)
	Skirmisher,  // hit and dart back, flees at low HP
	Ranged,      // keeps distance, kites, backs off when you close in
	Caster,      // stays at range, telegraphed spells, blinks away
	Ambusher,    // hidden until you come close (burrowed, in water, disguised)
	Sentry,      // 360 vision, raises an alarm, then fights or flees to allies
	Swarm,       // many weak bodies, ignores tokens, low cost
	Summoner,    // stays back and calls adds
	Tank,        // shield/guard, protects allies, slow
	Critter,     // passive ambient life
	Boss
};

/** How a spawned enemy spends its idle time. Filled from the spawn group's Formation. */
UENUM(BlueprintType)
enum class EDLIdleMode : uint8
{
	Guard,    // stand at the spawn point, idle anims (Solo, Camp, Nest, Den)
	Wander,   // random reachable points within the spawn radius (Roam, Scatter, Herd, Ambient)
	Pack,     // follow the group leader in a loose formation (Pack, Triad, Swarm)
	Patrol,   // walk a patrol route (Patrol, Circuit, DT_PatrolRoutes)
	Ambush    // hidden at the spawn point until a player is within RevealRange_m
};

UENUM(BlueprintType)
enum class EDLSpawnSchedule : uint8
{
	Always,
	Day,
	Night,    // also "Dusk+Night"
	Event,    // only while an event key is active (Breach, quest wave)
	Weather   // only while a weather key is active (Storm, Sandstorm)
};

UENUM(BlueprintType)
enum class EDLEnemyAbilityKind : uint8
{
	Melee,
	Ranged,
	Charge,    // gap closer / lunge / leap
	AoE,       // ground slam, nova, breath
	Summon,
	Buff,      // self or ally buff, howl
	Control,   // pull, root, charm, net
	Movement,  // dodge back, blink, burrow
	Passive    // aura or trait, never "used"
};

// ---------------------------------------------------------------------------------------------
// DataTable rows
// ---------------------------------------------------------------------------------------------

/** DT_EnemyAggroProfiles. Superset of world/DT_AggroProfiles (same first columns, same values). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLEnemyAggroProfileRow : public FTableRowBase
{
	GENERATED_BODY()

	/** How far it can see players, metres. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SightRange_m = 14.f;
	/** Half angle of the forward vision cone. 55 = a 110 degree cone. Ignored when Omni. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ConeHalfAngle_deg = 55.f;
	/** 360 degree vision (sentries, enraged spirits, constructs). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool Omni = false;
	/** Walking into it from behind closer than this wakes it. 0 = off. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CloseSense_m = 2.5f;
	/** In combat: a target further away than this for LoseSightGrace_s (settings) is dropped. 0 = off. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LoseSight_m = 22.f;
	/** It answers allies fighting within this radius. 0 = never assists. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AssistRadius_m = 20.f;
	/** It must have line of sight to the ally that is fighting. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool AssistNeedsLOS = true;
	/** Reaction time before it joins (the player gets the warning cue at the start of this). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AssistDelay_s = 0.6f;
	/** Whitie's leash rule: drops a target after chasing it this long without landing a hit. 0 = never. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LeashNoHit_s = 20.f;
	/** Evades at once if dragged further than this from home. 0 = never. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HardLeash_m = 70.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLEnemyDisposition Disposition = EDLEnemyDisposition::Hostile;
	/** When it enters combat, nearby allies get an assist check. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool CallsForHelp = true;
	/** It joins fights of allies it can see. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool AnswersAssist = true;
	/** How far an assist can chain (ally of an ally). 1 = only direct. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 AssistHops = 2;
	/** Starts hidden (burrowed, submerged, disguised) and is untargetable until revealed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool StartsHidden = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RevealRange_m = 0.f;
	/** Sentries: on aggro, every ally in this radius joins at once (no LOS needed). 0 = off. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AlarmRadius_m = 0.f;
	/** The "!" beat between noticing and attacking. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float NoticeDelay_s = 0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_EnemyArchetypes. One row per enemy id (row name = Mob_GreyWolf etc., same ids as DT_*_Enemies). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLEnemyArchetypeRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Family;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLBehaviourArchetype Archetype = EDLBehaviourArchetype::Brute;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLEnemyRank Rank = EDLEnemyRank::Normal;
	/** Enemies only assist allies with the same AssistGroup (wolves help wolves, not bandits). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName AssistGroup;
	/** Blank = Settings.DefaultPawnClass. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<APawn> PawnClass;
	/** Blank = Settings.DefaultStateTrees[Archetype]. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UStateTree> StateTree;
	/** Distance it likes to fight at (melee ~2, ranged ~14). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PreferredRange_m = 2.f;
	/** Without an attack token it circles the target at this radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float OrbitRadius_m = 5.f;
	/** Runs away below this HP fraction (0 = never). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FleeHPFrac = 0.f;
	/** Pack and brute mobs wait for a token; elites, named, bosses and swarms do not. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool UsesAttackTokens = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_EnemyAbilities. Row name = ability id as written in DT_*_Enemies.Abilities (Bite, Charge, ...). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLEnemyAbilityRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLEnemyAbilityKind Kind = EDLEnemyAbilityKind::Melee;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MinRange_m = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxRange_m = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Cooldown_s = 0.f;
	/** Wind-up the player can read and dodge. The GA plays this; the brain only uses it for pacing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Telegraph_s = 0.5f;
	/** Relative pick weight among the abilities that are in range and ready. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Weight = 1.f;
	/** Uses the target's attack token (melee hits). Ranged pokes and buffs usually do not. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool NeedsToken = true;
	/** Only below this own HP fraction (enrage moves, summons at 66%/33%). 1 = always. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float UseBelowHPFrac = 1.f;
	/** Blank = Settings.FallbackAbilities[Kind]. That GA reads the row via UDLEnemyBrainComponent::GetCurrentAbility. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<UGameplayAbility> AbilityClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimMontage> Montage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DamageMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_EnemyPrefixes. Prefixed mobs: rare higher-level variants with a fun prefix (world-loop doc). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLEnemyPrefixRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Prefix;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 LevelBonusMin = 3;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 LevelBonusMax = 8;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HPMult = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DamageMult = 1.3f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MoveSpeedMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Scale = 1.1f;
	/** Blank = keep the mob's own profile. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName AggroProfileOverride;
	/** Loose tag on the ASC; the pawn BP uses it for the look (material, VFX), the loot system for drops. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName GrantTag;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LootMult = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GoldMult = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Weight = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString NameColour;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// ---------------------------------------------------------------------------------------------
// Runtime structs
// ---------------------------------------------------------------------------------------------

/** One composition entry of a spawner: "Mob_FrostWolf x3" or "NM_FP_Whitemaw". */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSpawnEntry
{
	GENERATED_BODY()

	/** Row in the composite enemy table (FSA_EnemiesRow). For named monsters, their BaseMob. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName EnemyId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 CountMin = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 CountMax = 1;

	/** Named monster (NamedId set): bigger, prefixed name, own respawn, unique named item. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") FName NamedId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") FString NamedDisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") float NamedMeshScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") int32 NamedLevel = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") int32 NamedStars = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") float NamedHPMult = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") float NamedDamageMult = 1.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") float NamedRespawnMin_min = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") float NamedRespawnMax_min = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") FName NamedItem;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") float NamedItemDropChance = 0.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") FName NamedAggroProfile = TEXT("AP_Named");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") FString NamedColour = TEXT("#E8C15A");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Named") bool NamedNightOnly = false;

	bool IsNamed() const { return !NamedId.IsNone(); }
};

/** Everything the spawner hands to a fresh enemy. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLEnemySpawnInit
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FName EnemyId;
	UPROPERTY(BlueprintReadOnly) FName RegionId;
	UPROPERTY(BlueprintReadOnly) FString DisplayName;
	UPROPERTY(BlueprintReadOnly) FLinearColor NameColour = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly) FString Family;
	UPROPERTY(BlueprintReadOnly) int32 Level = 1;
	UPROPERTY(BlueprintReadOnly) int32 Stars = 1;
	UPROPERTY(BlueprintReadOnly) EDLEnemyRank Rank = EDLEnemyRank::Normal;
	UPROPERTY(BlueprintReadOnly) FName AggroProfile;
	UPROPERTY(BlueprintReadOnly) bool bPassive = false;
	UPROPERTY(BlueprintReadOnly) float HPMult = 1.f;
	UPROPERTY(BlueprintReadOnly) float DamageMult = 1.f;
	/** Kill XP in flat units (x XPUnit 1000) from the enemy row; 0 = use the rank default. */
	UPROPERTY(BlueprintReadOnly) float XPFracAtLevel = 0.f;
	UPROPERTY(BlueprintReadOnly) float MoveSpeed_cms = 450.f;
	UPROPERTY(BlueprintReadOnly) float AttackInterval_s = 1.5f;
	UPROPERTY(BlueprintReadOnly) float Scale = 1.f;
	UPROPERTY(BlueprintReadOnly) TArray<FName> Abilities;
	UPROPERTY(BlueprintReadOnly) FName PrefixId;
	UPROPERTY(BlueprintReadOnly) FName NamedId;
	UPROPERTY(BlueprintReadOnly) FName NamedItem;
	UPROPERTY(BlueprintReadOnly) float NamedItemDropChance = 0.f;
	UPROPERTY(BlueprintReadOnly) FName LootTable;
	UPROPERTY(BlueprintReadOnly) EDLIdleMode IdleMode = EDLIdleMode::Guard;
	UPROPERTY(BlueprintReadOnly) float WanderRadius_m = 10.f;
	UPROPERTY(BlueprintReadOnly) FVector HomeLocation = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) FRotator HomeRotation = FRotator::ZeroRotator;
};

namespace DLEnemyAI
{
	inline FLinearColor ParseHexColour(const FString& Hex, const FLinearColor& Fallback = FLinearColor::White)
	{
		if (Hex.IsEmpty()) { return Fallback; }
		return FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
	}
}
