// target_aggro (8 Dec 2026): see DLGroundShapes.h.
#include "VFX/DLGroundShapes.h"
#include "CanvasItem.h"
#include "CollisionQueryParams.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "TextureResource.h"
#include "RenderUtils.h"   // GWhiteTexture (RenderCore, public dependency of Engine)

namespace
{
	TAutoConsoleVariable<int32> CVarCanvasGroundShapes(
		TEXT("dl.HUD.CanvasGroundShapes"), 2,
		TEXT("target_aggro: ground rings/cones (aggro ring, telegraphs). 0 = debug lines only (invisible in Shipping), ")
		TEXT("1 = HUD canvas always, 2 = auto: canvas when the build has no debug drawing (Shipping)."),
		ECVF_Default);

	struct FQueuedShape
	{
		TWeakObjectPtr<const UWorld> World;
		FVector Center = FVector::ZeroVector;
		FVector Forward = FVector::ForwardVector;
		float Radius = 0.f;
		float HalfAngle = 180.f;
		FColor Color = FColor::White;
		float Thickness = 2.f;
		int32 Segments = 32;
		double EndTime = 0.0;
		bool bCone = false;
	};

	// Bounded: telegraphs are short; on a server without a HUD nothing is queued at all (see Queue).
	constexpr int32 MaxQueued = 256;
	TArray<FQueuedShape> GQueue;

	// GroundLift so the line is not buried in the ground it lies on.
	const FVector GroundLift(0.f, 0.f, 6.f);

