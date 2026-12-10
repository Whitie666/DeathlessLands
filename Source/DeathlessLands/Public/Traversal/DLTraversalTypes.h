// DeathlessLands - traversal pack: glider, fall damage, mounts and pets.
// Shared tags, enums, DataTable row structs (match code/traversal/datatables/*.csv) and runtime structs.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "Loot/DLLootTypes.h"      // EDLRarity (loot-gear pack)
#include "DLTraversalTypes.generated.h"

class UAnimSequenceBase;
class USkeletalMesh;
class UAnimInstance;
class UMaterialInterface;
class UTexture2D;
class UGameplayEffect;
class UDLPetTraitBase;
class ADLPetCharacter;

DECLARE_LOG_CATEGORY_EXTERN(LogDLTraversal, Log, All);

// ---------------------------------------------------------------------------
// Gameplay tags (defined in DLTraversalTypes.cpp, no ini entry needed)
// ---------------------------------------------------------------------------
namespace DLTraversalTags
{
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Gliding);           // State.Gliding (loose, replicated by the movement component on every machine)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Mounted);           // State.Mounted
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Mounted_CanFight);  // State.Mounted.CanFight (legendary mount)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_FallStagger);       // State.FallStagger
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_FallCripple);       // State.FallCripple

	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_DiveStrike);      // Ability.Traversal.DiveStrike
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_MountToggle);     // Ability.Traversal.MountToggle
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_AllowedWhileGliding); // put on ranged basic attacks
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_NoDismount);      // abilities that never dismount (emotes, potions, Return Spell)

	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_FallDamagePct);      // SetByCaller 0..1+ of max HP
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_DiveStrikeMult);     // SetByCaller weapon damage multiplier
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_LightningPct);       // SetByCaller 0..1 of max HP
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_PetDamagePct);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_PetHealPct);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_PetMarkPct);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_PetTraitMagnitude);  // passive trait GE magnitude
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Duration);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Seconds);            // stagger / cripple seconds

	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_LandingRoll);       // Event.Traversal.LandingRoll (play the roll montage)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_GliderDeployed);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_GliderFolded);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_DiveStrikeImpact);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_DamageTaken);       // send from your damage exec: Magnitude 1 = heavy hit
}

// ---------------------------------------------------------------------------
// Enums
// ---------------------------------------------------------------------------

/** Custom movement modes on UDLTraversalMovementComponent (MOVE_Custom + this). 1..4 are the prototype's EDLMoveMode
 *  (Slide, Climb, Mantle, Swim in Movement/DLCharacterMovementComponent.h), so the glider starts after them. */
UENUM(BlueprintType)
enum class EDLCustomMovementMode : uint8
{
	None   = 0 UMETA(Hidden),
	Glide  = 5,
	// 6..9 free
};

UENUM(BlueprintType)
enum class EDLMountCategory : uint8 { Beast, Vehicle, Hover };

UENUM(BlueprintType)
enum class EDLRiderPose : uint8 { Saddle, Seat, Stand, Kneel };

/** What the equipped mount is doing right now. Mounting is a toggle; toggled off, the mount follows as a pet (Whitie 2 Dec). */
UENUM(BlueprintType)
enum class EDLMountState : uint8
{
	None,     // nothing equipped in the Mount slot
	Stowed,   // equipped but dismissed (dungeons, raids, spooked, or player dismissed it)
	Pet,      // walking beside you
	Mounted   // you are riding it
};

UENUM(BlueprintType)
enum class EDLHeightWarning : uint8 { None, White, Orange, Red };

// ---------------------------------------------------------------------------
// DataTable rows
// ---------------------------------------------------------------------------

