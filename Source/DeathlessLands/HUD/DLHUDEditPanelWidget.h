// DeathlessLands - the options panel on the right in HUD edit mode (mockup 10 / hud mockup 05).
// Every button in WBP_HUDEditPanel calls one of the BlueprintCallable functions below; the panel keeps itself in sync
// with the selected part's layout and shows the ini text that will be saved.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "HUD/DLHUDTypes.h"
#include "DLHUDEditPanelWidget.generated.h"

class UDLHUDSubsystem;
class UTextBlock;
class USlider;
class UComboBoxString;

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLHUDEditPanelWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void BindToHUD(UDLHUDSubsystem* InHUD);
	void SetSelectedElement(EDLHUDElement Element, const FText& Name);
	void RefreshFromLayout();

	// ---- options for the selected part (buttons/sliders call these) ----
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void SetColumns(int32 Columns);
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void SetScale(float Scale);
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void SetOpacity(float Opacity);
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void SetSlotSpacing(float Spacing);
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void SetAnchor(EDLHUDAnchor Anchor);
	/** Flip a bool option by its property name: bVisible, bLocked, bHideOutOfCombat, bShowFrame, bShowKeyLabels,
	 *  bShowCooldownNumbers, bShowEmptySlots, bRotateMap, bShowTimers. */
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void SetOption(FName BoolOption, bool bValue);
	UFUNCTION(BlueprintPure, Category = "HUD Edit") bool GetOption(FName BoolOption) const;
	UFUNCTION(BlueprintPure, Category = "HUD Edit") FDLHUDElementLayout GetSelectedLayout() const;
	UFUNCTION(BlueprintPure, Category = "HUD Edit") EDLHUDElement GetSelected() const { return Selected; }
	/** Which option groups apply to the selected part (bars get layout/spacing/key labels, minimap rotate, ...). */
	UFUNCTION(BlueprintPure, Category = "HUD Edit") bool IsBar() const;
	UFUNCTION(BlueprintPure, Category = "HUD Edit") bool HasStatusIcons() const;

	// ---- bottom buttons ----
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void Save();
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void Cancel();
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void ResetThis();
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void ResetAll();
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void SwitchProfile(const FString& Name);
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void OpenConfigFolder();
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void CopyLayout();
	UFUNCTION(BlueprintCallable, Category = "HUD Edit") void PasteLayout();

protected:
	virtual void NativeDestruct() override;

	/** Fill toggles and highlight the active preset buttons in BP. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD Edit") void OnRefresh(EDLHUDElement Element, const FDLHUDElementLayout& Layout);
	/** Toast text ("Layout copied", "Clipboard has no layout"). */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD Edit") void ShowToast(const FText& Message);

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> PositionText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> FilePathText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> PreviewText;     // monospace ini preview
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<USlider> OpacitySlider;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<USlider> SpacingSlider;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UComboBoxString> ProfileCombo;

private:
	void ModifyLayout(TFunctionRef<void(FDLHUDElementLayout&)> Fn);

	TWeakObjectPtr<UDLHUDSubsystem> HUD;
	EDLHUDElement Selected = EDLHUDElement::SkillBar;
};
