// Fix pack "bows": tuning for bows, crossbows and their arrows.
// Everything here can be changed in Config/DefaultGame.ini under [/Script/DeathlessLands.DLRangedSettings]
// (or Project Settings > Game > Deathless Lands - Ranged) without a compile.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Core/DLTypes.h"
#include "DLRangedSettings.generated.h"

class UStaticMesh;
class UNiagaraSystem;
class UAnimSequenceBase;

/** How an arrow weapon shoots. */
UENUM(BlueprintType)
enum class EDLArrowWeaponKind : uint8
{
	None,
	Bow,        // left click: hold to draw, release to shoot
	Crossbow,   // left click: shoots at once
};

/** Per weapon type: how its arrow flies. */
USTRUCT(BlueprintType)
struct FDLArrowWeaponTuning
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	EDLWeaponType Weapon = EDLWeaponType::None;

	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	EDLArrowWeaponKind Kind = EDLArrowWeaponKind::Bow;

	/** Arrow speed at full draw, cm/s. */
	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	float Speed = 5000.f;

	/** Share of world gravity that pulls the arrow down (0 = flies straight). */
	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	float GravityScale = 0.5f;

	/** Enemies the right-click power shot passes through after the first one. */
	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	int32 PowerShotPierce = 2;

	/** Size of the arrow model (crossbow bolts are shorter). */
	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	float ArrowScale = 1.f;
};

/** Per skill: changes to the arrow a Projectile skill fires while a bow or crossbow is held. */
USTRUCT(BlueprintType)
struct FDLSkillArrowTuning
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	FName SkillId;

	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	int32 Pierce = 0;

	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	float SpeedMult = 1.f;

	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	float GravityMult = 1.f;

	/** Total fan angle in degrees when the skill fires several arrows (below 0 = the skill code's own spread). */
	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	float SpreadDeg = -1.f;

	/** Fix pack "bows_effects": DT_StatusEffects row put on every enemy the arrow hits (Root, Blind, Vulnerable, Burn...). */
	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	FName Status;

	/** Chance in % for Status (100 = always). */
	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	float StatusChance = 100.f;

	/** Above 0: several arrows leave one after another, this many seconds apart, each aimed again (Rapid Fire). */
	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	float SequenceInterval = 0.f;
};

