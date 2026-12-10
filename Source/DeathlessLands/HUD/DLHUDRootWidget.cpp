// DeathlessLands - see header.

#include "HUD/DLHUDRootWidget.h"
#include "HUD/DLQuickPotions.h"   // hud_round2
#include "HUD/DLHUDElementWidget.h"
#include "HUD/DLHUDEditPanelWidget.h"
#include "HUD/DLHUDSettings.h"
#include "HUD/DLHUDSubsystem.h"
#include "HUD/SDLHUDEditPanel.h"          // hud_menus_help
#include "Engine/GameViewportClient.h"   // hud_menus_help
#include "Engine/Engine.h"               // hud_menus_help
#include "HAL/IConsoleManager.h"         // hud_menus_help
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"           // hud_edit_input
#include "Components/PanelWidget.h"      // hud_edit_input
#include "TimerManager.h"
#include "Framework/Application/SlateApplication.h"   // hud_edit_input

namespace DLHUDRootPrivate
{
	static FVector2D AnchorFraction(EDLHUDAnchor A)
	{
		const int32 i = static_cast<int32>(A);
		return FVector2D((i % 3) * 0.5, (i / 3) * 0.5);
	}
	static constexpr float StickSpeed = 600.f;  // reference px per second at full stick
	static constexpr float StickDeadZone = 0.2f;

	// hud_menus_help: WBP_HUDEditPanel had no wired buttons and no size control; the native panel replaces it.
	static TAutoConsoleVariable<int32> CVarNativeEditPanel(
		TEXT("dl.HUD.NativeEditPanel"), 1,
		TEXT("1 = HUD edit mode shows the native Royal edit panel (size, opacity, show/lock, reset, save). 0 = WBP_HUDEditPanel."));
	static FText PartName(EDLHUDElement E)
	{
		switch (E)
		{
		case EDLHUDElement::Vitals:          return NSLOCTEXT("DLHUDEditPanel", "PVitals", "Health and mana");
		case EDLHUDElement::SkillBar:        return NSLOCTEXT("DLHUDEditPanel", "PSkillBar", "Skill bar");
		case EDLHUDElement::RelicBar:        return NSLOCTEXT("DLHUDEditPanel", "PRelicBar", "Relic bar");
		case EDLHUDElement::CastBar:         return NSLOCTEXT("DLHUDEditPanel", "PCastBar", "Cast bar");
		case EDLHUDElement::TargetFrame:     return NSLOCTEXT("DLHUDEditPanel", "PTarget", "Target");
		case EDLHUDElement::PartyFrames:     return NSLOCTEXT("DLHUDEditPanel", "PParty", "Party");
		case EDLHUDElement::AllianceFrames:  return NSLOCTEXT("DLHUDEditPanel", "PAlliance", "Alliance");
		case EDLHUDElement::Buffs:           return NSLOCTEXT("DLHUDEditPanel", "PBuffs", "Buffs");
		case EDLHUDElement::Debuffs:         return NSLOCTEXT("DLHUDEditPanel", "PDebuffs", "Debuffs");
		case EDLHUDElement::Minimap:         return NSLOCTEXT("DLHUDEditPanel", "PMinimap", "Minimap");
		case EDLHUDElement::PotionSlot:      return NSLOCTEXT("DLHUDEditPanel", "PPotions", "Potions");
		case EDLHUDElement::ReviveCountdown: return NSLOCTEXT("DLHUDEditPanel", "PRevive", "Revive countdown");
		case EDLHUDElement::DPSMeter:        return NSLOCTEXT("DLHUDEditPanel", "PDPS", "DPS meter");
		case EDLHUDElement::QuestTracker:    return NSLOCTEXT("DLHUDEditPanel", "PQuests", "Quest tracker");
		case EDLHUDElement::Chat:            return NSLOCTEXT("DLHUDEditPanel", "PChat", "Chat");
		default:                             return FText::GetEmpty();
		}
	}
}

// ----------------------------------------------------------------------------- lifetime

void UDLHUDRootWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);

	UDLHUDSubsystem* H = UDLHUDSubsystem::Get(GetOwningPlayer());
	HUD = H;
	if (!H || !ElementCanvas)
	{
		UE_LOG(LogDLHUD, Error, TEXT("HUD root: no local player subsystem or ElementCanvas missing in %s."), *GetClass()->GetName());
		return;
	}
	H->BindToPlayerController(GetOwningPlayer());
	H->OnLayoutChanged.AddUniqueDynamic(this, &UDLHUDRootWidget::HandleLayoutChanged);
	H->OnLayoutReloaded.AddUniqueDynamic(this, &UDLHUDRootWidget::HandleLayoutReloaded);
	H->OnEditModeChanged.AddUniqueDynamic(this, &UDLHUDRootWidget::HandleEditModeChanged);
	H->OnSelectionChanged.AddUniqueDynamic(this, &UDLHUDRootWidget::HandleSelectionChanged);

	if (EditBackdrop) { EditBackdrop->SetVisibility(ESlateVisibility::Collapsed); }
	if (EditHeader) { EditHeader->SetVisibility(ESlateVisibility::Collapsed); }

	CreateElements();
	ApplyAll();
}

void UDLHUDRootWidget::NativeDestruct()
{
	if (UDLHUDSubsystem* H = HUD.Get())
	{
		H->OnLayoutChanged.RemoveDynamic(this, &UDLHUDRootWidget::HandleLayoutChanged);
		H->OnLayoutReloaded.RemoveDynamic(this, &UDLHUDRootWidget::HandleLayoutReloaded);
		H->OnEditModeChanged.RemoveDynamic(this, &UDLHUDRootWidget::HandleEditModeChanged);
		H->OnSelectionChanged.RemoveDynamic(this, &UDLHUDRootWidget::HandleSelectionChanged);
		if (H->IsEditing())
		{
			H->EndEditMode(true);
		}
	}
	if (bEditInputActive)   // hud_edit_input: handlers are unbound above, so give input back here
	{
		EndEditInput();
		RestoreGameInputMode();
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
	}
	Elements.Reset();   // widgets are owned by the canvas; dropping refs lets GC take them with the root
	EditPanel = nullptr;
	ShowNativeEditPanel(false);   // hud_menus_help
	Super::NativeDestruct();
}

void UDLHUDRootWidget::CreateElements()
{
	const UDLHUDSettings* Settings = UDLHUDSettings::Get();
	for (const TPair<EDLHUDElement, TSoftClassPtr<UDLHUDElementWidget>>& Pair : Settings->ElementClasses)
	{
		TSubclassOf<UDLHUDElementWidget> Class = Pair.Value.LoadSynchronous(); // once per HUD creation
		if (Pair.Key == EDLHUDElement::PotionSlot && UDLQuickPotionsWidget::IsEnabled())
		{
			Class = UDLQuickPotionsWidget::StaticClass();   // hud_round2: two native potion squares (Z / X) instead of the count-only slot
		}
		if (!Class)
		{
			continue;
		}
		UDLHUDElementWidget* W = CreateWidget<UDLHUDElementWidget>(this, Class);
		if (!W)
		{
			continue;
		}
		W->Element = Pair.Key; // the map key wins over the class default
		UCanvasPanelSlot* CanvasSlot = ElementCanvas->AddChildToCanvas(W);
		CanvasSlot->SetAutoSize(true);
		CanvasSlot->SetZOrder(static_cast<int32>(Pair.Key));
		W->InitElement(HUD.Get());
		Elements.Add(Pair.Key, W);
	}
	UE_LOG(LogDLHUD, Log, TEXT("HUD root created %d parts."), Elements.Num());
}

UDLHUDElementWidget* UDLHUDRootWidget::GetElementWidget(EDLHUDElement Element) const
{
	const TObjectPtr<UDLHUDElementWidget>* Found = Elements.Find(Element);
	return Found ? Found->Get() : nullptr;
}

// ----------------------------------------------------------------------------- layout

