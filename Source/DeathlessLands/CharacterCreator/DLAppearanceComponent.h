// Applies an FDLAppearance to a skeletal mesh: body mesh, slider morph targets, height, skin colour, hair pieces,
// and the jiggle springs. Lives on ADLHeroCharacter (replicated) and on the creator's preview actor (local).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CharacterCreator/DLAppearanceTypes.h"
#include "DLAppearanceComponent.generated.h"

class USkeletalMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UAnimSequence;
class UGroomComponent;

// What the strands of a groom look like: length per group (the last value for any further group; none = full length),
// strand thickness and hidden parts (bit per group).
struct FDLGroomLook
{
	TConstArrayView<float> LengthScales;
	float WidthScale = 1.f;
	uint8 HiddenParts = 0;
	// On top of the groom's own values (1 = as the groom is): strand width at the root and at the tip, and how dense
	// the hair is for its own shadows (lower = light passes through, softer and more luminous hair).
	float RootScale = 1.f;
	float TipScale = 1.f;
	float ShadowDensity = 1.f;
	// Groups that are flyaway strands (bit per group) and their width scale (0 = hidden).
	uint8 FlyawayParts = 0;
	float FlyawayScale = 1.f;
};

UCLASS()
class DEATHLESSLANDS_API UDLAppearanceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLAppearanceComponent();

	// Server (hero) or local (preview): stores, replicates and applies.
	void SetAppearance(const FDLAppearance& NewAppearance);
	const FDLAppearance& GetAppearance() const { return Appearance; }
	// Accessories worn as a Helmet item (bit per DLCreator::GetAccessories() entry), on top of Appearance.Accessories.
	// Local only: every machine sets it from the replicated equipment (DLGear::SyncFromInventory).
	void SetGearAccessories(uint8 Bits);
	uint8 GetGearAccessories() const { return GearAccessories; }
	// Stores the values without applying them (the caller then runs one of the Apply...Only functions).
	void SetAppearanceQuiet(const FDLAppearance& NewAppearance) { Appearance = NewAppearance; }

	// The mesh to dress. Defaults to the owning character's mesh.
	void SetTargetMesh(USkeletalMeshComponent* Mesh);
	USkeletalMeshComponent* GetTargetMesh() const;

	// Hero: also swaps the locomotion anim blueprint with the body. Preview: plays an idle clip instead.
	void SetPreviewMode(bool bPreview) { bPreviewMode = bPreview; }

	// Re-applies everything (cheap when nothing changed).
	void ApplyAppearance();

	// Cheaper paths for live slider dragging in the creator.
	void ApplySlidersOnly();
	void ApplyColorsOnly();
	void ApplyHairOnly();
	// Only the strand look of the existing grooms (dl.Look.Hair* / dl.Creator.HairRoughness): groom widths, root/tip,
	// shadow density and the strand sheen. Creates and destroys nothing, so what the gear hides stays hidden.
	void ApplyHairLook();

	// True once a body mesh with the creator morph targets is on the target mesh.
	bool HasCreatorBody() const { return bCreatorBody; }
	// True when the body is a MetaHuman hero (separate head mesh, strand hair, bone-driven head, neck and shoulders).
	bool HasHumanBody() const { return bHumanBody; }

	// Porcelain skin look (dl.Look.SkinSmooth / SkinSheen / SkinGlow / SkinRosy) on the face and body skin materials.
	// Part of every skin refresh; also called for every live component when one of those cvars changes.
	void ApplySkinLook();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION()
	void OnRep_Appearance();

	void ApplyBodyMesh();
	void ApplySkin();
	void ApplyHair();
	void ResetJiggle();
	void TickJiggle(float DeltaTime);
	bool IsVisualClient() const;

	UPROPERTY(ReplicatedUsing = OnRep_Appearance)
	FDLAppearance Appearance;

	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> TargetMesh;

	// One slot per EDLHairPart (null when the piece is not worn).
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> HairComponents;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> HairMaterials;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> SkinMaterials;

	// Mesh the skin materials were made for (they are rebuilt when the body mesh changes).
	UPROPERTY(Transient)
	TObjectPtr<UObject> SkinMaterialsMesh;

	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> PreviewIdle;

	// MetaHuman bodies have a separate head mesh that follows the body's bones (leader pose).
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> HeadComponent;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> FaceMaterials;

	// Eyeball materials of the head (left and right), for the eye colour.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> EyeMaterials;
	// Parallel to EyeMaterials: true for the right eye (slot name starts with "eyeRight").
	TArray<bool> EyeIsRight;
	// creator_aaa_eyes. Parallel to EyeMaterials: the head slot of each eye and the material the head mesh gave it
	// (M_DL_Eye instances), so ApplyEyeColor can switch between that eye and the MetaHuman eye and back.
	TArray<int32> EyeSlots;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> EyeSimpleParents;

	// creator_aaa_eyes: MetaHuman's refractive eye (M_eye_eyeball_unified preset) and the wet tear line
	// (lacrimal fluid) from /Game/Grooms/Hair_MyAdvancedGroom. Set in the constructor so the cook keeps them.
	UPROPERTY()
	TObjectPtr<UMaterialInterface> MetaHumanEyeMaterial;
	UPROPERTY()
	TObjectPtr<UMaterialInterface> TearLineMaterial;
	// True when this look gets the MetaHuman eye (dl.Look.EyeTier, graphics quality, natural eye options).
	bool WantsMetaHumanEye() const;
