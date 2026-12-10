// DeathlessLands - see header. quest_markers_autostart (7 Dec 2026).
#include "Quests/DLQuestMarkerDraw.h"
#include "Quests/DLQuestUILibrary.h"

#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "RenderUtils.h"

namespace DLQuestMarkerDraw
{
	namespace
	{
		const FLinearColor InkDark(0.035f, 0.025f, 0.015f, 1.f);
		const FLinearColor Silver(0.82f, 0.84f, 0.90f, 1.f);
		const FLinearColor ProgressGrey(0.50f, 0.50f, 0.54f, 1.f);
		const FLinearColor WorldEventOrange = FLinearColor::FromSRGBColor(FColor(0xFF, 0x8A, 0x3D));

		FLinearColor WithAlpha(FLinearColor C, float A) { C.A = FMath::Clamp(A, 0.f, 1.f); return C; }

		void AddTri(TArray<FCanvasUVTri>& Tris, const FVector2D& A, const FVector2D& B, const FVector2D& C,
			const FLinearColor& CA, const FLinearColor& CB, const FLinearColor& CC)
		{
			FCanvasUVTri& T = Tris.AddDefaulted_GetRef();
			T.V0_Pos = A; T.V1_Pos = B; T.V2_Pos = C;
			T.V0_UV = T.V1_UV = T.V2_UV = FVector2D(0.5f, 0.5f);
			T.V0_Color = CA; T.V1_Color = CB; T.V2_Color = CC;
		}

		void DrawTris(UCanvas* Canvas, const TArray<FCanvasUVTri>& Tris)
		{
			if (!Canvas || Tris.Num() == 0) return;
			FCanvasTriangleItem Item(Tris, GWhiteTexture);
			Item.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Item);
		}

		/** Thick line as a quad (canvas lines do not blend reliably with alpha). */
		void AddSegment(TArray<FCanvasUVTri>& Tris, const FVector2D& A, const FVector2D& B, const FLinearColor& Col, float Thickness)
		{
			FVector2D Dir = B - A;
			if (Dir.SizeSquared() < 1e-4f) return;
			Dir.Normalize();
			const FVector2D N(-Dir.Y * Thickness * 0.5f, Dir.X * Thickness * 0.5f);
			// Small overlap at the ends hides the joints of polygon outlines.
			const FVector2D Ext = Dir * Thickness * 0.35f;
			const FVector2D A0 = A - Ext + N, A1 = A - Ext - N, B0 = B + Ext + N, B1 = B + Ext - N;
			AddTri(Tris, A0, B0, B1, Col, Col, Col);
			AddTri(Tris, A0, B1, A1, Col, Col, Col);
		}

		FVector2D Bezier(const FVector2D& P0, const FVector2D& P1, const FVector2D& P2, float T)
		{
			const float U = 1.f - T;
			return P0 * (U * U) + P1 * (2.f * U * T) + P2 * (T * T);
		}

