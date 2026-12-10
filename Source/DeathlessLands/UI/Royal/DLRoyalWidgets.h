// DeathlessLands - Royal UI kit v2, part 2 (5 Dec 2026): C++ logic for the core gameplay windows.
//
// Why: the 79 WBP_* layouts are built by the editor builder (ui/royal-style), but the windows whose parents are the
// pack base classes (UDLInventoryWidgetBase, UDLLootRollWidgetBase, UDLTradeWidgetBase) only fire BP_* events that
// nobody implemented, and nothing opened the windows at all. These subclasses fill the bound widgets themselves and
// UDLRoyalWindowSubsystem opens them, so no Blueprint graph work is needed:
//   WBP_ItemSlot        -> UDLRoyalItemSlot           (icon, rarity rim, stack/enchant text, drag/drop, RMB/Alt clicks)
//   WBP_InventoryWindow -> UDLRoyalInventoryWindow    (bag tabs, search, grid of slots, gold, sort; key I)
//   WBP_Vendor          -> UDLRoyalVendorWindow       (buy/gear/buyback lists, sell junk; F near a vendor NPC)
//   WBP_LootRoll        -> UDLRoyalLootRoll           (Need/Greed/Pass cards with timers, result lines; always on)
//   WBP_Trade           -> UDLRoyalTradeWindow        (request pop-up, both offers, lock/confirm/cancel)
//   WBP_GraveLoot       -> UDLRoyalGraveLoot          (grave header, items/gold/time, LOOT ALL; F near a grave)
// All bindings are BindWidgetOptional: a missing widget only disables that feature, it never breaks the compile.
// The widgets only ask the server (Server_ RPCs) and redraw on delegates, like the pack bases.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Tickable.h"
#include "InputCoreTypes.h"
#include "Engine/DeveloperSettings.h"
#include "Styling/SlateBrush.h"
#include "Inventory/DLInventoryTypes.h"
#include "Inventory/DLInventoryWidgets.h"
#include "DLRoyalWidgets.generated.h"

class UImage;
class UTextBlock;
class UButton;
class UPanelWidget;
class UUniformGridPanel;
class UEditableTextBox;
class UVerticalBox;
class UDLVendorComponent;
class UDLInventoryComponent;
class ADLGraveActor;
class APlayerState;

/** Keys and classes for the royal windows (DefaultGame.ini [/Script/DeathlessLands.DLRoyalUISettings]). */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Royal UI"))
class DEATHLESSLANDS_API UDLRoyalUISettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	static const UDLRoyalUISettings* Get() { return GetDefault<UDLRoyalUISettings>(); }

	UPROPERTY(Config, EditAnywhere, Category = "Keys") FKey InventoryKey = EKeys::I;
	/**
	 * Polled interact key. Default None (EKeys::Invalid): the hero's F (IA_Pickup) owns the routing, it picks up the
	 * nearest ground drop first and otherwise calls UDLRoyalWindowSubsystem::TryInteract (grave, then vendor); the
	 * gamepad Interact (X / Square) does the same after its own steps. Set a key here only for a pawn that is not
	 * ADLHeroCharacter, otherwise one press fires twice.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Keys") FKey InteractKey = EKeys::Invalid;
	/** Closes the top window. While a window is open the hero's Menu (Escape) skips the pause menu so one press does one thing. */
	UPROPERTY(Config, EditAnywhere, Category = "Keys") FKey CloseKey = EKeys::Escape;
	/**
	 * Loot roll answers. Only read while a roll card waits for this player's choice and the hero is alive. G is also
	 * Interact (equip last / loot / Rise again): the hero's Interact skips while a roll waits and this Greed key is
	 * held, and a downed hero's G stays Rise again. N is also "decline" on a paired-ultimate invite: Need is not taken
	 * from N while an invite is pending (the invite keeps N).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Keys") FKey RollNeedKey = EKeys::N;
	UPROPERTY(Config, EditAnywhere, Category = "Keys") FKey RollGreedKey = EKeys::G;
	UPROPERTY(Config, EditAnywhere, Category = "Keys") FKey RollPassKey = EKeys::P;

	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> ItemSlotClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Common/WBP_ItemSlot.WBP_ItemSlot_C")));
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> InventoryClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Windows/WBP_InventoryWindow.WBP_InventoryWindow_C")));
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> VendorClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Inventory/WBP_Vendor.WBP_Vendor_C")));
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> LootRollClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Inventory/WBP_LootRoll.WBP_LootRoll_C")));
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> TradeClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Inventory/WBP_Trade.WBP_Trade_C")));
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> GraveClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Inventory/WBP_GraveLoot.WBP_GraveLoot_C")));

	/** Where the icons v3 zip was imported (same as UDLAbilitySettings::IconRoot). */
	UPROPERTY(Config, EditAnywhere, Category = "Icons") FString IconRoot = TEXT("/Game/DeathlessLands/UI/Icons/");
	/** Icon region folders; a gear item's look region = LookSeed % count (icons exist for all 8). */
	UPROPERTY(Config, EditAnywhere, Category = "Icons") TArray<FString> IconRegions = { TEXT("Hearthmere"), TEXT("Greenvale"), TEXT("Mirewood"),
		TEXT("HanamiCoast"), TEXT("Emberfall"), TEXT("Frostpeak"), TEXT("ShatteredHighlands"), TEXT("TheScar") };

	/** F opens a vendor within this range (cm). */
	UPROPERTY(Config, EditAnywhere, Category = "Interact") float VendorRange = 400.f;
	/** 0 = off. Master switch so the old flow can be restored without a build (also console dl.UI.Royal 0). */
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bEnabled = true;
};