// DT_GliderFlight.csv (row Glider_Default)
USTRUCT(BlueprintType) struct FDLGliderFlightRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DeployMinHeight_m = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ForwardSpeed_mps = 14.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SinkRate_mps = 2.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Accel_mps2 = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TurnRate_degps = 75.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DiveSpeed_mps = 26.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DiveSinkRate_mps = 9.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FlareHeight_m = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FlareSink_mps = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FlareSpeedMult = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StaminaDrainPerSec = 1.f;   // Whitie 4 Dec: 100 s glide on a full bar
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StaminaDrainDive = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StaminaDrainInUpdraft = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float UpdraftLift_mps = 5.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WindDriftMult = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxWindDrift_mps = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FoldOnHitSeconds = 1.2f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float NoDeployAfterDamageSeconds = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DiveStrikeMinHeight_m = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DiveStrikeRange_m = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DiveStrikeRadius_m = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DiveStrikeSpeed_mps = 34.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DiveStrikeHeightPerStep_m = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DiveStrikeMaxMult = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RangedAttackSpeedMult = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LightningMinHeight_m = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LightningWarning_s = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LightningMaxHPPct = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LightningMinInterval_s = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LightningMaxInterval_s = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString StormWeathers;   // "W_Thunderstorm|W_SeaStorm"
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString RainWeathers;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RainSinkMult = 1.1f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString SandWeathers;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SandDriftMult = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString NoGlideWeathers;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// DT_GliderUpgrades.csv
USTRUCT(BlueprintType) struct FDLGliderUpgradeRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StaminaDrainMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SpeedMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TurnMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool LightHitsNoFold = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<USkeletalMesh> ExtraMesh;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName SkinId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Source;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// DT_GliderSkins.csv
USTRUCT(BlueprintType) struct FDLGliderSkinRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UMaterialInterface> SilkMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UMaterialInterface> WoodMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Source;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// DT_FallBands.csv (piecewise linear: at FromHeight the damage equals the previous band's MaxHPPct)
USTRUCT(BlueprintType) struct FDLFallBandRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FromHeight_m = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ToHeight_m = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxHPPct = 0.f;        // >= 999 means always lethal
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RollDamageMult = 1.f;  // 0 = landing roll negates, 1 = roll does nothing
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StaggerSeconds = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CrippleSeconds = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// DT_FallTuning.csv (row Default)
USTRUCT(BlueprintType) struct FDLFallTuningRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LandingRollWindow_s = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DeepWaterMinDepth_m = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DeepWaterSafeHeight_m = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DeepWaterHeightOffset_m = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DeepWaterLethalHeight_m = 70.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ShallowWaterHeightMult = 0.7f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SoftLandingSafeHeight_m = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName SoftLandingTag = TEXT("Landing.Soft");
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SnowThreshold = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SnowHeightMult = 0.85f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RiderDamageShare = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MountSpookSeconds = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CrippleMoveSpeedMult = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HeightIndicatorMin_m = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HeightIndicatorOrange_m = 15.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HeightIndicatorRed_m = 22.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SurvivorAchievementHeight_m = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// DT_Mounts.csv
USTRUCT(BlueprintType) struct FDLMountDefRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLMountCategory Category = EDLMountCategory::Beast;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool Enabled = true;          // false = not rolled until its assets exist
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DropWeight = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<USkeletalMesh> Mesh;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<UAnimInstance> AnimClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<ADLPetCharacter> PetClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UTexture2D> Icon;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName RiderSocket = TEXT("SOCKET_Saddle");
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLRiderPose RiderPose = EDLRiderPose::Saddle;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool CanSwim = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SwimSpeedMult = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float JumpZMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CapsuleRadius_cm = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MountedHalfHeight_cm = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RiderMeshOffsetZ_cm = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PetScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PetFollowDistance_m = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SummonCastSeconds = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MeshYaw_deg = -90.f;   // -90 = UE/Fab skeleton (+Y forward); 0 = +X forward (Blender)

	// ---- mounts_pets pack (6 Dec 2026): owned-pack creatures without Animation Blueprints ----
	// When AnimClass is empty, UDLMountAnimInstance (native) plays these clips by speed. Any clip may be empty.
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimSequenceBase> IdleAnim;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimSequenceBase> WalkAnim;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimSequenceBase> RunAnim;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimSequenceBase> SwimAnim;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimSequenceBase> JumpAnim;
	/** Pet Fighter trait bite / ram / kick (played full body, no montage asset needed). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimSequenceBase> AttackAnim;
	/** Speeds (cm/s) the walk / run clips were authored at, so the feet do not slide. 0 = 200 / 600. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WalkClipSpeed = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RunClipSpeed = 0.f;
	/** Uniform scale of the mesh itself (ridden and pet), on top of the import scale. Pet actor scale stays PetScale. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MeshScale = 1.f;
	/** Look variants (fur colours of the pack): LookSlots materials per variant, in material slot order; the variant is
	 *  LookSeed % (count / LookSlots). Empty = the mesh's own materials. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<TSoftObjectPtr<UMaterialInterface>> LookMaterials;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 LookSlots = 1;
	/** Extra skeletal meshes that follow the main mesh (mane, tail, saddle...), driven by it (leader pose). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<TSoftObjectPtr<USkeletalMesh>> ExtraMeshes;
	/** Where the stable window and pet frame show it (and the dummy text in the 3D preview). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Flavor;
	/** Portrait camera: distance multiplier on the mesh bounds and height offset (fraction of bounds). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PortraitZoom = 1.f;
	/** Source pack, for the credits / licence check (owned packs, free Fab). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Source;
	/** cat_rig (8 Dec 2026): companion only (house-cat size). It follows and fights as a pet but can never be ridden. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool PetOnly = false;
};

// DT_MountRarity.csv (row name = Common..Legendary)
USTRUCT(BlueprintType) struct FDLMountRarityRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DropWeight = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SpeedBonus = 0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TraitChance1 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TraitChance2 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float TraitChance3 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool CanFightFromSaddle = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

// DT_PetTraits.csv
USTRUCT(BlueprintType) struct FDLPetTraitRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Description;   // {0}=Magnitude%, {1}=Interval, {2}=Duration
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<UDLPetTraitBase> TraitClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Interval_s = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Range_m = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Magnitude = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Magnitude2 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Duration_s = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Weight = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool ActiveWhileRidden = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UTexture2D> Icon;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<UGameplayEffect> PassiveEffect; // applied to the owner while the mount is out (pet or ridden)
};

// ---------------------------------------------------------------------------
// Runtime structs
// ---------------------------------------------------------------------------

/**
 * One mount item. Lives in the inventory like any item (wrap it in FInstancedStruct: tradable, goes to the grave on
 * death with the usual 20% break chance). Equip it into EDLEquipSlot::Mount to use it.
 */
