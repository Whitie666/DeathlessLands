// DeathlessLands - fix pack ui_modern (8 Dec 2026): live 3D hero in the inventory (replaces the "HERO" placeholder).
//
// UDLHeroPreviewWidget is a plain UMG widget (no WBP needed) that shows a full-body render of the owning player's
// hero, lit by the world, from the front. Drag with the left mouse button to turn the camera around the hero; the
// mouse wheel zooms a little. The render comes from a scene capture owned by the hero pawn (show-only list: the pawn
// and what is attached to it: hair, clothes, armour, weapons), so nothing else of the world is drawn.
// Whitie 8 Dec: "should be just a picture doesnt have to be 3d animated": it is a still picture, taken when the
// inventory opens, while you drag to turn it, and again when the hero's look changes (new armour, hair, weapon;
// checked once a second without rendering). Nothing is captured while the inventory is closed; the capture
// component is removed when the widget goes away. Client only.
//   dl.UI.HeroPreview 1        0 = keep the old "HERO" placeholder
//   dl.UI.HeroPreviewRes 512   render target height in pixels (width is half)
//   dl.UI.HeroPreviewExposure 0.3  exposure bias of the capture
#pragma once

#include "CoreMinimal.h"
#include "Components/Widget.h"
#include "UObject/Object.h"
#include "DLHeroPreview.generated.h"

class APawn;
class UTextureRenderTarget2D;
class USceneCaptureComponent2D;
class SDLHeroPreview;

/** Scene capture of one hero, full body. Owned by UDLHeroPreviewWidget. */
UCLASS(Transient)
class DEATHLESSLANDS_API UDLHeroPreviewCapture : public UObject
{
	GENERATED_BODY()

public:
	/** Makes sure the render target and the capture on Pawn exist; returns the target (null when off / server). */
	UTextureRenderTarget2D* Ensure(APawn* Pawn);
	/** Captures now (called by the widget's tick while on screen, throttled to the Hz CVar). */
	void Capture(float YawOffset, float Zoom);
	void Stop();
	UTextureRenderTarget2D* GetTarget() const { return Target; }

	virtual void BeginDestroy() override;

private:
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Target;
	UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> CaptureComp;
	TWeakObjectPtr<APawn> Pawn;
};

UCLASS()
class DEATHLESSLANDS_API UDLHeroPreviewWidget : public UWidget
{
	GENERATED_BODY()

public:
	/** Desired size in Slate units (the inventory placeholder's SizeBox decides the real size). */
	UPROPERTY(EditAnywhere, Category = "Hero Preview") FVector2D PreviewSize = FVector2D(150.f, 420.f);

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

	/** Called by the Slate widget every frame it is painted. */
	void TickPreview(float DeltaTime);
	void AddYaw(float Delta);
	void AddZoom(float Delta);
	const FSlateBrush* GetBrush() const { return &Brush; }

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
#if WITH_EDITOR
	virtual const FText GetPaletteCategory() override;
#endif

private:
	UPROPERTY(Transient) TObjectPtr<UDLHeroPreviewCapture> Capture;
	TSharedPtr<SDLHeroPreview> MyPreview;
	FSlateBrush Brush;
	float YawOffset = 0.f;
	float Zoom = 0.f;
	float ShotCooldown = 0.f;
	float LookCheckLeft = 0.f;
	float ExtraShotIn = 0.f;
	double LastTickTime = 0.0;
	uint32 LastSignature = 0;
	bool bNeedShot = true;
};
