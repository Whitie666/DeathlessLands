// DeathlessLands - paired ultimate: shared enums, DataTable rows and tags.
//
// Whitie's rule: when a hero casts the ultimate next to another hero, BOTH consent, a flirty, touchy, consensual
// paired animation plays, and a paired ultimate fires instead of the normal one. Tasteful only (no explicit content).
//
// Consent has three layers (all must say yes):
//   1. "Allow paired ultimate invites" in Gameplay settings (UDLSkillComponent::bPairedOptIn, existing).
//   2. A live prompt on the partner's screen for every single use (Accept / Decline / ignore = decline).
//   3. Each player's "Paired style" limit (Sweet or Flirty). The scene picked never goes above the LOWER of the two.
// Plus a private per-hero block list and an optional "always accept from this hero" list. A block looks exactly
// like a decline to the inviter.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "NativeGameplayTags.h"
#include "Engine/NetSerialization.h"
#include "DLPairedTypes.generated.h"

class UAnimMontage;
class APlayerState;
class APawn;

DECLARE_LOG_CATEGORY_EXTERN(LogDLPaired, Log, All);

namespace DLPairedTags
{
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Paired);            // in a paired scene (both heroes)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_PairedInvite);      // has an open invite (sent or received)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Paired_Impact);     // AnimNotify on the burst frame (lead montage)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Paired_Start); // rose-gold ring + petals at the pair
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Paired_Burst); // combo element burst (element in cue params)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Paired_Link);  // Heartbound tether while near each other
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_Paired_Heartbound);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Buff_Paired_Entwined);
}

/** Body frame of a MetaHuman hero (from the character creator). Any = row works for both. */
UENUM(BlueprintType)
enum class EDLBodyFrame : uint8 { Any, Female, Male };

/** Sweet: hands, hugs, forehead touch, hand kiss. Flirty: adds waist holds, dip, cheek kiss, carry, close sway. */
UENUM(BlueprintType)
enum class EDLTouchLevel : uint8 { Sweet, Flirty };

/** Free ground the scene needs around the pair. Compact always fits (fallback). */
UENUM(BlueprintType)
enum class EDLSceneFootprint : uint8 { Compact, Medium, Large };

/** What I see when OTHER heroes pair (local cosmetic only). Minimal = everyone else's scenes play the hand clasp. */
UENUM(BlueprintType)
enum class EDLPairedSpectatorMode : uint8 { Full, SweetOnly, Minimal };

UENUM(BlueprintType)
enum class EDLPairedCameraMode : uint8 { Cinematic, KeepMine };

UENUM(BlueprintType)
enum class EDLPairedReply : uint8 { None, Accepted, Declined, TimedOut, Cancelled, Unavailable };

/** How the combo's burst is delivered. Summon / Shards / Barrier can be replaced in BP (K2_DeliverCombo). */
UENUM(BlueprintType)
enum class EDLPairedDelivery : uint8 { Nova, GroundZone, Pull, Barrier, Shards, Summon };

