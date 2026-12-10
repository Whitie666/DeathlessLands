// DeathlessLands - fix pack "melee_vfx" (8 Dec 2026) + "melee_vfx2" (8 Dec, R12 follow-up): a slash trail that rides the
// held melee weapon and follows the swing animation exactly (Whitie: "for melee weapons we can use all slashes, it
// should be the same, just follow animation"). One look for every melee type.
//
// melee_vfx2: the R12 build could not narrow the pack ribbon (NiagaraToolsets plugin not enabled, so NS_Trail_01 stayed
// 200 cm wide). Default mode is now "Mesh": the component samples the blade (from InnerFrac of the blade to the tip)
// every frame during the swing and builds a fading ribbon from those samples itself (ProceduralMeshComponent, engine
// plugin, on by default). The trail is therefore exactly as wide as the blade, for every weapon size, and needs no
// Niagara editing. Material M_DL_WeaponTrail is built by the VFX kit (Tools\VFXKit\run_vfx.bat build): unlit, translucent,
// colour and fade from vertex colours, streaks from the owned SwordTrailVFX mask texture. Mode=Niagara keeps the old way.
//
// The window is a fraction of the swing's own duration (PlayActionLocal gets the attack-speed-scaled duration), so faster
// attacks give shorter, faster trails. Ranged weapons, shields and casters' wands/scepters never trail.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DeveloperSettings.h"
#include "DLWeaponTrail.generated.h"

class UNiagaraSystem;
class UNiagaraComponent;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UProceduralMeshComponent;
class UMaterialInterface;

/** [/Script/DeathlessLands.DLWeaponTrailSettings] in DefaultGame.ini: swap the trail look without a compile. */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "DL Weapon Trails"))
class DEATHLESSLANDS_API UDLWeaponTrailSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLWeaponTrailSettings* Get() { return GetDefault<UDLWeaponTrailSettings>(); }

	UPROPERTY(config, EditAnywhere, Category = "Trail") bool bEnabled = true;
	/** "Mesh" = own blade-sized ribbon (default, melee_vfx2); "Niagara" = the pack ribbon systems below. */
	UPROPERTY(config, EditAnywhere, Category = "Trail") FName Mode = TEXT("Mesh");

	// ---- Mesh mode ----
	/** Unlit translucent material; colour + fade come from vertex colours. Built by the VFX kit. */
	UPROPERTY(config, EditAnywhere, Category = "Mesh") TSoftObjectPtr<UMaterialInterface> TrailMaterial;
	/** Trail colour (HDR-safe: keep the brightest channel at 1 or below; the material's Intensity scales it). */
	UPROPERTY(config, EditAnywhere, Category = "Mesh") FLinearColor TrailColor = FLinearColor(0.72f, 0.84f, 1.f, 1.f);
	/** Ribbon covers the blade from this fraction (0 = hilt) to the tip. */
	UPROPERTY(config, EditAnywhere, Category = "Mesh") float InnerFrac = 0.25f;
	/** How long a ribbon point lives (s), at a swing of ReferenceSwingSec; faster swings get shorter trails. */
	UPROPERTY(config, EditAnywhere, Category = "Mesh") float TrailLife = 0.18f;
	UPROPERTY(config, EditAnywhere, Category = "Mesh") float ReferenceSwingSec = 0.7f;
	UPROPERTY(config, EditAnywhere, Category = "Mesh") float MinTrailLife = 0.08f;
	/** Extra points between two frames when the tip moved farther than this (cm): smooth arcs at high attack speed. */
	UPROPERTY(config, EditAnywhere, Category = "Mesh") float SubdivideCm = 18.f;
	UPROPERTY(config, EditAnywhere, Category = "Mesh") int32 MaxPoints = 64;
	/** Alpha of the tip edge (the brightest line sits a little inside the edge, at BrightLineFrac of the ribbon). */
	UPROPERTY(config, EditAnywhere, Category = "Mesh") float TipEdgeAlpha = 0.35f;
	UPROPERTY(config, EditAnywhere, Category = "Mesh") float BrightLineFrac = 0.85f;

	// ---- Niagara mode (melee_vfx) ----
	UPROPERTY(config, EditAnywhere, Category = "Niagara") float SmallMaxBladeCm = 55.f;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") float LargeMinBladeCm = 120.f;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") TSoftObjectPtr<UNiagaraSystem> SmallTrail;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") TSoftObjectPtr<UNiagaraSystem> MediumTrail;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") TSoftObjectPtr<UNiagaraSystem> LargeTrail;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") TSoftObjectPtr<UNiagaraSystem> FallbackTrail;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") float SmallWidthCm = 200.f;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") float MediumWidthCm = 200.f;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") float LargeWidthCm = 200.f;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") float FallbackWidthCm = 200.f;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") float RollDeg = 0.f;
	UPROPERTY(config, EditAnywhere, Category = "Niagara") float CenterFrac = 0.62f;

	/** Part of the swing (0..1 of its duration) during which the blade leaves a trail. */
	UPROPERTY(config, EditAnywhere, Category = "Timing") float StartFrac = 0.08f;
	UPROPERTY(config, EditAnywhere, Category = "Timing") float EndFrac = 0.78f;
	UPROPERTY(config, EditAnywhere, Category = "Timing") float MinWindow = 0.12f;
	UPROPERTY(config, EditAnywhere, Category = "Timing") float MaxWindow = 0.9f;

	/** Heroes farther than this from the local camera get no trail (cm). */
	UPROPERTY(config, EditAnywhere, Category = "Performance") float MaxDistanceCm = 6000.f;
};