USTRUCT(BlueprintType) struct DEATHLESSLANDS_API FDLMountInstance
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) FGuid ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) FName MountId;              // DT_Mounts row
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) EDLRarity Rarity = EDLRarity::Common;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) float SpeedBonus = 0.4f;    // +40%..+100% ground speed while ridden
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) TArray<FName> Traits;       // DT_PetTraits rows (0..3)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) FString CustomName;         // player can rename (guess)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) int32 LookSeed = 0;         // random tint / pattern, like gear

	bool IsValid() const { return !MountId.IsNone(); }
	bool CanFightFromSaddle() const { return Rarity == EDLRarity::Legendary; }
};

/** Light replicated view of the equipped mount: everything other clients need to draw it. */
USTRUCT(BlueprintType) struct FDLMountVisualState
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName MountId;
	UPROPERTY(BlueprintReadOnly) EDLRarity Rarity = EDLRarity::Common;
	UPROPERTY(BlueprintReadOnly) int32 LookSeed = 0;
	UPROPERTY(BlueprintReadOnly) EDLMountState State = EDLMountState::None;
	UPROPERTY(BlueprintReadOnly) float SpeedMult = 1.f;      // 1 + SpeedBonus while Mounted
	UPROPERTY(BlueprintReadOnly) bool bCanFight = false;

	bool operator==(const FDLMountVisualState& O) const
	{
		return MountId == O.MountId && Rarity == O.Rarity && LookSeed == O.LookSeed && State == O.State && SpeedMult == O.SpeedMult && bCanFight == O.bCanFight;
	}
};

/** Fall result, broadcast for UI, achievements and logs. */
USTRUCT(BlueprintType) struct FDLFallResult
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) float Height_m = 0.f;          // effective height after water / snow / soft landing rules
	UPROPERTY(BlueprintReadOnly) float RawHeight_m = 0.f;
	UPROPERTY(BlueprintReadOnly) float DamagePct = 0.f;         // of max HP (1 = 100%)
	UPROPERTY(BlueprintReadOnly) bool bLethal = false;
	UPROPERTY(BlueprintReadOnly) bool bRolled = false;
	UPROPERTY(BlueprintReadOnly) bool bWater = false;
	UPROPERTY(BlueprintReadOnly) bool bSoftLanding = false;
	UPROPERTY(BlueprintReadOnly) bool bMounted = false;
	UPROPERTY(BlueprintReadOnly) float StaggerSeconds = 0.f;
	UPROPERTY(BlueprintReadOnly) float CrippleSeconds = 0.f;
};

/** Small helpers shared by the pack. */
struct DEATHLESSLANDS_API FDLTraversalUtil
{
	/** "A|B|C" contains Name? */
	static bool ListContains(const FString& PipeList, FName Name);
};
