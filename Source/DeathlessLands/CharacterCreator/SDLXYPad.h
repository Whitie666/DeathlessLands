// A small square pad that moves two values at once (-1..1 on both axes, up is +1): drag the dot, double-click to
// centre it. Used by the character creator for paired face sliders and for the light direction.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"
#include "Input/Reply.h"
#include "Input/CursorReply.h"

class SDLXYPad : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SDLXYPad) : _Size(140.f) {}
		// Width and height of the pad (slate units).
		SLATE_ARGUMENT(float, Size)
		// The current values, X and Y in -1..1.
		SLATE_ARGUMENT(TFunction<FVector2D()>, ValueGetter)
		// Called while dragging and on double-click (with 0, 0).
		SLATE_ARGUMENT(TFunction<void(FVector2D)>, ValueSetter)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

private:
	void SetFromScreen(const FGeometry& MyGeometry, const FVector2f& ScreenPosition);
	FVector2D GetValue() const;

	float Size = 140.f;
	TFunction<FVector2D()> Getter;
	TFunction<void(FVector2D)> Setter;
};
