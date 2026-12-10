// DeathlessLands - see header (fix pack card_draft_royal; reworked by fix pack playtest_8dec_b).
#include "UI/DLShellFit.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Blueprint/GameViewportSubsystem.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/ScaleBox.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "HAL/IConsoleManager.h"
#include "Widgets/Layout/Anchors.h"

namespace DLShellFitPrivate
{
	static TAutoConsoleVariable<int32> CVarShellFit(
		TEXT("dl.UI.ShellFit"), 1,
		TEXT("1 = Royal kit shell WBPs (dialogue, quest journal, paired invite) get a fixed size and place instead of covering the screen. 0 = off."));

	static const FName HostName(TEXT("DL_ShellFitScale"));

	static EHorizontalAlignment HAlignFor(float A)
	{
		return A < 0.25f ? HAlign_Left : (A > 0.75f ? HAlign_Right : HAlign_Center);
	}
	static EVerticalAlignment VAlignFor(float A)
	{
		return A < 0.25f ? VAlign_Top : (A > 0.75f ? VAlign_Bottom : VAlign_Center);
	}
}

bool DLShellFit::IsRoyalShell(const UUserWidget* Widget)
{
	if (!Widget || !Widget->WidgetTree)
	{
		return false;
	}
	const UPanelWidget* Root = Cast<UPanelWidget>(Widget->WidgetTree->RootWidget);
	if (!Root || Root->GetFName() != FName(TEXT("DL_Root")))
	{
		return false;
	}
	for (int32 i = 0; i < Root->GetChildrenCount(); ++i)
	{
		if (Cast<USizeBox>(Root->GetChildAt(i)))
		{
			return false; // hand-made layout: its own SizeBox decides the size
		}
	}
	return true;
}

// playtest_8dec_b (8 Dec): the old version moved the widget's viewport slot (position, anchors, alignment, desired size).
// In the packaged build the anchors ended at (0,0) while the 0.5 alignment stayed, so the journal sat centred on the top
// left corner of the screen and only its bottom right quarter showed (Whitie's J screenshot). The viewport slot is now
// never touched: the widget keeps covering the screen, and its content is moved into a sized box placed inside DL_Root:
//     DL_Root (Overlay, hit-test invisible)
//       DL_ShellFitScale (ScaleBox, ScaleToFit, DownOnly, fills the screen minus a margin)
//         SizeBox (Size)  ->  Overlay holding everything DL_Root held before (same slot padding/alignment)
// The ScaleBox shrinks the window on small screens or high UI scale, so it is never cut off. Runs once per widget.
bool DLShellFit::FitIfShell(UUserWidget* Widget, const FVector2D& Size, const FVector2D& Anchor, const FVector2D& Alignment)
{
	using namespace DLShellFitPrivate;
	if (CVarShellFit.GetValueOnGameThread() == 0 || !Widget || !Widget->WidgetTree)
	{
		return false;
	}
	UOverlay* Root = Cast<UOverlay>(Widget->WidgetTree->RootWidget);
	if (Root && Root->GetFName() == FName(TEXT("DL_Root")))
	{
		for (int32 i = 0; i < Root->GetChildrenCount(); ++i)
		{
			if (UWidget* C = Root->GetChildAt(i); C && C->GetFName() == HostName)
			{
				return true; // already fitted
			}
		}
	}
	if (!Root || !IsRoyalShell(Widget))
	{
		return false;
	}

	UScaleBox* Scale = Widget->WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), HostName);
	Scale->SetStretch(EStretch::ScaleToFit);
	Scale->SetStretchDirection(EStretchDirection::DownOnly);
	Scale->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	USizeBox* Box = Widget->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("DL_ShellFitSize"));
	Box->SetWidthOverride(Size.X);
	Box->SetHeightOverride(Size.Y);
	Box->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	UOverlay* Inner = Widget->WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("DL_ShellFitBody"));
	Inner->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	// Move DL_Root's children (fill image, title, body, close button ...) into the sized overlay, keeping their slots.
	struct FMoved { UWidget* W; FMargin Pad; EHorizontalAlignment H; EVerticalAlignment V; };
	TArray<FMoved> Moved;
	while (Root->GetChildrenCount() > 0)
	{
		UWidget* C = Root->GetChildAt(0);
		FMoved M{ C, FMargin(0.f), HAlign_Fill, VAlign_Fill };
		if (const UOverlaySlot* S = Cast<UOverlaySlot>(C ? C->Slot : nullptr))
		{
			M.Pad = S->GetPadding(); M.H = S->GetHorizontalAlignment(); M.V = S->GetVerticalAlignment();
		}
		Root->RemoveChildAt(0);
		if (C) Moved.Add(M);
	}
	for (const FMoved& M : Moved)
	{
		if (UOverlaySlot* S = Inner->AddChildToOverlay(M.W))
		{
			S->SetPadding(M.Pad); S->SetHorizontalAlignment(M.H); S->SetVerticalAlignment(M.V);
		}
	}
	Box->AddChild(Inner);
	if (UScaleBoxSlot* SS = Cast<UScaleBoxSlot>(Scale->AddChild(Box)))
	{
		SS->SetHorizontalAlignment(HAlignFor(Anchor.X));
		SS->SetVerticalAlignment(VAlignFor(Anchor.Y));
	}
	if (UOverlaySlot* RS = Root->AddChildToOverlay(Scale))
	{
		RS->SetHorizontalAlignment(HAlign_Fill);
		RS->SetVerticalAlignment(VAlign_Fill);
		// Margin from the screen edge; an anchor near an edge (dialogue at 0.92) keeps that distance from it.
		const float Edge = 24.f;
		const float Bottom = Anchor.Y > 0.75f ? FMath::Max(Edge, (1.f - Anchor.Y) * 1080.f) : Edge;
		const float Top = Anchor.Y < 0.25f ? FMath::Max(Edge, Anchor.Y * 1080.f) : Edge;
		RS->SetPadding(FMargin(Edge, Top, Edge, Bottom));
	}
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible); // the empty screen around the window lets clicks through

	// The widget itself covers the whole screen again (undo anything an older build or Blueprint set on the slot).
	if (UGameViewportSubsystem* VP = UGameViewportSubsystem::Get())
	{
		if (VP->IsWidgetAdded(Widget))
		{
			FGameViewportWidgetSlot Slot = VP->GetWidgetSlot(Widget);
			Slot.Anchors = FAnchors(0.f, 0.f, 1.f, 1.f);
			Slot.Offsets = FMargin(0.f);
			Slot.Alignment = FVector2D::ZeroVector;
			VP->SetWidgetSlot(Widget, Slot);
		}
	}
	(void)Alignment; // the pivot follows the anchor side (left/centre/right, top/centre/bottom)
	return true;
}
