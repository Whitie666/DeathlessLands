// DeathlessLands - skill + level-up card data types.
// Row structs match the CSVs in code/abilities/datatables (first CSV column = row name).
// Runtime structs are what the skill component replicates and saves.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "DLAbilityTypes.generated.h"

class UDLSkillComponent;
class UGameplayAbility;
class UFXSystemAsset;

// ------------------------------------------------------------------------------------------------
// Enums
// ------------------------------------------------------------------------------------------------

/** How the skill delivers its effect. One C++ code path per kind (UDLGameplayAbility_Skill::Deliver*). */
UENUM(BlueprintType)
enum class EDLSkillKind : uint8
{
	MeleeStrike, MeleeArc, Dash, Leap, Projectile, Beam, GroundAoE, Nova, Channel, Pull, Trap, Wall,
	Blink, SelfBuff, PartyBuff, Debuff, Heal, Shield, Guard, Summon, Form
};

/**
 * Whitie's cast rules (2 Dec / 3 Dec 2026):
 *  Instant   - combines with attacks and movement, never locks other skills.
 *  Rooted    - stronger, locks you in place for the cast animation (State.AnimLocked).
 *  Charged   - hold to charge, release to fire (State.Charging while held).
 *  Channeled - effect runs while held / for ChannelSec (State.Channeling); some are mobile (lasers).
 */
UENUM(BlueprintType)
enum class EDLCastType : uint8 { Instant, Rooted, Charged, Channeled };

UENUM(BlueprintType)
enum class EDLSkillSource : uint8 { Weapon, General, Named, Core, Relic, Ultimate, WeaponLegendary };

/** Card quality. Cards are always Magic or better (Whitie). Colours from DT_CardQuality (= item rarity colours). */
UENUM(BlueprintType)
enum class EDLCardQuality : uint8 { Magic, Rare, Epic, Heroic, Legendary, Cursed };

/** Every number a card can change on a skill. Names match Mod*Stat in DT_SkillCards. */
UENUM(BlueprintType)
enum class EDLSkillStat : uint8
{
	None,
	Damage, Area, Range, CooldownRecovery, ManaCost, CastSpeed, Duration,
	ProjectileCount, ProjectileSpeed, Pierce, Chain, Split, Ticks, RampDamage, GroundDamage,
	StatusChance, StatusPotency, StatusDuration, StatusSpread,
	CritChance, CritDamage, Lifesteal, Knockback, Charges, EchoChance, ExtraHits, ResetOnKill,
	ExecuteThreshold, ExecuteDamage, BonusVsElite, BonusVsControlled, BonusFromBehind,
	HealOnHit, HealOnCast, ManaOnHit, ManaOnCast, ShieldOnCast,
	SummonCount, SummonDuration, SummonPower, BuffPotency, HealPower, ShieldPower, Reflect,
	AttackSpeedAfterCast, MoveSpeedAfterCast, CritAfterCast, TenacityAfterCast, DamageReduction,
	DashDistance, UltimateCharge, DamageTakenWhileCasting,
	MAX UMETA(Hidden)
};

/** What a level gives (DT_LevelSchedule). */
UENUM(BlueprintType)
enum class EDLLevelEvent : uint8 { None, StartingSpell, SkillUnlock, CardDraft, UltimateQuest };

/** What the player is choosing right now. */
UENUM(BlueprintType)
enum class EDLDraftStage : uint8 { None, ChooseNewSkill, ChooseTargetSpell, ChooseCard };

// ------------------------------------------------------------------------------------------------
// Data table rows
// ------------------------------------------------------------------------------------------------

