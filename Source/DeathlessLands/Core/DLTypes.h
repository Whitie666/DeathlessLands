// Core data types shared by loot, skills, combat and UI.
// Numbers come from the "Loot, Gear and Gem System v1" design doc. Everything is plain structs
// so it can move to Data Tables (FTableRowBase rows) without changing gameplay code.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Loot/DLLootTypes.h"  // pack enum (replaces the prototype one)
#include "AI/DLEnemyAITypes.h"  // pack enum (replaces the prototype one)
#include "DLTypes.generated.h"

// What kind of item this is (where it can go).
UENUM(BlueprintType)
enum class EDLItemSlot : uint8
{
	None,
	Helmet,
	Shoulders,
	Chest,
	Hands,
	Legs,
	Boots,
	Coat,
	OneHand,
	TwoHand
};

// All 33 weapon types from the loot doc.
UENUM(BlueprintType)
enum class EDLWeaponType : uint8
{
	None,
	// 1h
	Sword, Axe, Mace, Dagger, Shield, Rapier, Scimitar, Hatchet, WarPick, Flail, Whip, Claws, Gauntlets,
	Sickle, ShortSpear, Chakram, Wand, Torch, Buckler,
	// 2h
	Greatsword, GreatHammer, Polearm, BattleStaff, Greataxe, Katana, Scythe, Halberd, Twinblade, Lance,
	Greatclub, Chainblade, WarScepter, Anchor,
	// bows and crossbows (fix pack "bows"; appended, so saved numbers of the older types stay the same)
	Shortbow, Longbow, Crossbow, HandCrossbow,
	// rebuild (Dec 2026): two-handed caster staff; right mouse charges a magic bolt
	MagicStaff,
	Count UMETA(Hidden)
};

UENUM(BlueprintType)
enum class EDLStat : uint8
{
	None,
	MaxHealth,
	MaxMana,
	ManaRegen,
	LifeRegen,
	AttackPower,
	SpellPower,
	Defense,
	WeaponDamage,
	PhysicalDamagePct,
	SpellDamagePct,
	ElementalDamage,
	AttackSpeedPct,
	CritChance,
	CritMultiplier,
	MoveSpeedPct,
	CooldownRecoveryPct,
	ResistancePct,
	LifeOnHit,
	LifestealPct,
	DodgeCharges,
	MagicFindPct,
	DamageReductionPct,
	AreaPct,
	SpellLevel
};

UENUM(BlueprintType)
enum class EDLSkillShape : uint8
{
	MeleeArc,	// cone in front of the caster
	SelfAoE,	// circle around the caster
	GroundAoE,	// circle at the target (or in front), with a telegraph
	Projectile,	// one or more bolts
	Dash		// caster rushes forward and hits along the path
};

UENUM(BlueprintType)
enum class EDLElement : uint8
{
	Physical,
	Fire,
	Cold,
	Lightning,
	Poison,
	Shadow,
	Holy
};

UENUM(BlueprintType)
enum class EDLSkillCategory : uint8
{
	Personal,
	Weapon,
	Ultimate,
	Legendary
};

USTRUCT(BlueprintType)
struct FDLAffix
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EDLStat Stat = EDLStat::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Value = 0.f;
};

// An item is a small struct, not an actor. Only pickups and equipped meshes spawn actors.
USTRUCT(BlueprintType)
struct FDLItem
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FGuid Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EDLItemSlot Slot = EDLItemSlot::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EDLWeaponType WeaponType = EDLWeaponType::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EDLRarity Rarity = EDLRarity::Common;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 ItemLevel = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FDLAffix> Implicits;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FDLAffix> Affixes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Sockets = 0;

	// Spells this weapon grants (1 for 1h, 2 for 2h).
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FName> GrantedSpells;

	// Extra strong spell on legendary weapons.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FName LegendarySpell;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 SpellLevel = 1;

	// One number that drives the random look (colours, finish, glow) on every machine.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 LookSeed = 0;

	bool IsValid() const { return Slot != EDLItemSlot::None; }
	bool IsWeapon() const { return Slot == EDLItemSlot::OneHand || Slot == EDLItemSlot::TwoHand; }
	float GetStatTotal(EDLStat Stat) const;
};

