// DeathlessLands - crafting_ui (6 Dec 2026): Royal UI logic for the crafting windows, no Blueprint graphs needed.
//
//   WBP_Blacksmith -> UDLRoyalBlacksmithWindow   Forge (recipes, what to forge, steering materials, odds, fee),
//                                                Refine (re-roll values / one affix, add socket, swap spell, raise rarity),
//                                                Salvage (pick items, yields, queue), Defenses (town defense recipes)
//   WBP_Enchanter  -> UDLRoyalEnchanterWindow    Enchant (stone picker, chance, never breaks), Fuse Stones, Fuse Gems
//   WBP_GemSockets -> UDLRoyalGemSocketsWindow   sockets of worn gear, skill links, gem pouch, skill summary, open gems
//
// All three derive from UDLCraftingWidgetBase (the crafting pack's parent class) through UDLRoyalCraftWindowBase, which
// binds the shared three-column layout (ui/royal-style/layouts, gen_layouts.py craft_window) and builds the rows at
// runtime from the hidden Tpl* template widgets. Requests go through UDLCraftingComponent (server RPCs); the server checks
// everything again (station in range, gold, materials, combat), the windows only preview and redraw on the answer.
//
// UDLRoyalCraftUISubsystem opens them: F next to a crafting NPC (routed by UDLRoyalWindowSubsystem::TryInteract), right-
// click a support gem in the bag (inventory "GemSockets" UI request), the optional GemSocketsKey, or DL.UI.Craft.
// Windows go on the Royal window stack, so Escape closes them and the cursor shows like for the other Royal windows.
#pragma once

#include "CoreMinimal.h"
#include "Crafting/DLCraftingWidgetBase.h"
#include "Crafting/DLCraftingTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Tickable.h"
#include "InputCoreTypes.h"
#include "Engine/DeveloperSettings.h"
#include "Inventory/DLInventoryTypes.h"
#include "DLRoyalCraftWindows.generated.h"

class UButton;
class UTextBlock;
class UImage;
class UPanelWidget;
class UVerticalBox;
class UWrapBox;
class UDLInventoryComponent;
class UDLCraftingStationComponent;
class UDLVendorComponent;
class UDLRoyalCraftWindowBase;
class UDataTable;

/** Classes, key and ranges for the crafting windows (DefaultGame.ini [/Script/DeathlessLands.DLRoyalCraftUISettings]). */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Royal Crafting UI"))
class DEATHLESSLANDS_API UDLRoyalCraftUISettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	static const UDLRoyalCraftUISettings* Get() { return GetDefault<UDLRoyalCraftUISettings>(); }

	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> BlacksmithClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Crafting/WBP_Blacksmith.WBP_Blacksmith_C")));
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> EnchanterClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Crafting/WBP_Enchanter.WBP_Enchanter_C")));
	UPROPERTY(Config, EditAnywhere, Category = "Classes") TSoftClassPtr<UUserWidget> GemSocketsClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Crafting/WBP_GemSockets.WBP_GemSockets_C")));

	/** Opens / closes the support gem window anywhere. None by default: every letter key is taken (right-click a gem, or the
	 *  GEMS button in the Blacksmith and Enchanter windows, opens it). Set a free key here if wanted. */
	UPROPERTY(Config, EditAnywhere, Category = "Keys") FKey GemSocketsKey = EKeys::Invalid;
	/** F opens a crafting NPC's window within this range (cm). Keep it below Crafting StationRange (600) so the server agrees. */
	UPROPERTY(Config, EditAnywhere, Category = "Interact") float InteractRange = 450.f;
	/** A Blacksmith / Enchanter window closes itself when the hero is this far from the NPC (cm). */
	UPROPERTY(Config, EditAnywhere, Category = "Interact") float AutoCloseRange = 900.f;
	/** Highest enchant level listed in the Enchanter's "chance by level" column (step 5). */
	UPROPERTY(Config, EditAnywhere, Category = "Enchant") int32 ChanceTableMax = 50;
	/** Salvaging Epic or better needs a second press of SALVAGE. */
	UPROPERTY(Config, EditAnywhere, Category = "Salvage") bool bConfirmEpicSalvage = true;
	/** 0 = off (F at a smith opens the shop as before). Also console dl.UI.CraftEnabled 0. */
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bEnabled = true;
};

/** Click target for runtime-built buttons (UButton::OnClicked is a dynamic delegate without arguments). */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalCraftClick : public UObject
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<UDLRoyalCraftWindowBase> Window;
	int32 Kind = 0;
	int32 Index = 0;
	FName Id;
	UFUNCTION() void Fire();
};

