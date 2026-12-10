// DeathlessLands - mounts_pets pack (6 Dec 2026): the stable window, its mount cards and the pet frame (Royal UI look).
//   WBP_StableWindow -> UDLRoyalStableWindow  (F9 / keybind UI.Stable, or the STABLE button in the bag's Stable tab)
//   WBP_StableCard   -> UDLRoyalStableCard    (one mount in the list)
//   WBP_PetFrame     -> UDLRoyalPetFrame      (HUD: companion portrait, state, traits, ride / call buttons; Alt+drag moves it)
// Layouts are built from ui/royal-style/layouts/*.json by the Royal UI builder. Every binding is BindWidgetOptional.
// The widgets only ask the server (inventory and mount RPCs) and redraw on delegates.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Inventory/DLInventoryTypes.h"
#include "Traversal/DLTraversalTypes.h"
#include "DLStableWidgets.generated.h"

class UImage;
class UTextBlock;
class UButton;
class UVerticalBox;
class UPanelWidget;
class UEditableTextBox;
class UDLInventoryComponent;
class UDLMountComponent;

namespace DLStableUI
{
	/** Equipped mount first, then the Stable bag in cell order. */
	DEATHLESSLANDS_API TArray<FDLInventoryEntry> GatherMounts(const UDLInventoryComponent* Inv);
	DEATHLESSLANDS_API FText StateText(EDLMountState State);
	DEATHLESSLANDS_API FText TypeLine(const FDLMountInstance& Mount);
	/** Puts the mount portrait (live render target, else T_Icon_Mount texture) into an image. */
	DEATHLESSLANDS_API void SetPortrait(UImage* Image, const UObject* WorldContext, const FDLMountInstance& Mount);
	DEATHLESSLANDS_API UDLMountComponent* LocalMount(const UUserWidget* W);
	DEATHLESSLANDS_API UDLInventoryComponent* LocalInventory(const UUserWidget* W);
}

DECLARE_DELEGATE_OneParam(FDLStableCardClicked, const FGuid& /*EntryId*/);

/** WBP_StableCard. */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalStableCard : public UUserWidget
{
	GENERATED_BODY()
public:
	void SetMount(const FDLInventoryEntry& Entry, bool bEquipped, bool bSelected);
	const FGuid& GetEntryId() const { return EntryId; }
	FDLStableCardClicked OnPicked;

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CardButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> Portrait;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> RarityRim;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> SelectGlow;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> InfoText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> EquippedBadge;

protected:
	virtual void NativeConstruct() override;
	UFUNCTION() void HandleClicked();
	FGuid EntryId;
};

/** WBP_StableWindow. */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalStableWindow : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Stable") void Rebuild();
	UFUNCTION(BlueprintCallable, Category = "Stable") void Select(const FGuid& EntryId);
	/** Window shown / hidden by UDLStableSubsystem (starts / stops the 3D preview). */
	void OnShown(bool bShown);

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CountText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPanelWidget> MountList;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> EmptyText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> DetailPanel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> PreviewImage;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TypeText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> FlavorText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StateText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> StatsBox;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> TraitsBox;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> EquipButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> EquipText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> RideButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> RideText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> PetButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> PetText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> GaitButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> GaitText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UEditableTextBox> RenameBox;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> RenameButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ReleaseButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ReleaseText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ToastText;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geo, float DeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& Mouse) override;
	virtual FReply NativeOnMouseMove(const FGeometry& Geo, const FPointerEvent& Mouse) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geo, const FPointerEvent& Mouse) override;

	UFUNCTION() void OnInvChanged();
	UFUNCTION() void OnInvResult(EDLInvResult Result, const FText& Message);
	UFUNCTION() void OnMountState(EDLMountState NewState, EDLMountState OldState);
	UFUNCTION() void OnMountFailed(const FText& Reason);
	UFUNCTION() void OnClose();
	UFUNCTION() void OnEquip();
	UFUNCTION() void OnRide();
	UFUNCTION() void OnPet();
	UFUNCTION() void OnGait();
	UFUNCTION() void OnRename();
	UFUNCTION() void OnRenameCommitted(const FText& Text, ETextCommit::Type Method);
	UFUNCTION() void OnRelease();

	void BindSources();
	void UnbindSources();
	void RefreshDetail();
	void RefreshButtons();
	void Toast(const FText& Text);
	bool GetSelected(FDLInventoryEntry& Out) const;
	bool IsSelectedEquipped() const;
	void AddLine(UVerticalBox* Box, const FText& Text, const FLinearColor& Color, int32 Size);

	UPROPERTY(Transient) TArray<TObjectPtr<UDLRoyalStableCard>> CardPool;
	TWeakObjectPtr<UDLInventoryComponent> BoundInv;
	TWeakObjectPtr<UDLMountComponent> BoundMount;
	FGuid SelectedId;
	FGuid ReleaseArmedId;
	float ReleaseArmedLeft = 0.f;
	float ToastLeft = 0.f;
	float RebindCheck = 0.f;
	int32 GaitIndex = 0;          // 0 idle, 1 walk, 2 run
	bool bShown = false;
	bool bDraggingPreview = false;
	float DragLastX = 0.f;
};

/** WBP_PetFrame: small HUD frame for the equipped companion. */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalPetFrame : public UUserWidget
{
	GENERATED_BODY()
public:
	/** Re-reads the equipped mount and its state (called on delegates and twice a second). */
	void Refresh();
	bool HasMount() const { return bHasMount; }

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> FrameRoot;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> Portrait;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> RarityRim;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StateText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TraitText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> RideButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> RideText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> PetButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> PetText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> StableButton;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geo, float DeltaTime) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& Mouse) override;
	virtual FReply NativeOnMouseMove(const FGeometry& Geo, const FPointerEvent& Mouse) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& Geo, const FPointerEvent& Mouse) override;

	UFUNCTION() void OnRide();
	UFUNCTION() void OnPet();
	UFUNCTION() void OnStable();
	UFUNCTION() void OnInvChanged();
	UFUNCTION() void OnMountState(EDLMountState NewState, EDLMountState OldState);
	void BindSources();

	TWeakObjectPtr<UDLInventoryComponent> BoundInv;
	TWeakObjectPtr<UDLMountComponent> BoundMount;
	FGuid ShownId;
	EDLMountState ShownState = EDLMountState::None;
	float Poll = 0.f;
	bool bHasMount = false;
	bool bDragging = false;
	FVector2D DragOffset = FVector2D::ZeroVector;
};
