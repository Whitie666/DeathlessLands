// DeathlessLands - shared HUD types: element ids, anchors, the per-element layout saved to DeathlessHUD.ini,
// gameplay tags the HUD listens to, and small view structs passed from data sources to widgets.
// Spec: /mnt/project-files/ui/UMG_spec.md §7c, §7d and /mnt/project-files/code/hud/README.md
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "NativeGameplayTags.h"
#include "Engine/DataTable.h"
#include "DLHUDTypes.generated.h"

class UTexture2D;

DEATHLESSLANDS_API DECLARE_LOG_CATEGORY_EXTERN(LogDLHUD, Log, All);

// ---------------------------------------------------------------------------
// Tags (native, no ini entry needed). State.Channeling lives in core-systems (DLCoreTypes.h).
// ---------------------------------------------------------------------------
namespace DLHUDTags
{
	// Casting locks (combat rule: no global cooldown, only the action you are in locks other skills)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Charging);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_AnimLocked);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_InCombat);

	// Ability identity: an ability's AssetTags hold exactly one of these children, e.g. Ability.Skill.DashStrike
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Skill);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Relic);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Ultimate);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Potion);

	// Cast bar events (sent by abilities to their own ASC with SendGameplayEventToActor; local only is fine)
	//   Event.HUD.ChargeStart / ChannelStart : EventMagnitude = duration in seconds, InstigatorTags = the Ability.* id tag
	//   Event.HUD.CastEnd                    : EventMagnitude = 1 completed, 0 interrupted
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_HUD_ChargeStart);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_HUD_ChannelStart);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_HUD_CastEnd);
}

// ---------------------------------------------------------------------------
// Elements
// ---------------------------------------------------------------------------

/** Every movable HUD part. The name (without the enum prefix) is the ini section: [HUD.RelicBar]. Append only. */
UENUM(BlueprintType)
enum class EDLHUDElement : uint8
{
	Vitals,           // health, mana, shield, XP
	SkillBar,         // 12 skills, the 12th is the ultimate
	RelicBar,         // 8 relic spells (Shift+1..8)
	CastBar,          // charge / channel
	TargetFrame,      // star badge, red or yellow bar, target of target
	PartyFrames,      // your party (up to 3 others)
	AllianceFrames,   // the other 3 parties of an alliance (compact)
	Buffs,            // your own buffs (left over the skill bar)
	Debuffs,          // your own debuffs, DoTs, control (right over the skill bar)
	Minimap,
	PotionSlot,
	ReviveCountdown,  // centre panel while Downed
	DPSMeter,
	QuestTracker,     // widget from the quest thread; position only
	Chat,             // widget from the chat thread; position only
	MAX UMETA(Hidden)
};

/** Screen anchor. The element's matching corner/edge sits on that anchor (BottomCenter = element bottom centre). */
UENUM(BlueprintType)
enum class EDLHUDAnchor : uint8
{
	TopLeft, TopCenter, TopRight,
	CenterLeft, Center, CenterRight,
	BottomLeft, BottomCenter, BottomRight
};

UENUM(BlueprintType)
enum class EDLDPSMeterMode : uint8
{
	DPS,          // damage per second over the fight
	Damage,       // total damage
	Healing,      // healing per second (HPS)
	DamageTaken
};

UENUM(BlueprintType)
enum class EDLDPSMeterSegment : uint8
{
	Current,      // this fight (or the last one while out of combat)
	Previous,     // the fight before that
	Overall       // since login or since your last Reset
};

/**
 * One HUD part's layout. Positions are in 1920x1080 reference units (= Slate units with the project DPI curve
 * "Shortest side, 1080 -> 1.0"), so a layout survives resolution changes. Only values that differ from the element's
 * default are written to the ini, so the file stays short and readable.
 */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLHUDElementLayout
{
	GENERATED_BODY()

	/** Offset from the anchor, in reference px. +X right, +Y down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout") FVector2D Position = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout") EDLHUDAnchor Anchor = EDLHUDAnchor::TopLeft;
	/** 0.6 .. 1.6 (60 % .. 160 %). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout") float Scale = 1.f;
	/** 0.2 .. 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout") float Opacity = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout") bool bVisible = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout") bool bLocked = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout") bool bHideOutOfCombat = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Layout") bool bShowFrame = true;

	// ---- bars (skill, relic, party) ----
	/** Columns of the grid. Rows follow from the slot count (8 relics, 4 columns -> 4x2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bar") int32 Columns = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bar") float SlotSpacing = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bar") bool bShowKeyLabels = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bar") bool bShowCooldownNumbers = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Bar") bool bShowEmptySlots = true;

	// ---- element specific (ignored by the others) ----
	/** Minimap: turn the map with the camera (false = north up, the arrow turns). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Minimap") bool bRotateMap = false;
	/** Minimap zoom, 0.5 .. 4 (1 = 120 m radius). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Minimap") float Zoom = 1.f;
	/** DPS meter. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DPS") EDLDPSMeterMode MeterMode = EDLDPSMeterMode::DPS;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DPS") EDLDPSMeterSegment MeterSegment = EDLDPSMeterSegment::Current;
	/** DPS meter rows shown before it scrolls; party/alliance frames: show buffs and debuffs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "DPS") int32 MaxRows = 8;
	/** Status rows: max icons (nameplates 8, own HUD 12). Party frames: show mana bars. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") int32 MaxIcons = 12;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") bool bShowTimers = true;

	/** Keeps values inside their legal ranges. */
	void Sanitize();
};

