#include "Loot/DLTooltipCompareWidget.h"
#include "Loot/DLItemCompareLibrary.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanelSlot.h"

void UDLTooltipCompareWidget::ShowFor(const FDLItemInstance& InHovered, const FDLItemInstance& InMainHand, const FDLItemInstance& InOffHand,
	const FDLItemInstance& InSameSlot, const TArray<FDLItemInstance>& InEquippedAll, FVector2D AnchorScreenPos, FVector2D AnchorSize)
{
	const bool bNewItem = InHovered.ItemId != Hovered.ItemId;
	Hovered = InHovered;
	MainHand = InMainHand;
	OffHand = InOffHand;
	SameSlot = InSameSlot;
	EquippedAll = InEquippedAll;
	AnchorPos = AnchorScreenPos;
	AnchorExtent = AnchorSize;
	if (bNewItem) bCompareOffHand = false; // every new hover starts on the main hand
	Rebuild();
	SetVisibility(ESlateVisibility::HitTestInvisible);
	bNeedsPosition = true; // size is only known after layout, so place it next tick
}

void UDLTooltipCompareWidget::Hide()
{
	SetVisibility(ESlateVisibility::Collapsed);
	Hovered = FDLItemInstance();
}

void UDLTooltipCompareWidget::CycleCompareTarget()
{
	if (!bCanCycle) return;
	bCompareOffHand = !bCompareOffHand;
	Rebuild();
	bNeedsPosition = true;
}

void UDLTooltipCompareWidget::Rebuild()
{
	const bool bOneHand = UDLItemCompareLibrary::IsOneHandWeapon(Hovered) && UDLItemCompareLibrary::GetEquipSlot(Hovered, false) == EDLEquipSlot::MainHand;
	bCanCycle = bOneHand && !UDLItemCompareLibrary::IsTwoHanded(MainHand); // shields are off hand only; over a 2h there is only one target
	if (!bCanCycle) bCompareOffHand = false;

	Result = UDLItemCompareLibrary::BuildCompare(Hovered, MainHand, OffHand, SameSlot, bCompareOffHand, EquippedAll, CharacterTotals);

	TArray<FDLItemInstance> Equipped;
	const bool bWeapon = UDLItemCompareLibrary::IsOneHandWeapon(Hovered) || UDLItemCompareLibrary::IsTwoHanded(Hovered)
		|| UDLItemCompareLibrary::GetEquipSlot(Hovered) == EDLEquipSlot::OffHand; // shields/bucklers still use the hand logic
	if (!bWeapon)
	{
		if (SameSlot.IsValid()) Equipped.Add(SameSlot);
	}
	else if (UDLItemCompareLibrary::IsTwoHanded(Hovered))
	{
		if (MainHand.IsValid()) Equipped.Add(MainHand);
		if (OffHand.IsValid()) Equipped.Add(OffHand);
	}
	else if (UDLItemCompareLibrary::IsTwoHanded(MainHand))
	{
		Equipped.Add(MainHand);
	}
	else
	{
		const FDLItemInstance& T = Result.ComparedSlot == EDLEquipSlot::OffHand ? OffHand : MainHand;
		if (T.IsValid()) Equipped.Add(T);
	}
	OnCompareReady(Hovered, Equipped, Result);
}

void UDLTooltipCompareWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	if (bNeedsPosition && GetVisibility() != ESlateVisibility::Collapsed)
	{
		Reposition(MyGeometry);
		bNeedsPosition = false;
	}
}

void UDLTooltipCompareWidget::Reposition(const FGeometry& MyGeometry)
{
	// Prefer the right side of the hovered slot; flip left if it would leave the screen; clamp vertically.
	const float Scale = UWidgetLayoutLibrary::GetViewportScale(this);
	const FVector2D Viewport = UWidgetLayoutLibrary::GetViewportSize(this) / FMath::Max(Scale, 0.01f);
	const FVector2D Size = GetDesiredSize();
	const FVector2D Anchor = AnchorPos / FMath::Max(Scale, 0.01f);
	const FVector2D Extent = AnchorExtent / FMath::Max(Scale, 0.01f);

	float X = Anchor.X + Extent.X + AnchorGap;
	if (X + Size.X > Viewport.X - ScreenMargin) X = Anchor.X - AnchorGap - Size.X;
	X = FMath::Clamp(X, ScreenMargin, FMath::Max(ScreenMargin, Viewport.X - ScreenMargin - Size.X));
	const float Y = FMath::Clamp(Anchor.Y, ScreenMargin, FMath::Max(ScreenMargin, Viewport.Y - ScreenMargin - Size.Y));

	if (UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Slot))
	{
		CanvasSlot->SetAutoSize(true);
		CanvasSlot->SetPosition(FVector2D(X, Y));
	}
	else
	{
		SetPositionInViewport(FVector2D(X, Y), false);
	}
}