/** DT_PairedScenes: one row per paired animation scene. Montages are authored together at a shared origin. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLPairedSceneRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLBodyFrame LeadFrame = EDLBodyFrame::Any;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLBodyFrame FollowFrame = EDLBodyFrame::Any;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLTouchLevel TouchLevel = EDLTouchLevel::Sweet;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLSceneFootprint Footprint = EDLSceneFootprint::Compact;
	/** Lead lifts the follow off the ground (needs the height ratio below). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bLift = false;
	/** Allowed lead height / follow height. Lifts use 0.95..1.35; most rows 0..99. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MinHeightRatio = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MaxHeightRatio = 99.f;

	/** Generic montages (MetaHuman skeleton). Frame-specific versions win when set. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimMontage> LeadMontage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimMontage> FollowMontage;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimMontage> LeadMontageFemale;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimMontage> LeadMontageMale;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimMontage> FollowMontageFemale;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UAnimMontage> FollowMontageMale;

	/** Follow root relative to the lead root at the scene origin (authoring layout, cm / deg). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FollowOffsetCm = 55.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FollowYawDeg = 180.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DurationSec = 3.4f;
	/** Fallback burst time if the montage has no Event.Paired.Impact notify. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ImpactTimeSec = 2.7f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BlendOutSec = 0.45f;
	/** Row in DT_PairedCameraShots. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName CameraShot = TEXT("Orbit_Mid");
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Weight = 1.f;
	/** Beat sheet for the animator (see anim/ANIM_CAMERA_SPEC.md). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (MultiLine = true)) FText Beats;
};

/** DT_PairedCombos: the paired ultimate that fires, by the two heroes' ultimate themes. Row name = "A_B" sorted. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLPairedComboRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ThemeA;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ThemeB;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Element = TEXT("love");
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLPairedDelivery Delivery = EDLPairedDelivery::Nova;
	/** Total weapon damage %. Half is dealt from each hero's ASC (both get DPS credit, both builds count). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WeaponDamagePctTotal = 800.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float RadiusCm = 1000.f;
	/** GroundZone / Barrier / Summon lifetime. 0 = instant. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DurationSec = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Ticks = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Count = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float KnockbackStrength = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float KnockupStrength = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Status1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Status1Chance = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Status2;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Status2Chance = 0.f;
	/** Extra buff on both heroes: AttackSpeedAfterCast, MoveSpeedAfterCast, CritAfterCast, TenacityAfterCast, DamageReduction, Lifesteal, Damage. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BuffStat;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BuffMagnitude = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BuffDurationSec = 0.f;
	/** % of each hero's max Life. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ShieldPctMaxLife = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HealPctMaxLife = 0.f;
	/** Summon / Barrier / Shards actor (BP). Empty = C++ falls back to a Nova with the same numbers. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<AActor> SpawnClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Summary;
};

/** DT_PairedCameraShots: cinematic camera for the two heroes in the scene. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLPairedCameraShotRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ArmLengthCm = 380.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FocusHeightCm = 145.f;
	/** Start yaw relative to the pair axis (lead -> follow). 90 = side-on. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StartYawDeg = 70.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float OrbitDegPerSec = 14.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PitchDeg = -8.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float FOV = 55.f;
	/** Arm length at the burst (pulls back so the explosion is visible). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BurstArmLengthCm = 720.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BlendInSec = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float BlendOutSec = 0.5f;
};

/** Per-player preferences sent to the server (Gameplay settings). Camera/spectator modes stay local. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLPairedPrefs
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) EDLTouchLevel MaxTouch = EDLTouchLevel::Flirty;
	/** "Allow paired ultimate invites" (consent opt-in). Default from UDLPairedSettings::bDefaultAllowInvites (on). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAllowInvites = true;
	/** Party / alliance members skip the prompt. Off by default: every use asks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAutoAcceptGroup = false;
	/** Hero keys ("<UniqueNetId>|<HeroName>") that skip the prompt (ticked "Always accept from X"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> AutoAccept;
	/** Hero keys whose invites are silently refused. The inviter sees the same message as a decline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> Blocked;
};

/** What the partner's prompt shows. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLPairedInviteView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) int32 InviteId = 0;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<APlayerState> From = nullptr;
	UPROPERTY(BlueprintReadOnly) FText FromName;
	UPROPERTY(BlueprintReadOnly) FText ComboName;
	UPROPERTY(BlueprintReadOnly) FText ComboSummary;
	UPROPERTY(BlueprintReadOnly) FName Element;
	/** Highest touch level that can play (min of both players' limits). Shown as a small heart pip on the prompt. */
	UPROPERTY(BlueprintReadOnly) EDLTouchLevel Touch = EDLTouchLevel::Sweet;
	UPROPERTY(BlueprintReadOnly) float ExpiresServerTime = 0.f;
	UPROPERTY(BlueprintReadOnly) float TimeoutSec = 6.f;
};

/** Replicated on ADLPairedScene. Everything a client needs to play the scene deterministically. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLPairedSceneSpec
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) TObjectPtr<APawn> Lead = nullptr;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<APawn> Follow = nullptr;
	UPROPERTY(BlueprintReadOnly) FName SceneRow;
	UPROPERTY(BlueprintReadOnly) FName ComboRow;
	/** Scene origin = where the lead root stands at frame 0; X axis = lead facing. */
	UPROPERTY(BlueprintReadOnly) FVector_NetQuantize10 OriginLocation = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) float OriginYaw = 0.f;
	UPROPERTY(BlueprintReadOnly) float StartServerTime = 0.f;
	/** Spectators with SweetOnly/Minimal swap Flirty scenes to this row locally. */
	UPROPERTY(BlueprintReadOnly) FName SweetFallbackRow = TEXT("HandClasp_Spin");
	/** Set by the server when the scene is cut short (death, hard cancel). Clients blend out at once. */
	UPROPERTY(BlueprintReadOnly) bool bAborted = false;

	FTransform GetOrigin() const { return FTransform(FRotator(0.f, OriginYaw, 0.f), OriginLocation); }
};

/** Body info the pairing logic needs. Implemented by the hero (character creator data). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLPairedBodyInfo
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite) EDLBodyFrame Frame = EDLBodyFrame::Any;
	/** Standing height, cm (creator height slider). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HeightCm = 175.f;
	/** 0..1 creator sliders, used to push hand/contact IK targets out so hands rest ON the body, not inside it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ChestSize = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WaistSize = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HipSize = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Muscle = 0.5f;
};
