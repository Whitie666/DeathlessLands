// DeathlessLands - Project Settings > Game > DeathlessLands Paired Ultimate. Defaults are the design numbers.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "PairedUltimate/DLPairedTypes.h"
#include "DLPairedSettings.generated.h"

class UDataTable;
class UUserWidget;
class ADLPairedScene;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Paired Ultimate"))
class DEATHLESSLANDS_API UDLPairedSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLPairedSettings* Get() { return GetDefault<UDLPairedSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---------------------------------------------------------------- tables / classes
	UPROPERTY(Config, EditAnywhere, Category = "Data") TSoftObjectPtr<UDataTable> SceneTable;   // DT_PairedScenes
	UPROPERTY(Config, EditAnywhere, Category = "Data") TSoftObjectPtr<UDataTable> ComboTable;   // DT_PairedCombos
	UPROPERTY(Config, EditAnywhere, Category = "Data") TSoftObjectPtr<UDataTable> CameraTable;  // DT_PairedCameraShots
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<ADLPairedScene> SceneClass;
	/** WBP_PairedInvite (parent UDLPairedInviteWidget). */
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> InviteWidgetClass;
	/** Row used when nothing else fits (must be Any/Any, Sweet, Compact). */
	UPROPERTY(Config, EditAnywhere, Category = "Data") FName FallbackScene = TEXT("HandClasp_Spin");
	UPROPERTY(Config, EditAnywhere, Category = "Data") FName FallbackCombo = TEXT("Heartbound");

	// ---------------------------------------------------------------- trigger rules
	/** Root-to-root distance. Same value as UDLAbilitySettings::PairedRangeCm (that one is used by the HUD glow). */
	UPROPERTY(Config, EditAnywhere, Category = "Trigger") float RangeCm = 350.f;
	UPROPERTY(Config, EditAnywhere, Category = "Trigger") float MaxHeightDiffCm = 90.f;
	/** Partner must be within this cone of the camera/forward so pressing F never targets someone behind you. */
	UPROPERTY(Config, EditAnywhere, Category = "Trigger") float MaxFacingAngleDeg = 110.f;
	UPROPERTY(Config, EditAnywhere, Category = "Trigger") bool bRequireLineOfSight = true;
	/** Only party / alliance members can be invited (no strangers). */
	UPROPERTY(Config, EditAnywhere, Category = "Trigger") bool bGroupOnly = true;
	/** Steepest ground (deg) the scene may play on; above it only Compact scenes play. Above 25 deg: not eligible. */
	UPROPERTY(Config, EditAnywhere, Category = "Trigger") float MaxSlopeDegForMedium = 12.f;
	UPROPERTY(Config, EditAnywhere, Category = "Trigger") float MaxSlopeDeg = 25.f;
	/** Free radius around the pair per footprint (Compact, Medium, Large). */
	UPROPERTY(Config, EditAnywhere, Category = "Trigger") FVector ClearanceRadiusCm = FVector(70.f, 120.f, 170.f);
	/** Either hero carrying one of these tags cannot pair (names, so missing tags from other packs are just skipped). */
	UPROPERTY(Config, EditAnywhere, Category = "Trigger") TArray<FName> BlockedTagNames = {
		TEXT("State.Downed"), TEXT("State.Dead"), TEXT("State.Paired"), TEXT("State.Charging"), TEXT("State.Channeling"),
		TEXT("State.AnimLocked"), TEXT("State.Drafting"), TEXT("State.Airborne"), TEXT("State.Mounted"), TEXT("State.Gliding"),
		TEXT("State.Swimming"), TEXT("State.Dueling"), TEXT("Status.Stun"), TEXT("Status.Freeze"), TEXT("Status.Knockup"),
		TEXT("Status.Charm"), TEXT("Status.Fear"), TEXT("Status.Silence") };

	// ---------------------------------------------------------------- consent / anti-spam
	UPROPERTY(Config, EditAnywhere, Category = "Consent") float InviteTimeoutSec = 6.f;
	/** After a decline / timeout / block, the same inviter cannot ask the same hero again for this long. */
	UPROPERTY(Config, EditAnywhere, Category = "Consent") float ReaskCooldownSec = 45.f;
	/** Three refusals in a row from the same hero -> that pair is muted until either hero logs out. */
	UPROPERTY(Config, EditAnywhere, Category = "Consent") int32 MuteAfterRefusals = 3;
	/** New heroes start with invites allowed (every use still asks). */
	UPROPERTY(Config, EditAnywhere, Category = "Consent") bool bDefaultAllowInvites = true;

	// ---------------------------------------------------------------- cooldowns
	/** Each hero after a paired ultimate (both of them). Matches DT_SkillTuning PairedUltimate CooldownSec. */
	UPROPERTY(Config, EditAnywhere, Category = "Cooldown") float HeroCooldownSec = 120.f;
	/** The same two heroes together. */
	UPROPERTY(Config, EditAnywhere, Category = "Cooldown") float PairCooldownSec = 300.f;
	/** The partner's own ultimate meter: kept (false) or emptied too (true). */
	UPROPERTY(Config, EditAnywhere, Category = "Cooldown") bool bPartnerSpendsMeter = false;
	/** Meter refunded to the initiator if the scene is aborted before the burst. */
	UPROPERTY(Config, EditAnywhere, Category = "Cooldown") float AbortRefund = 0.5f;

	// ---------------------------------------------------------------- the scene
	UPROPERTY(Config, EditAnywhere, Category = "Scene") float AlignSec = 0.3f;
	/** Damage reduction % and CC immunity while the two are entwined. */
	UPROPERTY(Config, EditAnywhere, Category = "Scene") float EntwinedDamageReductionPct = 80.f;
	/** Shove enemies away when the scene starts so the pair is not hit in the back. Bosses are staggered instead. */
	UPROPERTY(Config, EditAnywhere, Category = "Scene") float StartShoveRadiusCm = 600.f;
	UPROPERTY(Config, EditAnywhere, Category = "Scene") float StartShoveStrength = 900.f;
	/** Cull distance of the replicated scene actor (also the spectator range). */
	UPROPERTY(Config, EditAnywhere, Category = "Scene") float NetCullDistanceCm = 6000.f;

	// ---------------------------------------------------------------- Heartbound (always applied to both)
	UPROPERTY(Config, EditAnywhere, Category = "Heartbound") float HeartboundSec = 15.f;
	UPROPERTY(Config, EditAnywhere, Category = "Heartbound") float HeartboundDamagePct = 15.f;
	UPROPERTY(Config, EditAnywhere, Category = "Heartbound") float HeartboundLifestealPct = 5.f;
	/** Extra damage reduction while the partner is within LinkRangeCm (checked every 0.5 s). */
	UPROPERTY(Config, EditAnywhere, Category = "Heartbound") float HeartboundLinkDRPct = 15.f;
	UPROPERTY(Config, EditAnywhere, Category = "Heartbound") float LinkRangeCm = 1500.f;
};