/** Shared base of the three crafting windows: binds, templates, row builders, inventory helpers. */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLRoyalCraftWindowBase : public UDLCraftingWidgetBase
{
	GENERATED_BODY()
public:
	/** The NPC this window was opened at (null for the gem window). */
	void SetStation(UDLCraftingStationComponent* InStation);
	UDLCraftingStationComponent* GetStation() const { return Station.Get(); }
	/** Redraw on the next tick (inventory, gold or outcome changed). */
	void MarkDirty() { bDirty = true; }
	void ShowToast(const FText& Text, bool bBad = false);
	/** Called by UDLRoyalCraftClick. */
	virtual void HandleClick(int32 Kind, int32 Index, FName Id) {}
	/** Called when the window is shown (fresh state for the new visit). */
	virtual void OnOpened() { bDirty = true; }

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SubtitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ExtraButton1;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ExtraButton1Text;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ExtraButton2;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ExtraButton2Text;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> Tab0;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> Tab1;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> Tab2;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> Tab3;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> Tab0Text;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> Tab1Text;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> Tab2Text;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> Tab3Text;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ToastText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> LeftHeader;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CenterHeader;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ResultHeader;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> LeftList;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> CenterList;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> ResultList;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> GoldText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> MaterialsText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> FeeText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ActionButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ActionText;

	// templates (hidden; copied by the row builders)
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TplRowButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TplRowButtonSel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TplChip;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TplChipSel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> TplPill;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TplChipText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TplHead;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TplName;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TplBody;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TplSmall;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TplBig;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TplGood;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TplBad;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> TplPanel;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> TplTrough;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> TplFill;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> TplSocket;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> TplDivider;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& Geo, float DeltaTime) override;
	virtual bool NativeOnDrop(const FGeometry& Geo, const FDragDropEvent& Event, UDragDropOperation* Operation) override;

	// ---- per window
	virtual void Rebuild() {}
	virtual void OnRoyalOutcome(const FDLCraftOutcome& Outcome) {}
	virtual void OnDroppedEntry(const FDLInventoryEntry& Entry) {}
	virtual void OnActionPressed() {}
	virtual void OnTabPressed(int32 Index) {}
	virtual void OnExtraPressed(int32 Index) {}

	UFUNCTION() void HandleInvChanged();
	UFUNCTION() void HandleInvGold(int64 NewGold);
	UFUNCTION() void HandleRoyalOutcome(const FDLCraftOutcome& Outcome);
	UFUNCTION() void HandleTab0();
	UFUNCTION() void HandleTab1();
	UFUNCTION() void HandleTab2();
	UFUNCTION() void HandleTab3();
	UFUNCTION() void HandleExtra1();
	UFUNCTION() void HandleExtra2();
	UFUNCTION() void HandleAction();
	UFUNCTION() void HandleClose();

	// ---- builders (all rows are rebuilt from scratch; the lists are short)
	void BeginRebuild();
	UTextBlock* MakeLine(const UTextBlock* Tpl, const FText& Text, const FLinearColor* Color = nullptr, bool bWrap = true);
	UButton* MakeClick(const UButton* Tpl, UWidget* Content, int32 Kind, int32 Index, FName Id = NAME_None, bool bEnabled = true);
	UButton* MakeChip(const FText& Label, bool bSelected, int32 Kind, int32 Index, FName Id = NAME_None, bool bEnabled = true, const FLinearColor* Color = nullptr);
	/** A selectable list row: name (rarity colour) + a small second line, optional item icon. */
	UButton* MakeRow(const FText& Name, const FText& Sub, const FLinearColor& NameColor, bool bSelected, int32 Kind, int32 Index, FName Id = NAME_None,
		const FDLInventoryEntry* IconEntry = nullptr, bool bEnabled = true);
	UWidget* MakePanel(UWidget* Content);
	/** Rounded bar of coloured segments (weights need not add up to 1; an empty rest is drawn as trough). */
	UWidget* MakeBar(const TArray<TPair<float, FLinearColor>>& Segments, float Height, float Total = 1.f);
	UWrapBox* AddWrap(UPanelWidget* Parent);
	void AddTo(UPanelWidget* Parent, UWidget* Child, const FMargin& Pad = FMargin(0.f, 3.f));
	void AddHead(UPanelWidget* Parent, const FText& Text);
	void AddLine(UPanelWidget* Parent, const UTextBlock* Tpl, const FText& Text, const FLinearColor* Color = nullptr);
	void AddDivider(UPanelWidget* Parent);
	/** Name, type line, stats, spells, sockets of an item. Optional selection of affix / spell lines (Kind + selected index). */
	void AddItemCard(UPanelWidget* Parent, const FDLItemInstance& Item, int32 AffixClickKind = 0, int32 SelectedAffix = -1, int32 SpellClickKind = 0, int32 SelectedSpell = -1);
	void SetTabLabels(const TArray<FText>& Labels, int32 Active);
	void SetAction(const FText& Label, bool bEnabled);
	void SetFee(int64 Gold, bool bAffordable);

	// ---- data helpers (client side, for previews only)
	UDLInventoryComponent* GetInventory() const;
	int32 GetHeroLevel() const;
	int64 GetGold() const;
	/** Owned count of a material kind (Scrap, Family, Essence, DungeonShard, BossCore) from DT_Materials_All. */
	int32 CountKind(const FString& Kind) const;
	/** Owned material stacks of a kind, most first. */
	TArray<FDLStackDrop> StacksOfKind(const FString& Kind) const;
	FString MaterialKind(FName MaterialId) const;
	FText StackName(FName StackId, int32 Level = 0) const;
	int32 CountStack(FName StackId, int32 Level = -1) const;
	/** Gear entries in the bag and/or worn, worn first. */
	TArray<FDLInventoryEntry> GearEntries(bool bWorn, bool bBag) const;
	FText ItemName(const FDLItemInstance& Item) const;
	FText ItemTypeLine(const FDLItemInstance& Item) const;
	bool IsWeapon(const FDLItemInstance& Item) const;
	FText SkillName(FName Skill) const;
	FText GemName(const FDLSocketedGem& Gem) const;
	static FLinearColor RarityLinear(EDLRarity Rarity);
	static FLinearColor GemColor(const FDLSocketedGem& Gem);
	FText MaterialsSummary() const;
	FText NeedsText(const FDLMaterialNeeds& Need, bool& bOutHaveAll) const;
	bool StationOffers(EDLCraftStation Service) const;
	void OpenSibling(int32 Which);   // 0 shop (vendor on the same NPC), 1 blacksmith, 2 enchanter, 3 gems, 4 inventory

	UPROPERTY(Transient) TArray<TObjectPtr<UDLRoyalCraftClick>> Clicks;
	TWeakObjectPtr<UDLCraftingStationComponent> Station;
	int32 TabIndex = 0;
	bool bDirty = true;
	float ToastLeft = 0.f;
	float RebuildWait = 0.f;
	bool bHasOutcome = false;
	FDLCraftOutcome LastOutcome;
};

