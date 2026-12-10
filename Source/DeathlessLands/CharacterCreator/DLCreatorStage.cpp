#include "CharacterCreator/DLCreatorStage.h"
#include "CharacterCreator/DLAppearanceComponent.h"
#include "Gear/DLGearVisualComponent.h"
#include "Materials/MaterialInterface.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/DLTypes.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	struct FViewPreset
	{
		float Height;    // look-at height above the floor (cm, for a body of normal height)
		float Distance;  // camera distance (cm)
	};

	FViewPreset GetPreset(EDLCreatorView View)
	{
		switch (View)
		{
		case EDLCreatorView::Face:  return { 166.f, 135.f };
		case EDLCreatorView::Torso: return { 128.f, 240.f };
		case EDLCreatorView::Legs:  return { 55.f, 290.f };
		default:                    return { 96.f, 540.f };
		}
	}

	// Colour and strength of the three lights for one lighting preset (SetLightPreset). Entry 0 is the room as built.
	struct FLightRig
	{
		FLinearColor KeyColor;
		float KeyIntensity;   // candelas
		FLinearColor RimColor;
		float RimIntensity;
		FLinearColor FillColor;
		float FillIntensity;
	};

	const FLightRig& GetLightRig(int32 Preset)
	{
		static const FLightRig Rigs[ADLCreatorStage::NumLightPresets] =
		{
			// Studio: near-neutral daylight key from the front left, a soft neutral rim, a fill strong enough to stand in for
			// the sky light the game has. creator_hair_color (Whitie 8 Dec: hair colour in the creator did not match the game):
			// the old warm key + a blue rim 1.8x brighter than the key shone through the strands (hair transmits back light
			// strongly) and tinted every hair colour cool and light; the world has no such rim.
			{ FLinearColor(1.f, 0.96f, 0.91f), 105.f, FLinearColor(0.93f, 0.96f, 1.f), 70.f, FLinearColor(0.92f, 0.90f, 0.88f), 26.f },
			// Warm dusk: low orange key, a soft rosy rim.
			{ FLinearColor(1.f, 0.60f, 0.32f), 80.f, FLinearColor(0.95f, 0.55f, 0.45f), 55.f, FLinearColor(0.85f, 0.50f, 0.32f), 10.f },
			// Cool moon: pale blue key, a strong cold rim.
			{ FLinearColor(0.58f, 0.70f, 1.f), 60.f, FLinearColor(0.62f, 0.78f, 1.f), 290.f, FLinearColor(0.42f, 0.50f, 0.75f), 8.f },
		};
		return Rigs[FMath::Clamp(Preset, 0, ADLCreatorStage::NumLightPresets - 1)];
	}

	// The key and rim lights as built, and the point (about chest height) the key turns around and aims at once the pad moves it.
	const FVector KeyLightLocation(300.f, -220.f, 260.f);
	const FVector RimLightLocation(-280.f, 190.f, 250.f);
	const FVector LightPivot(0.f, 0.f, 100.f);

	// Spot lights shine along their own +X: turn one at Location so it points at the hero.
	FRotator AimAtPivot(const FVector& Location)
	{
		return (LightPivot - Location).Rotation();
	}
}