// Base stats of a weapon type. Rarity, affixes, ilvl and enchanting only add on top.
USTRUCT(BlueprintType)
struct FDLWeaponTypeDef : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EDLWeaponType Type = EDLWeaponType::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bTwoHanded = false;

	// Off-hand only (shield, buckler). Does not swing on left click.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bOffHandOnly = false;

	// Light attack fires a bolt instead of a swing (wand, chakram, war scepter).
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bRanged = false;

	// Base damage per hit at ilvl 1. Grows with ilvl.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float BaseDamage = 10.f;

	// Multiplies the 0.5 starting attacks per second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float SpeedMult = 1.f;

	// Percent.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float BaseCrit = 5.f;

	// Centimetres.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Reach = 200.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EDLElement Element = EDLElement::Physical;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FName> SpellPool;
};

// Definition of a skill or spell. Effects are drawn from Shape + Element + final Radius, so a
// fire spell converted to cold looks cold, and area bonuses make the visual bigger too.
USTRUCT(BlueprintType)
struct FDLSkillDef : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FName Id;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EDLSkillCategory Category = EDLSkillCategory::Personal;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EDLSkillShape Shape = EDLSkillShape::MeleeArc;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EDLElement Element = EDLElement::Physical;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float ManaCost = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Cooldown = 3.f;

	// Damage as a multiple of the caster's base hit.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float DamageMult = 1.f;

	// Cast range or melee reach (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Range = 300.f;

	// Area radius (cm) before Area bonuses.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Radius = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 Projectiles = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float DashDistance = 0.f;

	// Percent of damage dealt returned as life.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float LifeLeechPct = 0.f;

	// Spells scale with Spell Power, attacks with Attack Power.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bSpell = true;

	// Seconds before the hit lands (telegraph time for ground spells).
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Windup = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Knockback = 0.f;

	// Optional per-spell animation; falls back to a generic cast if empty.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FSoftObjectPath Montage;
};

// Everything a client needs to draw one spell effect. Sent once per cast.
USTRUCT(BlueprintType)
struct FDLSpellCue
{
	GENERATED_BODY()

	UPROPERTY()
	FName SkillId;

	UPROPERTY()
	EDLSkillShape Shape = EDLSkillShape::MeleeArc;

	UPROPERTY()
	EDLElement Element = EDLElement::Physical;

	UPROPERTY()
	FVector_NetQuantize Start;

	UPROPERTY()
	FVector_NetQuantize End;

	// Final radius after Area bonuses.
	UPROPERTY()
	float Radius = 0.f;

	UPROPERTY()
	float Duration = 0.3f;

	// Hostile telegraph (enemy attacks) draws red.
	UPROPERTY()
	bool bTelegraph = false;
};

class UMeshComponent;

namespace DLUtil
{
	// Gives a mesh the plain engine shape material in one flat colour (placeholder art).
	void TintMesh(UMeshComponent* Mesh, const FLinearColor& Color);

	FLinearColor RarityColor(EDLRarity Rarity);
	FString RarityName(EDLRarity Rarity);
	FString StatName(EDLStat Stat);
	bool IsPercentStat(EDLStat Stat);
	FString FormatAffix(const FDLAffix& Affix);
	FLinearColor ElementColor(EDLElement Element);
	FString ElementName(EDLElement Element);
	FString EquipSlotName(EDLEquipSlot Slot);
	FString ItemSlotName(EDLItemSlot Slot);
	// Stat curve shared by items and enemies so nothing outscales by accident.
	inline float LevelScale(int32 Level) { return 1.f + 0.12f * FMath::Max(0, Level); }
}
