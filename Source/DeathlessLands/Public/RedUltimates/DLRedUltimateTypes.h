// DeathlessLands - red ultimates: data types.
//
// The 20 red ultimates (ULT_<Theme>_<Name>, slot 12) come from the level 24 red quest; the 100 upgrades (UPG_<Theme>_<n>)
// from the red quests at 29, 34, 39, 44 and 49 (1 of 3 of that boss's 5). The skill pack already delivers every ultimate
// through its generic Kind (Nova, Dash, Summon...) and folds the upgrades' stat mods into the params. This pack adds what
// those generic paths cannot do: one SIGNATURE mechanic per ultimate and the special behaviour of every upgrade
// (DT_RedUltimateEffects, one row per ULT_/UPG_ name), the red boss kill hook (bonus loot + DefeatBoss credit for omen
// holders) and the HUD (red ultimate slot, meter, upgrade pips, Red Omen panel).
//
// Value conventions of DT_RedUltimateEffects (V1 / V2 / V3, DurationSec, RadiusM):
//   "Frac"    = a fraction of the ultimate's own resolved damage (WeaponDamagePct after cards, gems and gear).
//   Hit_StatusExact: Status = one or more of DT_StatusEffects ("Stun|Knockup"); V1 = magnitude (0 = row default,
//                    0 < V1 <= 5 = multiplier of the row's BaseMagnitude, > 5 = the magnitude itself); V2 = chance %;
//                    V3 = who: 0 all, 1 normal enemies only, 2 elites and bosses only; DurationSec 0 = row default.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "DLRedUltimateTypes.generated.h"