/** DT_SkillTuning: one row per skill / relic / ultimate / weapon legendary / core skill (628 rows). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSkillTuningRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLSkillSource Source = EDLSkillSource::Weapon;
	/** Starting / Weapon / General / Named / Core / Relic / Ultimate / Legendary */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Pool;
	/** Weapon type for weapon-pool skills (Sword, Dagger...), empty otherwise. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Weapon;
	/** phys fire frost storm poison blood shadow holy nature earth water sand arcane guard love */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Element;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLSkillKind Kind = EDLSkillKind::MeleeStrike;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLCastType CastType = EDLCastType::Instant;

	/** Damage per hit/tick as % of weapon damage (180 = 180%). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WeaponDamagePct = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FlatDamage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CooldownSec = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ManaCost = 10.f;
	/** Rooted: cast animation lock. Charged: time to full charge. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CastTimeSec = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ChannelSec = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RangeM = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RadiusM = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float AngleDeg = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DurationSec = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Ticks = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ProjectileCount = 0;
	/** cm/s */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ProjectileSpeed = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Pierce = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Chain = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MaxCharges = 1;

	/** Status ids from DT_StatusEffects (Burn, Bleed, Stun...). Chance in %. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Status1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Status1Chance = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Status2;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Status2Chance = 0.f;

	/** Gameplay tag of the BP buff GE for SelfBuff/PartyBuff/Form skills (Buff.Skill.<Name>). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BuffEffect;

	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bMobileWhileCasting = true;
	/** True for Rooted/Charged/Channeled: grants the lock tag while busy (combat rule). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bLocksOtherSkills = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bUsableInAir = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bCardsAllowed = true;

	/** Optional BP ability that replaces the generic UDLGameplayAbility_Skill (core skills, bespoke spells). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<UGameplayAbility> AbilityClassOverride;
	/** Key into DT_SkillMontages (Kind.CastType by default), filled per weapon type in the editor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName MontageSlot;

	/** VFX slot ids (DT_VFXSlots). The element part is swapped at runtime when a card changes the element. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName VFXCast;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName VFXProjectile;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName VFXImpact;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName VFXArea;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName VFXTrail;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName SFXSlot;

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString IconPath;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName UltimateBoss;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Summary;
};

/** DT_SkillCards: 50 rows per skill (row name = <Skill>__<CardId>). Values are Magic-quality values. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSkillCardRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Skill;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName CardId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Index = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Template;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	/** {0} {1} {2} = Mod1..3 values after quality scaling. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
	/** Card can only be offered at this quality or higher. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLCardQuality MinQuality = EDLCardQuality::Magic;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Weight = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLSkillStat Mod1Stat = EDLSkillStat::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Mod1Value = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool Mod1Scales = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLSkillStat Mod2Stat = EDLSkillStat::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Mod2Value = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool Mod2Scales = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLSkillStat Mod3Stat = EDLSkillStat::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Mod3Value = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool Mod3Scales = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName AddStatus;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ElementOverride;
	/** Card.Flag.* tags as text (Card.Flag.Returns). Parsed once on load. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Flags;
};

/** DT_UltimateUpgradeCards: red-quest ultimate upgrades (Legendary, applied by the quest reward). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLUltimateUpgradeRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BossId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 TierLevel = 29;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Theme;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLSkillStat Mod1Stat = EDLSkillStat::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Mod1Value = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLSkillStat Mod2Stat = EDLSkillStat::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Mod2Value = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLSkillStat Mod3Stat = EDLSkillStat::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Mod3Value = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName AddStatus;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Flags;
};

/** DT_GeneralCards: hero-wide cards offered when the player picks "General" instead of a spell. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLGeneralCardRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	/** "DLAttributeSet.AttackPower", several separated by | get the same value.
	 *  Life, Mana, ManaRegen, LifeRegen, Defense, WeaponDamage are applied as % of base; the rest are added. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Attribute;
	/** Magic value (percent points or flat for counts). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Value = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLCardQuality MinQuality = EDLCardQuality::Magic;
	/** Fixed drawback "Attribute:Value" (Life:-10 = -10% max life). Not scaled by quality. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Drawback;
};

/** DT_CursedCards: weird, fun trade-offs with a big upside. Offered only as an optional EXTRA card next to the normal
 *  ones (owner decision 4 Dec): Reroll Crystal 15% per reroll, plus DraftCursedOfferChance on normal offers. The CurseTag
 *  behaviours are in DLCurses.h; Benefit/Drawback attributes go into the card-attributes GE. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLCursedCardRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
	/** Same rules as FDLGeneralCardRow::Attribute. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString BenefitAttribute;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BenefitValue = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DrawbackAttribute;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DrawbackValue = 0.f;
	/** Curse.* tag granted while the card is owned; gameplay code reacts to it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName CurseTag;
};

/** DT_CardQuality */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLCardQualityRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Order = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Weight = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ValueMult = 1.f;
	/** Added to count stats (projectiles, pierce...) on top of ValueMult rounding. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 CountBonus = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Colour;
};

/** DT_LevelSchedule */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLLevelScheduleRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 FromLevel = 1;
	/** 0 = endless (no max level). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 ToLevel = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Every = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLLevelEvent Event = EDLLevelEvent::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Choices = 3;
	/** Empty = no minimum. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString MinQuality;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_StatusEffects */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLStatusEffectRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Kind;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BaseMagnitude = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BaseDurationSec = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MaxStacks = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;
	/** BP GE: SetByCaller Data.Status.Magnitude + Data.Status.Duration, grants GrantedTag. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<class UGameplayEffect> EffectClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName GrantedTag;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName VFXSlot;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bIsControl = false;
	/** Control on bosses is scaled by this (0.3 = 30% duration). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BossMagnitudeMult = 1.f;
};

/**
 * DT_VFXSlots: Projectile/Impact/Cast/Area/Beam/Trail/Aura x element (+ Status.*).
 * Asset = Niagara OR Cascade system from the project's VFX packs (Whitie: "projectile vfxes are in the project").
 * Filled automatically by ue_python/scan_vfx_packs.py, then by hand where the guess is wrong.
 */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLVFXSlotRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Category;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Element;
	/** UNiagaraSystem or UParticleSystem (both are UFXSystemAsset). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UFXSystemAsset> Asset;
	/** Optional: a pack's own projectile Blueprint. Must derive from ADLSkillProjectile to be used for hits;
	 *  any other actor class is spawned as a cosmetic attachment only. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<AActor> ProjectileClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Keywords;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Scale = 1.f;
	/** Slot used when Asset is empty (Projectile.fire -> Projectile.phys). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Fallback;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_SkillVFXOverrides: give one skill its own pack effect instead of the element default. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSkillVFXOverrideRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UFXSystemAsset> Cast;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UFXSystemAsset> Projectile;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UFXSystemAsset> Impact;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UFXSystemAsset> Area;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UFXSystemAsset> Trail;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_SkillMontages: MontageSlot (Kind.CastType) x weapon type -> montage. Missing = generic per slot. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSkillMontageRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName MontageSlot;
	/** Empty = any weapon. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Weapon;
	/** A montage, or a plain animation sequence (played as a dynamic montage on "DefaultSlot"; fix pack anims). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<class UAnimSequenceBase> Montage;
	/** Fallback hit time if the montage has no "Hit" AnimNotify (seconds into the montage). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HitTime = 0.25f;
};

// ------------------------------------------------------------------------------------------------
// Runtime
// ------------------------------------------------------------------------------------------------

/** One card the hero picked. Kept per life (permadeath wipes it). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLCardPick
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 Level = 0;
	/** Skill row name; NAME_None = a General or Cursed card. */
	UPROPERTY(BlueprintReadOnly, SaveGame) FName Skill;
	/** Row name in DT_SkillCards / DT_GeneralCards / DT_CursedCards / DT_UltimateUpgradeCards. */
	UPROPERTY(BlueprintReadOnly, SaveGame) FName CardRow;
	UPROPERTY(BlueprintReadOnly, SaveGame) EDLCardQuality Quality = EDLCardQuality::Magic;
	UPROPERTY(BlueprintReadOnly, SaveGame) bool bRerolled = false;
	/** 1 for the first copy of this card, 2 for the second... (cards stack). */
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 StackIndex = 1;
	/** Weapon-spell cards stay attached to the weapon item (guess, spec 4a). */
	UPROPERTY(BlueprintReadOnly, SaveGame) FGuid WeaponItemId;
};