		/** Unit outline (radius ~1, y down). */
		TArray<FVector2D> UnitShape(EShape Shape)
		{
			TArray<FVector2D> P;
			switch (Shape)
			{
			case EShape::Diamond:
				P = { {0.f, -1.f}, {0.8f, 0.f}, {0.f, 1.f}, {-0.8f, 0.f} };
				break;
			case EShape::Shield:
			{
				P.Add({ -0.82f, -0.86f });
				P.Add({ 0.f, -0.94f });
				P.Add({ 0.82f, -0.86f });
				P.Add({ 0.82f, -0.05f });
				for (int32 i = 1; i <= 8; ++i) P.Add(Bezier({ 0.82f, -0.05f }, { 0.78f, 0.62f }, { 0.f, 1.f }, i / 8.f));
				for (int32 i = 1; i < 8; ++i) P.Add(Bezier({ 0.f, 1.f }, { -0.78f, 0.62f }, { -0.82f, -0.05f }, i / 8.f));
				P.Add({ -0.82f, -0.05f });
				break;
			}
			case EShape::Board:
			{
				const float H = 0.82f, R = 0.2f;
				const FVector2D Corners[4] = { {H - R, -H + R}, {H - R, H - R}, {-H + R, H - R}, {-H + R, -H + R} };
				const float StartDeg[4] = { -90.f, 0.f, 90.f, 180.f };
				for (int32 c = 0; c < 4; ++c)
				{
					for (int32 i = 0; i <= 4; ++i)
					{
						const float A = FMath::DegreesToRadians(StartDeg[c] + 90.f * i / 4.f);
						P.Add(Corners[c] + FVector2D(FMath::Cos(A), FMath::Sin(A)) * R);
					}
				}
				break;
			}
			case EShape::Flame:
			{
				// Teardrop: sharp tip on top, round bottom.
				const int32 N = 28;
				for (int32 i = 0; i < N; ++i)
				{
					const float T = 2.f * PI * i / N;
					const float X = 0.78f * FMath::Sin(T) * FMath::Pow(FMath::Abs(FMath::Sin(T * 0.5f)), 1.15f);
					const float Y = -FMath::Cos(T) * 1.02f + 0.02f;
					P.Add({ X, Y });
				}
				break;
			}
			case EShape::Hourglass:
				P = { {-0.68f, -1.f}, {0.68f, -1.f}, {0.62f, -0.86f}, {0.1f, 0.f}, {0.62f, 0.86f}, {0.68f, 1.f},
					{-0.68f, 1.f}, {-0.62f, 0.86f}, {-0.1f, 0.f}, {-0.62f, -0.86f} };
				break;
			case EShape::Hexagon:
				for (int32 i = 0; i < 6; ++i)
				{
					const float A = FMath::DegreesToRadians(-90.f + 60.f * i);
					P.Add({ 0.92f * FMath::Cos(A), FMath::Sin(A) });
				}
				break;
			}
			return P;
		}

		/** Point inside the shape the fan starts from (every rim point must be visible from it). */
		FVector2D UnitFanCenter(EShape Shape)
		{
			switch (Shape)
			{
			case EShape::Shield: return { 0.f, -0.12f };
			case EShape::Flame: return { 0.f, 0.3f };
			default: return { 0.f, 0.f };
			}
		}