void UDLHUDRootWidget::PlaceElement(UDLHUDElementWidget* Widget, const FDLHUDElementLayout& Layout)
{
	UCanvasPanelSlot* CanvasSlot = Widget ? Cast<UCanvasPanelSlot>(Widget->Slot) : nullptr;
	if (!CanvasSlot)
	{
		return;
	}
	const FVector2D A = DLHUDRootPrivate::AnchorFraction(Layout.Anchor);
	CanvasSlot->SetAnchors(FAnchors(A.X, A.Y));
	CanvasSlot->SetAlignment(A);
	CanvasSlot->SetPosition(Layout.Position);
	Widget->ApplyLayout(Layout);
}

void UDLHUDRootWidget::ApplyAll()
{
	const UDLHUDSubsystem* H = HUD.Get();
	if (!H)
	{
		return;
	}
	for (const TPair<EDLHUDElement, TObjectPtr<UDLHUDElementWidget>>& Pair : Elements)
	{
		PlaceElement(Pair.Value, H->GetLayout(Pair.Key));
	}
	ScheduleClamp();
}

void UDLHUDRootWidget::HandleLayoutChanged(EDLHUDElement Element)
{
	if (const UDLHUDSubsystem* H = HUD.Get())
	{
		PlaceElement(GetElementWidget(Element), H->GetLayout(Element));
		ScheduleClamp();
		if (EditPanel)
		{
			EditPanel->RefreshFromLayout();
		}
	}
}

void UDLHUDRootWidget::HandleLayoutReloaded()
{
	ApplyAll();
	if (EditPanel)
	{
		EditPanel->RefreshFromLayout();
	}
}

void UDLHUDRootWidget::ScheduleClamp()
{
	UWorld* World = GetWorld();
	if (bClampScheduled || !World)
	{
		return;
	}
	bClampScheduled = true;
	World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		bClampScheduled = false;
		ClampToScreen();
	}));
}

void UDLHUDRootWidget::ClampToScreen()
{
	UDLHUDSubsystem* H = HUD.Get();
	if (!H || !ElementCanvas)
	{
		return;
	}
	const FVector2D Screen = ElementCanvas->GetCachedGeometry().GetLocalSize();
	if (Screen.X < 100.0 || Screen.Y < 100.0)
	{
		return; // not laid out yet
	}
	for (const TPair<EDLHUDElement, TObjectPtr<UDLHUDElementWidget>>& Pair : Elements)
	{
		UDLHUDElementWidget* W = Pair.Value;
		if (!W || W->IsDragging() || W->GetVisibility() == ESlateVisibility::Collapsed)
		{
			continue;
		}
		const FDLHUDElementLayout L = H->GetLayout(Pair.Key);
		const FVector2D Size = W->GetDesiredSize() * L.Scale;
		const FVector2D A = DLHUDRootPrivate::AnchorFraction(L.Anchor);
		// Top-left of the scaled element in canvas space
		const FVector2D TopLeft = Screen * A + L.Position - Size * A;
		const FVector2D Min(0, 0);
		const FVector2D Max = Screen - Size;
		const FVector2D Clamped(FMath::Clamp(TopLeft.X, Min.X, FMath::Max(Min.X, Max.X)), FMath::Clamp(TopLeft.Y, Min.Y, FMath::Max(Min.Y, Max.Y)));
		if (!Clamped.Equals(TopLeft, 0.5))
		{
			FDLHUDElementLayout Fixed = L;
			Fixed.Position += Clamped - TopLeft;
			H->SetLayout(Pair.Key, Fixed, /*bSaveNow*/ false); // broadcasts -> PlaceElement; clamp converges in one pass
		}
	}
}

// ----------------------------------------------------------------------------- edit mode