ADLCreatorStage::ADLCreatorStage()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	Turntable = CreateDefaultSubobject<USceneComponent>(TEXT("Turntable"));
	Turntable->SetupAttachment(Root);

	// The mannequin faces +Y in its own space; turned so it faces the camera on +X.
	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Turntable);
	Body->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Body->bCastDynamicShadow = true;

	Appearance = CreateDefaultSubobject<UDLAppearanceComponent>(TEXT("Appearance"));
	Appearance->SetIsReplicated(false);
	Appearance->SetPreviewMode(true);
	Gear = CreateDefaultSubobject<UDLGearVisualComponent>(TEXT("Gear")); Gear->SetIsReplicated(false); Gear->SetPreviewMode(true);

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Root);
	Camera->SetFieldOfView(40.f);
	// Fixed exposure: the room looks the same in SDR and HDR and does not pump when the lights are the only bright thing.
	Camera->PostProcessSettings.bOverride_AutoExposureMethod = true;
	Camera->PostProcessSettings.AutoExposureMethod = AEM_Manual;
	Camera->PostProcessSettings.bOverride_AutoExposureBias = true;
	Camera->PostProcessSettings.AutoExposureBias = 0.f;
	Camera->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Camera->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
	Camera->PostProcessSettings.bOverride_MotionBlurAmount = true;
	Camera->PostProcessSettings.MotionBlurAmount = 0.f;
	Camera->PostProcessSettings.bOverride_VignetteIntensity = true;
	Camera->PostProcessSettings.VignetteIntensity = 0.7f;
	Camera->PostProcessBlendWeight = 1.f;

	// Warm key from the front left, cold rim from behind, faint fill.
	KeyLight = CreateDefaultSubobject<USpotLightComponent>(TEXT("KeyLight"));
	KeyLight->SetupAttachment(Root);
	// Placed as before the light pad (zero rotation): Studio at offset 0,0 must look exactly as it did.
	KeyLight->SetRelativeLocation(KeyLightLocation);
	KeyLight->SetIntensityUnits(ELightUnits::Candelas);
	KeyLight->SetIntensity(GetLightRig(0).KeyIntensity);
	KeyLight->SetLightColor(GetLightRig(0).KeyColor);
	KeyLight->SetOuterConeAngle(32.f);
	KeyLight->SetInnerConeAngle(18.f);
	KeyLight->SetAttenuationRadius(1200.f);
	KeyLight->SetSourceRadius(22.f);
	KeyLight->SetCastShadows(true);

	RimLight = CreateDefaultSubobject<USpotLightComponent>(TEXT("RimLight"));
	RimLight->SetupAttachment(Root);
	RimLight->SetRelativeLocation(RimLightLocation);
	RimLight->SetIntensityUnits(ELightUnits::Candelas);
	RimLight->SetIntensity(GetLightRig(0).RimIntensity);
	RimLight->SetLightColor(GetLightRig(0).RimColor);
	RimLight->SetOuterConeAngle(30.f);
	RimLight->SetInnerConeAngle(16.f);
	RimLight->SetAttenuationRadius(1200.f);
	RimLight->SetSourceRadius(14.f);
	RimLight->SetCastShadows(true);

	FillLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FillLight"));
	FillLight->SetupAttachment(Root);
	FillLight->SetRelativeLocation(FVector(260.f, 260.f, 110.f));
	FillLight->SetIntensityUnits(ELightUnits::Candelas);
	FillLight->SetIntensity(GetLightRig(0).FillIntensity);
	FillLight->SetLightColor(GetLightRig(0).FillColor);
	FillLight->SetAttenuationRadius(900.f);
	FillLight->SetSourceRadius(40.f);
	FillLight->SetCastShadows(false);

	// Closed box (inner size 14 x 14 x 7 m) so the menu world's sun and sky stay outside.
	MakeBlock(TEXT("Floor"),   FVector(0.f, 0.f, -50.f),     FVector(16.f, 16.f, 1.f));
	MakeBlock(TEXT("Ceiling"), FVector(0.f, 0.f, 750.f),     FVector(16.f, 16.f, 1.f));
	MakeBlock(TEXT("WallN"),   FVector(-750.f, 0.f, 350.f),  FVector(1.f, 16.f, 8.f));
	MakeBlock(TEXT("WallS"),   FVector(750.f, 0.f, 350.f),   FVector(1.f, 16.f, 8.f));
	MakeBlock(TEXT("WallE"),   FVector(0.f, 750.f, 350.f),   FVector(16.f, 1.f, 8.f));
	MakeBlock(TEXT("WallW"),   FVector(0.f, -750.f, 350.f),  FVector(16.f, 1.f, 8.f));
	// creator_mesh_hair: the backdrop screen in front of the far wall (the camera looks down -X from +X). The engine plane
	// is pitched up: its local +X is up on screen and local -Y is screen right (M_DL_CreatorBackdrop maps its UVs so).
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
		Backdrop = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Backdrop"));
		Backdrop->SetupAttachment(Root);
		if (Plane.Succeeded())
		{
			Backdrop->SetStaticMesh(Plane.Object);
		}
		Backdrop->SetRelativeLocationAndRotation(FVector(-690.f, 0.f, 300.f), FRotator(90.f, 0.f, 0.f));
		Backdrop->SetRelativeScale3D(FVector(7.2f, 14.4f, 1.f));
		Backdrop->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Backdrop->SetCanEverAffectNavigation(false);
		Backdrop->SetCastShadow(false);
		Backdrop->bReceivesDecals = false;
		Backdrop->SetHiddenInGame(true);   // shown in BeginPlay when the material exists
	}
	// Low round plinth under the hero.
	if (UStaticMeshComponent* Plinth = MakeBlock(TEXT("Plinth"), FVector(0.f, 0.f, -4.f), FVector(1.7f, 1.7f, 0.08f)))
	{
		static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		if (Cylinder.Succeeded())
		{
			Plinth->SetStaticMesh(Cylinder.Object);
		}
	}
}

