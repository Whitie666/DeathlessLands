// DeathlessLands - mounts_pets pack (6 Dec 2026): 3D mount portraits made in game, so mounts need no icon textures.
// A small capture stage far below the map (mesh + scene capture + 3 lights) renders:
//   - a cached square portrait per mount type + colour (inventory / stable slots, pet frame), and
//   - one live, turntable preview for the stable window (drag to turn).
// Clients only (nothing on a dedicated server). Render targets are capped (MaxCachedPortraits) and freed with the world.
// DL.Stable.BakeIcons writes PNGs of every enabled mount to Saved/DLStable/Icons for import as T_Icon_Mount_<Id>.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLMountPortraitSubsystem.generated.h"

class UTextureRenderTarget2D;
class USkeletalMeshComponent;
class USceneCaptureComponent2D;
class UPointLightComponent;
class AActor;

UCLASS()
class DEATHLESSLANDS_API UDLMountPortraitSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static UDLMountPortraitSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override { return !IsTemplate() && (PendingCaptures.Num() > 0 || bPreviewActive); }

	/** Square portrait of this mount look. Returns at once; the picture fills in within a couple of frames. Null on a server. */
	UTextureRenderTarget2D* GetPortrait(FName MountId, int32 LookSeed);

	/** Live preview: shows this mount on the stage and renders every frame until StopPreview. */
	UTextureRenderTarget2D* StartPreview(FName MountId, int32 LookSeed);
	void SetPreviewYaw(float Yaw) { PreviewYaw = Yaw; }
	float GetPreviewYaw() const { return PreviewYaw; }
	/** Preview gait: 0 idle, else a speed in cm/s (the window's "walk" toggle). */
	void SetPreviewSpeed(float Speed);
	void StopPreview();

	/** Writes PNGs of every enabled DT_Mounts row (look 0) to Saved/DLStable/Icons. Returns how many were queued. */
	int32 BakeIcons(bool bIncludeDisabled);

private:
	struct FPending
	{
		FName MountId;
		int32 LookSeed = 0;
		TWeakObjectPtr<UTextureRenderTarget2D> Target;
		int32 FramesLeft = 2;   // let the pose evaluate before capturing
		FString ExportPath;     // non-empty: also save a PNG
	};

	bool EnsureStage();
	void ShowOnStage(FName MountId, int32 LookSeed, float Yaw);
	void Frame(float Yaw);
	void Capture(UTextureRenderTarget2D* Target);
	UTextureRenderTarget2D* MakeTarget(int32 Size) const;
	static uint64 Key(FName MountId, int32 LookSeed);
	static int32 LookVariant(FName MountId, int32 LookSeed);

	UPROPERTY(Transient) TObjectPtr<AActor> Stage;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> StageMesh;
	UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> StageCamera;
	UPROPERTY(Transient) TArray<TObjectPtr<UPointLightComponent>> StageLights;
	UPROPERTY(Transient) TMap<uint64, TObjectPtr<UTextureRenderTarget2D>> Cache;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> PreviewTarget;
	TArray<float> StageLightBase;
	TArray<uint64> CacheOrder;   // oldest first
	TArray<FPending> PendingCaptures;

	FName ShownMountId;
	int32 ShownLook = INDEX_NONE;
	FName PreviewMountId;
	int32 PreviewLook = 0;
	float PreviewYaw = 200.f;
	bool bPreviewActive = false;
	int32 BakeWritten = 0;
	int32 BakeFailed = 0;
};
