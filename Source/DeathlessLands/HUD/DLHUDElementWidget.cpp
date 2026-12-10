// DeathlessLands - see header.

#include "HUD/DLHUDElementWidget.h"
#include "HUD/DLHUDSubsystem.h"
#include "HUD/DLHUDSettings.h"
#include "UI/DLInterfaceScale.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/TextBlock.h"
#include "AbilitySystemComponent.h"

namespace DLHUDElementPrivate
{
	/** Fraction of the screen (and of the element) for an anchor. Shared with the root. */
	static FVector2D AnchorFraction(EDLHUDAnchor A)
	{
		const int32 i = static_cast<int32>(A);
		return FVector2D((i % 3) * 0.5, (i / 3) * 0.5);
	}
	static constexpr float ResizeGrabPx = 18.f;
}

void UDLHUDElementWidget::InitElement(UDLHUDSubsystem* InHUD)
{
	HUD = InHUD;
	if (EditNameText)
	{
		EditNameText->SetText(DisplayName);
	}
	if (InHUD)
	{
		InHUD->OnHeroChanged.AddUniqueDynamic(this, &UDLHUDElementWidget::HandleHeroChanged);
		InHUD->OnCombatChanged.AddUniqueDynamic(this, &UDLHUDElementWidget::HandleCombatChanged);
		NativeHeroChanged(InHUD->GetHeroPawn(), InHUD->GetHeroASC());
	}
}

void UDLHUDElementWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (EditOverlay) { EditOverlay->SetVisibility(ESlateVisibility::Collapsed); }
	if (ResizeHandle) { ResizeHandle->SetVisibility(ESlateVisibility::Collapsed); }
}

void UDLHUDElementWidget::NativeDestruct()
{
	if (UDLHUDSubsystem* H = HUD.Get())
	{
		H->OnHeroChanged.RemoveDynamic(this, &UDLHUDElementWidget::HandleHeroChanged);
		H->OnCombatChanged.RemoveDynamic(this, &UDLHUDElementWidget::HandleCombatChanged);
	}
	NativeHeroChanged(nullptr, nullptr); // children unbind their ASC delegates here
	Super::NativeDestruct();
}

UAbilitySystemComponent* UDLHUDElementWidget::GetHeroASC() const
{
	const UDLHUDSubsystem* H = HUD.Get();
	return H ? H->GetHeroASC() : nullptr;
}

void UDLHUDElementWidget::HandleHeroChanged(APawn* Hero, UAbilitySystemComponent* ASC)
{
	NativeHeroChanged(Hero, ASC);
	RefreshVisibility();
}

void UDLHUDElementWidget::HandleCombatChanged(bool /*bInCombat*/)
{
	if (CurrentLayout.bHideOutOfCombat)
	{
		RefreshVisibility();
	}
}

void UDLHUDElementWidget::ApplyLayout(const FDLHUDElementLayout& Layout)
{
	CurrentLayout = Layout;
	SetRenderTransformPivot(DLHUDElementPrivate::AnchorFraction(Layout.Anchor));
	// hud_round2: the whole UI is drawn at the player's interface size (default 70 %); the minimap cancels it so it
	// keeps its old on-screen size (Whitie 8 Dec). The player's own minimap size still multiplies on top.
	const float Keep = Element == EDLHUDElement::Minimap ? 1.f / FMath::Max(UDLInterfaceScale::GetApplied(), 0.1f) : 1.f;
	SetRenderScale(FVector2D(Layout.Scale * Keep, Layout.Scale * Keep));
	SetRenderOpacity(Layout.Opacity);
	if (Frame)
	{
		Frame->SetVisibility(Layout.bShowFrame ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}
	OnLayoutApplied(Layout);
	RefreshVisibility();
}

void UDLHUDElementWidget::RefreshVisibility()
{
	const UDLHUDSubsystem* H = HUD.Get();
	bool bShow;
	if (bEditMode)
	{
		bShow = true; // every part is placeable in edit mode, hidden ones show faded
		SetRenderOpacity(CurrentLayout.bVisible ? CurrentLayout.Opacity : 0.35f);
	}
	else
	{
		SetRenderOpacity(CurrentLayout.Opacity);
		const bool bCombatOk = !CurrentLayout.bHideOutOfCombat || (H && H->IsInCombat());
		bShow = CurrentLayout.bVisible && bCombatOk && WantsContentVisible();
	}
	// HUD parts never take clicks outside edit mode unless they have buttons (DPS meter, revive, party): those
	// children set their own inner widgets to Visible; the element root stays SelfHitTestInvisible.
	SetVisibility(bShow ? (bEditMode ? ESlateVisibility::Visible : ESlateVisibility::SelfHitTestInvisible) : ESlateVisibility::Collapsed);
}

void UDLHUDElementWidget::SetEditMode(bool bEditing)
{
	bEditMode = bEditing;
	DragMode = EDragMode::None;
	if (EditOverlay) { EditOverlay->SetVisibility(bEditing ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	if (ResizeHandle) { ResizeHandle->SetVisibility(bEditing && !CurrentLayout.bLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }
	NativeEditModeChanged(bEditing);
	OnEditModeChanged(bEditing);
	RefreshVisibility();
}

void UDLHUDElementWidget::SetSelected(bool bInSelected)
{
	if (bSelected != bInSelected)
	{
		bSelected = bInSelected;
		OnSelectedChanged(bSelected);
	}
	// hud_menus_help: no WBP graph implements OnSelectedChanged, so mark the selected part natively:
	// its outline is full strength, the others are dimmed.
	if (EditOverlay)
	{
		EditOverlay->SetRenderOpacity(bSelected ? 1.f : 0.45f);
	}
}

// ----------------------------------------------------------------------------- edit mode mouse

FReply UDLHUDElementWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (!bEditMode)
	{
		return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
	}
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Handled();   // hud_edit_input: right/middle click never reaches the game while editing
	}
	if (DragMode != EDragMode::None && HasMouseCapture())
	{
		return FReply::Handled();   // already dragging (preview pass started it)
	}
	if (UDLHUDSubsystem* H = HUD.Get())
	{
		H->SelectElement(Element);
	}
	if (CurrentLayout.bLocked)
	{
		return FReply::Handled(); // selectable, not movable
	}
	const FVector2D Local = Geometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	const FVector2D Size = Geometry.GetLocalSize();
	const bool bCorner = Local.X > Size.X - DLHUDElementPrivate::ResizeGrabPx && Local.Y > Size.Y - DLHUDElementPrivate::ResizeGrabPx;
	DragMode = bCorner ? EDragMode::Resize : EDragMode::Move;
	DragStartMouse = MouseEvent.GetScreenSpacePosition();
	DragStartLayout = CurrentLayout;
	DragStartSize = Size;
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply UDLHUDElementWidget::NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	// hud_edit_input: Slate tunnels preview events parent -> child, so the part itself starts the drag before any
	// inner Visible widget (skill slots, potion squares, DPS buttons) handles the click. Every button is eaten here.
	if (!bEditMode)
	{
		return Super::NativeOnPreviewMouseButtonDown(Geometry, MouseEvent);
	}
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		return NativeOnMouseButtonDown(Geometry, MouseEvent);
	}
	return FReply::Handled();
}

FReply UDLHUDElementWidget::NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	return bEditMode ? FReply::Handled() : Super::NativeOnMouseButtonDoubleClick(Geometry, MouseEvent);
}