UENUM(BlueprintType)
enum class EDLRedUltEffect : uint8
{
	None,
	// ---- signatures (one per ultimate)
	Sig_BurningGround,       // Supernova: burning ground. V1 Frac per 1 s tick, Duration, Radius (0 = the nova's radius)
	Sig_PhoenixRebirth,      // Phoenix: window Duration; first lethal hit -> V1 of max HP + flame burst V2 Frac (Radius)
	Sig_MeteorScatter,       // Hearthfall: V1 meteors over Duration round the aim point, V2 Frac each, Radius each
	Sig_Brand,               // Brand: cone targets marked Duration: +V1 fire damage taken; marked death spreads Status in V2 m
	Sig_Avatar,              // Avatar of Ash: Duration; mesh x V1; each landed hit -> fire wave V2 Frac, V3 deg cone, Radius m
	Sig_TsunamiCarry,        // Black Tsunami: V1 pushes over Duration, V2 push strength (cm), Radius = band half-width
	Sig_Undertow,            // Undertow: params radius V1 m, Status chance V2, Status duration Duration
	Sig_ThousandCuts,        // Thousand Cuts: after the dash, V1 targets in Radius, V2 Frac each, end behind the last
	Sig_Typhoon,             // Eye of the Typhoon: mobile cast; Duration of pulses V1 Frac in Radius; ranged hits from > V2 m deflected
	Sig_SummonCount,         // Drowned Retinue: V1 summons living V2 s
	Sig_QuakeRings,          // Matriarch's Quake: V1 rings, +V2 m each, V3 Frac each, Duration = total time, Radius = first ring
	Sig_Bastion,             // Living Bastion: allies within Radius of the ring take V1 less damage for Duration
	Sig_Chains,              // Chains of the Deep Forge: up to V1 enemies in Radius chained Duration; up to V2 of your damage moved
	Sig_ColossusFist,        // Colossus Fist: fist lands V2 s later on the target, V1 Frac, Radius, Status
	Sig_MoltenArmor,         // Molten Armor: Duration; hits on you x V1, attackers within V2 m get Status
	Sig_PaleTwin,            // Pale Twin: Duration; every skill hit you land is echoed at V1
	Sig_SwapReflect,         // Through the Glass: swap with the target; next V1 hits in Duration reflected at V2
	Sig_Hex,                 // Hex of Many Faces: Status (Charm) Duration on enemies in Radius (bosses V1 s); they hit each other
	Sig_Shatterstorm,        // Shatterstorm: after V1 s every enemy in Radius takes V2 Frac
	Sig_VoidStep,            // Void Step: hidden + invulnerable Duration, then sure crit V2 Frac in Radius, refund V1 of cooldowns
	// ---- params (folded into UDLSkillDataSubsystem::ResolveParams, so tooltips show them)
	Param_AlwaysCrit,        // +1000 crit chance on the ultimate
	Param_CastTimeMult,      // cast time x V1 (0 = instant)
	Param_RangeMult,         // range x V1
	Param_AreaMult,          // radius x V1, damage x V2 (0 or 1 = unchanged)
	Param_AreaPerSecond,     // radius x (1 + min(V2, V1 x (channel + duration seconds)))
	Param_DurationMult,      // duration and channel x V1
	Param_PierceAll,         // pierce + V1
	Param_AddLifesteal,      // lifesteal + V1 points
	// ---- on cast (before the delivery)
	Cast_PullTarget,         // pull the current target to you (V1 strength)
	Cast_PullToPoint,        // pull enemies within Radius of the aim point into it (V1 strength)
	Cast_Shotgun,            // V1 Frac to every enemy in a V2 deg cone, Radius m
	Cast_ShieldSlam,         // V1 Frac + Status (Duration) in a V2 deg cone, Radius m
	Cast_MarkTarget,         // target takes +V1 % for Duration: from your party (V2 0) or from everyone (V2 1)
	Cast_MarkStrongest,      // highest-HP enemy within Radius gets Status for Duration; killing it resets the ultimate
	Cast_BonusPerStatusNearby,// +V1 % per enemy with Status within Radius (max V2) for this cast
	Cast_BonusFromLastHits,  // +V1 % per enemy the previous cast hit (max V2)
	Cast_BonusSinceLastUse,  // up to +V1 % at V2 s since the previous cast
	Cast_RefundUlt,          // meter starts V1 full after the cast (and the cooldown left shrinks by V1)
	Cast_RandomCooldown,     // cooldown x random(V1..V2), skewed low by exponent V3
	Cast_ChanceFreeCooldown, // V1 %: no cooldown, meter stays full
	Cast_RefillDodges,       // dodge charges refilled
	Cast_DodgeIFrames,       // cast within V1 s of a dodge: invulnerable Duration s
	Cast_CCImmune,           // State.Unstoppable while the ultimate runs, + V1 s
	Cast_FlightDash,         // launch forward V1, up V2 (cm/s)
	Cast_HealAllies,         // allies within Radius healed V1 of max HP
	Cast_ShieldAllies,       // allies within Radius shielded V1 of their max HP
	Cast_HealSelfCooldown,   // heal V1 of max HP, once per V2 s
	Cast_PartyAttr,          // allies within Radius: Status names the attribute, + V1 for Duration
	Cast_PartyUltCharge,     // allies within Radius (not you): + V1 % ultimate charge
	Cast_PartyCleanse,       // allies within Radius: crowd control removed
	Cast_SelfAttr,           // you: Status names the attribute, + V1 for Duration (+ the ultimate's own time)
	Cast_SelfAttrPct,        // you: Status names the attribute, + V1 % for Duration
	Cast_TauntAndDR,         // Status (Taunt) on enemies in Radius for Duration; you take V1 less damage for Duration
	// ---- after the cast (timers)
	After_Repeat,            // V3 repeats V1 s apart, V2 Frac, area x Radius (as a multiplier)
	After_EndShockwave,      // at the end: V1 Frac in Radius at you (V2 0) or the aim point (V2 1), + Status
	After_Shells,            // V1 shells round the target V3 s later, V2 Frac each, Radius scatter
	After_Volley,            // projectile kinds: + V1 projectiles (params); others: V1 bolts at the nearest enemies (V2 Frac), Radius
	After_GroundPool,        // pool at the aim point: Status + V1 Frac per tick for Duration, Radius
	After_PulseAllies,       // V1 helpers (wolves, mercenary, stars) hit the nearest enemy each second: V2 Frac, Radius, Duration;
	                         //   V3 1 = anchored at the aim point, 0 = around you
	After_Turret,            // turret at your feet: every V2 s the nearest enemy within Radius takes V1 Frac, for Duration
	After_RepairKit,         // kit at your feet for Duration: the first ally within Radius heals V1 of max HP
	After_RevealLowHP,       // owner sees enemies under V1 HP within Radius through walls for Duration (custom depth 252)
	After_ReflectMelee,      // Duration: V1 of melee damage (attackers within V2 m) reflected
	After_SelfDR,            // Duration: you take V1 less damage
	After_AlliesBehindDR,    // Duration: allies behind you within Radius take V1 less damage
	After_ElementImmune,     // Duration: no damage of element Status
	After_Stealth,           // Duration: Stealth + V1, enemies drop you
	After_ArmorFromDamage,   // damage dealt in the next V2 s x V1 -> Defense for Duration
	After_DodgeCounter,      // a dodge within Duration: V1 Frac to enemies within Radius (once)
	After_CheatDeath,        // Duration: a lethal hit leaves you at 1 HP, once per V1 s
	After_AllyCheatDeath,    // while the ultimate runs (min Duration): allies within Radius survive one lethal hit at 1 HP
	After_Rewind,            // Duration: falling under V2 HP (or a lethal hit) rewinds you V1 s (place + HP), once
	// ---- on each ultimate hit (primary hits)
	Hit_StatusExact,         // see the header comment
	Hit_HealPerHit,          // heal V1 of max HP per enemy hit
	Hit_ArmorPen,            // ignore V1 % armor
	Hit_BonusVsBoss,         // +V1 % to bosses
	Hit_BonusVsElite,        // +V1 % to elites (not bosses)
	Hit_BonusVsBreach,       // +V1 % to Breach enemies and enemies of The Scar
	Hit_BonusMissingHP,      // +V1 % per 1 % HP the target is missing
	Hit_BonusPerMetre,       // +V1 % per metre to the target (max V2)
	Hit_Execute,             // non-boss under V1 HP: killed
	Hit_DoubleBelow,         // target under V1 HP: hit again at V2
	Hit_FreezeBelow,         // target under V1 HP: Status (Freeze) for Duration
	Hit_NoHeal,              // target cannot heal for Duration
	Hit_SpreadDebuffs,       // the target's statuses jump to V1 enemies within Radius
	Hit_SplitFirst,          // first target hit: V1 more hits at V2 on the nearest enemies within Radius
	Hit_LinkShare,           // targets chained for Duration: V1 of damage one takes goes to the others
	Hit_Decoy,               // BP event OnRedUltSpecial(Decoy); fallback: Status on enemies (V3 1 = not bosses) for Duration
	// ---- on each ultimate kill
	Kill_RefundUlt,          // + V1 ultimate
	Kill_RefundIfExecute,    // target was under V2 HP before the hit: + V1 ultimate
	Kill_Burst,              // V1 Frac + Status in Radius at the corpse
	Kill_ExplodeIfStatus,    // the dead target had Status: V1 Frac in Radius
	Kill_RaiseThrall,        // the dead rise for Duration: nearest enemy within Radius takes V1 Frac each second
	Kill_StackDamage,        // + V1 % damage for Duration, stacking
	Kill_BonusGold,          // + V1 x (100 + 10 x level) gold
	Kill_DropConsumable,     // V1 %: a random potion into the bag
	Kill_DropStone,          // V1 %: V2 Stones of Enchantment (level 1)
	MAX UMETA(Hidden)
};

