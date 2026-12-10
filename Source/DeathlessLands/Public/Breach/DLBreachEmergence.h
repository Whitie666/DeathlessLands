// DeathlessLands - Breach emergence: what players see and hear when a Breach opens.
//
// Sequence (times per tier from DT_BreachEmergence):
//   Tremor  - the ground shakes around the anchor (camera shake + controller rumble with distance falloff),
//             a low rumble swells, dust bursts out of the ground, a glowing crack decal spreads. Players in
//             WarningRadius get an on-screen warning; the Breach shows on the minimap.
//   Rise    - the cave mouth (rock kit from UDLBreachEmergenceSettings::CavePieces) pushes up out of the ground
//             with jitter, debris and dust. Server nudges anyone standing on the footprint out of the way.
//             A boom and a shake spike when it locks in place; the rock gets collision.
//   Ignite  - flame rings light up from the inside out (tier decides rings, flames, size), embers, fire light,
//             the mouth glows in the tier colour.
//   Open    - flames, glow and loop sounds stay while the Breach is open. Entry is allowed only from here on.
//   Closing - on clear / collapse / overflow the fire dies down and the cave sinks back into the ground.
//
// Networking: the server writes one replicated number (EmergeStartServerTime). Every machine derives the phase from
// the replicated server clock, so late joiners and players who walk into relevance mid-sequence see the right state,
// and a server restart never replays it (portal restored after the sequence = shown fully open).
// The dedicated server spawns only the rock (collision), never FX, lights, sound or UI.
//
// Cost: rock = a few Nanite meshes (shared across Breaches). FX, lights and the decal exist only on clients within
// VisualSpawnDistance and are torn down past VisualDespawnDistance. Flames capped by MaxFlamesPerBreach (56; SS uses ~54). The
// component ticks every frame only during Tremor..Ignite and Closing; while Open it ticks at 2 Hz for the distance
// check. No shadows from the Breach lights.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataTable.h"
#include "Engine/DeveloperSettings.h"
#include "Camera/CameraShakeBase.h"
#include "Blueprint/UserWidget.h"
#include "Breach/DLBreachTypes.h"
#include "DLBreachEmergence.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UFXSystemAsset;
class UFXSystemComponent;
class UPointLightComponent;
class UDecalComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UAudioComponent;
class UTexture2D;
class UTextBlock;
class UDLMinimapMarkerComponent;
class ADLBreachPortal;

UENUM(BlueprintType)
enum class EDLBreachEmergePhase : uint8
{
	Hidden,    // server has not started it yet
	Tremor,
	Rise,
	Ignite,
	Open,
	Closing
};