/** One card offered in a draft. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLCardOffer
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName CardRow;
	UPROPERTY(BlueprintReadOnly) EDLCardQuality Quality = EDLCardQuality::Magic;
	/** Which table: 0 skill, 1 general, 2 cursed. */
	UPROPERTY(BlueprintReadOnly) uint8 Table = 0;
	/** How many of this card the hero already has (for the "x2" badge). */
	UPROPERTY(BlueprintReadOnly) int32 OwnedStacks = 0;
	/** Cursed card (Table 2): always an optional extra next to at least the normal number of non-cursed cards.
	 *  The holo card UI reads it for the cursed look (FDLCardView::bCursed). */
	UPROPERTY(BlueprintReadOnly) bool bCursed = false;
};

/** The open draft (owner-only replication). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLDraftState
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) EDLDraftStage Stage = EDLDraftStage::None;
	UPROPERTY(BlueprintReadOnly) int32 Level = 0;
	UPROPERTY(BlueprintReadOnly) EDLCardQuality MinQuality = EDLCardQuality::Magic;
	/** ChooseNewSkill: skill row names offered. */
	UPROPERTY(BlueprintReadOnly) TArray<FName> SkillChoices;
	/** ChooseCard: the target spell (NAME_None = General). */
	UPROPERTY(BlueprintReadOnly) FName TargetSkill;
	UPROPERTY(BlueprintReadOnly) TArray<FDLCardOffer> Cards;
	UPROPERTY(BlueprintReadOnly) bool bRerollUsed = false;
	/** Server time the draft opened (UI can show how long it has been open). */
	UPROPERTY(BlueprintReadOnly) float OpenedServerTime = 0.f;
};

