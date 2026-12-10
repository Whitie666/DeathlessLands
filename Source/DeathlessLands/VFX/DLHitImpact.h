// DeathlessLands - fix pack "hit_impacts" (8 Dec 2026). Whitie: "I would like hit registration like blood and so on shown,
// some impact hit on asset register with models".
//
// Every damaging hit shows an impact on the TARGET, at the point of its body that faces the attacker:
//   Blood  (red, Vefects Free Blood: spray that lands on the floor and leaves splats) - people, beasts, heroes
//   Ichor  (black blood)            - undead, husks, zombies, skeletons, drowned
//   Sap    (green blood)            - treants, barklings, spores, mushrooms, thorn beasts
//   Spirit (stylised energy hit)    - wisps, kitsune spirits, ghosts, seraphs
//   Sparks (metal sparks)           - armoured knights, constructs, iron/brass things
//   Stone  (rock chips + dust)      - golems, gargoyles, statues, crystal
//   Ice    (ice shards + frost)     - frost / ice / snow creatures
//   Ember  (fire sparks)            - fire, cinder, magma, ash creatures
// plus a short white/red hit flash on the enemy's body (overlay material built by Tools\VFXKit\run_vfx.bat hitflash).
// The hit SOUND already plays (ADLCharacterBase::Multicast_HitSound); this pack rides on that same multicast, so there
// is no new network traffic. Floating damage numbers are separate and unchanged.
//
// Options (Settings > Video > advanced): "Hit effects" Off / Low / Full and "Blood and gore" Off / On. Blood and gore Off
// turns blood/ichor/sap into a neutral dust puff (sparks, stone, ice, ember, spirit stay). On Low effect quality
// (sg.EffectsQuality 0) Full drops to Low by itself: one small system per hit, no second layer, no flash, half the budget.
// Everything is pooled (Niagara/Cascade AutoRelease pools), preloaded asynchronously when a world starts (no first-hit
// hitch), throttled per target and per second, and culled by distance to the local camera. Dismemberment is NOT here
// (separate backlog item).
//
// Which kind a target gets: actor tag "Impact.<Kind>" > hero = Blood > keyword rules on the enemy's name + look name
// (first match, ini-editable) > its Audio.Material hit material (Plate/Mail/Metal = Sparks, Stone = Stone, Ethereal =
// Spirit, Wood = Sap) > Blood.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Subsystems/WorldSubsystem.h"
#include "Engine/StreamableManager.h"
#include "DLHitImpact.generated.h"

class ADLCharacterBase;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UFXSystemComponent;

UENUM(BlueprintType)
enum class EDLHitImpactKind : uint8
{
	Blood, Ichor, Sap, Spirit, Sparks, Stone, Ice, Ember,
	/** Gore off: neutral dust puff instead of any liquid. */
	Neutral
};

/** One impact look: up to two systems (Niagara or Cascade, by soft path). Secondary only on Full. */
USTRUCT(BlueprintType)
struct FDLHitImpactLook
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLHitImpactKind Kind = EDLHitImpactKind::Blood;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FSoftObjectPath Primary;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FSoftObjectPath Secondary;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float PrimaryScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SecondaryScale = 1.f;
	/** Some pack systems loop: every spawned system is told to stop after this many seconds (pool takes it back). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float StopAfter = 0.6f;
	/** Hit flash tint for this kind (HDR-safe, brightest channel <= 1). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FLinearColor FlashColor = FLinearColor(1.f, 0.35f, 0.3f, 1.f);
};

/** Keywords (comma separated, case-insensitive, matched inside enemy name + look name) -> kind. First match wins. */
USTRUCT(BlueprintType)
struct FDLHitImpactRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Keywords;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLHitImpactKind Kind = EDLHitImpactKind::Blood;
};