/** One row per Breach tier (row names I, II, III, IV, V, S, SS). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLBreachEmergenceRow : public FTableRowBase
{
	GENERATED_BODY()

	// ---- Timing ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing") float TremorSeconds = 5.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing") float RiseSeconds = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timing") float IgniteSeconds = 1.5f;

	// ---- Tremor ----
	/** Camera shake / rumble reach, full strength inside 30% of it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tremor") float TremorRadius_m = 80.f;
	/** On-screen warning for players inside this distance when the tremor starts (or who walk in during it). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tremor") float WarningRadius_m = 150.f;
	/** Camera shake strength at the centre (1 = strong). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tremor") float ShakeScale = 0.6f;
	/** Controller rumble at the centre, 0..1 (scaled again by the player's vibration setting). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tremor") float RumbleIntensity = 0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tremor") int32 DustBursts = 6;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tremor") float DustRadius_m = 20.f;
	/** Glowing crack decal radius under the cave. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tremor") float ScorchRadius_m = 9.f;

	// ---- Cave ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cave") float CaveScale = 1.f;

	// ---- Flames ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") int32 FlameRings = 1;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") int32 FlamesPerRing = 6;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") int32 FlamesAddedPerRing = 4;
	/** Gap between the cave footprint edge and the first ring. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") float FirstRingOffset_m = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") float RingSpacing_m = 2.5f;
	/** How far round the cave the rings reach, centred on the mouth (360 = full circle). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") float FlameArcDeg = 220.f;
	/** Clear path in front of the mouth, full angle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") float PathGapDeg = 26.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") float FlameScale = 0.8f;
	/** Each ring further out is this much bigger. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") float OuterRingScaleMult = 1.15f;
	/** Two big flames either side of the mouth. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") bool bMouthFlankFlames = false;
	/** Wall of fire across the mouth's threshold (V, S, SS). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") bool bMouthFireWall = false;
	/** Flames on top of the rock (S, SS). Points come from the settings. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") bool bCrownFlames = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Flames") int32 EmberEmitters = 1;

	// ---- Light and colour ----
	/** Mouth glow, minimap marker and warning title colour. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light") FLinearColor TierColour = FLinearColor(0.55f, 0.7f, 1.f);
	/** Warm fire light in front of the mouth, candela. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light") float FireLightIntensity_cd = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light") float FireLightRadius_m = 12.f;
	/** Tier-coloured light inside the mouth, candela. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light") float MouthLightIntensity_cd = 15.f;
	/** Emissive strength of the mouth material. Keep <= 6 so HDR highlights do not clip. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Light") float MouthGlow = 2.f;

	// ---- Sound / gameplay ----
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sound") float SoundVolume = 1.f;
	/** Sideways push (cm/s) for anyone standing where the rock comes up. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gameplay") float PushStrength = 650.f;

	float TotalSeconds() const { return TremorSeconds + RiseSeconds + IgniteSeconds; }
};

/** One rock of the cave kit, relative to the cave root (+X = the way the mouth faces, Z up, root on the ground). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLBreachCavePiece
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cave") TSoftObjectPtr<UStaticMesh> Mesh;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cave") FVector Location = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cave") FRotator Rotation = FRotator::ZeroRotator;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cave") FVector Scale = FVector(1.f);
	/** Optional material override (empty = the mesh's own). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cave") TSoftObjectPtr<UMaterialInterface> Material;
};

/** Project Settings > Game > DeathlessLands Breach Emergence. Every asset is swappable without code. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Breach Emergence"))
class DEATHLESSLANDS_API UDLBreachEmergenceSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLBreachEmergenceSettings* Get() { return GetDefault<UDLBreachEmergenceSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	const FDLBreachEmergenceRow* GetRow(EDLBreachTier Tier) const;

	UPROPERTY(Config, EditAnywhere, Category = "Data", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLBreachEmergenceRow"))
	TSoftObjectPtr<UDataTable> EmergenceTable;

	// ---- Cave kit ----
	UPROPERTY(Config, EditAnywhere, Category = "Cave") TArray<FDLBreachCavePiece> CavePieces;
	/** Centre of the mouth opening, relative to the cave root (unscaled). */
	UPROPERTY(Config, EditAnywhere, Category = "Cave") FVector MouthLocation = FVector(380.f, 0.f, 210.f);
	/** Width of the glowing mouth plane, metres (unscaled). */
	UPROPERTY(Config, EditAnywhere, Category = "Cave") float MouthSize_m = 4.f;
	/** Radius of the rock on the ground, metres (unscaled). Flames start outside it; players inside are pushed out. */
	UPROPERTY(Config, EditAnywhere, Category = "Cave") float FootprintRadius_m = 6.f;
	/** Extra depth below the rock's height it starts from, metres. */
	UPROPERTY(Config, EditAnywhere, Category = "Cave") float SinkExtra_m = 1.5f;
	/** Rock follows the ground slope up to this tilt. */
	UPROPERTY(Config, EditAnywhere, Category = "Cave") float MaxGroundTiltDeg = 12.f;
	/** Flames either side of the mouth and on the crown, relative to the cave root (unscaled). */
	UPROPERTY(Config, EditAnywhere, Category = "Cave") TArray<FVector> MouthFlankPoints;
	UPROPERTY(Config, EditAnywhere, Category = "Cave") TArray<FVector> CrownFlamePoints;

	UPROPERTY(Config, EditAnywhere, Category = "Cave") TSoftObjectPtr<UStaticMesh> MouthMesh;
	/** Unlit translucent/additive material; parameters TierColour (vector), Glow (scalar). */
	UPROPERTY(Config, EditAnywhere, Category = "Cave") TSoftObjectPtr<UMaterialInterface> MouthMaterial;
	/** Deferred decal; parameters TierColour, Glow, Reveal (0..1). */
	UPROPERTY(Config, EditAnywhere, Category = "Cave") TSoftObjectPtr<UMaterialInterface> ScorchDecalMaterial;

	// ---- Effects (Niagara or Cascade) ----
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> FlameFX;
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> FlameLargeFX;
	/** Flames at or above this FlameScale use FlameLargeFX. */
	UPROPERTY(Config, EditAnywhere, Category = "FX") float LargeFlameScale = 1.2f;
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> FireWallFX;
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> EmberFX;
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> DustBurstFX;
	/** Looping dust/smoke at the base while the rock rises. */
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> RiseDustFX;
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> DebrisFX;
	/** One-shot when the rock locks in place. */
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> ImpactFX;
	/** One-shot at the mouth when the fire ignites. */
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> IgniteFX;
	/** Looping swirl inside the mouth. */
	UPROPERTY(Config, EditAnywhere, Category = "FX", meta = (AllowedClasses = "/Script/Niagara.NiagaraSystem,/Script/Engine.ParticleSystem")) TSoftObjectPtr<UFXSystemAsset> MouthFX;
	UPROPERTY(Config, EditAnywhere, Category = "FX") float MouthFXScale = 1.f;
	/** Rotation of the swirl relative to the mouth (+X out of the cave). */
	UPROPERTY(Config, EditAnywhere, Category = "FX") FRotator MouthFXRotation = FRotator::ZeroRotator;

	// ---- Sound slots (DT_SoundSlots names, first one that exists wins) ----
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FName> TremorLoopSlots;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FName> RiseSlots;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FName> ImpactSlots;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FName> IgniteSlots;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FName> FireLoopSlots;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FName> PortalLoopSlots;
	UPROPERTY(Config, EditAnywhere, Category = "Sound") TArray<FName> CloseSlots;

	// ---- UI ----
	UPROPERTY(Config, EditAnywhere, Category = "UI") TSoftObjectPtr<UTexture2D> MarkerIcon;
	UPROPERTY(Config, EditAnywhere, Category = "UI") float MarkerIconSize = 22.f;
	UPROPERTY(Config, EditAnywhere, Category = "UI") int32 MarkerPriority = 50;
	/** Optional BP child of UDLBreachWarningWidget for a styled warning (empty = built-in text). */
	UPROPERTY(Config, EditAnywhere, Category = "UI") TSoftClassPtr<class UDLBreachWarningWidget> WarningWidgetClass;
	UPROPERTY(Config, EditAnywhere, Category = "UI") float WarningSeconds = 4.5f;

	// ---- Budget ----
	UPROPERTY(Config, EditAnywhere, Category = "Performance") float VisualSpawnDistance_m = 260.f;
	UPROPERTY(Config, EditAnywhere, Category = "Performance") float VisualDespawnDistance_m = 320.f;
	UPROPERTY(Config, EditAnywhere, Category = "Performance") float FlameCullDistance_m = 180.f;
	UPROPERTY(Config, EditAnywhere, Category = "Performance") float LightCullDistance_m = 110.f;
	UPROPERTY(Config, EditAnywhere, Category = "Performance") int32 MaxFlamesPerBreach = 56;
};

