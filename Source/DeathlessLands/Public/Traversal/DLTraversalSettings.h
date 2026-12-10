// Project Settings > Game > DeathlessLands Traversal. Saved to Config/DefaultGame.ini.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "Traversal/DLTraversalTypes.h"
#include "AttributeSet.h"
#include "DLTraversalSettings.generated.h"

class UDataTable;
class UGameplayEffect;
class USkeletalMesh;
class UAnimSequenceBase;
class UNiagaraSystem;
class USoundBase;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Traversal"))
class DEATHLESSLANDS_API UDLTraversalSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLTraversalSettings* Get() { return GetDefault<UDLTraversalSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---------------- Tables ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLGliderFlightRow"))
	TSoftObjectPtr<UDataTable> GliderFlightTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLGliderUpgradeRow"))
	TSoftObjectPtr<UDataTable> GliderUpgradeTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLGliderSkinRow"))
	TSoftObjectPtr<UDataTable> GliderSkinTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLFallBandRow"))
	TSoftObjectPtr<UDataTable> FallBandTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLFallTuningRow"))
	TSoftObjectPtr<UDataTable> FallTuningTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLMountDefRow"))
	TSoftObjectPtr<UDataTable> MountTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLMountRarityRow"))
	TSoftObjectPtr<UDataTable> MountRarityTable;
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLPetTraitRow"))
	TSoftObjectPtr<UDataTable> PetTraitTable;

	UPROPERTY(Config, EditAnywhere, Category = "Tables") FName GliderFlightRow = TEXT("Glider_Default");
	UPROPERTY(Config, EditAnywhere, Category = "Tables") FName FallTuningRow = TEXT("Default");

	// ---------------- Glider ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Glider") TSoftObjectPtr<USkeletalMesh> GliderMesh;            // /Game/DL/Blender/Glider/SK_Glider
	UPROPERTY(Config, EditAnywhere, Category = "Glider") TSoftObjectPtr<UAnimSequenceBase> GliderDeployAnim;   // Glider_Deploy
	UPROPERTY(Config, EditAnywhere, Category = "Glider") TSoftObjectPtr<UAnimSequenceBase> GliderFoldAnim;     // Glider_Fold
	UPROPERTY(Config, EditAnywhere, Category = "Glider") TSoftObjectPtr<UAnimSequenceBase> GliderFoldedAnim;   // Glider_Folded (hold)
	UPROPERTY(Config, EditAnywhere, Category = "Glider") TSoftObjectPtr<UAnimSequenceBase> GliderFlutterAnim;  // Glider_Flutter (loop)
	/** Socket on the hero skeleton (add it on spine_05, X out of the back, Z to the head). */
	UPROPERTY(Config, EditAnywhere, Category = "Glider") FName GliderBackSocket = TEXT("GliderSocket");
	/** Hide the folded glider on the back when not gliding (false = always show the folded pack, true = only while gliding). */
	UPROPERTY(Config, EditAnywhere, Category = "Glider") bool bHideGliderWhenFolded = false;
	UPROPERTY(Config, EditAnywhere, Category = "Glider") FName DefaultGliderSkin = TEXT("GS_Patchwork");
	/** Quest that unlocks the glider (UDLGliderComponent::ServerGrantGlider is called by the quest reward). */
	UPROPERTY(Config, EditAnywhere, Category = "Glider") FName GliderUnlockQuest = TEXT("Q_K30_Glider");

	/** Infinite GE applied while gliding: AttackSpeed x0.5 for ranged basic attacks (DT_GliderFlight.RangedAttackSpeedMult). */
	UPROPERTY(Config, EditAnywhere, Category = "Glider|Effects") TSoftClassPtr<UGameplayEffect> GlidingEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_TraversalGliding")));  // R5: native default (DLTraversalEffects.h)
	/** Instant damage GE for the Dive Strike: your normal weapon damage exec, scaled by SetByCaller Data.DiveStrikeMult (1..4). */
	UPROPERTY(Config, EditAnywhere, Category = "Glider|Effects") TSoftClassPtr<UGameplayEffect> DiveStrikeDamageEffect;
	UPROPERTY(Config, EditAnywhere, Category = "Glider|Effects") TSoftClassPtr<UGameplayEffect> LightningEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_TraversalLightning")));     // R5 native default. GE_GliderLightning (SetByCaller Data.LightningPct of max HP)
	UPROPERTY(Config, EditAnywhere, Category = "Glider|Effects") TSoftObjectPtr<UNiagaraSystem> LightningWarningFX;  // 2 s glow on the glider
	UPROPERTY(Config, EditAnywhere, Category = "Glider|Effects") TSoftObjectPtr<UNiagaraSystem> LightningStrikeFX;
	UPROPERTY(Config, EditAnywhere, Category = "Glider|Effects") TSoftObjectPtr<UNiagaraSystem> DiveStrikeImpactFX;