/** Added to a hero the first time it swings (no change to the hero's constructor or save data). */
UCLASS()
class DEATHLESSLANDS_API UDLWeaponTrailComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLWeaponTrailComponent();

	/**
	 * Trail on the held melee weapon(s) for one swing. Duration = the swing animation's length (attack speed already
	 * applied). DelayOverride / WindowOverride >= 0 replace the StartFrac / EndFrac window (seconds).
	 */
	static void PlaySwing(AActor* Owner, USkeletalMeshComponent* Body, UStaticMeshComponent* Main, UStaticMeshComponent* Off,
		bool bMainMelee, bool bOffMelee, float Duration, float DelayOverride = -1.f, float WindowOverride = -1.f);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FPoint
	{
		FVector Inner = FVector::ZeroVector;
		FVector Tip = FVector::ZeroVector;
		float Time = 0.f;
	};
	struct FHand
	{
		// Niagara mode
		TWeakObjectPtr<UNiagaraComponent> FX;
		TWeakObjectPtr<UNiagaraSystem> System;
		// Mesh mode
		TWeakObjectPtr<UProceduralMeshComponent> Ribbon;
		TWeakObjectPtr<UStaticMeshComponent> Weapon;
		FVector LocalInner = FVector::ZeroVector;   // blade points in the weapon component's space
		FVector LocalTip = FVector::ZeroVector;
		TArray<FPoint> Points;
		bool bEmitting = false;
		float Life = 0.18f;
		// both
		FTimerHandle StartTimer;
		FTimerHandle StopTimer;
	};
	FHand Hands[2];
	float SwingDuration = 0.7f;

	void Schedule(int32 HandIndex, USkeletalMeshComponent* Body, UStaticMeshComponent* Weapon, const FName HandBone, float Delay, float Window);
	void Start(int32 HandIndex, TWeakObjectPtr<USkeletalMeshComponent> Body, TWeakObjectPtr<UStaticMeshComponent> Weapon, FName HandBone, float Window);
	void Stop(int32 HandIndex);

	/** Blade hilt/tip in world space from the mesh bounds; false when there is no usable blade. */
	static bool FindBlade(USkeletalMeshComponent* Body, UStaticMeshComponent* Weapon, FName HandBone, FVector& OutHilt, FVector& OutTip);
	void StartNiagara(int32 HandIndex, UStaticMeshComponent* Weapon, const FVector& Hilt, const FVector& Tip, float Window);
	void StartMesh(int32 HandIndex, UStaticMeshComponent* Weapon, const FVector& Hilt, const FVector& Tip, float Window);
	void AddPoint(FHand& H, const FVector& Inner, const FVector& Tip, float Now);
	void RebuildRibbon(FHand& H, float Now);
};