/** The tremor: smooth low-frequency perlin shake, infinite; the component drives ShakeScale every frame. */
UCLASS()
class DEATHLESSLANDS_API UDLBreachTremorShakePattern : public UCameraShakePattern
{
	GENERATED_BODY()

public:
	UDLBreachTremorShakePattern(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(EditAnywhere, Category = "Tremor") float LocationAmplitude_cm = 6.f;
	UPROPERTY(EditAnywhere, Category = "Tremor") float RotationAmplitude_deg = 0.7f;
	UPROPERTY(EditAnywhere, Category = "Tremor") float Frequency = 9.f;

protected:
	virtual void GetShakePatternInfoImpl(FCameraShakeInfo& OutInfo) const override;
	virtual void StartShakePatternImpl(const FCameraShakePatternStartParams& Params) override;
	virtual void UpdateShakePatternImpl(const FCameraShakePatternUpdateParams& Params, FCameraShakePatternUpdateResult& OutResult) override;
	virtual bool IsFinishedImpl() const override { return false; }

private:
	float Time = 0.f;
	float Seed = 0.f;
};

UCLASS()
class DEATHLESSLANDS_API UDLBreachTremorShake : public UCameraShakeBase
{
	GENERATED_BODY()

public:
	UDLBreachTremorShake(const FObjectInitializer& ObjectInitializer);
};

/** Screen warning ("The ground trembles..."). Built in C++; a BP child can restyle it with OnShowWarning. */
UCLASS()
class DEATHLESSLANDS_API UDLBreachWarningWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void ShowWarning(const FText& Title, const FText& Subtitle, FLinearColor Colour, float Seconds);

	UFUNCTION(BlueprintImplementableEvent, Category = "Breach") void OnShowWarning(const FText& Title, const FText& Subtitle, FLinearColor Colour);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UPROPERTY(Transient) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> SubtitleText;
	float Age = 0.f;
	float Life = 4.5f;
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLBreachEmergenceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLBreachEmergenceComponent();

	// ---- Server (called by ADLBreachPortal) ----
	/** After InitFromSpec. Starts the sequence, or skips it when the Breach opened long ago (restored after a restart). */
	void ServerBegin(const FDLBreachSpec& Spec);
	/** Test: sink the cave and play the whole sequence again (DL.Breach.EmergeReplay). */
	void ServerReplay();