/** Shared helpers (rarity colours are LINEAR, made from Whitie's sRGB rarity colours). */
namespace DLRoyalUI
{
	DEATHLESSLANDS_API FLinearColor RarityColor(EDLRarity Rarity);
	DEATHLESSLANDS_API TSoftObjectPtr<UTexture2D> EntryIcon(const UObject* WorldContext, const FDLInventoryEntry& Entry);
	DEATHLESSLANDS_API FText EntryName(const FDLInventoryEntry& Entry);
	DEATHLESSLANDS_API FText GoldText(int64 Gold);
}

// ------------------------------------------------------------------------------------------------ item slot

DECLARE_DELEGATE_TwoParams(FDLRoyalSlotClicked, class UDLRoyalItemSlot* /*Slot*/, const FPointerEvent& /*Mouse*/);

/** WBP_ItemSlot. One bag cell, worn slot, vendor/trade line icon. */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalItemSlot : public UUserWidget
{
	GENERATED_BODY()
public:
	/** Owner = the inventory window for drag/drop and clicks (may be null for display-only slots). */
	void SetEntry(const FDLInventoryEntry& InEntry, FDLItemRef InRef, UDLInventoryWidgetBase* InOwner);
	void SetEmpty(FDLItemRef InRef, UDLInventoryWidgetBase* InOwner);
	void SetHighlighted(bool bOn);
	const FDLInventoryEntry& GetEntry() const { return Entry; }
	bool HasEntry() const { return bHasEntry; }

	/** Extra click handler (vendor and trade lists use it instead of the inventory rules). */
	FDLRoyalSlotClicked OnClicked;

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> SlotBG;
	/** Rarity ("quality") background behind the icon: Frames/T_SlotBG_Item_<Rarity>. Layouts made before 6 Dec have no such layer. */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> RarityBG;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> Icon;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> RarityRim;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> SelectRing;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> NewDot;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> EnchantText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StackText;

protected:
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& Mouse) override;
	virtual void NativeOnDragDetected(const FGeometry& Geo, const FPointerEvent& Mouse, UDragDropOperation*& OutOperation) override;
	virtual bool NativeOnDrop(const FGeometry& Geo, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeOnDragEnter(const FGeometry& Geo, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeOnDragLeave(const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	virtual void NativeOnMouseEnter(const FGeometry& Geo, const FPointerEvent& Mouse) override;
	virtual void NativeOnMouseLeave(const FPointerEvent& Mouse) override;   // g7 R5: defined in DLRoyalCompareHover.cpp

	UPROPERTY(Transient) TObjectPtr<UDLInventoryWidgetBase> Owner;
	FDLInventoryEntry Entry;
	FDLItemRef Ref;
	bool bHasEntry = false;
	/** The layout's own rim brush (one texture tinted by rarity), kept for when a rarity has no frame texture. */
	UPROPERTY(Transient) FSlateBrush DefaultRimBrush;
	bool bRimBrushSaved = false;
};

// ------------------------------------------------------------------------------------------------ inventory

/** WBP_InventoryWindow (key I). */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalInventoryWindow : public UDLInventoryWidgetBase
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Royal UI") void ShowBag(EDLBag Bag);
	UFUNCTION(BlueprintCallable, Category = "Royal UI") void SetFilter(FName Filter, int32 MinRarity);
	UFUNCTION(BlueprintCallable, Category = "Royal UI") void Rebuild();

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TabGear;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TabGems;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TabMaterials;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TabStable;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TabGearText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TabGemsText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TabMaterialsText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TabStableText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> FilterAll;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> FilterWeapons;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> FilterArmor;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> FilterSets;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> FilterRarePlus;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> FilterJunk;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UEditableTextBox> SearchBox;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UUniformGridPanel> ItemGrid;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> GoldText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> JunkText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ToastText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SortButton;
	/** Worn slots (WBP_ItemSlot each), named Equip_<EDLEquipSlot name>, e.g. Equip_Helmet. Found by name at construct. */

	UPROPERTY(EditAnywhere, Category = "Royal UI") int32 Columns = 10;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geo, float DeltaTime) override;

	UFUNCTION() void OnInvChanged();
	UFUNCTION() void OnInvEntry(const FDLInventoryEntry& InEntry, bool bRemoved);
	UFUNCTION() void OnInvGold(int64 NewGold);
	UFUNCTION() void OnInvResult(EDLInvResult Result, const FText& Message);
	UFUNCTION() void OnTabGear();
	UFUNCTION() void OnTabGems();
	UFUNCTION() void OnTabMaterials();
	UFUNCTION() void OnTabStable();
	UFUNCTION() void OnFilterAll();
	UFUNCTION() void OnFilterWeapons();
	UFUNCTION() void OnFilterArmor();
	UFUNCTION() void OnFilterSets();
	UFUNCTION() void OnFilterRarePlus();
	UFUNCTION() void OnFilterJunk();
	UFUNCTION() void OnSearch(const FText& Text);
	UFUNCTION() void OnSort();
	UFUNCTION() void OnClose();

	void RefreshHeader();
	void RefreshEquipment();
	UDLRoyalItemSlot* MakeSlot();

	EDLBag Bag = EDLBag::Gear;
	FName Filter;
	int32 MinRarity = 0;
	FString Search;
	float ToastLeft = 0.f;
	bool bDirty = true;
	UPROPERTY(Transient) TArray<TObjectPtr<UDLRoyalItemSlot>> SlotPool;
	UPROPERTY(Transient) TMap<EDLEquipSlot, TObjectPtr<UDLRoyalItemSlot>> EquipSlots;
};

