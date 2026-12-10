// Ragdoll on death + downed pose settings (5 Dec 2026). [/Script/DeathlessLands.DLRagdollSettings] in DefaultGame.ini.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLRagdollSettings.generated.h"

class UAnimSequenceBase;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Ragdoll and Downed"))
class DEATHLESSLANDS_API UDLRagdollSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLRagdollSettings* Get() { return GetDefault<UDLRagdollSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---- Ragdoll on death ---------------------------------------------------------------------

	/** Off = the old behaviour (death animation / ragdoll only for meshes that had one). */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll") bool bEnabled = true;

	/** Ragdolls simulating at once on this machine; the oldest goes to sleep (keeps its pose) when a new one starts.
	 *  Console dl.Ragdoll.Max overrides it (scalability: Low 8, Medium 16, High 24, Epic 32). */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll", meta = (ClampMin = "0")) int32 MaxSimulatingRagdolls = 24;

	/** Deaths farther than this from the local camera collapse without physics (cheap). */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll", meta = (Units = "m")) float MaxRagdollDistance_m = 70.f;

	/** Velocity change (cm/s) from the killing blow, away from the killer, plus an upward part. Scaled down for big
	 *  bodies by capsule half height (92 cm = 1.0, a 4 m boss about 0.35). */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll") float KillImpulse_cms = 380.f;
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll") float KillUpImpulse_cms = 150.f;
	/** Share of the body's own velocity the ragdoll keeps (a running enemy tumbles forward). */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll") float InheritVelocity = 1.f;

	/** After this the ragdoll is put to sleep and stops costing physics time. */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll", meta = (Units = "s")) float SettleTime_s = 4.f;
	/** Corpses sink into the ground this long after death (enemies; the actor is destroyed by its own life span). */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll", meta = (Units = "s")) float CorpseSinkDelay_s = 4.5f;
	/** Heroes: the body stays until the grave takes over. */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll", meta = (Units = "s")) float HeroCorpseSinkDelay_s = 30.f;
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll", meta = (Units = "s")) float SinkDuration_s = 1.5f;

	/** Bodies without a physics asset (some creature meshes) and far deaths: topple over and lie still. */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll", meta = (Units = "s")) float CollapseTime_s = 0.5f;

	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll") FName RagdollCollisionProfile = TEXT("Ragdoll");

	/** Listen hosts and single player simulate; a dedicated server never does (nobody looks at it). */
	UPROPERTY(Config, EditAnywhere, Category = "Ragdoll") bool bSimulateOnDedicatedServer = false;

	// ---- Downed (heroes in the revive window) -------------------------------------------------

	/** Lying poses for downed heroes (any skeleton compatible with SK_DL_Body). One is picked per player. */
	UPROPERTY(Config, EditAnywhere, Category = "Downed", meta = (AllowedClasses = "/Script/Engine.AnimSequenceBase"))
	TArray<FSoftObjectPath> DownedPoses;

	/** Blend into the downed pose (collapse) and back out on revive. */
	UPROPERTY(Config, EditAnywhere, Category = "Downed", meta = (Units = "s")) float DownedBlendIn_s = 0.45f;
	UPROPERTY(Config, EditAnywhere, Category = "Downed", meta = (Units = "s")) float DownedBlendOut_s = 0.5f;
};