	// ---- Portal hooks (all machines) ----
	/** Tier swell / state change (portal's OnRep_Presentation). */
	void OnPortalPresentationChanged();
	/** Entry is refused until the fire is lit. */
	UFUNCTION(BlueprintPure, Category = "Breach") bool IsOpenForEntry() const;
	UFUNCTION(BlueprintPure, Category = "Breach") EDLBreachEmergePhase GetPhase() const { return Phase; }
	/** 0..1 over the whole sequence (for a BP progress ring, the map icon pulse, etc.). */
	UFUNCTION(BlueprintPure, Category = "Breach") float GetEmergeProgress() const;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION() void OnRep_EmergeStart();

	/** Server world time the tremor started. < 0 = not started. */
	UPROPERTY(ReplicatedUsing = OnRep_EmergeStart) double EmergeStartServerTime = -1.0;

private:
	ADLBreachPortal* GetPortal() const;
	bool IsDedicatedServer() const;
	double ServerNow() const;
	const FDLBreachEmergenceRow& Row() const;
	EDLBreachEmergePhase ComputePhase(double Elapsed) const;

	void EnsureCave();
	void PlaceCave();
	void SetCaveRise(float Alpha, float Jitter);
	void SetCaveCollision(bool bOn);
	void ServerPushPawnsOff();

	void EnsureVisuals();
	void DestroyVisuals();
	void BuildFlames();
	void SetFlamesLit(float IgniteAlpha, bool bInstant);
	void UpdateLights(float Alpha);
	void UpdateDecal(float Reveal, float Glow);
	UFXSystemComponent* SpawnFX(const TSoftObjectPtr<UFXSystemAsset>& Asset, const FVector& WorldLoc, const FRotator& WorldRot, float Scale, bool bOneShot, bool bActivateNow = true);

	void UpdateLocalPlayerFeedback(float DeltaTime, double Elapsed);
	void StopLocalFeedback();
	void ShowWarningIfInRange();
	void PlaySlotAt(const TArray<FName>& Slots, const FVector& Loc, float Volume);
	UAudioComponent* SpawnSlotLoop(const TArray<FName>& Slots, float Volume, bool b2D);
	void EnsureMarker();

	void EnterPhase(EDLBreachEmergePhase NewPhase, double Elapsed);
	void Evaluate(double Elapsed, float DeltaTime);
	float GetViewDistance() const;
	void ScheduleTicking();

	EDLBreachEmergePhase Phase = EDLBreachEmergePhase::Hidden;
	EDLBreachTier CachedTier = EDLBreachTier::I;
	FDLBreachEmergenceRow CachedRow;
	bool bRowCached = false;
	int32 Seed = 0;

	// Cave (all machines)
	UPROPERTY(Transient) TObjectPtr<USceneComponent> CaveRoot;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> CaveMeshes;
	FTransform CaveRestTransform;   // relative to the owner root
	FVector GroundNormal = FVector::UpVector;
	float SinkDepth = 800.f;
	bool bCaveCollision = false;
	bool bServerPushed = false;
	double ClosingStartTime = -1.0;

	// Visuals (clients)
	bool bVisualsSpawned = false;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> MouthPlane;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> MouthMID;
	UPROPERTY(Transient) TObjectPtr<UDecalComponent> ScorchDecal;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ScorchMID;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> FireLight;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> MouthLight;
	UPROPERTY(Transient) TArray<TObjectPtr<UFXSystemComponent>> Flames;
	TArray<int32> FlameRing;          // ring index per flame (-1 = mouth / crown, lit last)
	UPROPERTY(Transient) TArray<TObjectPtr<UFXSystemComponent>> Embers;
	UPROPERTY(Transient) TObjectPtr<UFXSystemComponent> MouthSwirl;
	UPROPERTY(Transient) TObjectPtr<UFXSystemComponent> RiseDust;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> FireLoop;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> PortalLoop;
	TArray<float> DustTimes;          // tremor dust bursts not fired yet (elapsed seconds)
	bool bRiseFXDone = false;
	bool bImpactDone = false;
	bool bIgniteFXDone = false;
	int32 RingsLit = -1;

	// Local player feedback (clients)
	UPROPERTY(Transient) TObjectPtr<UCameraShakeBase> ShakeInstance;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> TremorLoop;
	UPROPERTY(Transient) TObjectPtr<UDLMinimapMarkerComponent> Marker;
	bool bWarned = false;
	float RumbleAccum = 0.f;
	float ImpactKick = 0.f;           // short shake spike when the rock locks in
};
