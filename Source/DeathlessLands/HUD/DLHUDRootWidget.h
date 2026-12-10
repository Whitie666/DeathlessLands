// DeathlessLands - WBP_HUDRoot parent. Creates every HUD part from UDLHUDSettings::ElementClasses into one canvas,
// places them from the layout, keeps them on screen, and runs HUD edit mode (mouse, keyboard and gamepad).
//
// UMG hierarchy (WBP_HUDRoot):
//   Overlay
//    ├─ EditBackdrop   (Border, dark 55% + 20 px grid material M_HUD_EditGrid; Collapsed outside edit mode)
//    ├─ ElementCanvas  (CanvasPanel, fills the screen)          <- required
//    └─ EditHeader     (top-centre pill "HUD EDIT MODE · drag to move ..."; optional)
// Add it to the viewport from your HUD class / PlayerController (one instance per local player, ZOrder 0).
// Windows (character, inventory, map) go into the CommonUI window layer above it, not into this canvas.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HUD/DLHUDTypes.h"
#include "DLHUDRootWidget.generated.h"

class UCanvasPanel;
class UDLHUDElementWidget;
class UDLHUDEditPanelWidget;
class UDLHUDSubsystem;

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLHUDRootWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "HUD") UDLHUDElementWidget* GetElementWidget(EDLHUDElement Element) const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;
	virtual FReply NativeOnAnalogValueChanged(const FGeometry& Geometry, const FAnalogInputEvent& AnalogEvent) override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;
	// hud_edit_input: while editing, every click / wheel that no HUD part takes is eaten here (never an attack).
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual FReply NativeOnKeyUp(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;

	/** Restore the game's input mode after edit mode (default: Game only, cursor hidden). Override in BP if a window is open. */
	UFUNCTION(BlueprintNativeEvent, Category = "HUD") void RestoreGameInputMode();

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCanvasPanel> ElementCanvas;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> EditBackdrop;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> EditHeader;

private:
	UFUNCTION() void HandleLayoutChanged(EDLHUDElement Element);
	UFUNCTION() void HandleLayoutReloaded();
	UFUNCTION() void HandleEditModeChanged(bool bEditing);
	UFUNCTION() void HandleSelectionChanged(EDLHUDElement Selected);

	void CreateElements();
	void PlaceElement(UDLHUDElementWidget* Widget, const FDLHUDElementLayout& Layout);
	void ApplyAll();
	/** One frame after a layout change: push parts that ended up off screen back inside (never while dragging). */
	void ScheduleClamp();
	void ClampToScreen();
	void NudgeSelected(const FVector2D& Delta, float ScaleDelta = 0.f);
	void SelectNext(int32 Direction);

	UPROPERTY() TMap<EDLHUDElement, TObjectPtr<UDLHUDElementWidget>> Elements;
	UPROPERTY() TObjectPtr<UDLHUDEditPanelWidget> EditPanel;
	/** hud_menus_help: native Royal edit panel (Slate, in the game viewport) used instead of WBP_HUDEditPanel. */
	TSharedPtr<class SWidget> NativeEditPanel;
	void ShowNativeEditPanel(bool bShow);
	TWeakObjectPtr<UDLHUDSubsystem> HUD;
	bool bClampScheduled = false;
	/** Gamepad left stick while editing (ticks only in edit mode; Tick is otherwise off). */
	FVector2D StickMove = FVector2D::ZeroVector;

	// hud_edit_input: UI-only input while editing; game input comes back on Save / Cancel / Esc / destruct.
	void BeginEditInput(APlayerController* PC);
	void EndEditInput();
	bool IsEditingNow() const;
	/** Visibility of this root and every panel between it and ElementCanvas before edit mode (restored after). */
	TArray<TPair<TWeakObjectPtr<UWidget>, ESlateVisibility>> SavedHitTest;
	TWeakObjectPtr<APawn> LockedPawn;
	bool bEditInputActive = false;
};
