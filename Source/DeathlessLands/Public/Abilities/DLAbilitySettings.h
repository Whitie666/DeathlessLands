// DeathlessLands - Project Settings > Game > DeathlessLands Abilities.
// Every table, effect class and tuning constant the skill system needs. Defaults match the generated data.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GameplayTagContainer.h"
#include "Abilities/DLAbilityTypes.h"
#include "DLAbilitySettings.generated.h"

class UDataTable;
class UGameplayEffect;
class UGameplayAbility;
class ADLSkillProjectile;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Abilities"))
class DEATHLESSLANDS_API UDLAbilitySettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLAbilitySettings* Get() { return GetDefault<UDLAbilitySettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---------------- Tables
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> SkillTuningTable;      // DT_SkillTuning
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> SkillCardsTable;       // DT_SkillCards
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> GeneralCardsTable;     // DT_GeneralCards
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> CursedCardsTable;      // DT_CursedCards
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> UltimateUpgradeTable;  // DT_UltimateUpgradeCards
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> CardQualityTable;      // DT_CardQuality
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> LevelScheduleTable;    // DT_LevelSchedule
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> StatusEffectsTable;    // DT_StatusEffects
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> VFXSlotsTable;         // DT_VFXSlots
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> SkillVFXOverridesTable; // DT_SkillVFXOverrides
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> SkillMontagesTable;    // DT_SkillMontages (made in editor)

	// ---------------- Effects (BP children made once, see README)
	/** Instant GE, modifier IncomingDamage <- Execution UDLDamageExecution. */
	UPROPERTY(Config, EditAnywhere, Category = "Effects") TSoftClassPtr<UGameplayEffect> DamageEffect;
	/** Instant GE, ManaCurrent += SetByCaller Data.Cost (negative). */
	UPROPERTY(Config, EditAnywhere, Category = "Effects") TSoftClassPtr<UGameplayEffect> CostEffect;
	/** Instant GE, IncomingHeal += SetByCaller Data.Heal. */
	UPROPERTY(Config, EditAnywhere, Category = "Effects") TSoftClassPtr<UGameplayEffect> HealEffect;
	/** Instant GE, IncomingShield += SetByCaller Data.Shield. */
	UPROPERTY(Config, EditAnywhere, Category = "Effects") TSoftClassPtr<UGameplayEffect> ShieldEffect;
	/** Infinite GE with State.Drafting + damage immunity (belt and braces with the attribute set check). */
	UPROPERTY(Config, EditAnywhere, Category = "Effects") TSoftClassPtr<UGameplayEffect> DraftingEffect;
	/** Infinite GE made by ue_python/make_card_effects.py: for every attribute X one Additive modifier
	 *  (SetByCaller Data.Attr.X) and one MultiplyAdditive modifier (SetByCaller Data.AttrPct.X).
	 *  Holds the sum of all General + Cursed cards; re-applied when a card is picked. */
	UPROPERTY(Config, EditAnywhere, Category = "Effects") TSoftClassPtr<UGameplayEffect> CardAttributesEffect;
	/** Generic duration buffs used by "after cast" card stats. SetByCaller Data.Magnitude + Data.Duration. */
	UPROPERTY(Config, EditAnywhere, Category = "Effects") TMap<EDLSkillStat, TSoftClassPtr<UGameplayEffect>> AfterCastEffects;
	/** Buff.Skill.<Name> -> BP buff GE for SelfBuff/PartyBuff/Form skills. Missing = GenericSkillBuffEffect. */
	UPROPERTY(Config, EditAnywhere, Category = "Effects") TMap<FGameplayTag, TSoftClassPtr<UGameplayEffect>> SkillBuffEffects;
	UPROPERTY(Config, EditAnywhere, Category = "Effects") TSoftClassPtr<UGameplayEffect> GenericSkillBuffEffect;

	// ---------------- Classes
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UGameplayAbility> DefaultSkillAbility;   // UDLGameplayAbility_Skill or a BP child
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<ADLSkillProjectile> DefaultProjectileClass;
	/** BP actor for Trap/Wall/GroundAoE/LeavesGround zones (ADLSkillAreaActor child). */
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<AActor> DefaultAreaClass;
	/** Summons: Summon skills spawn this pawn class unless the skill has a BP override. */
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<APawn> DefaultSummonClass;

	/** Where the v3 icon set was imported; IconPath "Skills/Weapon/Sword/T_Icon_Skill_X.png" is appended. */
	UPROPERTY(Config, EditAnywhere, Category = "Classes") FString IconRoot = TEXT("/Game/DeathlessLands/UI/Icons/");