// ------------------------------------------------------------------------------------------------ vendor

/** WBP_Vendor. Opened by UDLRoyalWindowSubsystem::OpenVendor; RMB on a bag item sells while it is open. */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalVendorWindow : public UDLInventoryWidgetBase
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Royal UI") void SetVendor(UDLVendorComponent* InVendor);
	UDLVendorComponent* GetVendor() const { return Vendor.Get(); }

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> RestockText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TabBuy;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TabGear;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TabBuyback;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> OfferList;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> SellJunkButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SellJunkText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> GoldText;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geo, float DeltaTime) override;
	UFUNCTION() void OnStock();
	UFUNCTION() void OnInvChanged();
	UFUNCTION() void OnInvGold(int64 NewGold);
	UFUNCTION() void OnTabBuy();
	UFUNCTION() void OnTabGear();
	UFUNCTION() void OnTabBuyback();
	UFUNCTION() void OnSellJunk();
	UFUNCTION() void OnClose();
	void Rebuild();
	void AddOfferRow(const FDLInventoryEntry& Preview, int64 Price, const FText& Note, TFunction<void(bool /*bShift*/)> OnBuy);

	enum class ETab : uint8 { Buy, Gear, Buyback };
	ETab Tab = ETab::Buy;
	TWeakObjectPtr<UDLVendorComponent> Vendor;
	TArray<TFunction<void(bool)>> RowActions;
	float RestockTick = 0.f;
};

