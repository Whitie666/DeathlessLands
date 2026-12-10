// Hero animation sets (fix pack "anims", 6 Dec 2026): which clip plays for swimming, gliding, falls, landings,
// draw/sheathe and each weapon family's light/heavy/air attacks. Every entry is a list or a path, so a clip can be
// swapped in Config/DefaultGame.ini [/Script/DeathlessLands.DLHeroAnimSettings] without a compile.
// The clips are made by Tools/anims/build_hero_anims.py (retargets onto the hero skeleton). A path that does not load
// is skipped, so the game keeps working with the old prototype clips until that script has run.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLHeroAnimSettings.generated.h"

class UAnimSequenceBase;
class UAnimMontage;

USTRUCT()
struct DEATHLESSLANDS_API FDLWeaponAnimFamily
{
	GENERATED_BODY()

	UPROPERTY(Config, EditAnywhere, Category = "Family") FName Family;
	/** EDLWeaponType names (Sword, Greataxe...) that use this family. "Dual" and "None" are picked in code. */
	UPROPERTY(Config, EditAnywhere, Category = "Family") TArray<FName> Weapons;
	/** Light attack combo, played in order. */
	UPROPERTY(Config, EditAnywhere, Category = "Family") TArray<FSoftObjectPath> Light;
	UPROPERTY(Config, EditAnywhere, Category = "Family") FSoftObjectPath Heavy;
	/** heavy_charge (8 Dec): optional wind-up clip while right click is held (held on its last frame), then Heavy plays
	 *  from the start. Empty = Heavy itself plays and pauses at HeavyHoldFrac (its own wind-up), then finishes on release. */
	UPROPERTY(Config, EditAnywhere, Category = "Family") FSoftObjectPath Charge;
	/** Fraction of the Heavy clip where the wind-up pose is held while charging (no Charge clip). */
	UPROPERTY(Config, EditAnywhere, Category = "Family") float HeavyHoldFrac = 0.35f;
	/** Light attack while in the air. */
	UPROPERTY(Config, EditAnywhere, Category = "Family") FSoftObjectPath Air;
	/** Upper-body clips when the weapons come out / go away (out of combat). Empty = instant swap. */
	UPROPERTY(Config, EditAnywhere, Category = "Family") FSoftObjectPath Draw;
	UPROPERTY(Config, EditAnywhere, Category = "Family") FSoftObjectPath Sheathe;
	/** anims_v2 (8 Dec): family used instead while this family's first Light clip is not in the project yet
	 *  (e.g. the Mega Spear clips before Tools/anims/build_hero_anims.py made them). Empty = none. */
	UPROPERTY(Config, EditAnywhere, Category = "Family") FName Fallback;
};