// ------------------------------------------------------------------------------------------------ blacksmith

UCLASS()
class DEATHLESSLANDS_API UDLRoyalBlacksmithWindow : public UDLRoyalCraftWindowBase
{
	GENERATED_BODY()
public:
	/** 0 Forge, 1 Refine, 2 Salvage, 3 Defenses. */
	void ShowTab(int32 Index);
	virtual void HandleClick(int32 Kind, int32 Index, FName Id) override;
	virtual void OnOpened() override;

protected:
	virtual void Rebuild() override;
	virtual void OnRoyalOutcome(const FDLCraftOutcome& Outcome) override;
	virtual void OnDroppedEntry(const FDLInventoryEntry& Entry) override;
	virtual void OnActionPressed() override;
	virtual void OnTabPressed(int32 Index) override { ShowTab(Index); }
	virtual void OnExtraPressed(int32 Index) override;

	void BuildForge();
	void BuildRefine();
	void BuildSalvage();
	void BuildDefenses();
	void BuildResult();
	void SendNextSalvage();
	FDLForgeRequest MakeForgeRequest() const;
	TArray<FName> ForgeTargets(bool bWeapons) const;

	// forge
	FName RecipeId = TEXT("F_Basic");
	FName Target;                      // None = surprise me
	TArray<FDLStackDrop> Steering;     // materials the player put in, in order
	// refine
	FGuid RefineItem;
	EDLCraftAction RefineAction = EDLCraftAction::RerollValues;
	int32 AffixIndex = -1;
	int32 SpellIndex = -1;
	FName EssenceId;
	// salvage
	TSet<FGuid> SalvagePick;
	TArray<FGuid> SalvageQueue;
	bool bSalvageArmed = false;        // Epic+ confirm
	float SalvageWait = 0.f;
	// defenses
	FName DefenseId;
	// row index -> id caches for clicks
	TArray<FGuid> ListedItems;
	TArray<FName> ListedNames;
};

// ------------------------------------------------------------------------------------------------ enchanter