// ------------------------------------------------------------------------------------------------ loot roll

/** WBP_LootRoll: always on screen (spawned by the window subsystem), one card per open roll. */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalLootRoll : public UDLLootRollWidgetBase
{
	GENERATED_BODY()
public:
	/** Keys N/G/P act on the oldest open card. */
	void ChooseOldest(EDLRollChoice Choice);
	/** True while a card still waits for this player's Need / Greed / Pass (what ChooseOldest would answer). */
	bool HasPendingChoice() const;

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> Cards;
	UPROPERTY(EditAnywhere, Category = "Royal UI") int32 MaxVisible = 4;
	UPROPERTY(EditAnywhere, Category = "Royal UI") float ResultSeconds = 6.f;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geo, float DeltaTime) override;
	UFUNCTION() void OnStarted(const FDLLootRollView& Roll);
	UFUNCTION() void OnFinished(const FDLLootRollResult& Result);
	UFUNCTION() void OnCardButton();

	struct FCard
	{
		FDLLootRollView View;
		TWeakObjectPtr<UWidget> Root;
		TWeakObjectPtr<UImage> TimerFill;
		TWeakObjectPtr<UTextBlock> TimerText;
		TWeakObjectPtr<UTextBlock> StatusText;
		TArray<TWeakObjectPtr<UButton>> Buttons;   // Need, Greed, Pass
		EDLRollChoice Chosen = EDLRollChoice::None;
		float ResultLeft = -1.f;                   // >= 0: showing the result line
	};
	TArray<FCard> Open;
	void ChooseCard(FCard& Card, EDLRollChoice Choice);
	void SetVisibleCards();
};

// ------------------------------------------------------------------------------------------------ trade

/** WBP_Trade: request pop-up + the trade window. Always alive (hidden) so requests arrive. */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalTradeWindow : public UDLTradeWidgetBase
{
	GENERATED_BODY()
public:
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> RequestPanel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> RequestText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> AcceptButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> DeclineButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> TradePanel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> PartnerText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> MyLines;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> TheirLines;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UEditableTextBox> MyGoldBox;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TheirGoldText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> MyStateText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TheirStateText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> LockButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ConfirmButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ConfirmText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CancelButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ToastText;

	bool IsTradeOpen() const { return bOpen; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geo, float DeltaTime) override;
	virtual bool NativeOnDrop(const FGeometry& Geo, const FDragDropEvent& Event, UDragDropOperation* Operation) override;
	UFUNCTION() void OnRequested(const FString& FromName, APlayerState* From);
	UFUNCTION() void OnUpdated(const FDLTradeView& View);
	UFUNCTION() void OnEnded(EDLTradeEndReason Reason);
	UFUNCTION() void OnAccept();
	UFUNCTION() void OnDecline();
	UFUNCTION() void OnLock();
	UFUNCTION() void OnConfirm();
	UFUNCTION() void OnCancel();
	UFUNCTION() void OnGoldCommitted(const FText& Text, ETextCommit::Type Method);
	void FillLines(UVerticalBox* Box, const FDLTradeOffer& Offer, bool bMine);
	void ShowPanels();

	bool bOpen = false;
	bool bRequest = false;
	float RequestLeft = 0.f;
	float ToastLeft = 0.f;
};

// ------------------------------------------------------------------------------------------------ grave

/** WBP_GraveLoot. Opened by UDLRoyalWindowSubsystem::OpenGrave (F near a grave). */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalGraveLoot : public UUserWidget
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category = "Royal UI") void SetGrave(ADLGraveActor* InGrave);
	ADLGraveActor* GetGrave() const;
	UFUNCTION(BlueprintCallable, Category = "Royal UI") void LootAll();

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ItemCountText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TimeLeftText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> GoldText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ClaimText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> LootAllButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geo, float DeltaTime) override;
	UFUNCTION() void OnClaimed(APlayerState* ClaimedBy);
	UFUNCTION() void OnLootAll();
	UFUNCTION() void OnClose();
	TWeakObjectPtr<ADLGraveActor> Grave;
};

