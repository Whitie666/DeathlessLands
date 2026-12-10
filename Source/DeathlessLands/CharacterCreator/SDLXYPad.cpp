#include "CharacterCreator/SDLXYPad.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Input/CursorReply.h"
#include "Rendering/DrawElements.h"

namespace
{
	// Same palette as the creator screen (SDLCreator.cpp DLCreatorStyle).
	const FLinearColor PadGold(0.95f, 0.72f, 0.28f, 1.f);
	const FLinearColor PadBronze(0.30f, 0.19f, 0.06f, 1.f);
	constexpr float DotSize = 14.f;
}

void SDLXYPad::Construct(const FArguments& InArgs)
{
	Size = FMath::Max(InArgs._Size, 24.f);
	Getter = InArgs._ValueGetter;
	Setter = InArgs._ValueSetter;
}

FVector2D SDLXYPad::ComputeDesiredSize(float) const
{
	return FVector2D(Size, Size);
}

FVector2D SDLXYPad::GetValue() const
{
	const FVector2D V = Getter ? Getter() : FVector2D::ZeroVector;
	return FVector2D(FMath::Clamp(V.X, -1.0, 1.0), FMath::Clamp(V.Y, -1.0, 1.0));
}

int32 SDLXYPad::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	static const FSlateRoundedBoxBrush Back(FLinearColor(0.02f, 0.015f, 0.012f, 0.95f), 3.f, PadBronze, 1.5f);
	static const FSlateRoundedBoxBrush BackHot(FLinearColor(0.03f, 0.02f, 0.014f, 0.97f), 3.f, PadGold, 1.5f);
	static const FSlateRoundedBoxBrush Dot(PadGold, DotSize * 0.5f, FLinearColor(0.05f, 0.03f, 0.01f, 1.f), 1.5f);
	static const FSlateRoundedBoxBrush DotHot(FLinearColor(1.f, 0.9f, 0.6f, 1.f), DotSize * 0.5f, FLinearColor::White, 1.5f);

	const ESlateDrawEffect Effect = ShouldBeEnabled(bParentEnabled) ? ESlateDrawEffect::None : ESlateDrawEffect::DisabledEffect;
	const bool bHot = IsHovered() || HasMouseCapture();
	const FVector2f Local = FVector2f(AllottedGeometry.GetLocalSize());
	const float W = Local.X;
	const float H = Local.Y;

	// The dark box.
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), bHot ? &BackHot : &Back, Effect);

	// Quarter grid, then the centre cross a little brighter.
	const FLinearColor Grid(0.30f, 0.19f, 0.06f, 0.45f);
	const FLinearColor Centre(0.55f, 0.40f, 0.18f, 0.8f);
	for (int32 i = 1; i <= 3; ++i)
	{
		const float Fx = W * i / 4.f;
		const float Fy = H * i / 4.f;
		const FLinearColor& Tint = i == 2 ? Centre : Grid;
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), TArray<FVector2f>{ FVector2f(Fx, 3.f), FVector2f(Fx, H - 3.f) }, Effect, Tint, true, 1.f);
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), TArray<FVector2f>{ FVector2f(3.f, Fy), FVector2f(W - 3.f, Fy) }, Effect, Tint, true, 1.f);
	}

	// Where the values are: thin gold lines through the dot.
	const FVector2D Value = GetValue();
	const float Px = (float)((Value.X + 1.0) * 0.5) * W;
	const float Py = (float)((1.0 - Value.Y) * 0.5) * H; // up is +1
	const FLinearColor Track = PadGold * FLinearColor(1.f, 1.f, 1.f, 0.35f);
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), TArray<FVector2f>{ FVector2f(Px, 2.f), FVector2f(Px, H - 2.f) }, Effect, Track, true, 1.f);
	FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), TArray<FVector2f>{ FVector2f(2.f, Py), FVector2f(W - 2.f, Py) }, Effect, Track, true, 1.f);

	// The dot.
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId + 3,
		AllottedGeometry.ToPaintGeometry(FVector2f(DotSize, DotSize), FSlateLayoutTransform(FVector2f(Px - DotSize * 0.5f, Py - DotSize * 0.5f))),
		bHot ? &DotHot : &Dot, Effect);

	return LayerId + 3;
}

void SDLXYPad::SetFromScreen(const FGeometry& MyGeometry, const FVector2f& ScreenPosition)
{
	if (!Setter)
	{
		return;
	}
	const FVector2f Local = FVector2f(MyGeometry.AbsoluteToLocal(ScreenPosition));
	const FVector2f LocalSize = FVector2f(MyGeometry.GetLocalSize());
	const float X = FMath::Clamp(Local.X / FMath::Max(LocalSize.X, 1.f), 0.f, 1.f) * 2.f - 1.f;
	const float Y = 1.f - FMath::Clamp(Local.Y / FMath::Max(LocalSize.Y, 1.f), 0.f, 1.f) * 2.f;
	Setter(FVector2D(X, Y));
}

FReply SDLXYPad::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && IsEnabled())
	{
		SetFromScreen(MyGeometry, FVector2f(MouseEvent.GetScreenSpacePosition()));
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply SDLXYPad::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && HasMouseCapture())
	{
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply SDLXYPad::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (HasMouseCapture())
	{
		SetFromScreen(MyGeometry, FVector2f(MouseEvent.GetScreenSpacePosition()));
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SDLXYPad::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton && IsEnabled())
	{
		if (Setter)
		{
			Setter(FVector2D::ZeroVector);
		}
		// Keep the capture off: the release that follows a double-click must not drag the dot away again.
		return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Handled();
	}
	return FReply::Unhandled();
}

FCursorReply SDLXYPad::OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const
{
	return FCursorReply::Cursor(EMouseCursor::Crosshairs);
}