	// ---------------- Progression (Whitie: 12 skills, ultimate 12th, unlock every other level)
	UPROPERTY(Config, EditAnywhere, Category = "Progression") int32 MaxSkillSlots = 12;
	/** How many Starting-pool spells a new hero gets at level 1 (Whitie: starting spells only from the weapon's own pool). */
	UPROPERTY(Config, EditAnywhere, Category = "Progression") int32 StartingSpellCount = 1;
	/** Skill unlocks roll from General pool + the hero's starting weapon pool (Whitie 3 Dec). */
	UPROPERTY(Config, EditAnywhere, Category = "Progression") bool bUnlocksUseStartingWeaponPool = true;
	/** Weight of weapon-pool skills vs general-pool skills when rolling unlock choices. */
	UPROPERTY(Config, EditAnywhere, Category = "Progression") float WeaponPoolWeight = 2.f;
	UPROPERTY(Config, EditAnywhere, Category = "Progression") float GeneralPoolWeight = 1.f;
	/** Pool=Core skills that are still offered in every skill unlock draft (Whitie: revive skills are in every random pool). */
	UPROPERTY(Config, EditAnywhere, Category = "Progression") TArray<FName> CoreSkillsInUnlockPool = { FName(TEXT("Revive")) };
	/** "Random" archetype: roll from every weapon pool. */
	UPROPERTY(Config, EditAnywhere, Category = "Progression") FName RandomArchetypeName = TEXT("Random");
	/** Card drafts can also offer the General (hero-wide) card set as a "spell". */
	UPROPERTY(Config, EditAnywhere, Category = "Progression") bool bOfferGeneralCards = true;
	/** Weapon spells (Z X C V) can take cards (cards stay on the weapon item, guess). */
	UPROPERTY(Config, EditAnywhere, Category = "Progression") bool bCardsOnWeaponSpells = true;

	// ---------------- Draft
	/** Owner decision 5 (4 Dec): level-up drafts can be opened during combat, the game never pauses (co-op) and drafts
	 *  queue, so the player takes them now or after the fight. The hero stays immortal and can't act while choosing
	 *  (Whitie), so in combat the window is limited: it closes on its own after DraftCombatMaxOpenSeconds (the draft stays
	 *  queued with the same offers), and a window can open again in combat only DraftCombatReopenCooldown seconds after the
	 *  last one that was open in combat closed (pick, "Later" or time out). Out of combat there is no limit. 0 = no limit.
	 *  Both defaults are guesses (not set by the owner). bAllowDraftInCombat = false would refuse in-combat opening. */
	UPROPERTY(Config, EditAnywhere, Category = "Draft", meta = (ClampMin = "0")) float DraftCombatMaxOpenSeconds = 10.f;
	UPROPERTY(Config, EditAnywhere, Category = "Draft", meta = (ClampMin = "0")) float DraftCombatReopenCooldown = 20.f;
	/** 0 = no limit. If set, an open draft auto-picks the first card after this many seconds (anti-abuse of immortality). */
	UPROPERTY(Config, EditAnywhere, Category = "Draft") float DraftAutoPickSeconds = 0.f;
	UPROPERTY(Config, EditAnywhere, Category = "Draft") bool bAllowDraftInCombat = true;
	/** Reroll Crystal: rerolls all 3 once per draft. Chances per reroll (Whitie 2 Dec: "15% chance at least one card is
	 *  higher quality, 15% chance of a cursed card"). The cursed card is ADDED as an optional extra pick next to the normal
	 *  cards (owner decision 4 Dec: a draft never consists only of cursed cards). */
	UPROPERTY(Config, EditAnywhere, Category = "Draft") float RerollQualityUpChance = 0.15f;
	UPROPERTY(Config, EditAnywhere, Category = "Draft") float RerollCursedChance = 0.15f;
	/** Chance that a normal (not rerolled) card offer also shows one optional cursed card next to the normal ones.
	 *  0 = cursed cards only come from the Reroll Crystal (the loot doc rule). */
	UPROPERTY(Config, EditAnywhere, Category = "Draft") float DraftCursedOfferChance = 0.f;
	UPROPERTY(Config, EditAnywhere, Category = "Draft") int32 MaxRerollsPerDraft = 1;
	/** Item id of the Reroll Crystal in the loot tables (for inventory integration). */
	UPROPERTY(Config, EditAnywhere, Category = "Draft") FName RerollCrystalItemId = TEXT("RerollCrystal");