// ------------------------------------------------------------------------------------------------ opener

/**
 * Opens the royal windows for the local player: key I toggles the inventory, F opens a nearby vendor or grave (routed by
 * ADLHeroCharacter: F picks up a ground drop first, then calls TryInteract; InteractKey is None by default so this
 * subsystem does not poll F as well), Escape closes the top window, N/G/P answer the oldest loot roll. The loot-roll and trade widgets are created at
 * start (hidden until needed) so rolls and trade requests always show. Keys come from UDLRoyalUISettings; they are
 * read with PlayerController::WasInputKeyJustPressed, so they work next to Enhanced Input without new input assets.
 * Console: dl.UI.Royal 0 turns it off, DL.UI.Open Inventory|Vendor|Grave opens a window by hand.
 */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalWindowSubsystem : public ULocalPlayerSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	UFUNCTION(BlueprintCallable, Category = "Royal UI") void ToggleInventory();
	UFUNCTION(BlueprintCallable, Category = "Royal UI") void OpenVendor(UDLVendorComponent* Vendor);
	UFUNCTION(BlueprintCallable, Category = "Royal UI") void OpenGrave(ADLGraveActor* Grave);
	UFUNCTION(BlueprintCallable, Category = "Royal UI") void CloseTop();
	UFUNCTION(BlueprintCallable, Category = "Royal UI") bool TryInteract();
	/**
	 * What TryInteract would open now, without opening it: the nearest lootable grave (graves first), else the nearest
	 * vendor in VendorRange. Returns false when nothing is in range. Iterates actors: callers that ask every frame
	 * (the HUD prompt) should throttle it.
	 */
	bool FindInteractTarget(ADLGraveActor*& OutGrave, UDLVendorComponent*& OutVendor) const;
	/** Royal UI switched on (settings bEnabled and dl.UI.Royal). The hero's routing skips TryInteract when off. */
	bool IsRoyalUIActive() const { return IsTickable(); }
	/** A royal window (bag, vendor, grave, trade...) is open. */
	bool HasOpenWindow() const;
	/** A loot roll card waits for this player's answer (N/G/P act on it). */
	bool IsLootRollAwaitingChoice() const;
	/** Called by the windows' close buttons. */
	void CloseWindow(UUserWidget* Window);
	/** mounts_pets: shows / hides a window this subsystem did not make (stable window) on the same stack, so Escape,
	 *  the cursor and the open/close sounds work the same. The caller keeps the widget alive. */
	void ShowExternal(UUserWidget* Window, bool bShow) { Show(Window, bShow); }

	// crafting_ui: lets UDLRoyalCraftUISubsystem make and stack its windows like the others (Esc, cursor, sounds).
	UUserWidget* MakeWindow(const TSoftClassPtr<UUserWidget>& Cls, int32 ZOrder) { return Make(Cls, ZOrder); }
	void ShowWindow(UUserWidget* W, bool bShow) { Show(W, bShow); }
	bool IsWindowShown(const UUserWidget* W) const { return IsShown(W); }
	bool IsInventoryShown() const { return IsShown(Inventory); }

private:
	APlayerController* GetPC() const;
	UUserWidget* Make(const TSoftClassPtr<UUserWidget>& Cls, int32 ZOrder);
	void Show(UUserWidget* W, bool bShow);
	void EnsureAlwaysOn();
	void UpdateInputMode();
	bool IsShown(const UUserWidget* W) const;

	UPROPERTY(Transient) TObjectPtr<UUserWidget> Inventory;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> Vendor;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> Grave;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> LootRoll;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> Trade;
	TArray<TWeakObjectPtr<UUserWidget>> Stack;   // open windows, top last
	TWeakObjectPtr<APlayerController> BoundPC;
	bool bCursorWasShown = false;
};