		void DrawMarkerText(UCanvas* Canvas, const FString& Str, const FVector2D& At, float HeightPx, const FLinearColor& Col, bool bOutline, UFont* Font = nullptr)
		{
			if (!Canvas || Str.IsEmpty()) return;
			UFont* F = Font ? Font : (GEngine ? GEngine->GetLargeFont() : nullptr);
			if (!F) return;
			const float MaxH = FMath::Max(1.f, F->GetMaxCharHeight());
			FCanvasTextItem Item(At, FText::FromString(Str), F, Col);
			const float Scale = HeightPx / MaxH;
			Item.Scale = FVector2D(Scale, Scale);
			Item.bCentreX = true;
			Item.bCentreY = true;
			Item.bOutlined = bOutline;
			Item.OutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.8f * Col.A);
			Item.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Item);
		}

		void DrawLock(UCanvas* Canvas, const FVector2D& C, float S, float Alpha)
		{
			TArray<FCanvasUVTri> Tris;
			const FLinearColor Body = WithAlpha(FLinearColor(0.12f, 0.11f, 0.12f), 0.95f * Alpha);
			const FLinearColor Rim = WithAlpha(Silver, 0.9f * Alpha);
			const FVector2D TL = C + FVector2D(-S * 0.5f, -S * 0.1f), BR = C + FVector2D(S * 0.5f, S * 0.55f);
			AddTri(Tris, TL, { BR.X, TL.Y }, BR, Body, Body, Body);
			AddTri(Tris, TL, BR, { TL.X, BR.Y }, Body, Body, Body);
			// Shackle: half circle.
			const FVector2D SC = C + FVector2D(0.f, -S * 0.1f);
			FVector2D Prev = SC + FVector2D(-S * 0.3f, 0.f);
			for (int32 i = 1; i <= 8; ++i)
			{
				const float A = PI + PI * i / 8.f;
				const FVector2D Cur = SC + FVector2D(FMath::Cos(A), FMath::Sin(A)) * S * 0.3f;
				AddSegment(Tris, Prev, Cur, Rim, FMath::Max(1.5f, S * 0.12f));
				Prev = Cur;
			}
			AddSegment(Tris, TL, { BR.X, TL.Y }, Rim, 1.2f);
			AddSegment(Tris, { BR.X, TL.Y }, BR, Rim, 1.2f);
			AddSegment(Tris, BR, { TL.X, BR.Y }, Rim, 1.2f);
			AddSegment(Tris, { TL.X, BR.Y }, TL, Rim, 1.2f);
			DrawTris(Canvas, Tris);
		}
	}

	EShape ShapeFor(EQuestMarker Type, bool bWorldEvent)
	{
		if (bWorldEvent) return EShape::Hexagon;
		switch (Type)
		{
		case EQuestMarker::Yellow: return EShape::Diamond;
		case EQuestMarker::Green: return EShape::Shield;
		case EQuestMarker::Blue: return EShape::Board;
		case EQuestMarker::Red: return EShape::Flame;
		case EQuestMarker::Black: return EShape::Hourglass;
		}
		return EShape::Hexagon;
	}

	FLinearColor BaseColour(EQuestMarker Type, bool bWorldEvent)
	{
		if (bWorldEvent) return WorldEventOrange;
		return UDLQuestUILibrary::GetMarkerColour(Type);
	}

	TArray<FVector2D> ShapePoints(EShape Shape, const FVector2D& Center, float HalfSize, float FlickerX)
	{
		TArray<FVector2D> P = UnitShape(Shape);
		for (FVector2D& V : P) V = Center + FVector2D(V.X * HalfSize * FlickerX, V.Y * HalfSize);
		return P;
	}

	TArray<FVector2D> CirclePoints(const FVector2D& Center, float Radius, int32 Segments)
	{
		TArray<FVector2D> P;
		Segments = FMath::Max(6, Segments);
		for (int32 i = 0; i < Segments; ++i)
		{
			const float A = 2.f * PI * i / Segments;
			P.Add(Center + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radius);
		}
		return P;
	}

	void FillPolygon(UCanvas* Canvas, const FVector2D& Center, const TArray<FVector2D>& Rim, const FLinearColor& Inner, const FLinearColor& Outer)
	{
		if (Rim.Num() < 3) return;
		TArray<FCanvasUVTri> Tris;
		Tris.Reserve(Rim.Num());
		for (int32 i = 0; i < Rim.Num(); ++i)
		{
			AddTri(Tris, Center, Rim[i], Rim[(i + 1) % Rim.Num()], Inner, Outer, Outer);
		}
		DrawTris(Canvas, Tris);
	}

	void StrokePolygon(UCanvas* Canvas, const TArray<FVector2D>& Rim, const FLinearColor& Colour, float Thickness)
	{
		if (Rim.Num() < 2) return;
		TArray<FCanvasUVTri> Tris;
		for (int32 i = 0; i < Rim.Num(); ++i) AddSegment(Tris, Rim[i], Rim[(i + 1) % Rim.Num()], Colour, Thickness);
		DrawTris(Canvas, Tris);
	}

	float DrawMarker(UCanvas* Canvas, const FVector2D& InCenter, float Size, const FMarkerStyle& Style, float Time)
	{
		if (!Canvas || Size < 4.f || Style.Alpha <= 0.01f) return InCenter.Y;
		const float A = FMath::Clamp(Style.Alpha, 0.f, 1.f);
		const bool bAnim = Style.bAnimate;
		const bool bLocked = Style.Glyph == EDLMarkerGlyph::Locked;
		const bool bInProgress = Style.Glyph == EDLMarkerGlyph::InProgress;
		const EShape Shape = ShapeFor(Style.Type, Style.bWorldEvent);
		const bool bBlack = !Style.bWorldEvent && Style.Type == EQuestMarker::Black;

		// Bob 9 px peak to peak over 1.6 s (at 1080p; Size carries the UI scale), glow pulse 2 s (red 1.1 s).
		const float Px = Size / 46.f;
		const float Bob = bAnim ? FMath::Sin(Time * 2.f * PI / 1.6f) * 4.5f * Px : 0.f;
		const FVector2D C = InCenter + FVector2D(0.f, Bob);
		const float Half = Size * 0.5f;
		const bool bRed = !Style.bWorldEvent && Style.Type == EQuestMarker::Red;
		const float PulsePeriod = bRed ? 1.1f : 2.f;
		const float Pulse = 0.7f + 0.3f * FMath::Sin(Time * 2.f * PI / PulsePeriod);

		FLinearColor Base = BaseColour(Style.Type, Style.bWorldEvent);
		if (bInProgress) Base = ProgressGrey;
		if (bLocked) Base = FLinearColor::LerpUsingHSV(Base, ProgressGrey, 0.5f) * 0.55f;
		Base.A = 1.f;

		// Red flame flicker (width wobble + noise), off with reduced motion.
		float FlickerX = 1.f;
		if (bRed && bAnim && !bLocked)
		{
			FlickerX = 1.f + 0.05f * FMath::Sin(Time * 17.f) + 0.04f * FMath::PerlinNoise1D(Time * 5.3f);
		}

		const FVector2D FanC = C + UnitFanCenter(Shape) * Half;

		// 1) Glow behind the icon (not for in-progress grey or locked).
		if (!bInProgress && !bLocked)
		{
			const FLinearColor GlowCol = bBlack ? Silver : Base;
			const TArray<FVector2D> GlowRim = ShapePoints(Shape, C, Half * 1.5f, FlickerX);
			FillPolygon(Canvas, FanC, GlowRim, WithAlpha(GlowCol, 0.42f * Pulse * A), WithAlpha(GlowCol, 0.f));
		}

		// 2) Per-type extras behind the icon.
		if (bRed && !bLocked)
		{
			// Orange back-flame, a little taller, licking up.
			const float Lick = bAnim ? 0.06f * FMath::Sin(Time * 11.f + 1.3f) : 0.f;
			const FVector2D BC = C + FVector2D(0.f, -Half * (0.14f + Lick));
			const TArray<FVector2D> Back = ShapePoints(EShape::Flame, BC, Half * 1.2f, FlickerX * 1.08f);
			FillPolygon(Canvas, BC + FVector2D(0.f, Half * 0.3f), Back,
				WithAlpha(FLinearColor(1.f, 0.62f, 0.12f), 0.85f * A), WithAlpha(FLinearColor(1.f, 0.35f, 0.05f), 0.55f * A));
		}
		if (bBlack && bAnim && !bLocked)
		{
			// Smoke puffs rising from the hourglass.
			for (int32 i = 0; i < 3; ++i)
			{
				const float Ph = FMath::Frac(Time / 2.4f + i / 3.f);
				const FVector2D PC = C + FVector2D(FMath::Sin(Ph * 6.f + i * 2.1f) * Half * 0.3f, -Half * (0.7f + Ph * 1.2f));
				const TArray<FVector2D> Puff = CirclePoints(PC, Half * (0.16f + 0.24f * Ph), 14);
				FillPolygon(Canvas, PC, Puff, WithAlpha(FLinearColor(0.7f, 0.7f, 0.74f), 0.38f * (1.f - Ph) * A), WithAlpha(FLinearColor(0.5f, 0.5f, 0.55f), 0.f));
			}
		}

		// 3) The icon: gradient fill, dark ink outline, inner highlight rim.
		const TArray<FVector2D> Rim = ShapePoints(Shape, C, Half, FlickerX);
		FLinearColor Inner, Outer;
		if (bBlack)
		{
			Inner = FLinearColor(0.16f, 0.16f, 0.19f); Outer = FLinearColor(0.02f, 0.02f, 0.025f);
		}
		else
		{
			Inner = FLinearColor::LerpUsingHSV(Base, FLinearColor::White, bLocked ? 0.1f : 0.32f);
			Outer = Base * 0.68f;
		}
		const float IconA = (bLocked ? 0.8f : 1.f) * A;
		FillPolygon(Canvas, FanC, Rim, WithAlpha(Inner, IconA), WithAlpha(Outer, IconA));
		StrokePolygon(Canvas, Rim, WithAlpha(bBlack ? Silver : InkDark, 0.95f * IconA), FMath::Max(1.5f, 2.6f * Px));
		if (!bBlack)
		{
			const TArray<FVector2D> InnerRim = ShapePoints(Shape, FanC + (C - FanC) * 1.f, Half * 0.84f, FlickerX);
			StrokePolygon(Canvas, InnerRim, WithAlpha(FLinearColor::LerpUsingHSV(Base, FLinearColor::White, 0.55f), 0.55f * IconA), FMath::Max(1.f, 1.2f * Px));
		}

		// Notice board pins (four gold studs).
		if (Shape == EShape::Board)
		{
			const FLinearColor Pin = WithAlpha(FLinearColor(0.98f, 0.84f, 0.42f), 0.95f * IconA);
			for (int32 i = 0; i < 4; ++i)
			{
				const FVector2D Off((i % 2 == 0 ? -1.f : 1.f) * Half * 0.86f, (i < 2 ? -1.f : 1.f) * Half * 0.86f);
				const TArray<FVector2D> Stud = CirclePoints(C + Off, FMath::Max(1.5f, Half * 0.11f), 8);
				FillPolygon(Canvas, C + Off, Stud, Pin, Pin * 0.8f);
			}
		}

		// Campaign: dashed gold ring turning around the diamond.
		if (Shape == EShape::Diamond && !bInProgress && !bLocked)
		{
			TArray<FCanvasUVTri> Tris;
			const int32 Dashes = 16;
			const float R = Half * 1.32f;
			const float Spin = bAnim ? Time * 0.9f : 0.f;
			const FLinearColor RingCol = WithAlpha(FLinearColor::LerpUsingHSV(Base, FLinearColor::White, 0.15f), (0.6f + 0.35f * Pulse) * A);
			for (int32 d = 0; d < Dashes; ++d)
			{
				const float A0 = Spin + 2.f * PI * d / Dashes;
				const float A1 = A0 + 2.f * PI / Dashes * 0.55f;
				const float AM = (A0 + A1) * 0.5f;
				const FVector2D P0 = C + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * R;
				const FVector2D PM = C + FVector2D(FMath::Cos(AM), FMath::Sin(AM)) * R;
				const FVector2D P1 = C + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * R;
				AddSegment(Tris, P0, PM, RingCol, FMath::Max(1.5f, 2.2f * Px));
				AddSegment(Tris, PM, P1, RingCol, FMath::Max(1.5f, 2.2f * Px));
			}
			DrawTris(Canvas, Tris);
		}

		// 4) Glyph.
		FString Glyph = Style.GlyphOverride;
		if (Glyph.IsEmpty())
		{
			Glyph = (Style.Glyph == EDLMarkerGlyph::TurnIn || bInProgress) ? TEXT("?") : TEXT("!");
		}
		FLinearColor GlyphCol = FLinearColor(1.f, 0.98f, 0.94f);
		if (!bBlack && !Style.bWorldEvent && Style.Type == EQuestMarker::Yellow && !bInProgress) GlyphCol = InkDark;
		if (bInProgress) GlyphCol = FLinearColor(0.9f, 0.9f, 0.92f);
		if (bLocked) GlyphCol = FLinearColor(0.62f, 0.6f, 0.58f);
		const float GlyphY = Shape == EShape::Flame ? C.Y + Half * 0.22f : (Shape == EShape::Shield ? C.Y - Half * 0.05f : C.Y);
		DrawMarkerText(Canvas, Glyph, FVector2D(C.X, GlyphY), Size * (Shape == EShape::Hourglass ? 0.5f : 0.62f), WithAlpha(GlyphCol, IconA),
			GlyphCol != InkDark);

		float Bottom = C.Y + Half;
		if (bLocked)
		{
			DrawLock(Canvas, C + FVector2D(Half * 0.55f, Half * 0.5f), Half * 0.55f, A);
			if (Style.LockedLevel > 0)
			{
				DrawMarkerText(Canvas, FString::Printf(TEXT("Lv %d"), Style.LockedLevel), FVector2D(C.X, Bottom + Size * 0.18f), Size * 0.3f,
					WithAlpha(FLinearColor(0.75f, 0.72f, 0.68f), A), true, GEngine ? GEngine->GetMediumFont() : nullptr);
				Bottom += Size * 0.34f;
			}
		}
		return Bottom;
	}
}