void UDLHUDRootWidget::HandleEditModeChanged(bool bEditing)
{
	APlayerController* PC = GetOwningPlayer();
	if (EditBackdrop) { EditBackdrop->SetVisibility(bEditing ? ESlateVisibility::Visible : ESlateVisibility::Collapsed); }
	if (EditHeader) { EditHeader->SetVisibility(bEditing ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed); }

	for (const TPair<EDLHUDElement, TObjectPtr<UDLHUDElementWidget>>& Pair : Elements)
	{
		Pair.Value->SetEditMode(bEditing);
	}

	const bool bNativePanel = DLHUDRootPrivate::CVarNativeEditPanel.GetValueOnGameThread() != 0;   // hud_menus_help
	if (bNativePanel && EditHeader) { EditHeader->SetVisibility(ESlateVisibility::Collapsed); }    // the native panel has the hints
	ShowNativeEditPanel(bEditing && bNativePanel);
	if (bEditing)
	{
		if (!EditPanel && !bNativePanel)
		{
			if (TSubclassOf<UDLHUDEditPanelWidget> PanelClass = UDLHUDSettings::Get()->EditPanelClass.LoadSynchronous())
			{
				EditPanel = CreateWidget<UDLHUDEditPanelWidget>(this, PanelClass);
				UCanvasPanelSlot* PanelSlot = ElementCanvas->AddChildToCanvas(EditPanel);
				PanelSlot->SetAutoSize(true);
				// Left of screen centre: the default layout keeps that area free, so the panel covers no HUD part.
				PanelSlot->SetAnchors(FAnchors(0.5f, 0.5f));
				PanelSlot->SetAlignment(FVector2D(0.5, 0.5));
				PanelSlot->SetPosition(FVector2D(-470, 60));
				PanelSlot->SetZOrder(1000);
			}
		}
		if (EditPanel)
		{
			EditPanel->SetVisibility(ESlateVisibility::Visible);
			EditPanel->BindToHUD(HUD.Get());
		}
		HandleSelectionChanged(HUD.IsValid() ? HUD->GetSelectedElement() : EDLHUDElement::SkillBar);
		BeginEditInput(PC);   // hud_edit_input: UI only, hero input off, parts hit-testable
		SetKeyboardFocus();
	}
	else
	{
		if (EditPanel)
		{
			EditPanel->SetVisibility(ESlateVisibility::Collapsed); // kept (small) for the next edit session
		}
		StickMove = FVector2D::ZeroVector;
		EndEditInput();   // hud_edit_input: hero input back on, old hit-test restored
		RestoreGameInputMode();
	}
}

// ----------------------------------------------------------------------------- hud_edit_input

bool UDLHUDRootWidget::IsEditingNow() const
{
	return bEditInputActive || (HUD.IsValid() && HUD->IsEditing());
}

void UDLHUDRootWidget::BeginEditInput(APlayerController* PC)
{
	if (!bEditInputActive)
	{
		// The WBP root overlay / canvas may be HitTestInvisible (HUD never takes clicks in play), which also hides
		// every child from the mouse: that is why parts could not be dragged. Open the chain from the canvas up to
		// this root for the edit session; the root itself becomes Visible so empty screen space eats the click.
		SavedHitTest.Reset();
		for (UWidget* W = ElementCanvas; W; W = W->GetParent())
		{
			SavedHitTest.Emplace(W, W->GetVisibility());
			if (W->GetVisibility() == ESlateVisibility::HitTestInvisible)
			{
				W->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			}
		}
		SavedHitTest.Emplace(this, GetVisibility());
		SetVisibility(ESlateVisibility::Visible);
		bEditInputActive = true;
	}
	if (!PC)
	{
		return;
	}
	PC->FlushPressedKeys();   // a held W / mouse button must not keep running or attacking
	if (APawn* Pawn = PC->GetPawn())
	{
		if (!LockedPawn.IsValid())
		{
			Pawn->DisableInput(PC);
			LockedPawn = Pawn;
		}
	}
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	PC->SetShowMouseCursor(true);
}

void UDLHUDRootWidget::EndEditInput()
{
	for (int32 i = SavedHitTest.Num() - 1; i >= 0; --i)
	{
		if (UWidget* W = SavedHitTest[i].Key.Get())
		{
			W->SetVisibility(SavedHitTest[i].Value);
		}
	}
	SavedHitTest.Reset();
	bEditInputActive = false;
	APlayerController* PC = GetOwningPlayer();
	if (APawn* Pawn = LockedPawn.Get())
	{
		if (PC)
		{
			Pawn->EnableInput(PC);
		}
	}
	LockedPawn.Reset();
	if (PC)
	{
		PC->FlushPressedKeys();   // no stuck keys from the edit session
	}
}

FReply UDLHUDRootWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (IsEditingNow())
	{
		SetKeyboardFocus();
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
}