/** [/Script/DeathlessLands.DLHitImpactSettings] in DefaultGame.ini. Empty arrays there = the built-in defaults below. */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "DL Hit Impacts"))
class DEATHLESSLANDS_API UDLHitImpactSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLHitImpactSettings();
	static const UDLHitImpactSettings* Get() { return GetDefault<UDLHitImpactSettings>(); }

	UPROPERTY(config, EditAnywhere, Category = "Impacts") bool bEnabled = true;
	UPROPERTY(config, EditAnywhere, Category = "Impacts") TArray<FDLHitImpactLook> Looks;
	UPROPERTY(config, EditAnywhere, Category = "Impacts") TArray<FDLHitImpactRule> Rules;
	/** Height of the impact on the body, as a fraction of the capsule half height above its centre. */
	UPROPERTY(config, EditAnywhere, Category = "Impacts") float BodyHeightFrac = 0.35f;
	UPROPERTY(config, EditAnywhere, Category = "Impacts") float CritScale = 1.45f;
	/** Size scale on Low. */
	UPROPERTY(config, EditAnywhere, Category = "Impacts") float LowScale = 0.65f;

	/** Overlay flash on enemies (unlit additive material with FlashColor / FlashAlpha parameters). */
	UPROPERTY(config, EditAnywhere, Category = "Flash") FSoftObjectPath FlashMaterial;
	UPROPERTY(config, EditAnywhere, Category = "Flash") float FlashSeconds = 0.11f;
	UPROPERTY(config, EditAnywhere, Category = "Flash") float FlashAlpha = 0.55f;
	UPROPERTY(config, EditAnywhere, Category = "Flash") float CritFlashAlpha = 0.9f;

	/** Same target: no new impact sooner than this (s); multi-hit skills stay readable. */
	UPROPERTY(config, EditAnywhere, Category = "Performance") float PerTargetInterval = 0.07f;
	/** All targets together: at most this many impacts per second (half on Low). */
	UPROPERTY(config, EditAnywhere, Category = "Performance") int32 MaxPerSecond = 30;
	/** Targets farther than this from the local camera get no impact (cm). */
	UPROPERTY(config, EditAnywhere, Category = "Performance") float MaxDistanceCm = 5000.f;
};

/** Player choices, saved in GameUserSettings.ini [DeathlessLands.HitImpactUser] (no compile-time settings class needed). */
struct DEATHLESSLANDS_API FDLHitImpactUser
{
	/** 0 = Off, 1 = Low, 2 = Full (default). */
	static int32 GetLevel();
	static void SetLevel(int32 Level);
	/** Blood and gore (default on). */
	static bool GetGore();
	static void SetGore(bool bOn);
	/** What actually plays now: user level, capped to Low when the effects quality is Low (sg.EffectsQuality 0). */
	static int32 GetEffectiveLevel();
};

/** Client-side player of hit impacts (dedicated servers never create it). */
UCLASS()
class DEATHLESSLANDS_API UDLHitImpactSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLHitImpactSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Called on every client (and listen host / standalone) for each damaging hit. */
	void PlayHit(ADLCharacterBase* Victim, const AActor* HitInstigator, bool bCrit);

	/** Which impact a target gets (also used by the dl.HitFX.Kind console command). */
	static EDLHitImpactKind ResolveKind(const ADLCharacterBase* Victim);
	static const TCHAR* KindName(EDLHitImpactKind Kind);

private:
	const FDLHitImpactLook* FindLook(EDLHitImpactKind Kind) const;
	UFXSystemComponent* SpawnSystem(const FSoftObjectPath& Path, const FVector& Location, const FRotator& Rotation, float Scale, float StopAfter);
	void Flash(ADLCharacterBase* Victim, const FLinearColor& Color, float Alpha);
	bool PassesBudget(const ADLCharacterBase* Victim, int32 Level);

	TSharedPtr<FStreamableHandle> PreloadHandle;
	UPROPERTY(Transient) TArray<TObjectPtr<UObject>> Loaded;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> FlashBase;

	TMap<TWeakObjectPtr<const AActor>, double> LastHitTime;
	TMap<TWeakObjectPtr<const AActor>, EDLHitImpactKind> KindCache;
	double BudgetWindowStart = 0.0;
	int32 BudgetUsed = 0;
};