UENUM()
enum class EDLHeroLoco : uint8
{
	SwimSurfaceIdle, SwimSurfaceMove, SwimUnderIdle, SwimUnderMove,
	Glide, GlideDive, FallHigh, Climb, Slide,
	LandSoft, LandMedium, LandHard,
	CrouchIdle, CrouchWalk, CrouchEnter, CrouchExit, Mantle,   // crouch_climb (8 Dec)
	LocoIdle, LocoWalk, LocoRun, LocoSprint, JumpRun, StairsWalk, StairsRun, RunStop,   // crouch_climb: Whitie's Mixamo set
	Count UMETA(Hidden)
};

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Hero Animations"))
class DEATHLESSLANDS_API UDLHeroAnimSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLHeroAnimSettings();
	static const UDLHeroAnimSettings* Get() { return GetDefault<UDLHeroAnimSettings>(); }

	// ---- Locomotion clips: first path that loads wins ----
	UPROPERTY(Config, EditAnywhere, Category = "Swim") TArray<FSoftObjectPath> SwimSurfaceIdle;
	UPROPERTY(Config, EditAnywhere, Category = "Swim") TArray<FSoftObjectPath> SwimSurfaceMove;
	UPROPERTY(Config, EditAnywhere, Category = "Swim") TArray<FSoftObjectPath> SwimUnderIdle;
	UPROPERTY(Config, EditAnywhere, Category = "Swim") TArray<FSoftObjectPath> SwimUnderMove;
	UPROPERTY(Config, EditAnywhere, Category = "Air") TArray<FSoftObjectPath> Glide;
	UPROPERTY(Config, EditAnywhere, Category = "Air") TArray<FSoftObjectPath> GlideDive;
	UPROPERTY(Config, EditAnywhere, Category = "Air") TArray<FSoftObjectPath> FallHigh;
	UPROPERTY(Config, EditAnywhere, Category = "Air") TArray<FSoftObjectPath> Climb;
	UPROPERTY(Config, EditAnywhere, Category = "Air") TArray<FSoftObjectPath> Slide;
	UPROPERTY(Config, EditAnywhere, Category = "Landing") TArray<FSoftObjectPath> LandSoft;
	UPROPERTY(Config, EditAnywhere, Category = "Landing") TArray<FSoftObjectPath> LandMedium;
	UPROPERTY(Config, EditAnywhere, Category = "Landing") TArray<FSoftObjectPath> LandHard;
	// crouch_climb (Whitie 8 Dec "crouching is not using correct animation", "end of climbing should morph to a roll or
	// stand up"). Mixamo clips made by Tools/anims (Run_HeroAnims.bat mixamo,fix). Empty / not loaded = the old look.
	UPROPERTY(Config, EditAnywhere, Category = "Crouch") TArray<FSoftObjectPath> CrouchIdle;
	UPROPERTY(Config, EditAnywhere, Category = "Crouch") TArray<FSoftObjectPath> CrouchWalk;
	/** One-shots when crouching / standing up on the spot (cut as soon as the hero moves). */
	UPROPERTY(Config, EditAnywhere, Category = "Crouch") TArray<FSoftObjectPath> CrouchEnter;
	UPROPERTY(Config, EditAnywhere, Category = "Crouch") TArray<FSoftObjectPath> CrouchExit;
	/** Pull-up onto a ledge (mantle / top of a climb), fitted to the mantle's length; ends crouched on the ledge. */
	UPROPERTY(Config, EditAnywhere, Category = "Climb") TArray<FSoftObjectPath> Mantle;
	/** After the pull-up: stand up from the crouch (empty = CrouchExit), or a forward roll when the player keeps moving. */
	UPROPERTY(Config, EditAnywhere, Category = "Climb") TArray<FSoftObjectPath> ClimbStand;
	/** Speed (cm/s) the crouch walk clip was made at; the clip plays faster/slower with the real speed. */
	UPROPERTY(Config, EditAnywhere, Category = "Crouch") float CrouchWalkClipSpeed = 160.f;
	UPROPERTY(Config, EditAnywhere, Category = "Crouch") bool bCrouchTransitions = true;
	UPROPERTY(Config, EditAnywhere, Category = "Crouch") float CrouchTransitionRate = 1.6f;
	/** The pull-up clip is played over about this many seconds (mantles take 0.2-0.65 s; the clip rate is capped at MantleMaxRate). */
	UPROPERTY(Config, EditAnywhere, Category = "Climb") float MantleFitSec = 0.55f;
	/** Climb finish: roll when a move key is held at the top, else stand up. */
	UPROPERTY(Config, EditAnywhere, Category = "Climb") bool bClimbFinishRoll = true;
	UPROPERTY(Config, EditAnywhere, Category = "Climb") float ClimbStandRate = 1.5f;
	/** Part of the pull-up clip that is played (fractions of its length): Mixamo climbs start hanging / running in and
	 *  end walking away; only the pull itself is shown during the mantle. */
	UPROPERTY(Config, EditAnywhere, Category = "Climb") float MantleFromFrac = 0.25f;
	UPROPERTY(Config, EditAnywhere, Category = "Climb") float MantleToFrac = 0.8f;
	UPROPERTY(Config, EditAnywhere, Category = "Climb") float MantleMaxRate = 4.f;

	// crouch_climb (Whitie 8 Dec "use all this": Mixamo clips + Action Adventure Pack + Pro Melee Axe Pack).
	// Ground locomotion: empty / not loaded = the old Manny clips (MM_Idle / MM_Walk_Fwd / MM_Run_Fwd).
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") TArray<FSoftObjectPath> LocoIdle;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") TArray<FSoftObjectPath> LocoWalk;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") TArray<FSoftObjectPath> LocoRun;
	/** Shown above the run speed while sprinting (blends in between SprintBlendFrom and SprintBlendTo). */
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") TArray<FSoftObjectPath> LocoSprint;
	/** Jump taken at speed: one of these instead of the standing jump, kept for the whole time in the air. */
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") TArray<FSoftObjectPath> JumpRun;
	/** Walking / running up stairs (or a very steep slope). */
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") TArray<FSoftObjectPath> StairsWalk;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") TArray<FSoftObjectPath> StairsRun;
	/** One-shot when the hero lets go of the keys at a run (cut as soon as a move key is pressed). */
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") TArray<FSoftObjectPath> RunStop;
	/** Idle variations, one picked at random after standing still a while (cut by any move, attack or skill). */
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") TArray<FSoftObjectPath> IdleFidgets;
	/** Speeds (cm/s) the settings clips above were made at (measured from the FBX hips). Manny fallbacks keep 230/500. */
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float WalkClipSpeed = 180.f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float RunClipSpeed = 460.f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float SprintClipSpeed = 570.f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float SprintBlendFrom = 540.f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float SprintBlendTo = 720.f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float RunningJumpMinSpeed = 350.f;
	/** Stairs: on when height gained per distance walked (smoothed) passes On, off below Off. */
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float StairsRiseOn = 0.4f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float StairsRiseOff = 0.2f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float StairsWalkClipSpeed = 150.f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float StairsRunClipSpeed = 380.f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float RunStopMinSpeed = 380.f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float RunStopRate = 1.2f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") bool bIdleFidgets = true;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float IdleFidgetAfterSec = 14.f;
	UPROPERTY(Config, EditAnywhere, Category = "Locomotion") float IdleFidgetJitterSec = 10.f;

	// ---- Tuning ----
	/** Speed (cm/s) at which the swim stroke fully replaces treading water. */
	UPROPERTY(Config, EditAnywhere, Category = "Swim") float SwimStrokeSpeed = 250.f;
	/** Falling longer than this (s) and faster than FallHighSpeed (cm/s, negative) switches to the high-fall clip. */
	UPROPERTY(Config, EditAnywhere, Category = "Air") float FallHighAfterSec = 0.8f;
	UPROPERTY(Config, EditAnywhere, Category = "Air") float FallHighSpeed = -1300.f;
	/** Landing clip by the fastest downward speed of the fall (cm/s, negative). Hard plays always (about 11 m and up);
	 *  medium and soft only when no attack/skill plays and the hero is not running on. */
	UPROPERTY(Config, EditAnywhere, Category = "Landing") float LandSoftSpeed = -500.f;
	UPROPERTY(Config, EditAnywhere, Category = "Landing") float LandMediumSpeed = -950.f;
	UPROPERTY(Config, EditAnywhere, Category = "Landing") float LandHardSpeed = -1500.f;
	UPROPERTY(Config, EditAnywhere, Category = "Landing") float LandMaxMoveSpeed = 260.f;

	/** Draw/sheathe: the weapon model jumps between hand and hip/back at this fraction of the clip. */
	UPROPERTY(Config, EditAnywhere, Category = "Weapons") float DrawSwapFraction = 0.45f;
	UPROPERTY(Config, EditAnywhere, Category = "Weapons") float SheatheSwapFraction = 0.6f;
	/** Play rate of draw/sheathe clips (Mixamo ones are slow). */
	UPROPERTY(Config, EditAnywhere, Category = "Weapons") float DrawRate = 1.4f;
	/** A live tab target closer than this (cm) brings the weapons out with the draw clip. 0 = only attacks draw. */
	UPROPERTY(Config, EditAnywhere, Category = "Weapons") float DrawOnTargetRange = 1500.f;

	UPROPERTY(Config, EditAnywhere, Category = "Weapons") TArray<FDLWeaponAnimFamily> Families;

	// ---- hip_fit_spawn (8 Dec 2026): where weapons sit in the hand and on the body. All ini only. ----
	/** Held melee weapons: the grip point in the closed fist, as fractions of the hand length (wrist to middle knuckle),
	 *  along the fingers and out of the palm. Read from the hero's own hand bones, so any body/skeleton fits. */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float HeldGripAlong = 0.94f;
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float HeldGripPalm = 0.47f;
	/** The blade runs along the knuckle line out of the thumb side of the fist, tilted this much toward the fingertips. */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float HeldTiltDeg = 10.f;
	/** Extra shift (cm) of every held melee weapon in hand space: X along the fingers, Y out of the palm, Z toward the thumb. */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") FVector HeldOffset = FVector::ZeroVector;
	/** Close the fingers around a drawn melee weapon (same curl as the bow grip, DLRangedSettings GripAxis/GripDegrees). */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") bool bMeleeFist = true;

	/** Stowed one-handers at the hip. Half width of the base body at the hip (cm from the pelvis; measured on
	 *  SKM_DL_HumanMale/Female: 19-20 cm), scaled by the hero's hip-bone spacing, plus the morph table below. */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float HipSkinHalfWidth = 19.5f;
	/** Gap between the hip skin and the weapon's grip line (cm): room for the handle and a scabbard. */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float HipClearance = 3.5f;
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float HipForward = 3.f;
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float HipUp = 5.f;
	/** Blade from straight down: this far toward the back (so it runs behind the leg) and this far out from the thigh. */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float HipBackDeg = 50.f;
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float HipOutDeg = 6.f;
	/** Two-handers and shields on the back: grip this far (cm) behind the upper spine (back skin is ~13.5 cm). */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float BackDepth = 20.f;
	/** No stowed weapon reaches lower than this (cm above the feet): long ones (lance, polearms) slide up along themselves. */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") float StowMinHeight = 15.f;
	/** cm of extra hip half width per unit of each body morph (creator sliders; values from DLCreatorBuild's morphs). */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") TMap<FName, float> HipMorphCm = {
		{ TEXT("DL_Hips"), 4.f }, { TEXT("DL_Hips_Neg"), -2.5f }, { TEXT("DL_Weight"), 2.5f }, { TEXT("DL_Weight_Neg"), -1.7f },
		{ TEXT("DL_Thighs"), 2.f }, { TEXT("DL_Thighs_Neg"), -1.3f }, { TEXT("DL_Muscle"), 1.f }, { TEXT("DL_Muscle_Neg"), -0.5f },
		{ TEXT("DL_Butt"), 2.f } };
	/** Same for the depth of the back (two-handers, shields). */
	UPROPERTY(Config, EditAnywhere, Category = "WeaponFit") TMap<FName, float> BackMorphCm = {
		{ TEXT("DL_Weight"), 1.8f }, { TEXT("DL_Weight_Neg"), -1.2f }, { TEXT("DL_Muscle"), 1.5f }, { TEXT("DL_Muscle_Neg"), -0.8f },
		{ TEXT("DL_Butt"), 3.f } };

	/** heavy_charge (Whitie 8 Dec): right click on a melee weapon = hold to charge, let go to strike. Full charge after
	 *  this many seconds; holding longer strikes by itself. */
	UPROPERTY(Config, EditAnywhere, Category = "Heavy") float HeavyMaxChargeSec = 1.0f;
	/** Extra damage at full charge: heavy x2.5 becomes x2.5 * (1 + this). */
	UPROPERTY(Config, EditAnywhere, Category = "Heavy") float HeavyChargeDamageBonus = 0.6f;
	/** Extra reach at full charge (fraction). */
	UPROPERTY(Config, EditAnywhere, Category = "Heavy") float HeavyChargeReachBonus = 0.15f;
	/** A press shorter than this is a quick heavy (no charge pose, no bonus). */
	UPROPERTY(Config, EditAnywhere, Category = "Heavy") float HeavyTapSec = 0.18f;
	/** The hero stands still while charging (Whitie's rooted rule: rooted = stronger). */
	UPROPERTY(Config, EditAnywhere, Category = "Heavy") bool bHeavyChargeRoots = true;

	const TArray<FSoftObjectPath>& GetLoco(EDLHeroLoco Clip) const;
	const FDLWeaponAnimFamily* FindFamily(FName Family) const;
	/** Family for a weapon type name ("Sword"), or for the code keys "Dual" / "None". */
	const FDLWeaponAnimFamily* FindFamilyForWeapon(FName Weapon) const;

	/** First path of the list that loads as an animation (montages give their first clip). Cached, kept alive. */
	static UAnimSequenceBase* LoadFirst(const TArray<FSoftObjectPath>& Paths);
	static UAnimSequenceBase* LoadClip(const FSoftObjectPath& Path);
	/** A montage asset gives its first segment's clip, a sequence gives itself. */
	static UAnimSequenceBase* ToSequence(UObject* Asset);
};

/** Called from ADLHeroCharacter::BeginPlay: with -DLAnimGallery on the command line, runs DL.Anim.Gallery once the
 *  local hero exists and quits when done (screenshot check; add -DLAnimGallerySkills for the skill clips). */
DEATHLESSLANDS_API void DLHeroAnimsStartGalleryFromCommandLine(UWorld* World);