FReply UDLHUDRootWidget::NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	return IsEditingNow() ? FReply::Handled() : Super::NativeOnMouseButtonUp(Geometry, MouseEvent);
}

FReply UDLHUDRootWidget::NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	return IsEditingNow() ? FReply::Handled() : Super::NativeOnMouseButtonDoubleClick(Geometry, MouseEvent);
}

FReply UDLHUDRootWidget::NativeOnMouseWheel(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	return IsEditingNow() ? FReply::Handled() : Super::NativeOnMouseWheel(Geometry, MouseEvent);   // no camera zoom
}

FReply UDLHUDRootWidget::NativeOnKeyUp(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	return IsEditingNow() ? FReply::Handled() : Super::NativeOnKeyUp(Geometry, KeyEvent);
}

void UDLHUDRootWidget::ShowNativeEditPanel(bool bShow)
{
	// hud_menus_help: the panel lives in the game viewport above the HUD (Z 90, under the pause menu at 100).
	UGameViewportClient* GVC = GEngine ? GEngine->GameViewport : nullptr;
	if (!bShow)
	{
		if (NativeEditPanel.IsValid() && GVC)
		{
			GVC->RemoveViewportWidgetContent(NativeEditPanel.ToSharedRef());
		}
		NativeEditPanel.Reset();
		return;
	}
	if (NativeEditPanel.IsValid() || !GVC)
	{
		return;
	}
	TWeakObjectPtr<UDLHUDRootWidget> WeakThis(this);
	NativeEditPanel = SNew(SDLHUDEditPanel)
		.HUD(HUD)
		.OnCycle([WeakThis](int32 Dir) { if (WeakThis.IsValid()) { WeakThis->SelectNext(Dir); } })
		.NameOf([WeakThis](EDLHUDElement E) -> FText
		{
			const UDLHUDElementWidget* W = WeakThis.IsValid() ? WeakThis->GetElementWidget(E) : nullptr;
			return (W && !W->DisplayName.IsEmpty()) ? W->DisplayName : DLHUDRootPrivate::PartName(E);
		});
	GVC->AddViewportWidgetContent(NativeEditPanel.ToSharedRef(), 90);
}

void UDLHUDRootWidget::RestoreGameInputMode_Implementation()
{
	if (APlayerController* PC = GetOwningPlayer())
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->SetShowMouseCursor(false);
	}
}

void UDLHUDRootWidget::HandleSelectionChanged(EDLHUDElement Selected)
{
	for (const TPair<EDLHUDElement, TObjectPtr<UDLHUDElementWidget>>& Pair : Elements)
	{
		Pair.Value->SetSelected(Pair.Key == Selected);
	}
	if (EditPanel)
	{
		const UDLHUDElementWidget* W = GetElementWidget(Selected);
		EditPanel->SetSelectedElement(Selected, W ? W->DisplayName : FText::GetEmpty());
	}
}

void UDLHUDRootWidget::NudgeSelected(const FVector2D& Delta, float ScaleDelta)
{
	UDLHUDSubsystem* H = HUD.Get();
	if (!H)
	{
		return;
	}
	const EDLHUDElement E = H->GetSelectedElement();
	FDLHUDElementLayout L = H->GetLayout(E);
	if (L.bLocked)
	{
		return;
	}
	L.Position += Delta;
	L.Scale += ScaleDelta;
	L.Sanitize();
	H->SetLayout(E, L, false);
}

void UDLHUDRootWidget::SelectNext(int32 Direction)
{
	UDLHUDSubsystem* H = HUD.Get();
	if (!H || Elements.Num() == 0)
	{
		return;
	}
	TArray<EDLHUDElement> Keys;
	Elements.GetKeys(Keys);
	Keys.Sort();
	const int32 Cur = Keys.IndexOfByKey(H->GetSelectedElement());
	const int32 Next = (FMath::Max(Cur, 0) + Direction + Keys.Num()) % Keys.Num();
	H->SelectElement(Keys[Next]);
}