/** Resolved numbers of one skill = tuning row + every card + gear. Same function feeds combat and UI. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSkillParams
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName Skill;
	UPROPERTY(BlueprintReadOnly) FName Element;
	UPROPERTY(BlueprintReadOnly) EDLSkillKind Kind = EDLSkillKind::MeleeStrike;
	UPROPERTY(BlueprintReadOnly) EDLCastType CastType = EDLCastType::Instant;
	UPROPERTY(BlueprintReadOnly) float WeaponDamagePct = 0.f;
	UPROPERTY(BlueprintReadOnly) float FlatDamage = 0.f;
	UPROPERTY(BlueprintReadOnly) float CooldownSec = 0.f;
	UPROPERTY(BlueprintReadOnly) float ManaCost = 0.f;
	UPROPERTY(BlueprintReadOnly) float CastTimeSec = 0.f;
	UPROPERTY(BlueprintReadOnly) float ChannelSec = 0.f;
	UPROPERTY(BlueprintReadOnly) float RangeCm = 0.f;
	UPROPERTY(BlueprintReadOnly) float RadiusCm = 0.f;
	UPROPERTY(BlueprintReadOnly) float AngleDeg = 0.f;
	UPROPERTY(BlueprintReadOnly) float DurationSec = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 Ticks = 1;
	UPROPERTY(BlueprintReadOnly) int32 ProjectileCount = 0;
	UPROPERTY(BlueprintReadOnly) float ProjectileSpeed = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 Pierce = 0;
	UPROPERTY(BlueprintReadOnly) int32 Chain = 0;
	UPROPERTY(BlueprintReadOnly) int32 Split = 0;
	UPROPERTY(BlueprintReadOnly) int32 MaxCharges = 1;
	UPROPERTY(BlueprintReadOnly) bool bMobileWhileCasting = true;
	UPROPERTY(BlueprintReadOnly) bool bLocksOtherSkills = false;
	/** Status id -> chance %. */
	UPROPERTY(BlueprintReadOnly) TMap<FName, float> Statuses;
	/** Every other stat (crit, lifesteal, echo, summon count...) as a flat sum. Area/Duration already applied. */
	UPROPERTY(BlueprintReadOnly) TMap<EDLSkillStat, float> Extra;
	/** Card.Flag.* collected from picked cards. */
	UPROPERTY(BlueprintReadOnly) FGameplayTagContainer Flags;
	/** Visual scale for VFX (grows with area, Whitie: bigger area = bigger effect). */
	UPROPERTY(BlueprintReadOnly) float VisualScale = 1.f;

	float GetExtra(EDLSkillStat Stat) const { const float* V = Extra.Find(Stat); return V ? *V : 0.f; }
};

/** A learned skill (or ultimate) in the hero's 12 slots. Fast-array replicated, cooldown + charges inside. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLLearnedSkill : public FFastArraySerializerItem
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, SaveGame) FName Skill;
	/** = the spec InputID: 1..11 keys 1-8,Q,E,R, 12 ultimate (key 9 since R4, was F), 21..25 weapon/set spells (Z X C V G), 101..108 relic bar. */
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 Slot = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 LearnedLevel = 0;
	/** Server time when the next charge is ready (0 = all charges ready). */
	UPROPERTY(BlueprintReadOnly) float RechargeEndServerTime = 0.f;
	UPROPERTY(BlueprintReadOnly) float RechargeDuration = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 Charges = 1;
	UPROPERTY(BlueprintReadOnly) int32 MaxCharges = 1;
	/** Source item for weapon / relic spells. */
	UPROPERTY(BlueprintReadOnly, SaveGame) FGuid ItemId;
};