	// ---------------- Attributes (your GAS attribute set) ----------------
	/** e.g. DLAttributeSet.Health. Used by the Medic trait and logs. */
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute HealthAttribute;
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayAttribute MaxHealthAttribute;
	/** Extra tags that block deploying the glider (State.Downed / State.Dead / State.FallStagger are always blocked). Add State.Dueling here. */
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayTagContainer GlideBlockedTags;
	/** Extra tags that block mounting (add State.InCombat if you want "no mounting in combat"). */
	UPROPERTY(Config, EditAnywhere, Category = "Attributes") FGameplayTagContainer MountBlockedTags;

	// ---------------- Fall damage ----------------
	/** Instant GE: Health -= MaxHealth * SetByCaller(Data.FallDamagePct). Must ignore armor (no damage exec, direct modifier or own exec). */
	UPROPERTY(Config, EditAnywhere, Category = "Fall") TSoftClassPtr<UGameplayEffect> FallDamageEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_TraversalFallDamage")));  // R5: native default
	/** Duration GE (SetByCaller Data.Seconds) granting State.FallStagger (blocks movement input + skills). */
	UPROPERTY(Config, EditAnywhere, Category = "Fall") TSoftClassPtr<UGameplayEffect> FallStaggerEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_TraversalFallStagger")));
	/** Duration GE (SetByCaller Data.Seconds) granting State.FallCripple (-40% move speed via the movement component). */
	UPROPERTY(Config, EditAnywhere, Category = "Fall") TSoftClassPtr<UGameplayEffect> FallCrippleEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_TraversalFallCripple")));
	/** Players only by default; enemies get it too when their character has UDLFallDamageComponent (DT_FallRules: enemies take the same fall damage). */
	UPROPERTY(Config, EditAnywhere, Category = "Fall") bool bLogFalls = false;

	// ---------------- Mounts and pets ----------------
	/** Base class spawned for the pet when the row has no PetClass (BP child of ADLPetCharacter). */
	UPROPERTY(Config, EditAnywhere, Category = "Mounts") TSoftClassPtr<class ADLPetCharacter> DefaultPetClass;
	/** Instant GEs used by the built-in traits. */
	UPROPERTY(Config, EditAnywhere, Category = "Mounts|Traits") TSoftClassPtr<UGameplayEffect> PetDamageEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_TraversalPetDamage")));   // R5 native default. SetByCaller Data.PetDamagePct (your damage exec scales by source AttackPower)
	UPROPERTY(Config, EditAnywhere, Category = "Mounts|Traits") TSoftClassPtr<UGameplayEffect> PetHealEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_TraversalPetHeal")));     // R5 native default. SetByCaller Data.PetHealPct of max HP
	UPROPERTY(Config, EditAnywhere, Category = "Mounts|Traits") TSoftClassPtr<UGameplayEffect> PetMarkEffect = TSoftClassPtr<UGameplayEffect>(FSoftObjectPath(TEXT("/Script/DeathlessLands.DLGE_TraversalPetMark")));     // R5 native default. Duration SetByCaller Data.Duration, Data.PetMarkPct
	/** Seconds you cannot resummon after a pet is spooked (rider fall) or after dismissing in combat. */
	UPROPERTY(Config, EditAnywhere, Category = "Mounts") float ResummonCooldownSeconds = 5.f;
	/** Pet teleports to you when farther than this (m). */
	UPROPERTY(Config, EditAnywhere, Category = "Mounts") float PetTeleportDistance_m = 40.f;
	/** Water deeper than this (m) dismounts a rider whose mount cannot swim. */
	UPROPERTY(Config, EditAnywhere, Category = "Mounts") bool bDismountInWaterIfCannotSwim = true;

	// ---------------- Updrafts ----------------
	UPROPERTY(Config, EditAnywhere, Category = "Updrafts") float UpdraftScheduleRefreshSeconds = 5.f;
	UPROPERTY(Config, EditAnywhere, Category = "Updrafts") float WindyThreshold = 0.5f;  // schedule "Wind>0.5"

	// ---------------- Map rules (R5) ----------------
	/** A map whose short name contains one of these (case-insensitive) gets SetMapRules(no glide) at world BeginPlay.
	 *  An AWorldSettings actor tag DL.NoGlide does the same. Dungeon and raid maps. */
	UPROPERTY(Config, EditAnywhere, Category = "Map Rules") TArray<FString> NoGlideMapKeywords = { TEXT("Dungeon"), TEXT("Raid") };
	/** Same for mounts (tag DL.NoMount). */
	UPROPERTY(Config, EditAnywhere, Category = "Map Rules") TArray<FString> NoMountMapKeywords = { TEXT("Dungeon"), TEXT("Raid") };

	// ---------------- Glider / swim input contexts (R5) ----------------
	/** Added (priority 5) while gliding / swimming when the settings-pack input assets are in use. Asset name in
	 *  DLInputSettings.MappableContexts, so the player's remapped keys apply. Empty = never added. */
	UPROPERTY(Config, EditAnywhere, Category = "Input") FName GliderContextName = TEXT("IMC_Glider");
	UPROPERTY(Config, EditAnywhere, Category = "Input") FName SwimContextName = TEXT("IMC_Swim");
	UPROPERTY(Config, EditAnywhere, Category = "Input") int32 GliderSwimContextPriority = 5;
};