FReply UDLHUDRootWidget::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	UDLHUDSubsystem* H = HUD.Get();
	if (!H || !H->IsEditing())
	{
		return Super::NativeOnKeyDown(Geometry, KeyEvent);
	}
	const FKey Key = KeyEvent.GetKey();
	const float Step = KeyEvent.IsShiftDown() ? UDLHUDSettings::Get()->GridSize : 1.f;

	// Keyboard: arrows nudge 1 px (Shift = one grid cell), Tab cycles parts, Esc leaves (keeps changes).
	// Gamepad:  D-pad nudges, LB/RB cycle parts, LT/RT scale, A lock/unlock, X reset this, Y save & leave, B cancel.
	if (Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left)   { NudgeSelected(FVector2D(-Step, 0)); return FReply::Handled(); }
	if (Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right) { NudgeSelected(FVector2D(Step, 0));  return FReply::Handled(); }
	if (Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up)       { NudgeSelected(FVector2D(0, -Step)); return FReply::Handled(); }
	if (Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down)   { NudgeSelected(FVector2D(0, Step));  return FReply::Handled(); }
	if (Key == EKeys::Tab)                         { SelectNext(KeyEvent.IsShiftDown() ? -1 : 1); return FReply::Handled(); }
	if (Key == EKeys::Gamepad_RightShoulder)       { SelectNext(1);  return FReply::Handled(); }
	if (Key == EKeys::Gamepad_LeftShoulder)        { SelectNext(-1); return FReply::Handled(); }
	if (Key == EKeys::Gamepad_RightTrigger || Key == EKeys::Add || Key == EKeys::Equals)       { NudgeSelected(FVector2D::ZeroVector, 0.05f);  return FReply::Handled(); }
	if (Key == EKeys::Gamepad_LeftTrigger || Key == EKeys::Subtract || Key == EKeys::Hyphen)   { NudgeSelected(FVector2D::ZeroVector, -0.05f); return FReply::Handled(); }
	if (Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		FDLHUDElementLayout L = H->GetLayout(H->GetSelectedElement());
		L.bLocked = !L.bLocked;
		H->SetLayout(H->GetSelectedElement(), L, false);
		return FReply::Handled();
	}
	if (Key == EKeys::Gamepad_FaceButton_Left)  { H->ResetElement(H->GetSelectedElement()); return FReply::Handled(); }
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Top || Key == EKeys::Gamepad_Special_Right) { H->EndEditMode(true); return FReply::Handled(); }
	if (Key == EKeys::Gamepad_FaceButton_Right) { H->EndEditMode(false); return FReply::Handled(); }
	return FReply::Handled(); // swallow everything else while editing (no skills fire)
}

FReply UDLHUDRootWidget::NativeOnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& AnalogEvent)
{
	const UDLHUDSubsystem* H = HUD.Get();
	if (!H || !H->IsEditing())
	{
		return Super::NativeOnAnalogValueChanged(Geometry, AnalogEvent);
	}
	const float V = FMath::Abs(AnalogEvent.GetAnalogValue()) < DLHUDRootPrivate::StickDeadZone ? 0.f : AnalogEvent.GetAnalogValue();
	if (AnalogEvent.GetKey() == EKeys::Gamepad_LeftX) { StickMove.X = V; return FReply::Handled(); }
	if (AnalogEvent.GetKey() == EKeys::Gamepad_LeftY) { StickMove.Y = -V; return FReply::Handled(); }
	return Super::NativeOnAnalogValueChanged(Geometry, AnalogEvent);
}

void UDLHUDRootWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
	// The widget class has "Tick Frequency: Auto"; this only does work in edit mode with the stick held.
	Super::NativeTick(Geometry, DeltaTime);
	// hud_edit_input: clicking a button of the native edit panel moves keyboard focus there; take it back so
	// Esc / arrows / Tab keep working (UI-only mode sends unhandled keys nowhere).
	if (bEditInputActive && !HasKeyboardFocus() && !HasFocusedDescendants()
		&& FSlateApplication::IsInitialized() && FSlateApplication::Get().GetPressedMouseButtons().Num() == 0)
	{
		SetKeyboardFocus();
	}
	if (!StickMove.IsNearlyZero() && HUD.IsValid() && HUD->IsEditing())
	{
		NudgeSelected(StickMove * DLHUDRootPrivate::StickSpeed * DeltaTime);
	}
}
