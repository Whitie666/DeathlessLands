// target_aggro (8 Dec 2026): ground rings and cones drawn by the HUD canvas.
//
// Why: DLSpellFX drew every ground ring/cone (aggro ring of the tab target, spell and enemy telegraphs) with
// DrawDebugLine. The packaged game is a Shipping build, where ENABLE_DRAW_DEBUG is 0 and DrawDebugLine does nothing,
// so none of them ever showed for players. These helpers project the shape onto the screen and draw it with canvas
// lines and triangles instead: works in every build, needs no asset, costs a few dozen projected points per shape.
//
// Two ways in:
//  - DrawRing / DrawCone: draw now (call from ADLHUD::DrawHUD with its canvas).
//  - QueueRing / QueueCone: for code without a canvas (DLSpellFX). ADLHUD::DrawHUD draws the queue every frame
//    (DrawQueued); a shape lives for its duration (<= 0 = one frame, like a non-persistent debug line).
// CVar dl.HUD.CanvasGroundShapes: 0 = old debug lines only, 1 = canvas always, 2 = auto (canvas when the build has no
// debug drawing, i.e. Shipping; default).
#pragma once

#include "CoreMinimal.h"

class UCanvas;
class UWorld;
class AActor;

namespace DLGroundShapes
{
	struct FStyle
	{
		FLinearColor Edge = FLinearColor(1.f, 0.8f, 0.2f, 0.9f);
		FLinearColor Fill = FLinearColor(1.f, 0.8f, 0.2f, 0.10f);   // alpha 0 = no fill
		float Thickness = 2.f;                                        // screen pixels
		int32 Segments = 48;
		/** Trace down at every edge point so the shape lies on slopes and steps (HUD aggro ring only: costs traces). */
		bool bFollowGround = false;
	};

	/** true = DLSpellFX should queue its ground shapes for the canvas instead of debug lines. */
	DEATHLESSLANDS_API bool UseCanvas();

	DEATHLESSLANDS_API void DrawRing(UCanvas* Canvas, const UWorld* World, const FVector& Center, float Radius, const FStyle& Style, const TArray<const AActor*>& Ignore = TArray<const AActor*>());
	DEATHLESSLANDS_API void DrawCone(UCanvas* Canvas, const UWorld* World, const FVector& Center, const FVector& Forward, float Radius, float HalfAngleDeg, const FStyle& Style, const TArray<const AActor*>& Ignore = TArray<const AActor*>());

	DEATHLESSLANDS_API void QueueRing(const UWorld* World, const FVector& Center, float Radius, const FColor& Color, float Duration, float Thickness, int32 Segments);
	DEATHLESSLANDS_API void QueueCone(const UWorld* World, const FVector& Center, const FVector& Forward, float Radius, float HalfAngleDeg, const FColor& Color, float Duration, float Thickness);
	/** Draws and ages the queued shapes of this world. Call once per frame from the local HUD. */
	DEATHLESSLANDS_API void DrawQueued(UCanvas* Canvas, const UWorld* World, float UIScale);
}