	// ---------------- Damage formula (UDLDamageExecution)
	/** AttackPower / SpellPower rating -> % bonus: Bonus% = Rating * RatingToPct. */
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float RatingToPct = 0.5f;
	/** Mitigation = Defense / (Defense + DefenseK * AttackerLevel + DefenseBase). */
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float DefenseK = 50.f;
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float DefenseBase = 400.f;
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float MaxDefenseMitigation = 0.75f;
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float ResistCap = 75.f;
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float DamageReductionCap = 60.f;
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float MaxShieldFractionOfLife = 1.f;
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float ExecuteHealthFraction = 0.3f;
	/** Share of a hit a Guard skill blocks (rest goes through). */
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float GuardBlockFraction = 0.8f;
	/** Base heal of a Heal skill as % of the caster's max life, before cards and Healing Done. */
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float HealBasePctOfLife = 18.f;
	/** Base shield of a Shield skill as % of the caster's max life. */
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float ShieldBasePctOfLife = 25.f;
	/** Buff skill default strength (Data.Magnitude) before Buff Potency cards. */
	UPROPERTY(Config, EditAnywhere, Category = "Damage") float BuffBaseMagnitude = 20.f;
	/** Tag on elite / boss enemies (the enemy brain should add Enemy.Rank.Elite / Enemy.Boss as loose tags). */
	UPROPERTY(Config, EditAnywhere, Category = "Damage") FGameplayTagContainer EliteOrBossTags;
	UPROPERTY(Config, EditAnywhere, Category = "Damage") FGameplayTagContainer ControlledTags;

	// ---------------- Card scaling
	/** Area cards: each pick adds max(MinAreaStep, Value * AreaFalloff^(picks-1)) (Whitie: always at least +10%). */
	UPROPERTY(Config, EditAnywhere, Category = "Cards") float AreaFalloff = 0.85f;
	UPROPERTY(Config, EditAnywhere, Category = "Cards") float MinAreaStepPct = 10.f;
	/** Cooldown recovery is diminishing: CD = Base / (1 + Recovery/100). Never below MinCooldownSec. */
	UPROPERTY(Config, EditAnywhere, Category = "Cards") float MinCooldownSec = 0.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Cards") float MaxManaCostReductionPct = 90.f;
	/** VFX scale = (1 + Area%/100)^VisualAreaExponent, so bigger areas look bigger without exploding. */
	UPROPERTY(Config, EditAnywhere, Category = "Cards") float VisualAreaExponent = 0.75f;

	// ---------------- Cursed cards (DT_CursedCards CurseTag column, DLCurses.h). Defaults = the card texts.
	/** Curse damage that hits the hero himself (Unstable Ground, Lightning Rod in a thunderstorm) and the health drains
	 *  (Endless Hunger, Nightborn, Overcharge) stop at 1 HP when false, so an optional curse never downs a permadeath hero. */
	UPROPERTY(Config, EditAnywhere, Category = "Curses") bool bCurseSelfDamageCanKill = false;
	/** Blood Magic: health paid per point of mana cost. */
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float BloodMagicHealthPerMana = 1.f;
	/** Mirror Dance: mana per dodge (a dodge needs this much mana). */
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float MirrorDanceManaCost = 15.f;
	/** Mirror Dance: how long after a dodge the free recast may arrive (server and client each open it on their dodge). */
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float MirrorDanceWindowSec = 1.f;
	/** Unstable Ground: every N s (in combat) the ground under the hero erupts after a short warning. */
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float EruptionIntervalSec = 10.f;
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float EruptionWarningSec = 1.f;
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float EruptionRadiusCm = 300.f;
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float EruptionWeaponDamagePct = 300.f;
	/** Lightning Rod: a storm strike on a random enemy near the hero every N s (and on the hero in a thunderstorm). */
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float LightningRodIntervalSec = 4.f;
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float LightningRodRangeCm = 1500.f;
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float LightningRodWeaponDamagePct = 150.f;
	/** Death Dancer: damage around the hero when a dodge starts. */
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float DancerDodgeRadiusCm = 250.f;
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float DancerDodgeWeaponDamagePct = 75.f;
	/** Lone Wolf: party members closer than this count as "near". */
	UPROPERTY(Config, EditAnywhere, Category = "Curses") float LoneWolfRangeCm = 2000.f;

	// ---------------- Paired ultimate (Whitie: consensual, replaces the normal ultimate near another hero)
	UPROPERTY(Config, EditAnywhere, Category = "Paired Ultimate") float PairedRangeCm = 350.f;
	/** Both players must have "Allow paired ultimates" on in Gameplay settings (consent). */
	UPROPERTY(Config, EditAnywhere, Category = "Paired Ultimate") bool bRequireBothOptIn = true;
	UPROPERTY(Config, EditAnywhere, Category = "Paired Ultimate") FName PairedUltimateSkill = TEXT("PairedUltimate");
};