/** Trail effect per damage element. */
USTRUCT(BlueprintType)
struct FDLArrowTrail
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Config, Category = "Ranged")
	EDLElement Element = EDLElement::Physical;

	UPROPERTY(EditAnywhere, Config, Category = "Ranged", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem"))
	FSoftObjectPath Trail;
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Deathless Lands - Ranged"))
class DEATHLESSLANDS_API UDLRangedSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLRangedSettings();

	static const UDLRangedSettings* Get() { return GetDefault<UDLRangedSettings>(); }

	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---------- Weapons ----------

	UPROPERTY(EditAnywhere, Config, Category = "Weapons")
	TArray<FDLArrowWeaponTuning> Weapons;

	UPROPERTY(EditAnywhere, Config, Category = "Weapons")
	TArray<FDLSkillArrowTuning> SkillArrows;

	// ---------- Draw and damage ----------

	/** Damage of a tapped shot, as a share of a fully drawn one. */
	UPROPERTY(EditAnywhere, Config, Category = "Draw", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float MinChargeDamage = 0.45f;

	/** Arrow speed of a tapped shot, as a share of a fully drawn one. */
	UPROPERTY(EditAnywhere, Config, Category = "Draw", meta = (ClampMin = "0.3", ClampMax = "1.0"))
	float MinChargeSpeed = 0.7f;

	/** Full draw takes this share of the attack interval (left click). */
	UPROPERTY(EditAnywhere, Config, Category = "Draw")
	float DrawFractionLight = 0.6f;

	/** Full draw takes this share of the power shot's (doubled) interval (right click). */
	UPROPERTY(EditAnywhere, Config, Category = "Draw")
	float DrawFractionHeavy = 0.5f;

	UPROPERTY(EditAnywhere, Config, Category = "Draw")
	float MaxFullDrawSeconds = 1.6f;

	/** Even a tap takes this long before the arrow leaves. */
	UPROPERTY(EditAnywhere, Config, Category = "Draw")
	float MinDrawSeconds = 0.15f;

	/** A held draw lets go by itself after this long. */
	UPROPERTY(EditAnywhere, Config, Category = "Draw")
	float MaxHoldSeconds = 6.f;

	/** Time after the arrow leaves before the attack ends. */
	UPROPERTY(EditAnywhere, Config, Category = "Draw")
	float ReleaseRecovery = 0.25f;

	UPROPERTY(EditAnywhere, Config, Category = "Damage")
	float LightDamageMult = 1.f;

	UPROPERTY(EditAnywhere, Config, Category = "Damage")
	float PowerShotDamageMult = 2.5f;

	/** A power shot takes this many normal attack intervals. */
	UPROPERTY(EditAnywhere, Config, Category = "Damage")
	float PowerShotIntervalMult = 2.f;

	/** Each enemy an arrow passes through lowers its damage to this share. */
	UPROPERTY(EditAnywhere, Config, Category = "Damage", meta = (ClampMin = "0.1", ClampMax = "1.0"))
	float PierceDamageFalloff = 0.8f;

	/** Movement input while drawing a left-click shot / aiming a power shot (1 = no slow down). */
	UPROPERTY(EditAnywhere, Config, Category = "Draw", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DrawMoveScale = 0.6f;

	UPROPERTY(EditAnywhere, Config, Category = "Draw", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float PowerShotMoveScale = 0.4f;

	// ---------- Aim ----------

	/** Left click shots fly at the tab target when there is one (false = always where the camera points). */
	UPROPERTY(EditAnywhere, Config, Category = "Aim")
	bool bLightShotsAimAtTarget = true;

	/** Longest lead on a moving target, in seconds of arrow flight. */
	UPROPERTY(EditAnywhere, Config, Category = "Aim")
	float MaxLeadSeconds = 1.f;

	/** Where the arrow starts, measured from the hero's centre: up and forward along the shot (cm). */
	UPROPERTY(EditAnywhere, Config, Category = "Aim")
	float MuzzleUp = 45.f;

	UPROPERTY(EditAnywhere, Config, Category = "Aim")
	float MuzzleForward = 55.f;

	/** Camera field of view while aiming a power shot, as a share of the normal one. */
	UPROPERTY(EditAnywhere, Config, Category = "Aim", meta = (ClampMin = "0.4", ClampMax = "1.0"))
	float PowerShotFOVScale = 0.72f;

	UPROPERTY(EditAnywhere, Config, Category = "Aim")
	float ZoomInterpSpeed = 9.f;

	/** Arrows fly this much further than the weapon's reach before they vanish. */
	UPROPERTY(EditAnywhere, Config, Category = "Aim")
	float RangeSlack = 1.5f;

	// ---------- Arrow look ----------

	UPROPERTY(EditAnywhere, Config, Category = "Arrow", meta = (AllowedClasses = "/Script/Engine.StaticMesh"))
	FSoftObjectPath ArrowMesh;

	/** Turns the arrow model so its tip points along +X. */
	UPROPERTY(EditAnywhere, Config, Category = "Arrow")
	FRotator ArrowMeshRotation = FRotator::ZeroRotator;

	/** Target arrow length in cm (the model is scaled to it; 0 keeps the model's own size). */
	UPROPERTY(EditAnywhere, Config, Category = "Arrow")
	float ArrowLength = 80.f;

	/** An arrow that hits the world stays stuck for this long. */
	UPROPERTY(EditAnywhere, Config, Category = "Arrow")
	float StuckSeconds = 6.f;

	UPROPERTY(EditAnywhere, Config, Category = "Arrow")
	TArray<FDLArrowTrail> Trails;

	// ---------- Animation (upper body, so the legs keep moving) ----------

	/** Pulling the string back. Fitted to the draw time, then held on its last frame until the release. */
	UPROPERTY(EditAnywhere, Config, Category = "Animation", meta = (AllowedClasses = "/Script/Engine.AnimSequenceBase"))
	FSoftObjectPath DrawClip;

	/** Letting go. Crossbow left clicks use the Bow family's light attack clips (UDLHeroAnimSettings) instead. */
	UPROPERTY(EditAnywhere, Config, Category = "Animation", meta = (AllowedClasses = "/Script/Engine.AnimSequenceBase"))
	FSoftObjectPath LooseClip;

	// Fix pack "crossbow_aim": crossbows level the weapon at the shoulder (Wraith's scope raise, held while aiming)
	// and fire with a gunner's recoil clip (Wraith rifle, Belica pistol for hand crossbows). Built by
	// Tools/bows/Run_CrossbowAnims.bat. A missing clip falls back to the old behaviour (Bow family light attack).

	/** Raising a crossbow to the shoulder for an aimed (right click) shot. Held on its last frame until the shot. */
	UPROPERTY(EditAnywhere, Config, Category = "Animation", meta = (AllowedClasses = "/Script/Engine.AnimSequenceBase"))
	FSoftObjectPath CrossbowAimClip;

	/** Seconds the raise takes (the aim clip is fitted to it, never longer than the aim time itself). */
	UPROPERTY(EditAnywhere, Config, Category = "Animation", meta = (ClampMin = "0.05"))
	float CrossbowRaiseSeconds = 0.3f;

	/** Left click (shoots at once) and aimed shot with a crossbow. */
	UPROPERTY(EditAnywhere, Config, Category = "Animation", meta = (AllowedClasses = "/Script/Engine.AnimSequenceBase"))
	FSoftObjectPath CrossbowFireClip;

	UPROPERTY(EditAnywhere, Config, Category = "Animation", meta = (AllowedClasses = "/Script/Engine.AnimSequenceBase"))
	FSoftObjectPath CrossbowPowerFireClip;

	/** Hand crossbows: empty = the crossbow clip of the same kind. */
	UPROPERTY(EditAnywhere, Config, Category = "Animation", meta = (AllowedClasses = "/Script/Engine.AnimSequenceBase"))
	FSoftObjectPath HandCrossbowAimClip;

	UPROPERTY(EditAnywhere, Config, Category = "Animation", meta = (AllowedClasses = "/Script/Engine.AnimSequenceBase"))
	FSoftObjectPath HandCrossbowFireClip;

	UPROPERTY(EditAnywhere, Config, Category = "Animation", meta = (AllowedClasses = "/Script/Engine.AnimSequenceBase"))
	FSoftObjectPath HandCrossbowPowerFireClip;

	// ---------- In the hand ----------

	/** Extra turn / shift of a held bow, on top of the weapon model row (hand bone space). */
	UPROPERTY(EditAnywhere, Config, Category = "Held")
	FRotator BowHeldRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, Config, Category = "Held")
	FVector BowHeldOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, Config, Category = "Held")
	FRotator CrossbowHeldRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, Config, Category = "Held")
	FVector CrossbowHeldOffset = FVector::ZeroVector;

	/** Bows sit in the left hand (the right hand draws). Crossbows stay in the main hand. */
	UPROPERTY(EditAnywhere, Config, Category = "Held")
	bool bBowInLeftHand = true;

	/** Show an arrow on the string while drawing. */
	UPROPERTY(EditAnywhere, Config, Category = "Held")
	bool bShowNockedArrow = true;

	// ---------- Hand grip (fix pack "weapon_grip") ----------
	// Retargeted clips leave the hero's fingers open or bent the wrong way. While a bow or crossbow is out, the finger
	// bones of the gripping hands ignore the clip: every joint takes its reference pose turned by the curl below about
	// GripAxis (bone local space). Try values live with DL.Bow.Grip, then copy them here.

	UPROPERTY(EditAnywhere, Config, Category = "Grip")
	bool bGripFingers = true;

	/** Local bone axis the fingers curl around (left hand bones). */
	UPROPERTY(EditAnywhere, Config, Category = "Grip")
	FVector GripAxis = FVector(0.f, 0.f, 1.f);

	/** Right hand axis = GripAxis * this, per component (right side bones are mirrored). */
	UPROPERTY(EditAnywhere, Config, Category = "Grip")
	FVector RightGripAxisScale = FVector(1.f, 1.f, 1.f);

	/** Curl in degrees of the 1st, 2nd and 3rd joint of index, middle, ring and pinky (a fist on a grip). */
	UPROPERTY(EditAnywhere, Config, Category = "Grip")
	FVector GripDegrees = FVector(55.f, 75.f, 45.f);

	/** Thumb: local axis (left hand) and degrees per joint. Its own axis (fix pack "hand_pose": Z+ made the thumb stick
	 *  up and out of the fist, so the default turns the other way). Try live with DL.Bow.Thumb. */
	UPROPERTY(EditAnywhere, Config, Category = "Grip")
	FVector ThumbAxis = FVector(0.f, 0.f, -1.f);

	UPROPERTY(EditAnywhere, Config, Category = "Grip")
	FVector ThumbDegrees = FVector(10.f, 25.f, 20.f);

	/** Fix pack "hand_pose": turn of the bow hand at the wrist (bone space of the bow hand, hand_l by default) while a bow
	 *  is out. The held bow keeps its angle and stays in the fingers; the hand turns around it.
	 *  Try live with DL.Bow.Wrist bow <pitch> <yaw> <roll>, then copy the values here. */
	UPROPERTY(EditAnywhere, Config, Category = "Grip")
	FRotator BowWristRotation = FRotator::ZeroRotator;

	/** Same for the crossbow's trigger hand (hand_r). DL.Bow.Wrist crossbow <pitch> <yaw> <roll>. */
	UPROPERTY(EditAnywhere, Config, Category = "Grip")
	FRotator CrossbowWristRotation = FRotator::ZeroRotator;

	/** A bow's string hand: a lighter hook (the fingers on the string). */
	UPROPERTY(EditAnywhere, Config, Category = "Grip")
	FVector StringHandDegrees = FVector(25.f, 50.f, 30.f);

	/** How fast the grip blends in and out (full weight per second). */
	UPROPERTY(EditAnywhere, Config, Category = "Grip", meta = (ClampMin = "0.5"))
	float GripBlendSpeed = 8.f;

	// ---------- Lookups ----------

	const FDLArrowWeaponTuning* FindWeapon(EDLWeaponType Type) const;
	const FDLSkillArrowTuning* FindSkillArrow(FName SkillId) const;
	FSoftObjectPath FindTrail(EDLElement Element) const;

	static UStaticMesh* LoadArrowMesh();
	static UNiagaraSystem* LoadTrail(EDLElement Element);
};

namespace DLRanged
{
	/** Bow or crossbow (EDLArrowWeaponKind::None for every other weapon type). */
	DEATHLESSLANDS_API EDLArrowWeaponKind KindOf(EDLWeaponType Type);
	inline bool IsArrowWeapon(EDLWeaponType Type) { return KindOf(Type) != EDLArrowWeaponKind::None; }

	/**
	 * Launch direction that makes an arrow leaving From at Speed land on To under gravity (GravityZ is negative, cm/s2).
	 * Uses the flat (low) arc; aims straight at To when gravity is off, and at the furthest reach when To is too far.
	 */
	DEATHLESSLANDS_API FVector SolveLaunchDirection(const FVector& From, const FVector& To, float Speed, float GravityZ);
}
