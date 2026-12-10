// DeathlessLands - base class of every movable HUD part. Handles layout (opacity, scale, frame on/off, visibility rules)
// and HUD edit mode (drag to move, corner to resize, click to select). Children only draw their own content.
//
// UMG: make WBP_<Part> with one of the C++ children as parent. Optional named widgets this base uses:
//   EditOverlay   - dashed outline + name tag, shown only in edit mode (hit-test invisible)
//   ResizeHandle  - small gold square bottom-right, shown only in edit mode
//   Frame         - the royal frame / backdrop, hidden when the player turns "Frame and title" off
//   EditNameText  - UTextBlock in the name tag, filled with DisplayName
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HUD/DLHUDTypes.h"
#include "DLHUDElementWidget.generated.h"

class UDLHUDSubsystem;
class UAbilitySystemComponent;
class UTextBlock;
class APawn;

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLHUDElementWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Which part this is (sets the ini section and the default layout). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	EDLHUDElement Element = EDLHUDElement::Vitals;

	/** Name in the edit-mode tag and the edit panel title. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "HUD")
	FText DisplayName;

	/** Called once by the root right after creation. */
	void InitElement(UDLHUDSubsystem* InHUD);

	/** Root applies position/anchor; this applies the rest (scale, opacity, frame, bar options). */
	virtual void ApplyLayout(const FDLHUDElementLayout& Layout);
	const FDLHUDElementLayout& GetCurrentLayout() const { return CurrentLayout; }

	/** Content rule on top of the layout's own visibility (target frame only with a target, revive only when downed...). */
	virtual bool WantsContentVisible() const { return true; }
	/** Re-evaluate visibility (layout, combat, edit mode, content). */
	void RefreshVisibility();

	void SetEditMode(bool bEditing);
	void SetSelected(bool bSelected);

	/** Edit mode drag is running (root skips its clamp pass until release). */
	bool IsDragging() const { return DragMode != EDragMode::None; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	/** hud_edit_input: edit mode grabs the click before inner widgets (slots, potion squares, buttons) can eat it. */
	virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual FReply NativeOnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual FReply NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;
	virtual FReply NativeOnMouseWheel(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;   // hud_menus_help: wheel = size

	/** The hero pawn changed (spawn, respawn after the free revive, possession). Rebind attribute delegates here. */
	virtual void NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* ASC) {}
	/** Edit mode toggled: show placeholder content so an empty part can still be placed. */
	virtual void NativeEditModeChanged(bool bEditing) {}

	UFUNCTION(BlueprintImplementableEvent, Category = "HUD") void OnLayoutApplied(const FDLHUDElementLayout& Layout);
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD") void OnEditModeChanged(bool bEditing);
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD") void OnSelectedChanged(bool bNowSelected);

	UDLHUDSubsystem* GetHUD() const { return HUD.Get(); }
	UAbilitySystemComponent* GetHeroASC() const;
	bool IsEditing() const { return bEditMode; }

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> EditOverlay;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> ResizeHandle;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> Frame;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> EditNameText;

	FDLHUDElementLayout CurrentLayout;

private:
	UFUNCTION() void HandleHeroChanged(APawn* Hero, UAbilitySystemComponent* ASC);
	UFUNCTION() void HandleCombatChanged(bool bInCombat);

	enum class EDragMode : uint8 { None, Move, Resize };
	EDragMode DragMode = EDragMode::None;
	FVector2D DragStartMouse = FVector2D::ZeroVector;   // absolute (desktop px)
	FDLHUDElementLayout DragStartLayout;
	FVector2D DragStartSize = FVector2D::ZeroVector;    // local size at drag start

	TWeakObjectPtr<UDLHUDSubsystem> HUD;
	bool bEditMode = false;
	bool bSelected = false;
};