public:
	// Re-checks every eye after a graphics setting changed (the MetaHuman eye is never shown on Low).
	static void RefreshEyeTiers();
protected:

	void ApplyHead(USkeletalMesh* HeadMesh);

	// Strand hair and eyebrows (fitted grooms bound to the head mesh).
	UPROPERTY(Transient)
	TObjectPtr<UGroomComponent> HairGroom;

	UPROPERTY(Transient)
	TObjectPtr<UGroomComponent> BrowsGroom;

	UPROPERTY(Transient)
	TObjectPtr<UGroomComponent> BeardGroom;

	// Strand materials, one per material slot of the groom. The grooms built by DLCreatorGrooms have a slot per part,
	// so every part of a style can take its own colour.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> HairStrandMaterials;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BrowsStrandMaterials;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> BeardStrandMaterials;

	// creator_mesh_hair (8 Dec): the style's skinned mesh hair (DLCreator::FGroomStyle::IsMeshHair), on the body's
	// skeleton (leader pose = the body), tagged "DLMeshHair" for the gear (hoods and helmets hide it). One dynamic
	// material per part (own colour), parts hidden by material section, length per part and volume are morphs; it
	// carries copies of the head's face and body morphs, so face and body sliders move it with the head.
	UPROPERTY(Transient)
	TObjectPtr<USkeletalMeshComponent> MeshHair;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> MeshHairMaterials;

	void ApplyMeshHair(const DLCreator::FGroomStyle* Style);
	// Colours, hidden parts, part lengths and volume of the mesh hair (cheap: what slider dragging calls).
	void ApplyMeshHairLook();
	// creator_mesh_hair v7: mesh hair sway (material WPO) from the head spring; zero = at rest.
	void SetMeshHairSway(const FVector& WorldOffsetCm, float IdleCm);

	void ApplyGrooms();
	// The hair groom's look for the current appearance and look cvars (PartLengths backs Look.LengthScales).
	void MakeHairLook(FDLGroomLook& Look, float (&PartLengths)[FDLAppearance::MaxHairParts]) const;
	// Puts the groom on the head (or takes it off: Name null) with its look. Cheap when only the look changed, so it
	// is also what live slider dragging calls.
	UGroomComponent* SetGroom(UGroomComponent* Comp, const TCHAR* Name, bool bFemaleFit, TArray<TObjectPtr<UMaterialInstanceDynamic>>& Materials, const FDLGroomLook& Look);
	// Iris, pupil, sclera and glow on the head's eye materials (each eye its own colours with heterochromia).
	void ApplyEyeColor();
	// Makeup layers on the face materials (MU_<Layer>Color / Amount / Gloss / Style).
	void ApplyMakeup();
	void ApplyHairStrandColor();

	// Head accessories (DLCreator::GetAccessories()), on the head mesh's DL_<Piece> sockets.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> AccessoryComponents;
	TArray<FName> AccessoryPieces; // piece name of each entry in AccessoryComponents
	uint8 GearAccessories = 0;

	void ApplyAccessories();
	void DestroyAccessories();
	// Moves and sizes each accessory for the current face sliders and hairstyle (DLAccessoryFit.inl).
	void UpdateAccessoryFit();

	bool bPreviewMode = false;
	bool bCreatorBody = false;
	bool bHumanBody = false;

	// ---------- jiggle ----------
	struct FJiggleSpring
	{
		FName Bone;
		FVector LocalAnchor = FVector::ZeroVector;   // anchor point in the bone's space
		FVector Position = FVector::ZeroVector;      // simulated point, world space
		FVector Velocity = FVector::ZeroVector;
		float Stiffness = 200.f;
		float DampingRatio = 0.2f;
		bool bInitialized = false;
		FVector Offset = FVector::ZeroVector;        // result: simulated - anchor, in mesh space (cm, unscaled)
	};
	FJiggleSpring ChestSpring;
	FJiggleSpring ButtSpring;
	FJiggleSpring BulgeSpring;
	FJiggleSpring HairSpring;
	bool bJiggleZeroed = true;
	float JiggleSleepCheck = 0.f;
	bool bJiggleInRange = true;

	// Hair pieces' transform relative to the head bone before sway is added.
	TArray<FTransform> HairBaseTransforms;

	void StepSpring(FJiggleSpring& Spring, float DeltaTime, float StiffnessScale);
	void SetupSpring(FJiggleSpring& Spring, FName Bone, const FVector& MeshSpaceOffset, float Stiffness, float DampingRatio);
};