/** DT_RedUltimateEffects (120 rows: the 20 ULT_ signatures and the 100 UPG_ upgrades). Generated by
 *  boss_ultimates/_generator/make_red_ult_effects.py; the same rows are compiled in (DLRedUltimateDefaults.inl). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLRedUltEffectRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLRedUltEffect Effect = EDLRedUltEffect::None;
	/** Status id(s) of DT_StatusEffects ("Stun|Knockup"), an attribute name (Cast_PartyAttr), or an element (After_ElementImmune). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Status;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float V1 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float V2 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float V3 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DurationSec = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RadiusM = 0.f;
	/** Designer note, shown in the Red Omen panel under the upgrade's own description. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** A timed red-ultimate effect running on the hero (HUD buff row, Red Omen panel). Replicated to the owner. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLRedUltWindow
{
	GENERATED_BODY()
	/** ULT_ / UPG_ row that started it. */
	UPROPERTY(BlueprintReadOnly) FName Source;
	UPROPERTY(BlueprintReadOnly) EDLRedUltEffect Effect = EDLRedUltEffect::None;
	/** Server time (GameState::GetServerWorldTimeSeconds) when it ends. */
	UPROPERTY(BlueprintReadOnly) float EndServerTime = 0.f;
	UPROPERTY(BlueprintReadOnly) float Duration = 0.f;
};

/** One red omen tier for the Red Omen panel (24 = the ultimate itself, 29..49 = upgrades). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLRedOmenTier
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) int32 Level = 24;
	/** RedPool_Ultimate<Level> pick (Q_R29_Wolf), None while not rolled. */
	UPROPERTY(BlueprintReadOnly) FName QuestId;
	/** Ember / Tide / Iron / Mirror / Wolf / Rot ... */
	UPROPERTY(BlueprintReadOnly) FName ThemeKey;
	UPROPERTY(BlueprintReadOnly) FName BossId;
	UPROPERTY(BlueprintReadOnly) FText BossName;
	/** Theme word of the upgrade boss (Bleed, Poison ...), empty for the 24. */
	UPROPERTY(BlueprintReadOnly) FText ThemeText;
	UPROPERTY(BlueprintReadOnly) bool bQuestActive = false;
	UPROPERTY(BlueprintReadOnly) bool bQuestDone = false;
	/** What was picked: the ULT_ skill (24) or the UPG_ row. None while open. */
	UPROPERTY(BlueprintReadOnly) FName Chosen;
	UPROPERTY(BlueprintReadOnly) FText ChosenName;
	UPROPERTY(BlueprintReadOnly) FText ChosenText;
};

/** Everything the HUD and the Red Omen panel show for one hero (built on the owning client from replicated state). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLRedUltimateView
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) bool bHasUltimate = false;
	UPROPERTY(BlueprintReadOnly) FName Skill;
	UPROPERTY(BlueprintReadOnly) FText DisplayName;
	UPROPERTY(BlueprintReadOnly) FText Description;
	UPROPERTY(BlueprintReadOnly) FText SignatureText;
	UPROPERTY(BlueprintReadOnly) FName ThemeKey;
	UPROPERTY(BlueprintReadOnly) FText BossName;
	/** 0..1 */
	UPROPERTY(BlueprintReadOnly) float Meter = 0.f;
	UPROPERTY(BlueprintReadOnly) TArray<FName> Upgrades;
	UPROPERTY(BlueprintReadOnly) TArray<FText> UpgradeNames;
	UPROPERTY(BlueprintReadOnly) TArray<FText> UpgradeTexts;
	UPROPERTY(BlueprintReadOnly) TArray<FDLRedUltWindow> Windows;
	UPROPERTY(BlueprintReadOnly) TArray<FDLRedOmenTier> Tiers;
};