UCLASS()
class DEATHLESSLANDS_API UDLRoyalEnchanterWindow : public UDLRoyalCraftWindowBase
{
	GENERATED_BODY()
public:
	/** 0 Enchant, 1 Fuse Stones, 2 Fuse Gems. */
	void ShowTab(int32 Index);
	virtual void HandleClick(int32 Kind, int32 Index, FName Id) override;
	/** Preselect an item (dropped on the window or picked elsewhere). */
	void SelectItem(const FGuid& ItemId) { EnchantItem = ItemId; MarkDirty(); }

protected:
	virtual void Rebuild() override;
	virtual void OnRoyalOutcome(const FDLCraftOutcome& Outcome) override;
	virtual void OnDroppedEntry(const FDLInventoryEntry& Entry) override;
	virtual void OnActionPressed() override;
	virtual void OnTabPressed(int32 Index) override { ShowTab(Index); }
	virtual void OnExtraPressed(int32 Index) override;

	void BuildEnchant();
	void BuildFuseStones();
	void BuildFuseGems();
	void BuildChanceTable();
	TMap<int32, int32> StonesOwned() const;          // level -> count
	TArray<int32> GemsToFuse(FName GemId) const;      // pouch indices, best levels first

	FGuid EnchantItem;
	int32 StoneLevel = 1;
	int32 FuseLevel = 1;
	FName FuseGemId;
	TArray<FText> LastAttempts;                       // this visit, newest first
	TArray<FGuid> ListedItems;
};

// ------------------------------------------------------------------------------------------------ support gems

UCLASS()
class DEATHLESSLANDS_API UDLRoyalGemSocketsWindow : public UDLRoyalCraftWindowBase
{
	GENERATED_BODY()
public:
	virtual void HandleClick(int32 Kind, int32 Index, FName Id) override;
	/** Right-clicked gem in the bag: preselect it in the pouch. */
	void FocusGemEntry(const FGuid& EntryId);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void Rebuild() override;
	virtual void OnRoyalOutcome(const FDLCraftOutcome& Outcome) override;
	virtual void OnDroppedEntry(const FDLInventoryEntry& Entry) override;
	virtual void OnActionPressed() override;
	virtual void OnExtraPressed(int32 Index) override;
	UFUNCTION() void HandleGemLevelUps(const TArray<FDLGemLevelUp>& LevelUps);
	UFUNCTION() void HandleSupportsChanged();

	void BuildSkillSummary(UPanelWidget* Parent, const FDLItemInstance& Item);
	int32 FirstFreeSocket(const FDLItemInstance& Item) const { return Item.Gems.Num() < Item.SocketCount ? Item.Gems.Num() : -1; }

	FGuid SelectedItem;
	int32 SelectedPouch = -1;
	FGuid FocusEntry;
	TArray<FGuid> ListedItems;
	TArray<FGuid> PouchEntryIds;   // pouch index -> entry id (GetBag(Gems) order == server's gem index)
	TWeakObjectPtr<class UDLSkillSupportComponent> BoundSupports;
};

// ------------------------------------------------------------------------------------------------ opener

/**
 * Opens the crafting windows for the local player. UDLRoyalWindowSubsystem::TryInteract asks TryInteractStation first
 * (a crafting NPC wins over a vendor that is not closer; the same NPC opens the crafting window, whose SHOP button opens the
 * vendor). Right-clicking a support gem in the bag opens the gem window. Windows close themselves when the hero walks away.
 */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalCraftUISubsystem : public ULocalPlayerSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	bool IsActive() const;
	/** Nearest open crafting NPC within InteractRange (null when none). */
	UDLCraftingStationComponent* FindStation(float* OutDistance = nullptr) const;
	/** True when F should open the crafting window instead of Vendor (same NPC, or the crafting NPC is not farther). */
	bool PrefersStationOver(const UDLVendorComponent* Vendor) const;
	/** F: opens the crafting window of the nearest crafting NPC when PrefersStationOver(Vendor). */
	bool TryInteractStation(UDLVendorComponent* Vendor);

	/** Which: 1 blacksmith, 2 enchanter (null station = nearest; without a station the windows still preview). */
	void OpenStationWindow(UDLCraftingStationComponent* Station, int32 Which, int32 Tab = 0);
	void ToggleGemSockets(const FGuid& FocusEntry = FGuid());
	void CloseAll();
	UUserWidget* GetWindow(int32 Which) const;

private:
	APlayerController* GetPC() const;
	class UDLRoyalWindowSubsystem* Royal() const;
	UUserWidget* Ensure(int32 Which);
	UFUNCTION() void HandleNeedsUI(FName Effect, const FGuid& EntryId);

	UPROPERTY(Transient) TObjectPtr<UUserWidget> Blacksmith;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> Enchanter;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> GemSockets;
	TWeakObjectPtr<APlayerController> BoundPC;
	TWeakObjectPtr<UDLInventoryComponent> BoundInventory;
	float RangeCheck = 0.f;
};