USTRUCT()
struct DEATHLESSLANDS_API FDLLearnedSkillArray : public FFastArraySerializer
{
	GENERATED_BODY()
	UPROPERTY() TArray<FDLLearnedSkill> Items;
	UPROPERTY(NotReplicated) TObjectPtr<UDLSkillComponent> Owner = nullptr;

	void PostReplicatedAdd(const TArrayView<int32>& AddedIndices, int32 FinalSize);
	void PostReplicatedChange(const TArrayView<int32>& ChangedIndices, int32 FinalSize);
	void PreReplicatedRemove(const TArrayView<int32>& RemovedIndices, int32 FinalSize);

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FDLLearnedSkill, FDLLearnedSkillArray>(Items, DeltaParms, *this);
	}
};
template<> struct TStructOpsTypeTraits<FDLLearnedSkillArray> : public TStructOpsTypeTraitsBase2<FDLLearnedSkillArray>
{
	enum { WithNetDeltaSerializer = true };
};

/** A stored level / free draft reward in the hero save (same fields as FDLLevelReward, which lives in
 *  DLSkillDataSubsystem.h and cannot be used here). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSavedLevelReward
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) int32 Level = 0;
	UPROPERTY(SaveGame) EDLLevelEvent Event = EDLLevelEvent::None;
	UPROPERTY(SaveGame) int32 Choices = 3;
	UPROPERTY(SaveGame) EDLCardQuality MinQuality = EDLCardQuality::Magic;
};

/** A queued quest/NPC draft in the hero save (ultimate unlock / upgrade, trainer swap), with its offers when its window
 *  had already been open (combat time limit, or open at save time). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSavedQueuedDraft
{
	GENERATED_BODY()
	/** UDLSkillComponent::EDraftKind as a number (2 UltimateUnlock, 3 UltimateUpgrade, 5 TrainerSwap). */
	UPROPERTY(SaveGame) uint8 Kind = 0;
	UPROPERTY(SaveGame) FName Theme;
	UPROPERTY(SaveGame) EDLCardQuality MinQuality = EDLCardQuality::Magic;
	UPROPERTY(SaveGame) int32 SwapInput = INDEX_NONE;
	/** Stage None = roll the offers when it opens. */
	UPROPERTY(SaveGame) FDLDraftState Parked;
};

/** What gets written to the character save (permadeath deletes it). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSkillSaveData
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) FName ArchetypeWeapon;
	UPROPERTY(SaveGame) TArray<FDLLearnedSkill> Skills;
	/** Card picks, cursed cards included (DT_CursedCards rows, Skill None): their Curse.* tags come back on import. */
	UPROPERTY(SaveGame) TArray<FDLCardPick> Picks;
	/** Older saves: levels with a stored reward. Newer saves use PendingRewardList (bHasDraftQueue). */
	UPROPERTY(SaveGame) TArray<int32> PendingLevels;
	/** The draft queue (owner decision 5): every stored level / free draft in order, and the quest/NPC drafts. */
	UPROPERTY(SaveGame) bool bHasDraftQueue = false;
	UPROPERTY(SaveGame) TArray<FDLSavedLevelReward> PendingRewardList;
	UPROPERTY(SaveGame) TArray<FDLSavedQueuedDraft> QueuedDrafts;
	/** The level / free draft that was open or put away ("Later", combat limit): reopened with the same offers and
	 *  reroll state (a used Reroll Crystal is not handed back by a relog). */
	UPROPERTY(SaveGame) FDLDraftState ParkedLevelDraft;
	UPROPERTY(SaveGame) int32 RerollCrystals = 0;
	UPROPERTY(SaveGame) int32 LastProcessedLevel = 0;
	/** Draft seed: offers are deterministic per hero + level, so relogging can't fish for better cards. */
	UPROPERTY(SaveGame) int32 Seed = 0;
	/** Ultimate meter 0..1. */
	UPROPERTY(SaveGame) float UltimateCharge = 0.f;
	/** Seconds left on each cooldown at save time (server pauses when offline, so remaining time is kept). */
	UPROPERTY(SaveGame) TMap<FName, float> CooldownLeft;
};
