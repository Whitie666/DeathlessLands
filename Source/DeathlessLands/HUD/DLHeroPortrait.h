// DeathlessLands - hud_round2 (8 Dec 2026): live face portrait of a hero for the HUD (hero frame, party frames) and
// the profile window. A scene capture owned by the hero pawn renders only that hero (show-only list: the pawn and
// what is attached to it: hair, clothes, weapons) from in front of its head into a small render target a few times
// a second. Lit by the world (day / night shows), no fog, sky, bloom, motion blur or Lumen in the capture.
//   dl.HUD.Portraits      1 = on, 0 = no captures (frames show the plain plum disc)
//   dl.HUD.PortraitHz     captures per second for your own hero (party members use half), default 4
//   dl.HUD.PortraitMode   0 = lit (default), 1 = flat colours (always readable, no lighting)
//   dl.HUD.PortraitExposure  exposure bias for the lit portrait (default 0.5)
//   dl.HUD.PortraitStill  ui_modern (Whitie 8 Dec: "should be just a picture, doesnt have to be 3d animated"):
//                         1 = still picture (default): a few shots right after the hero appears (meshes stream in),
//                         then a new picture only when the hero's look changes (hair, armour, weapons: checked once a
//                         second from the attached meshes, no capture). 0 = live portrait at PortraitHz (old).
// Client only: nothing is made on a dedicated server. One capture per watched hero; Stop() or GC removes it.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Styling/SlateBrush.h"
#include "DLHeroPortrait.generated.h"

class APawn;
class UTextureRenderTarget2D;
class USceneCaptureComponent2D;

UCLASS(Transient)
class DEATHLESSLANDS_API UDLHeroPortrait : public UObject
{
	GENERATED_BODY()

public:
	/** Start (or move to) capturing Pawn. Returns the render target (null on a server or when portraits are off). */
	UTextureRenderTarget2D* Watch(APawn* Pawn, int32 Size, float HzScale = 1.f);
	/** Stop capturing and drop the capture component (the render target is kept for a quick restart). */
	void Stop();
	/** Capture once now (profile window opening). */
	void CaptureNow();
	/** ui_modern: take a new still picture soon (a few shots, so streamed meshes are in). */
	void RequestRecapture();

	UTextureRenderTarget2D* GetTarget() const { return Target; }
	APawn* GetPawn() const { return WatchedPawn.Get(); }

	/** Round brush (gold ring) showing Texture; a plain plum disc when Texture is null. Size in Slate units. */
	static FSlateBrush MakeRoundBrush(UObject* Texture, float Size, float RingWidth = 2.f);

	virtual void BeginDestroy() override;

private:
	void Tick();
	void StillTick();
	uint32 LookSignature() const;
	bool PlaceCamera();
	void EnsureCapture(APawn* Pawn);

	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Target;
	UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> Capture;
	TWeakObjectPtr<APawn> WatchedPawn;
	TWeakObjectPtr<UWorld> TimerWorld;
	FTimerHandle Timer;
	float HzScale = 1.f;
	// ui_modern still mode
	int32 StillShotsLeft = 0;
	float StillClock = 0.f;
	float NextShotAt = 0.f;
	uint32 LastSignature = 0;
	bool bStillMode = false;
};
