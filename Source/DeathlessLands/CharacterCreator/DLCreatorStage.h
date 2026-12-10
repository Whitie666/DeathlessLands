// The small lit room the character creator shows the hero in. Spawned at run time in the menu world
// (no map of its own): a closed dark box with three lights, a preview body and the creator camera.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CharacterCreator/DLAppearanceTypes.h"
#include "DLCreatorStage.generated.h"

class UCameraComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class USpotLightComponent;
class UPointLightComponent;
class UDLAppearanceComponent;
class UDLGearVisualComponent;

enum class EDLCreatorView : uint8
{
	Body,
	Face,
	Torso,
	Legs
};

// What changed, so dragging a slider does not rebuild hair and materials.
enum class EDLCreatorChange : uint8
{
	All,
	Sliders,
	Colors,
	Hair
};

UCLASS(NotPlaceable)
class DEATHLESSLANDS_API ADLCreatorStage : public AActor
{
	GENERATED_BODY()

public:
	ADLCreatorStage();

	// Where the stage is built in the menu world: high above the backdrop, out of sight.
	static FVector GetSpawnLocation() { return FVector(0.f, 0.f, 60000.f); }

	void ShowAppearance(const FDLAppearance& Appearance, EDLCreatorChange Change);
	void SetView(EDLCreatorView NewView);
	EDLCreatorView GetView() const { return View; }
	void AddYaw(float Degrees) { TargetYaw += Degrees; }
	void SetYaw(float Degrees) { TargetYaw = Degrees; }
	void AddZoom(float Steps);
	// Small hop so the jiggle can be judged while editing.
	void Bounce();
	// Where the key light stands, -1..1 on both axes: X turns it around the hero (yaw +-60 degrees), Y raises or lowers
	// it (pitch +-35 degrees). 0, 0 = where the preset puts it. Only the look of the room: never saved.
	void SetLightOffset(FVector2D Offset);
	FVector2D GetLightOffset() const { return LightOffset; }
	// 0 Studio (the room as built), 1 Warm dusk (warm key, soft rim), 2 Cool moon (blue key, strong rim).
	void SetLightPreset(int32 Preset);
	int32 GetLightPreset() const { return LightPreset; }
	static constexpr int32 NumLightPresets = 3;

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	UStaticMeshComponent* MakeBlock(const TCHAR* Name, const FVector& Location, const FVector& Scale);
	// Puts the three lights where LightOffset and LightPreset want them.
	void ApplyLights();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	// Turned by mouse drag; the body hangs off it.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Turntable;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UDLAppearanceComponent> Appearance;

	// base_clothes (8 Dec): real undergarment meshes on the preview body (same Underwear piece heroes wear in game).
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UDLGearVisualComponent> Gear;

	// creator_mesh_hair (Whitie 8 Dec): "a simple landscape background drop - something mystical". A painted panorama
	// (T_DL_CreatorBackdrop, unlit M_DL_CreatorBackdrop, made by DLCreatorBuild -MeshHair) on a screen behind the hero;
	// hidden while the material is not in the project yet.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Backdrop;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpotLightComponent> KeyLight;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USpotLightComponent> RimLight;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> FillLight;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Blocks;

	EDLCreatorView View = EDLCreatorView::Body;
	float TargetYaw = 0.f;
	float CurrentYaw = 0.f;
	float Zoom = 1.f;
	float CurrentDistance = 330.f;
	float CurrentHeight = 95.f;
	float BounceTime = -1.f;
	float HeightScale = 1.f;
	FVector2D LightOffset = FVector2D::ZeroVector;
	int32 LightPreset = 0;
};