	FVector GroundPoint(const UWorld* World, const FVector& P, bool bFollow, const TArray<const AActor*>& Ignore)
	{
		if (!bFollow || !World)
		{
			return P + GroundLift;
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(DLGroundShape), false);
		for (const AActor* A : Ignore) { if (A) { Params.AddIgnoredActor(A); } }
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, P + FVector(0.f, 0.f, 120.f), P - FVector(0.f, 0.f, 260.f), ECC_Visibility, Params))
		{
			return Hit.ImpactPoint + GroundLift;
		}
		return P + GroundLift;
	}

	// Screen point of a world point; false when it is behind the camera.
	bool ToScreen(UCanvas* Canvas, const FVector& World, FVector2D& Out)
	{
		const FVector S = Canvas->Project(World);
		if (S.Z <= 0.f)
		{
			return false;
		}
		Out = FVector2D(S.X, S.Y);
		return true;
	}

	void Line(UCanvas* Canvas, const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Thickness)
	{
		FCanvasLineItem Item(A, B);
		Item.SetColor(Color);
		Item.LineThickness = Thickness;
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	void Tri(UCanvas* Canvas, const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& Color)
	{
		FCanvasTriangleItem Item(A, B, C, GWhiteTexture);
		Item.SetColor(Color);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	/** Edge = closed polyline Points (world); fill = fan from Center. bClosed false for cones (edges to the centre added). */
	void DrawShape(UCanvas* Canvas, const FVector& Center, const TArray<FVector>& Points, bool bCone, const DLGroundShapes::FStyle& Style)
	{
		const int32 N = Points.Num();
		if (N < 2)
		{
			return;
		}
		TArray<FVector2D> Screen;
		TArray<bool> Valid;
		Screen.SetNumUninitialized(N);
		Valid.SetNumUninitialized(N);
		int32 NumValid = 0;
		for (int32 i = 0; i < N; ++i)
		{
			Valid[i] = ToScreen(Canvas, Points[i], Screen[i]);
			NumValid += Valid[i] ? 1 : 0;
		}
		if (NumValid == 0)
		{
			return;
		}
		FVector2D C2;
		const bool bCenter = ToScreen(Canvas, Center, C2);
		// Fill: a fan from the centre (skipped for any triangle with a corner behind the camera).
		if (Style.Fill.A > 0.f && bCenter)
		{
			const int32 Last = bCone ? N - 1 : N;
			for (int32 i = 0; i < Last; ++i)
			{
				const int32 j = (i + 1) % N;
				if (Valid[i] && Valid[j])
				{
					Tri(Canvas, C2, Screen[i], Screen[j], Style.Fill);
				}
			}
		}
		// Edge: a soft dark under-line for contrast on bright ground, then the colour.
		const FLinearColor Shadow(0.f, 0.f, 0.f, Style.Edge.A * 0.35f);
		auto Seg = [&](const FVector2D& A, const FVector2D& B)
		{
			Line(Canvas, A + FVector2D(0.f, 1.f), B + FVector2D(0.f, 1.f), Shadow, Style.Thickness + 1.f);
			Line(Canvas, A, B, Style.Edge, Style.Thickness);
		};
		const int32 Last = bCone ? N - 1 : N;
		for (int32 i = 0; i < Last; ++i)
		{
			const int32 j = (i + 1) % N;
			if (Valid[i] && Valid[j])
			{
				Seg(Screen[i], Screen[j]);
			}
		}
		if (bCone && bCenter)
		{
			if (Valid[0])     { Seg(C2, Screen[0]); }
			if (Valid[N - 1]) { Seg(Screen[N - 1], C2); }
		}
	}
}

namespace DLGroundShapes
{
	bool UseCanvas()
	{
		const int32 Mode = CVarCanvasGroundShapes.GetValueOnGameThread();
		if (Mode == 0) { return false; }
		if (Mode == 1) { return true; }
#if ENABLE_DRAW_DEBUG
		return false;
#else
		return true;
#endif
	}

	void DrawRing(UCanvas* Canvas, const UWorld* World, const FVector& Center, float Radius, const FStyle& Style, const TArray<const AActor*>& Ignore)
	{
		if (!Canvas || Radius <= 1.f)
		{
			return;
		}
		const int32 Segs = FMath::Clamp(Style.Segments, 8, 128);
		TArray<FVector> Points;
		Points.Reserve(Segs);
		for (int32 i = 0; i < Segs; ++i)
		{
			const float A = 2.f * PI * i / Segs;
			Points.Add(GroundPoint(World, Center + FVector(FMath::Cos(A) * Radius, FMath::Sin(A) * Radius, 0.f), Style.bFollowGround, Ignore));
		}
		DrawShape(Canvas, Center + GroundLift, Points, false, Style);
	}

	void DrawCone(UCanvas* Canvas, const UWorld* World, const FVector& Center, const FVector& Forward, float Radius, float HalfAngleDeg, const FStyle& Style, const TArray<const AActor*>& Ignore)
	{
		if (!Canvas || Radius <= 1.f)
		{
			return;
		}
		if (HalfAngleDeg >= 179.f)
		{
			DrawRing(Canvas, World, Center, Radius, Style, Ignore);
			return;
		}
		const FVector Dir = Forward.GetSafeNormal2D().IsNearlyZero() ? FVector::ForwardVector : Forward.GetSafeNormal2D();
		const int32 Segs = FMath::Clamp(FMath::CeilToInt(Style.Segments * HalfAngleDeg / 180.f), 6, 96);
		TArray<FVector> Points;
		Points.Reserve(Segs + 1);
		for (int32 i = 0; i <= Segs; ++i)
		{
			const float Angle = -HalfAngleDeg + (2.f * HalfAngleDeg) * i / Segs;
			Points.Add(GroundPoint(World, Center + Dir.RotateAngleAxis(Angle, FVector::UpVector) * Radius, Style.bFollowGround, Ignore));
		}
		DrawShape(Canvas, Center + GroundLift, Points, true, Style);
	}

	static void Queue(const UWorld* World, FQueuedShape&& Shape, float Duration)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer || !IsInGameThread())
		{
			return;
		}
		const double Now = World->GetTimeSeconds();
		GQueue.RemoveAllSwap([Now](const FQueuedShape& S) { return !S.World.IsValid() || S.EndTime < Now; }, EAllowShrinking::No);
		if (GQueue.Num() >= MaxQueued)
		{
			GQueue.RemoveAt(0);
		}
		Shape.World = World;
		Shape.EndTime = Now + FMath::Max(Duration, 0.f);   // <= 0: drawn on the next frame, then gone
		GQueue.Add(MoveTemp(Shape));
	}

	void QueueRing(const UWorld* World, const FVector& Center, float Radius, const FColor& Color, float Duration, float Thickness, int32 Segments)
	{
		FQueuedShape S;
		S.Center = Center; S.Radius = Radius; S.Color = Color; S.Thickness = Thickness; S.Segments = Segments;
		Queue(World, MoveTemp(S), Duration);
	}

	void QueueCone(const UWorld* World, const FVector& Center, const FVector& Forward, float Radius, float HalfAngleDeg, const FColor& Color, float Duration, float Thickness)
	{
		FQueuedShape S;
		S.Center = Center; S.Forward = Forward; S.Radius = Radius; S.HalfAngle = HalfAngleDeg; S.Color = Color; S.Thickness = Thickness;
		S.Segments = 48; S.bCone = true;
		Queue(World, MoveTemp(S), Duration);
	}

	void DrawQueued(UCanvas* Canvas, const UWorld* World, float UIScale)
	{
		if (!Canvas || !World || GQueue.Num() == 0)
		{
			return;
		}
		const double Now = World->GetTimeSeconds();
		for (const FQueuedShape& S : GQueue)
		{
			if (S.World.Get() != World)
			{
				continue;
			}
			FStyle Style;
			const FLinearColor C = FLinearColor(S.Color);   // FColor is sRGB: converted to linear for the canvas
			Style.Edge = C.CopyWithNewOpacity(0.9f);
			Style.Fill = C.CopyWithNewOpacity(0.08f);
			Style.Thickness = FMath::Clamp(S.Thickness, 1.f, 6.f) * FMath::Clamp(UIScale, 0.75f, 2.f) * 0.8f;
			Style.Segments = S.Segments;
			if (S.bCone)
			{
				DrawCone(Canvas, World, S.Center, S.Forward, S.Radius, S.HalfAngle, Style);
			}
			else
			{
				DrawRing(Canvas, World, S.Center, S.Radius, Style);
			}
		}
		// Age: one-frame shapes (EndTime <= Now) were drawn once and go now.
		GQueue.RemoveAllSwap([Now, World](const FQueuedShape& S) { return !S.World.IsValid() || (S.World.Get() == World && S.EndTime <= Now); }, EAllowShrinking::No);
	}
}