UENUM(BlueprintType)
enum class EDLMinimapMarkerKind : uint8
{
	PartyMember, AllianceMember, QuestCampaign, QuestSide, QuestBoard, QuestObjective,
	Waystone, Vendor, Elite, Boss, Breach, Grave, WorldEvent, Custom, QuestUltimate, QuestBlack,
	// map_icons_8dec: town services (from the town NPCs' Services column) and quest turn-ins. Appended only, so values
	// saved in WBP DefaultIcons maps keep their meaning.
	Blacksmith, Enchanter, Crafter, Stable, Inn, Travel, QuestTurnIn
};

/** A marker that does not come from a UDLMinimapMarkerComponent (quest givers/objectives from the quest pack). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLHUDMapMarker
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) FLinearColor Color = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly) EDLMinimapMarkerKind Kind = EDLMinimapMarkerKind::QuestSide;
	UPROPERTY(BlueprintReadOnly) bool bTracked = false;
};

/** View of one action slot, filled by UDLActionBarWidget and drawn by UDLActionSlotWidget. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLActionSlotView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) bool bEmpty = true;
	UPROPERTY(BlueprintReadOnly) FGameplayTag AbilityId;            // Ability.Skill.DashStrike
	UPROPERTY(BlueprintReadOnly) FText DisplayName;
	UPROPERTY(BlueprintReadOnly) TObjectPtr<UTexture2D> Icon = nullptr;
	UPROPERTY(BlueprintReadOnly) FLinearColor ElementColor = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly) FText KeyLabel;                    // "1", "Shift 3", "LB A"
	UPROPERTY(BlueprintReadOnly) float CooldownRemaining = 0.f;
	UPROPERTY(BlueprintReadOnly) float CooldownDuration = 0.f;
	UPROPERTY(BlueprintReadOnly) float ActiveRemaining = 0.f;       // relic "active Ns", buff windows
	UPROPERTY(BlueprintReadOnly) bool bActive = false;              // green frame (buff of this skill running)
	UPROPERTY(BlueprintReadOnly) bool bNotEnoughMana = false;
	UPROPERTY(BlueprintReadOnly) bool bLocked = false;              // you are charging/channeling/anim locked: dim only
	UPROPERTY(BlueprintReadOnly) bool bBlocked = false;             // stunned, silenced: grey
	UPROPERTY(BlueprintReadOnly) bool bUltimate = false;
	UPROPERTY(BlueprintReadOnly) bool bPairedUltimate = false;      // paired ultimate replaces it when a hero is close
	/** Paired ultimate: the eligible partner's name while bPairedUltimate (UDLPairedUltimateComponent::GetCandidate). */
	UPROPERTY(BlueprintReadOnly) FText PartnerName;
	UPROPERTY(BlueprintReadOnly) int32 Count = -1;                  // potion stack, -1 = hidden
	/** boss_ultimates: the ultimate slot holds a red ultimate (ULT_*): red rim, meter, upgrade pips, right-click = Red Omen. */
	UPROPERTY(BlueprintReadOnly) bool bRedUltimate = false;
	/** boss_ultimates: ultimate meter 0..1 (ultimate slot only). */
	UPROPERTY(BlueprintReadOnly) float UltimateMeter = 0.f;
	/** boss_ultimates: red upgrades taken (0..5). */
	UPROPERTY(BlueprintReadOnly) int32 RedUpgradeCount = 0;
};

/** DT_HUDAbilityIcons row (row name = the ability id without the root, e.g. "DashStrike"). Generated from the icon manifest. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLHUDAbilityIconRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UTexture2D> Icon;
	/** phys, fire, frost, shadow, holy, nature, storm, blood, arcane, guard ... drives the slot glow colour. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Element;
	/** Skill, Relic, Ultimate, Core, General, Named. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Kind;
};

/** What the target frame and nameplates show. Filled by DLHUDAdapters from the enemy brain / player state. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLHUDTargetInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) bool bValid = false;
	UPROPERTY(BlueprintReadOnly) FText Name;
	UPROPERTY(BlueprintReadOnly) FLinearColor NameColor = FLinearColor(0.6921f, 0.6209f, 0.5225f); // sRGB #D9CFBF
	UPROPERTY(BlueprintReadOnly) int32 Level = 1;
	/** Star badge: normal 1, elite and named 2, boss 3. 0 = no badge (players, critters). */
	UPROPERTY(BlueprintReadOnly) int32 Stars = 1;
	/** Aggressive enemies get a red bar; neutral and passive ones a yellow bar. */
	UPROPERTY(BlueprintReadOnly) bool bAggressive = true;
	UPROPERTY(BlueprintReadOnly) bool bIsPlayer = false;
	UPROPERTY(BlueprintReadOnly) bool bIsAlly = false;
	UPROPERTY(BlueprintReadOnly) bool bEnraged = false;   // night-enraged spirits etc.
	UPROPERTY(BlueprintReadOnly) FText Subtitle;          // "Elite · Frostfang", prefix or family
	/** Boss affix hints (UDLBossAffixComponent::GetHints): one line per affix, shown as the subtitle's hover tooltip. */
	UPROPERTY(BlueprintReadOnly) TArray<FText> Hints;
	UPROPERTY(BlueprintReadOnly) TWeakObjectPtr<AActor> TargetOfTarget;
};