FReply UDLHUDElementWidget::NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (DragMode == EDragMode::None || !HasMouseCapture())
	{
		return Super::NativeOnMouseMove(Geometry, MouseEvent);
	}
	UDLHUDSubsystem* H = HUD.Get();
	if (!H)
	{
		return FReply::Handled();
	}
	// Desktop px -> Slate units (= 1080p reference units with the project DPI curve)
	const float ViewportScale = FMath::Max(UWidgetLayoutLibrary::GetViewportScale(this), 0.01f);
	const FVector2D Delta = (MouseEvent.GetScreenSpacePosition() - DragStartMouse) / ViewportScale;
	FDLHUDElementLayout L = DragStartLayout;
	const bool bSnap = !MouseEvent.IsAltDown();
	if (DragMode == EDragMode::Move)
	{
		L.Position = DragStartLayout.Position + Delta;
		if (bSnap)
		{
			const double Grid = FMath::Max(UDLHUDSettings::Get()->GridSize, 1.f);
			L.Position.X = FMath::GridSnap(L.Position.X, Grid);
			L.Position.Y = FMath::GridSnap(L.Position.Y, Grid);
		}
	}
	else // Resize: drag along the diagonal, scale relative to the unscaled size
	{
		const float Diag = FMath::Max(DragStartSize.Size(), 1.0);
		const float Along = (Delta.X * DragStartSize.X + Delta.Y * DragStartSize.Y) / Diag;
		L.Scale = DragStartLayout.Scale * (1.f + Along / (Diag * DragStartLayout.Scale));
		if (bSnap)
		{
			L.Scale = FMath::GridSnap(L.Scale, 0.05f);
		}
	}
	L.Sanitize();
	H->SetLayout(Element, L, /*bSaveNow*/ false);
	return FReply::Handled();
}

FReply UDLHUDElementWidget::NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (DragMode != EDragMode::None)
	{
		DragMode = EDragMode::None;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return Super::NativeOnMouseButtonUp(Geometry, MouseEvent);
}

void UDLHUDElementWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	DragMode = EDragMode::None;
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
}

FReply UDLHUDElementWidget::NativeOnMouseWheel(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	// hud_menus_help: in edit mode the mouse wheel over a part selects it and changes its size (5 % a notch).
	if (!bEditMode)
	{
		return Super::NativeOnMouseWheel(Geometry, MouseEvent);
	}
	UDLHUDSubsystem* H = HUD.Get();
	if (!H)
	{
		return FReply::Handled();
	}
	H->SelectElement(Element);
	if (!CurrentLayout.bLocked && DragMode == EDragMode::None)
	{
		FDLHUDElementLayout L = CurrentLayout;
		L.Scale = FMath::GridSnap(L.Scale + 0.05f * FMath::Sign(MouseEvent.GetWheelDelta()), 0.05f);
		L.Sanitize();
		H->SetLayout(Element, L, /*bSaveNow*/ false);
	}
	return FReply::Handled();
}