UStaticMeshComponent* ADLCreatorStage::MakeBlock(const TCHAR* Name, const FVector& Location, const FVector& Scale)
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMeshComponent* Block = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Block->SetupAttachment(Root);
	if (Cube.Succeeded())
	{
		Block->SetStaticMesh(Cube.Object);
	}
	Block->SetRelativeLocation(Location);
	Block->SetRelativeScale3D(Scale);
	Block->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Block->SetCanEverAffectNavigation(false);
	Blocks.Add(Block);
	return Block;
}

void ADLCreatorStage::BeginPlay()
{
	Super::BeginPlay();
	if (Gear) { Gear->SetBodyMesh(Body); FDLGearPieceDesc Under; Under.Slot = EDLGearSlot::Underwear; Under.ArmorClass = EDLArmorClass::Cloth; Gear->SetPieces({ Under }); }
	Appearance->SetTargetMesh(Body);
	// creator_mesh_hair: the mystical backdrop, when DLCreatorBuild -MeshHair has made it.
	if (Backdrop)
	{
		if (UMaterialInterface* M = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr,
			TEXT("/Game/CharacterCreator/Stage/M_DL_CreatorBackdrop.M_DL_CreatorBackdrop"), nullptr, LOAD_NoWarn | LOAD_Quiet)))
		{
			Backdrop->SetMaterial(0, M);
			Backdrop->SetHiddenInGame(false);
		}
	}
	for (int32 i = 0; i < Blocks.Num(); ++i)
	{
		// Near-black stone; the plinth (last block) a little lighter so the feet read.
		const bool bPlinth = i == Blocks.Num() - 1;
		DLUtil::TintMesh(Blocks[i], bPlinth ? FLinearColor(0.035f, 0.03f, 0.028f) : FLinearColor(0.012f, 0.011f, 0.012f));
	}
	SetView(EDLCreatorView::Body);
	const FViewPreset Preset = GetPreset(View);
	CurrentDistance = Preset.Distance;
	CurrentHeight = Preset.Height;
}

void ADLCreatorStage::ShowAppearance(const FDLAppearance& InAppearance, EDLCreatorChange Change)
{
	HeightScale = 1.f + 0.10f * InAppearance.GetSlider(EDLBodySlider::Height);
	if (Change == EDLCreatorChange::All || Appearance->GetAppearance().bFemale != InAppearance.bFemale)
	{
		Appearance->SetAppearance(InAppearance);
		return;
	}
	// Same body: write the new values and refresh only what changed.
	Appearance->SetAppearanceQuiet(InAppearance);
	switch (Change)
	{
	case EDLCreatorChange::Sliders: Appearance->ApplySlidersOnly(); Appearance->ApplyHairOnly(); break; // head size moves the hair
	case EDLCreatorChange::Colors:  Appearance->ApplyColorsOnly(); break;
	case EDLCreatorChange::Hair:    Appearance->ApplyHairOnly(); break;
	default: break;
	}
}

void ADLCreatorStage::SetView(EDLCreatorView NewView)
{
	View = NewView;
	Zoom = 1.f;
}

void ADLCreatorStage::AddZoom(float Steps)
{
	Zoom = FMath::Clamp(Zoom * FMath::Pow(0.9f, Steps), 0.45f, 1.6f);
}

void ADLCreatorStage::Bounce()
{
	BounceTime = 0.f;
}

void ADLCreatorStage::SetLightOffset(FVector2D Offset)
{
	LightOffset = FVector2D(FMath::Clamp(Offset.X, -1.0, 1.0), FMath::Clamp(Offset.Y, -1.0, 1.0));
	ApplyLights();
}

void ADLCreatorStage::SetLightPreset(int32 Preset)
{
	LightPreset = FMath::Clamp(Preset, 0, NumLightPresets - 1);
	ApplyLights();
}

void ADLCreatorStage::ApplyLights()
{
	const FLightRig& Rig = GetLightRig(LightPreset);
	if (KeyLight)
	{
		if (LightOffset.IsNearlyZero())
		{
			// Back to the original placement and rotation, so Studio at 0,0 matches the room as it always was.
			KeyLight->SetRelativeLocationAndRotation(KeyLightLocation, FRotator::ZeroRotator);
		}
		else
		{
			// Swing the key light around the hero: same distance, yaw +-60, height angle +-35 (kept above the floor
			// and short of straight overhead).
			const FVector Arm = KeyLightLocation - LightPivot;
			const double Radius = Arm.Size();
			const double BaseYaw = FMath::RadiansToDegrees(FMath::Atan2(Arm.Y, Arm.X));
			const double BasePitch = FMath::RadiansToDegrees(FMath::Asin(Arm.Z / Radius));
			const double Yaw = BaseYaw + LightOffset.X * 60.0;
			const double Pitch = FMath::Clamp(BasePitch + LightOffset.Y * 35.0, -5.0, 80.0);
			const FVector NewArm = FRotator(Pitch, Yaw, 0.0).Vector() * Radius;
			const FVector Location = LightPivot + NewArm;
			// Once moved by the pad it is aimed at the hero, wherever the pad puts it.
			KeyLight->SetRelativeLocationAndRotation(Location, AimAtPivot(Location));
		}
		KeyLight->SetLightColor(Rig.KeyColor);
		KeyLight->SetIntensity(Rig.KeyIntensity);
	}
	if (RimLight)
	{
		RimLight->SetLightColor(Rig.RimColor);
		RimLight->SetIntensity(Rig.RimIntensity);
	}
	if (FillLight)
	{
		FillLight->SetLightColor(Rig.FillColor);
		FillLight->SetIntensity(Rig.FillIntensity);
	}
}

void ADLCreatorStage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	CurrentYaw = FMath::FInterpTo(CurrentYaw, TargetYaw, DeltaSeconds, 10.f);

	// Hop: one quick up-and-down of the whole body.
	float Hop = 0.f;
	if (BounceTime >= 0.f)
	{
		BounceTime += DeltaSeconds;
		const float T = BounceTime / 0.42f;
		if (T >= 1.f)
		{
			BounceTime = -1.f;
		}
		else
		{
			Hop = 26.f * 4.f * T * (1.f - T);
		}
	}
	Turntable->SetRelativeLocationAndRotation(FVector(0.f, 0.f, Hop), FRotator(0.f, CurrentYaw, 0.f));

	const FViewPreset Preset = GetPreset(View);
	CurrentDistance = FMath::FInterpTo(CurrentDistance, Preset.Distance * Zoom, DeltaSeconds, 6.f);
	CurrentHeight = FMath::FInterpTo(CurrentHeight, Preset.Height * HeightScale, DeltaSeconds, 6.f);
	Camera->SetRelativeLocationAndRotation(FVector(CurrentDistance, 0.f, CurrentHeight), FRotator(0.f, 180.f, 0.f));
}
