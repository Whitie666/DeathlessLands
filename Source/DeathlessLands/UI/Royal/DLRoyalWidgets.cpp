// DeathlessLands - Royal UI kit v2, part 2: C++ logic for the core gameplay windows. See the header.
#include "DLRoyalWidgets.h"   // same folder: works with or without a Public/Private module layout

#include "Input/DLKeybindSubsystem.h"   // ui_keys_rebind
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/DLInventoryComponent.h"
#include "Stable/DLMountPortraitSubsystem.h"   // mounts_pets: mount slot portraits
#include "Stable/DLStableSubsystem.h"         // mounts_pets: Stable tab opens the stable window
#include "Traversal/DLMountLibrary.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Audio/DLSoundLibrary.h"   // g7 R5: window open/close and slot click sounds
#include "UI/Royal/DLRoyalCompareHover.h"   // g7 R5: gear comparison on hover
#include "Inventory/DLInventoryData.h"
#include "Inventory/DLInventoryRules.h"
#include "Inventory/DLTradeComponent.h"
#include "Inventory/DLVendorComponent.h"
#include "Loot/DLLootSubsystem.h"
#include "Loot/DLItemRarityLibrary.h"   // g7 R5: single rarity colour source
#include "Loot/DLWeaponModels.h"
#include "Gear/DLGearVisualComponent.h"
#include "Gear/DLGearVisualTypes.h"
#include "Misc/PackageName.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/Death/DLGraveActor.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "DLRoyalCraftWindows.h"   // crafting_ui: F at a Blacksmith / Enchanter
#include "Crafting/DLCraftingSubsystem.h"   // winter_gem: gem stock rows in the shop

// PerfP1 (6 Dec 2026): a widget class that does not exist (e.g. WBP_LootRoll / WBP_Trade before the Royal UI build
// made them) was LoadSynchronous'ed every frame by EnsureAlwaysOn: two FlushAsyncLoading per frame and ~29,000 log
// lines a minute. A failed load is now remembered and retried at most every RetrySeconds, with one warning per path.
namespace DLRoyalClassCache
{
	static constexpr double RetrySeconds = 30.0;
	static TMap<FSoftObjectPath, double>& NextTry() { static TMap<FSoftObjectPath, double> M; return M; }

	static UClass* Load(const TSoftClassPtr<UUserWidget>& Cls)
	{
		if (Cls.IsNull()) return nullptr;
		if (UClass* Already = Cls.Get()) return Already;
		const FSoftObjectPath Path = Cls.ToSoftObjectPath();
		const double Now = FPlatformTime::Seconds();
		if (const double* Next = NextTry().Find(Path))
		{
			if (Now < *Next) return nullptr;
		}
		UClass* C = Cls.LoadSynchronous();
		if (C)
		{
			NextTry().Remove(Path);
			return C;
		}
		if (!NextTry().Contains(Path))
		{
			UE_LOG(LogTemp, Warning, TEXT("[DLRoyalUI] widget class missing: %s (retry every %.0f s; run the Royal UI build to create it)"), *Path.ToString(), RetrySeconds);
		}
		NextTry().Add(Path, Now + RetrySeconds);
		return nullptr;
	}
}

#define LOCTEXT_NAMESPACE "DLRoyalUI"

static TAutoConsoleVariable<int32> CVarDLRoyalUI(TEXT("dl.UI.Royal"), 1,
	TEXT("1 = royal windows open on their keys (I inventory, hero F / Interact for vendor/grave, N/G/P loot roll). 0 = off (rollback)."));

// ================================================================================================ helpers
namespace DLRoyalUI
{
	FLinearColor RarityColor(EDLRarity Rarity)
	{
		// g7 R5: one source for rarity colours (Whitie's sRGB palette lives in UDLItemRarityLibrary).
		return UDLItemRarityLibrary::GetRarityColor(Rarity);
	}

	static FString ToAssetPath(const FString& Relative)
	{
		// "Armor/Hearthmere/T_Icon_X.png" -> "/Game/DeathlessLands/UI/Icons/Armor/Hearthmere/T_Icon_X.T_Icon_X"
		if (Relative.IsEmpty()) return FString();
		FString P = Relative;
		P.ReplaceInline(TEXT("\\"), TEXT("/"));
		if (!P.StartsWith(TEXT("/Game/")))
		{
			FString Root = UDLRoyalUISettings::Get()->IconRoot;
			if (!Root.EndsWith(TEXT("/"))) Root += TEXT("/");
			P = Root + P;
		}
		P = FPaths::GetBaseFilename(P, false);   // drop .png
		if (!P.Contains(TEXT("."))) P += TEXT(".") + FPaths::GetBaseFilename(P);
		return P;
	}

	/** True when the icon "Folder/T_Icon_X.png" was imported (not every model has a rendered icon). Asked once per path. */
	static bool IconExists(const FString& Relative)
	{
		static TMap<FString, bool> Known;
		if (const bool* Hit = Known.Find(Relative)) return *Hit;
		const FString Path = ToAssetPath(Relative);
		const bool bExists = !Path.IsEmpty() && FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path));
		Known.Add(Relative, bExists);
		return bExists;
	}

	/**
	 * Icon rendered from the item's own in-game model, if there is one (icons pack 6 Dec):
	 *   weapons  Weapons/Models/T_Icon_WM_<DT_WeaponModels row>.png   (the row DLWeaponModels picks for this look seed)
	 *   armor    Armor/Looks/T_Icon_<DT_GearLooks row>.png            (the row UDLGearVisualComponent::ResolveLook picks)
	 * Empty when that model has no icon: the caller keeps the painted regional icon.
	 */
	static FString ModelIconPath(const FDLItemInstance& Item, const FDLItemBaseRow& Base)
	{
		const UEnum* WeaponEnum = StaticEnum<EDLWeaponType>();
		const int64 WeaponValue = (WeaponEnum && !Base.WeaponType.IsEmpty()) ? WeaponEnum->GetValueByNameString(Base.WeaponType) : INDEX_NONE;
		if (WeaponValue != INDEX_NONE && (EDLWeaponType)WeaponValue != EDLWeaponType::None)
		{
			const FName Row = DLWeaponModels::FindRowName((EDLWeaponType)WeaponValue, Item.LookSeed);
			if (!Row.IsNone())
			{
				const FString Rel = FString::Printf(TEXT("Weapons/Models/T_Icon_WM_%s.png"), *Row.ToString());
				if (IconExists(Rel)) return Rel;
			}
			return FString();
		}
		FDLGearPieceDesc Piece;
		if (FDLGearPieceDesc::ParseBaseId(Item.BaseId, Piece.Slot, Piece.ArmorClass))
		{
			Piece.Rarity = (EDLGearRarity)(uint8)Item.Rarity;   // same order in both enums
			Piece.LookSeed = Item.LookSeed;
			Piece.EnchantLevel = Item.EnchantLevel;
			Piece.SetId = Item.SetId;
			Piece.NamedTheme = Item.NamedTheme;
			FDLGearResolvedLook Look;
			if (UDLGearVisualComponent::ResolveLook(Piece, Look) && !Look.LookRow.IsNone())
			{
				const FString Rel = FString::Printf(TEXT("Armor/Looks/T_Icon_%s.png"), *Look.LookRow.ToString());
				if (IconExists(Rel)) return Rel;
			}
		}
		return FString();
	}

	/** Frames/T_SlotBG_Item_<Rarity> or Frames/T_Frame_Item_<Rarity>; null when not imported. */
	static UTexture2D* RaritySlotArt(const TCHAR* Prefix, EDLRarity Rarity)
	{
		const UEnum* RarityEnum = StaticEnum<EDLRarity>();
		if (!RarityEnum) return nullptr;
		const FString Rel = FString::Printf(TEXT("Frames/%s_%s.png"), Prefix, *RarityEnum->GetNameStringByValue((int64)Rarity));
		return IconExists(Rel) ? TSoftObjectPtr<UTexture2D>(FSoftObjectPath(ToAssetPath(Rel))).LoadSynchronous() : nullptr;
	}

	TSoftObjectPtr<UTexture2D> EntryIcon(const UObject* WorldContext, const FDLInventoryEntry& E)
	{
		FString Rel;
		switch (E.Kind)
		{
		case EDLEntryKind::Gear:
		{
			const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
			const UDLLootSubsystem* LS = World ? World->GetSubsystem<UDLLootSubsystem>() : nullptr;
			if (const FDLItemBaseRow* Base = LS ? LS->FindBase(E.Item.BaseId) : nullptr)
			{
				Rel = ModelIconPath(E.Item, *Base);   // the item's own model, when its icon exists
				if (Rel.IsEmpty())
				{
					Rel = Base->IconPath;
					const TArray<FString>& Regions = UDLRoyalUISettings::Get()->IconRegions;
					if (Regions.Num() > 0)
					{
						Rel.ReplaceInline(TEXT("<Region>"), *Regions[FMath::Abs(E.Item.LookSeed) % Regions.Num()]);
					}
				}
			}
			break;
		}
		case EDLEntryKind::Relic:
		{
			const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
			const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
			if (const UDLSkillDataSubsystem* Skills = GI ? GI->GetSubsystem<UDLSkillDataSubsystem>() : nullptr)
			{
				return Skills->GetSkillIcon(E.RelicSkill);
			}
			break;
		}
		case EDLEntryKind::Stack:
			if (const FDLConsumableRow* C = DLInvData::FindConsumable(E.StackId))
			{
				Rel = C->IconPath;                                                   // Consumables/..., Defenses/T_Icon_DEF_<Type>.png
			}
			else
			{
				// DT_Materials_All has no icon column: goods icons are named after the row (Materials/T_Icon_Mat_WolfPelt.png).
				// Only Mat_/Item_ rows have art; other stacks (quest items) stay blank instead of logging a missing asset.
				const FString Id = E.StackId.ToString();
				if (Id.StartsWith(TEXT("Mat_")) || Id.StartsWith(TEXT("Item_"))) Rel = FString::Printf(TEXT("Materials/T_Icon_%s.png"), *Id);
			}
			break;
		case EDLEntryKind::Gem:
			if (E.Gem.IsValid()) Rel = FString::Printf(TEXT("Gems/T_Icon_%s.png"), *E.Gem.GemId.ToString());   // == DT_SupportGems.IconPath
			break;
		case EDLEntryKind::Mount:
			// mounts_pets: the row's baked icon (DL.Stable.BakeIcons + import), only when the texture really exists;
			// otherwise the slot uses the live 3D portrait.
			if (const FDLMountDefRow* MountDef = UDLMountLibrary::FindMount(E.Mount.MountId))
			{
				if (!MountDef->Icon.IsNull() && FPackageName::DoesPackageExist(MountDef->Icon.ToSoftObjectPath().GetLongPackageName()))
				{
					return MountDef->Icon;
				}
			}
			break;
		default: break;
		}
		const FString Path = ToAssetPath(Rel);
		return Path.IsEmpty() ? TSoftObjectPtr<UTexture2D>() : TSoftObjectPtr<UTexture2D>(FSoftObjectPath(Path));
	}

	FText EntryName(const FDLInventoryEntry& E) { return UDLInventoryRules::GetEntryDisplayName(E); }

	FText GoldText(int64 Gold) { return FText::AsNumber(Gold); }

	static APlayerState* OwnerPS(const UUserWidget* W)
	{
		const APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
		return PC ? PC->PlayerState : nullptr;
	}

	static UDLInventoryComponent* OwnerInventory(const UUserWidget* W) { return UDLInventoryComponent::FindFor(OwnerPS(W)); }

	static UDLRoyalWindowSubsystem* RoyalWindows(const UUserWidget* W)
	{
		const APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
		const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		return LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
	}

	static UClass* SlotClass()
	{
		UClass* C = DLRoyalClassCache::Load(UDLRoyalUISettings::Get()->ItemSlotClass);
		return (C && C->IsChildOf(UDLRoyalItemSlot::StaticClass())) ? C : UDLRoyalItemSlot::StaticClass();
	}

	static void SetText(UTextBlock* T, const FText& Text) { if (T) T->SetText(Text); }
	static void SetShown(UWidget* W, bool bShown) { if (W) W->SetVisibility(bShown ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed); }

	static int32 HeroLevel(const UUserWidget* W)
	{
		const APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		const UDLWorldDirectorSubsystem* WD = W && W->GetWorld() ? W->GetWorld()->GetSubsystem<UDLWorldDirectorSubsystem>() : nullptr;
		return (Pawn && WD) ? FMath::Max(1, WD->GetHeroLevel(Pawn)) : 1;
	}

	/** A text line styled like Template (font, colour) when the layout has one, else default. */
	static UTextBlock* MakeText(UWidgetTree* Tree, const UTextBlock* Template, const FText& Text, const FLinearColor* Color = nullptr)
	{
		UTextBlock* T = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		if (Template)
		{
			T->SetFont(Template->GetFont());
			T->SetColorAndOpacity(Template->GetColorAndOpacity());
			T->SetShadowOffset(Template->GetShadowOffset());
			T->SetShadowColorAndOpacity(Template->GetShadowColorAndOpacity());
		}
		if (Color) T->SetColorAndOpacity(FSlateColor(*Color));
		T->SetText(Text);
		return T;
	}

	static UButton* MakeButton(UWidgetTree* Tree, const UButton* Template, const UTextBlock* TextTemplate, const FText& Label)
	{
		UButton* B = Tree->ConstructWidget<UButton>(UButton::StaticClass());
		if (Template) B->SetStyle(Template->GetStyle());
		B->AddChild(MakeText(Tree, TextTemplate, Label));
		return B;
	}
}

using namespace DLRoyalUI;

// ================================================================================================ item slot
void UDLRoyalItemSlot::SetEntry(const FDLInventoryEntry& InEntry, FDLItemRef InRef, UDLInventoryWidgetBase* InOwner)
{
	Entry = InEntry;
	Ref = InRef;
	Owner = InOwner;
	bHasEntry = true;
	SetVisibility(ESlateVisibility::Visible);   // takes clicks, drags and drops
	const EDLRarity R = UDLInventoryRules::GetEntryRarity(Entry);
	const FLinearColor RC = RarityColor(R);
	// Rarity art (icons pack 6 Dec): a painted background behind the icon and an ornate frame over it, one pair per rarity.
	// Without those textures (or in a layout without the RarityBG layer) the slot keeps the plain rim tinted by rarity.
	if (RarityBG)
	{
		if (UTexture2D* BGTex = RaritySlotArt(TEXT("T_SlotBG_Item"), R))
		{
			RarityBG->SetBrushFromTexture(BGTex, false);
			RarityBG->SetColorAndOpacity(Entry.bJunk ? FLinearColor(0.45f, 0.45f, 0.45f, 1.f) : FLinearColor::White);
			RarityBG->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else RarityBG->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (RarityRim)
	{
		if (!bRimBrushSaved) { DefaultRimBrush = RarityRim->GetBrush(); bRimBrushSaved = true; }
		if (UTexture2D* FrameTex = RaritySlotArt(TEXT("T_Frame_Item"), R))
		{
			RarityRim->SetBrushFromTexture(FrameTex, false);
			RarityRim->SetColorAndOpacity(FLinearColor::White);
		}
		else
		{
			RarityRim->SetBrush(DefaultRimBrush);
			RarityRim->SetColorAndOpacity(RC);
		}
		RarityRim->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (Icon)
	{
		const TSoftObjectPtr<UTexture2D> Tex = EntryIcon(this, Entry);
		UTexture2D* Loaded = Tex.IsNull() ? nullptr : Tex.LoadSynchronous();   // 256 px UI icons, cached after the first load
		UTextureRenderTarget2D* MountPortrait = nullptr;
		if (!Loaded && Entry.Kind == EDLEntryKind::Mount)
		{
			// mounts_pets: no icon texture yet -> the in-game 3D portrait of this mount (UDLMountPortraitSubsystem).
			if (UDLMountPortraitSubsystem* Portraits = UDLMountPortraitSubsystem::Get(this))
			{
				MountPortrait = Portraits->GetPortrait(Entry.Mount.MountId, Entry.Mount.LookSeed);
			}
		}
		if (MountPortrait)
		{
			if (UMaterialInstanceDynamic* MID = Cast<UMaterialInterface>(Icon->GetBrush().GetResourceObject()) ? Icon->GetDynamicMaterial() : nullptr)
			{
				MID->SetTextureParameterValue(TEXT("Texture"), MountPortrait);
				MID->SetVectorParameterValue(TEXT("Rarity"), RC);
				MID->SetScalarParameterValue(TEXT("Dim"), Entry.bJunk ? 0.6f : 0.f);
			}
			else
			{
				Icon->SetBrushResourceObject(MountPortrait);
				Icon->SetColorAndOpacity(FLinearColor::White);
			}
			Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else if (Loaded)
		{
			// layouts give the icon the squircle mask material (M_UI_RoundedMask: Texture, Rarity, Dim): keep it
			if (UMaterialInstanceDynamic* MID = Cast<UMaterialInterface>(Icon->GetBrush().GetResourceObject()) ? Icon->GetDynamicMaterial() : nullptr)
			{
				MID->SetTextureParameterValue(TEXT("Texture"), Loaded);
				MID->SetVectorParameterValue(TEXT("Rarity"), RC);
				MID->SetScalarParameterValue(TEXT("Dim"), Entry.bJunk ? 0.6f : 0.f);
			}
			else
			{
				Icon->SetBrushFromTexture(Loaded, false);
				Icon->SetColorAndOpacity(Entry.bJunk ? FLinearColor(0.35f, 0.35f, 0.35f, 1.f) : FLinearColor::White);
			}
			Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else Icon->SetVisibility(ESlateVisibility::Hidden);
	}
	const int32 Enchant = Entry.Kind == EDLEntryKind::Gear ? Entry.Item.EnchantLevel : 0;
	if (EnchantText) { EnchantText->SetText(Enchant > 0 ? FText::FromString(FString::Printf(TEXT("+%d"), Enchant)) : FText::GetEmpty()); }
	if (StackText) { StackText->SetText(Entry.Kind == EDLEntryKind::Stack && Entry.Count > 1 ? FText::AsNumber(Entry.Count) : FText::GetEmpty()); }
	SetShown(NewDot, Entry.bNew);
	if (SelectRing) SelectRing->SetVisibility(Entry.bTradeLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

	FText Tip = EntryName(Entry);
	if (const UDLInventoryComponent* Inv = OwnerInventory(this))
	{
		const int64 Price = Inv->GetSellPrice(Entry, FMath::Max(1, Entry.Count));
		if (Price > 0) Tip = FText::Format(LOCTEXT("SlotTip", "{0}\nSells for {1} gold\nRMB equip/use · Shift+RMB off hand · Alt+LMB junk"), Tip, FText::AsNumber(Price));
	}
	Tip = DLRoyalCompareHover::AppendCompareText(this, Entry, Tip);   // g7 R5: stat deltas vs what is worn
	SetToolTipText(Tip);
}

void UDLRoyalItemSlot::SetEmpty(FDLItemRef InRef, UDLInventoryWidgetBase* InOwner)
{
	Entry = FDLInventoryEntry();
	Ref = InRef;
	Owner = InOwner;
	bHasEntry = false;
	SetVisibility(ESlateVisibility::Visible);   // empty cells are drop targets
	if (Icon) Icon->SetVisibility(ESlateVisibility::Hidden);
	if (RarityBG) RarityBG->SetVisibility(ESlateVisibility::Collapsed);
	if (RarityRim)
	{
		if (bRimBrushSaved) RarityRim->SetBrush(DefaultRimBrush);   // back to the plain rim for an empty cell
		RarityRim->SetColorAndOpacity(FLinearColor(0.25f, 0.2f, 0.3f, 0.6f));
	}
	SetText(EnchantText, FText::GetEmpty());
	SetText(StackText, FText::GetEmpty());
	SetShown(NewDot, false);
	if (SelectRing) SelectRing->SetVisibility(ESlateVisibility::Collapsed);
	SetToolTipText(FText::GetEmpty());
}

void UDLRoyalItemSlot::SetHighlighted(bool bOn)
{
	if (SelectRing) SelectRing->SetVisibility(bOn || Entry.bTradeLocked ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
}

FReply UDLRoyalItemSlot::NativeOnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& Mouse)
{
	if (bHasEntry || OnClicked.IsBound()) { UDLSoundLibrary::PlayUISound(this, TEXT("UI.Click")); }   // g7 R5: UI click
	if (OnClicked.IsBound())
	{
		OnClicked.Execute(this, Mouse);
		return FReply::Handled();
	}
	if (!bHasEntry || !Owner) return Super::NativeOnMouseButtonDown(Geo, Mouse);
	if (Mouse.GetEffectingButton() == EKeys::RightMouseButton)
	{
		Owner->RightClick(Entry, Mouse.IsShiftDown());
		return FReply::Handled();
	}
	if (Mouse.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		if (Mouse.IsAltDown())
		{
			Owner->AltClick(Entry);
			return FReply::Handled();
		}
		if (Mouse.IsControlDown() && Entry.Kind == EDLEntryKind::Stack && Entry.Count > 1)
		{
			if (UDLInventoryComponent* Inv = Owner->GetInventory()) Inv->Server_Split(Entry.EntryId, Entry.Count / 2);   // split in half
			return FReply::Handled();
		}
		return UWidgetBlueprintLibrary::DetectDragIfPressed(Mouse, this, EKeys::LeftMouseButton).NativeReply;
	}
	return Super::NativeOnMouseButtonDown(Geo, Mouse);
}

void UDLRoyalItemSlot::NativeOnDragDetected(const FGeometry& Geo, const FPointerEvent& Mouse, UDragDropOperation*& OutOperation)
{
	if (!bHasEntry) return;
	UDLItemDragOperation* Op = NewObject<UDLItemDragOperation>(this);
	Op->From = Ref;
	Op->EntryId = Entry.EntryId;
	Op->Entry = Entry;
	Op->Count = FMath::Max(1, Entry.Count);
	Op->Pivot = EDragPivot::CenterCenter;
	// drag visual: a copy of this slot
	if (UDLRoyalItemSlot* Visual = CreateWidget<UDLRoyalItemSlot>(GetOwningPlayer(), GetClass()))
	{
		Visual->SetEntry(Entry, Ref, nullptr);
		Visual->SetRenderOpacity(0.85f);
		Op->DefaultDragVisual = Visual;
	}
	OutOperation = Op;
}

bool UDLRoyalItemSlot::NativeOnDrop(const FGeometry& Geo, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	SetHighlighted(false);
	if (UDLItemDragOperation* Op = Cast<UDLItemDragOperation>(Operation))
	{
		if (Owner) { Owner->DropOn(Op, Ref); return true; }
	}
	return Super::NativeOnDrop(Geo, Event, Operation);
}

void UDLRoyalItemSlot::NativeOnDragEnter(const FGeometry& Geo, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	if (Cast<UDLItemDragOperation>(Operation)) SetHighlighted(true);
}

void UDLRoyalItemSlot::NativeOnDragLeave(const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	SetHighlighted(false);
}

void UDLRoyalItemSlot::NativeOnMouseEnter(const FGeometry& Geo, const FPointerEvent& Mouse)
{
	Super::NativeOnMouseEnter(Geo, Mouse);
	DLRoyalCompareHover::OnSlotHovered(this, Entry, bHasEntry, Geo);   // g7 R5: gear comparison (compare tooltip ShowFor)
	if (bHasEntry && Entry.bNew && Owner)
	{
		if (UDLInventoryComponent* Inv = Owner->GetInventory()) Inv->Server_ClearNew(Entry.EntryId);
		Entry.bNew = false;
		SetShown(NewDot, false);
	}
}

// ================================================================================================ inventory
void UDLRoyalInventoryWindow::NativeConstruct()
{
	Super::NativeConstruct();
	if (UDLInventoryComponent* Inv = GetInventory())
	{
		Inv->OnInventoryChanged.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnInvChanged);
		Inv->OnEquipmentChanged.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnInvChanged);
		Inv->OnEntryChanged.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnInvEntry);
		Inv->OnGoldChanged.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnInvGold);
		Inv->OnResult.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnInvResult);
	}
	if (TabGear) TabGear->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnTabGear);
	if (TabGems) TabGems->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnTabGems);
	if (TabMaterials) TabMaterials->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnTabMaterials);
	if (TabStable) TabStable->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnTabStable);
	if (FilterAll) FilterAll->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnFilterAll);
	if (FilterWeapons) FilterWeapons->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnFilterWeapons);
	if (FilterArmor) FilterArmor->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnFilterArmor);
	if (FilterSets) FilterSets->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnFilterSets);
	if (FilterRarePlus) FilterRarePlus->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnFilterRarePlus);
	if (FilterJunk) FilterJunk->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnFilterJunk);
	if (SearchBox) SearchBox->OnTextChanged.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnSearch);
	if (SortButton) SortButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnSort);
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalInventoryWindow::OnClose);

	// worn slots: WBP_ItemSlot instances named Equip_<Slot>
	EquipSlots.Reset();
	if (const UEnum* SlotEnum = StaticEnum<EDLEquipSlot>())
	{
		for (int32 i = 0; i < SlotEnum->NumEnums() - 1; ++i)
		{
			const FString SlotName = SlotEnum->GetNameStringByIndex(i);
			if (UDLRoyalItemSlot* S = Cast<UDLRoyalItemSlot>(GetWidgetFromName(FName(*(TEXT("Equip_") + SlotName)))))
			{
				EquipSlots.Add((EDLEquipSlot)SlotEnum->GetValueByIndex(i), S);
			}
		}
	}
	SetText(ToastText, FText::GetEmpty());
	bDirty = true;
}

void UDLRoyalInventoryWindow::NativeDestruct()
{
	if (UDLInventoryComponent* Inv = GetInventory())
	{
		Inv->OnInventoryChanged.RemoveDynamic(this, &UDLRoyalInventoryWindow::OnInvChanged);
		Inv->OnEquipmentChanged.RemoveDynamic(this, &UDLRoyalInventoryWindow::OnInvChanged);
		Inv->OnEntryChanged.RemoveDynamic(this, &UDLRoyalInventoryWindow::OnInvEntry);
		Inv->OnGoldChanged.RemoveDynamic(this, &UDLRoyalInventoryWindow::OnInvGold);
		Inv->OnResult.RemoveDynamic(this, &UDLRoyalInventoryWindow::OnInvResult);
	}
	SlotPool.Reset();
	EquipSlots.Reset();
	Super::NativeDestruct();
}

void UDLRoyalInventoryWindow::NativeTick(const FGeometry& Geo, float DeltaTime)
{
	Super::NativeTick(Geo, DeltaTime);
	if (bDirty && IsVisible()) Rebuild();   // rebuilds at most once a frame, only while shown
	if (ToastLeft > 0.f && (ToastLeft -= DeltaTime) <= 0.f) SetText(ToastText, FText::GetEmpty());
}

void UDLRoyalInventoryWindow::OnInvChanged() { bDirty = true; }
void UDLRoyalInventoryWindow::OnInvEntry(const FDLInventoryEntry&, bool) { bDirty = true; }
void UDLRoyalInventoryWindow::OnInvGold(int64) { RefreshHeader(); }
void UDLRoyalInventoryWindow::OnInvResult(EDLInvResult Result, const FText& Message)
{
	if (Result == EDLInvResult::Ok || Message.IsEmpty() || !ToastText) return;
	ToastText->SetText(Message);
	ToastText->SetColorAndOpacity(FSlateColor(FLinearColor::FromSRGBColor(FColor(0xE0, 0x59, 0x4F))));
	ToastLeft = 3.f;
}

void UDLRoyalInventoryWindow::ShowBag(EDLBag InBag) { Bag = InBag; bDirty = true; }
void UDLRoyalInventoryWindow::SetFilter(FName InFilter, int32 InMinRarity) { Filter = InFilter; MinRarity = InMinRarity; bDirty = true; }
void UDLRoyalInventoryWindow::OnTabGear() { ShowBag(EDLBag::Gear); }
void UDLRoyalInventoryWindow::OnTabGems() { ShowBag(EDLBag::Gems); }
void UDLRoyalInventoryWindow::OnTabMaterials() { ShowBag(EDLBag::Materials); }
void UDLRoyalInventoryWindow::OnTabStable()
{
	ShowBag(EDLBag::Stable);
	// mounts_pets: the Stable tab also opens the stable window (3D preview, ride, rename): mouse and gamepad path to it.
	const APlayerController* PC = GetOwningPlayer();
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	if (UDLStableSubsystem* Stable = LP ? LP->GetSubsystem<UDLStableSubsystem>() : nullptr)
	{
		if (!Stable->IsStableOpen()) Stable->SetStableOpen(true);
	}
}
void UDLRoyalInventoryWindow::OnFilterAll() { SetFilter(NAME_None, 0); }
void UDLRoyalInventoryWindow::OnFilterWeapons() { SetFilter(TEXT("Weapons"), 0); }
void UDLRoyalInventoryWindow::OnFilterArmor() { SetFilter(TEXT("Armor"), 0); }
void UDLRoyalInventoryWindow::OnFilterSets() { SetFilter(TEXT("Sets"), 0); }
void UDLRoyalInventoryWindow::OnFilterRarePlus() { SetFilter(NAME_None, (int32)EDLRarity::Rare); }
void UDLRoyalInventoryWindow::OnFilterJunk() { SetFilter(TEXT("Junk"), 0); }
void UDLRoyalInventoryWindow::OnSearch(const FText& Text) { Search = Text.ToString(); bDirty = true; }
void UDLRoyalInventoryWindow::OnSort() { SortBag(Bag); }
void UDLRoyalInventoryWindow::OnClose() { if (UDLRoyalWindowSubsystem* W = RoyalWindows(this)) W->CloseWindow(this); else SetVisibility(ESlateVisibility::Collapsed); }

UDLRoyalItemSlot* UDLRoyalInventoryWindow::MakeSlot()
{
	return CreateWidget<UDLRoyalItemSlot>(GetOwningPlayer(), SlotClass());
}

void UDLRoyalInventoryWindow::RefreshHeader()
{
	UDLInventoryComponent* Inv = GetInventory();
	if (!Inv) return;
	SetText(GoldText, GoldText ? DLRoyalUI::GoldText(Inv->GetGoldAmount()) : FText::GetEmpty());
	auto TabLabel = [Inv](UTextBlock* T, const FText& Name, EDLBag B)
	{
		if (!T) return;
		const int32 Size = Inv->GetBagSize(B);
		T->SetText(Size > 0 ? FText::Format(LOCTEXT("TabCount", "{0}  {1}/{2}"), Name, FText::AsNumber(Inv->GetUsedSlots(B)), FText::AsNumber(Size))
			: FText::Format(LOCTEXT("TabCountOpen", "{0}  {1}"), Name, FText::AsNumber(Inv->GetUsedSlots(B))));
	};
	TabLabel(TabGearText, LOCTEXT("Gear", "Gear"), EDLBag::Gear);
	TabLabel(TabGemsText, LOCTEXT("Gems", "Gems"), EDLBag::Gems);
	TabLabel(TabMaterialsText, LOCTEXT("Materials", "Materials"), EDLBag::Materials);
	TabLabel(TabStableText, LOCTEXT("Stable", "Stable"), EDLBag::Stable);
	if (JunkText)
	{
		int32 N = 0;
		int64 Value = 0;
		for (const FDLInventoryEntry& E : Inv->GetEntries())
		{
			if (E.bJunk && E.Bag != EDLBag::Equipped) { ++N; Value += Inv->GetSellPrice(E, FMath::Max(1, E.Count)); }
		}
		JunkText->SetText(N > 0 ? FText::Format(LOCTEXT("Junk", "Junk: {0} items · {1} gold"), FText::AsNumber(N), FText::AsNumber(Value)) : FText::GetEmpty());
	}
}

void UDLRoyalInventoryWindow::RefreshEquipment()
{
	UDLInventoryComponent* Inv = GetInventory();
	for (const TPair<EDLEquipSlot, TObjectPtr<UDLRoyalItemSlot>>& KV : EquipSlots)
	{
		if (!KV.Value) continue;
		FDLInventoryEntry E;
		if (Inv && Inv->GetEquipped(KV.Key, E)) KV.Value->SetEntry(E, FDLItemRef::Equip(KV.Key), this);
		else KV.Value->SetEmpty(FDLItemRef::Equip(KV.Key), this);
		if (KV.Key == EDLEquipSlot::OffHand && Inv && Inv->IsOffHandLocked())
		{
			KV.Value->SetToolTipText(LOCTEXT("OffLocked", "Locked by a two-handed weapon"));
			KV.Value->SetRenderOpacity(0.5f);
		}
		else KV.Value->SetRenderOpacity(1.f);
	}
}

void UDLRoyalInventoryWindow::Rebuild()
{
	bDirty = false;
	RefreshHeader();
	RefreshEquipment();
	if (!ItemGrid) return;
	const bool bFiltered = !Filter.IsNone() || MinRarity > 0 || !Search.IsEmpty() || Bag == EDLBag::Materials;
	const TArray<FDLInventoryEntry> Cells = bFiltered ? GetFiltered(Bag, Filter, Search, MinRarity) : GetCells(Bag);
	const int32 Cols = FMath::Max(1, Columns);
	// reuse slot widgets (no per-refresh garbage: memory rule)
	while (SlotPool.Num() < Cells.Num())
	{
		UDLRoyalItemSlot* S = MakeSlot();
		if (!S) break;
		SlotPool.Add(S);
	}
	ItemGrid->ClearChildren();
	for (int32 i = 0; i < Cells.Num() && i < SlotPool.Num(); ++i)
	{
		UDLRoyalItemSlot* S = SlotPool[i];
		const FDLInventoryEntry& E = Cells[i];
		const FDLItemRef R = FDLItemRef::Cell(Bag, bFiltered ? E.SlotIndex : i);
		if (E.EntryId.IsValid()) S->SetEntry(E, R, this);
		else S->SetEmpty(R, this);
		ItemGrid->AddChildToUniformGrid(S, i / Cols, i % Cols);
	}
}

// ================================================================================================ vendor
void UDLRoyalVendorWindow::NativeConstruct()
{
	Super::NativeConstruct();
	if (UDLInventoryComponent* Inv = GetInventory())
	{
		Inv->OnInventoryChanged.AddUniqueDynamic(this, &UDLRoyalVendorWindow::OnInvChanged);
		Inv->OnGoldChanged.AddUniqueDynamic(this, &UDLRoyalVendorWindow::OnInvGold);
	}
	if (TabBuy) TabBuy->OnClicked.AddUniqueDynamic(this, &UDLRoyalVendorWindow::OnTabBuy);
	if (TabGear) TabGear->OnClicked.AddUniqueDynamic(this, &UDLRoyalVendorWindow::OnTabGear);
	if (TabBuyback) TabBuyback->OnClicked.AddUniqueDynamic(this, &UDLRoyalVendorWindow::OnTabBuyback);
	if (SellJunkButton) SellJunkButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalVendorWindow::OnSellJunk);
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalVendorWindow::OnClose);
	Rebuild();
}

void UDLRoyalVendorWindow::NativeDestruct()
{
	if (UDLInventoryComponent* Inv = GetInventory())
	{
		Inv->OnInventoryChanged.RemoveDynamic(this, &UDLRoyalVendorWindow::OnInvChanged);
		Inv->OnGoldChanged.RemoveDynamic(this, &UDLRoyalVendorWindow::OnInvGold);
	}
	SetVendor(nullptr);
	Super::NativeDestruct();
}

void UDLRoyalVendorWindow::SetVendor(UDLVendorComponent* InVendor)
{
	if (UDLVendorComponent* Old = Vendor.Get()) Old->OnStockChanged.RemoveDynamic(this, &UDLRoyalVendorWindow::OnStock);
	Vendor = InVendor;
	ActiveVendor = InVendor;
	if (InVendor) InVendor->OnStockChanged.AddUniqueDynamic(this, &UDLRoyalVendorWindow::OnStock);
	Tab = ETab::Buy;
	Rebuild();
}

void UDLRoyalVendorWindow::NativeTick(const FGeometry& Geo, float DeltaTime)
{
	Super::NativeTick(Geo, DeltaTime);
	if ((RestockTick -= DeltaTime) > 0.f) return;
	RestockTick = 1.f;
	if (const UDLVendorComponent* V = Vendor.Get())
	{
		const int32 S = FMath::Max(0, FMath::CeilToInt(V->GetSecondsToRestock()));
		SetText(RestockText, FText::Format(LOCTEXT("Restock", "Restock in {0}:{1}"), FText::AsNumber(S / 60),
			FText::FromString(FString::Printf(TEXT("%02d"), S % 60))));
	}
}

void UDLRoyalVendorWindow::OnStock() { Rebuild(); }
void UDLRoyalVendorWindow::OnInvChanged() { Rebuild(); }
void UDLRoyalVendorWindow::OnInvGold(int64 NewGold) { SetText(GoldText, DLRoyalUI::GoldText(NewGold)); }
void UDLRoyalVendorWindow::OnTabBuy() { Tab = ETab::Buy; Rebuild(); }
void UDLRoyalVendorWindow::OnTabGear() { Tab = ETab::Gear; Rebuild(); }
void UDLRoyalVendorWindow::OnTabBuyback() { Tab = ETab::Buyback; Rebuild(); }
void UDLRoyalVendorWindow::OnSellJunk()
{
	UDLInventoryComponent* Inv = GetInventory();
	if (Inv && Vendor.IsValid()) Inv->Server_VendorSellJunk(Vendor.Get());
}
void UDLRoyalVendorWindow::OnClose() { if (UDLRoyalWindowSubsystem* W = RoyalWindows(this)) W->CloseWindow(this); else SetVisibility(ESlateVisibility::Collapsed); }

void UDLRoyalVendorWindow::AddOfferRow(const FDLInventoryEntry& Preview, int64 Price, const FText& Note, TFunction<void(bool)> OnBuy)
{
	if (!OfferList || !WidgetTree) return;
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	UDLRoyalItemSlot* S = CreateWidget<UDLRoyalItemSlot>(GetOwningPlayer(), SlotClass());
	const int32 Index = RowActions.Add(MoveTemp(OnBuy));
	if (S)
	{
		S->SetEntry(Preview, FDLItemRef(), nullptr);
		S->OnClicked.BindWeakLambda(this, [this, Index](UDLRoyalItemSlot*, const FPointerEvent& Mouse)
		{
			if (Mouse.GetEffectingButton() == EKeys::RightMouseButton && RowActions.IsValidIndex(Index)) RowActions[Index](Mouse.IsShiftDown());
		});
		Row->AddChildToHorizontalBox(S);
	}
	const FLinearColor RC = RarityColor(UDLInventoryRules::GetEntryRarity(Preview));
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Col->AddChildToVerticalBox(MakeText(WidgetTree, TitleText, EntryName(Preview), &RC));
	if (!Note.IsEmpty()) Col->AddChildToVerticalBox(MakeText(WidgetTree, RestockText, Note));
	if (UHorizontalBoxSlot* CS = Row->AddChildToHorizontalBox(Col))
	{
		CS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		CS->SetVerticalAlignment(VAlign_Center);
		CS->SetPadding(FMargin(10, 0));
	}
	const FLinearColor Gold = FLinearColor::FromSRGBColor(FColor(0xE8, 0xC7, 0x7A));
	if (UHorizontalBoxSlot* PS = Row->AddChildToHorizontalBox(MakeText(WidgetTree, GoldText, FText::Format(LOCTEXT("Price", "{0} g"), FText::AsNumber(Price)), &Gold)))
	{
		PS->SetVerticalAlignment(VAlign_Center);
	}
	if (UVerticalBoxSlot* VS = OfferList->AddChildToVerticalBox(Row)) VS->SetPadding(FMargin(0, 3));
}

void UDLRoyalVendorWindow::Rebuild()
{
	UDLInventoryComponent* Inv = GetInventory();
	UDLVendorComponent* V = Vendor.Get();
	if (Inv) SetText(GoldText, DLRoyalUI::GoldText(Inv->GetGoldAmount()));
	if (V) SetText(TitleText, V->GetVendorName());
	if (!OfferList) return;
	OfferList->ClearChildren();
	RowActions.Reset();
	if (!Inv || !V) return;
	TWeakObjectPtr<UDLInventoryComponent> WInv = Inv;
	TWeakObjectPtr<UDLVendorComponent> WV = V;
	switch (Tab)
	{
	case ETab::Buy:
	{
		const int32 Level = HeroLevel(this);
		for (const FDLVendorStockState& St : V->GetStock())
		{
			const FDLVendorStockRow* Row = DLInvData::FindStock(St.StockRow);
			if (!Row) continue;
			FDLInventoryEntry P;
			P.Kind = EDLEntryKind::Stack;
			P.Bag = EDLBag::Materials;
			P.StackId = Row->ItemId;
			P.StackLevel = Row->StackLevel;
			P.Count = 1;
			// winter_gem: gem stock (ItemId = DT_SupportGems row) shows as a gem (icon, name, tooltip from the gem row)
			if (const UDLCraftingSubsystem* GemSys = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr)
			{
				if (GemSys->FindGem(Row->ItemId))
				{
					P.Kind = EDLEntryKind::Gem;
					P.Bag = EDLBag::Gems;
					P.StackId = NAME_None;
					P.Gem.GemId = Row->ItemId;
					P.Gem.Level = 1;
				}
			}
			const FText Note = St.Left < 0 ? LOCTEXT("Always", "always in stock") : St.Left == 0 ? LOCTEXT("SoldOut", "sold out · restock soon")
				: FText::Format(LOCTEXT("Left", "{0} left"), FText::AsNumber(St.Left));
			const FName StockRow = St.StockRow;
			AddOfferRow(P, V->GetBuyPrice(StockRow, Level), Note, [WInv, WV, StockRow](bool bShift)
			{
				if (WInv.IsValid() && WV.IsValid()) WInv->Server_VendorBuy(WV.Get(), StockRow, bShift ? 10 : 1);
			});
		}
		break;
	}
	case ETab::Gear:
	{
		const TArray<FDLVendorGearOffer>& Offers = V->GetGearOffers();
		for (int32 i = 0; i < Offers.Num(); ++i)
		{
			FDLInventoryEntry P;
			P.Kind = EDLEntryKind::Gear;
			P.Item = Offers[i].Item;
			P.EntryId = Offers[i].Item.ItemId;
			AddOfferRow(P, V->GetGearPrice(i), FText::GetEmpty(), [WInv, WV, i](bool)
			{
				if (WInv.IsValid() && WV.IsValid()) WInv->Server_VendorBuyGear(WV.Get(), i);
			});
		}
		break;
	}
	case ETab::Buyback:
	{
		const TArray<FDLInventoryEntry> List = Inv->GetBuybackList();
		const TArray<int64> Prices = Inv->GetBuybackPrices();
		for (int32 i = 0; i < List.Num(); ++i)
		{
			AddOfferRow(List[i], Prices.IsValidIndex(i) ? Prices[i] : 0, FText::GetEmpty(), [WInv, WV, i](bool)
			{
				if (WInv.IsValid() && WV.IsValid()) WInv->Server_VendorBuyback(WV.Get(), i);
			});
		}
		break;
	}
	}
	// sell junk
	int32 N = 0;
	int64 Value = 0;
	for (const FDLInventoryEntry& E : Inv->GetEntries())
	{
		if (E.bJunk && E.Bag != EDLBag::Equipped) { ++N; Value += Inv->GetSellPrice(E, FMath::Max(1, E.Count)); }
	}
	SetText(SellJunkText, FText::Format(LOCTEXT("SellJunk", "SELL JUNK ({0}) · {1} g"), FText::AsNumber(N), FText::AsNumber(Value)));
	if (SellJunkButton)
	{
		SellJunkButton->SetVisibility(V->BuysItems() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		SellJunkButton->SetIsEnabled(N > 0);
	}
}

// ================================================================================================ loot roll
void UDLRoyalLootRoll::NativeConstruct()
{
	Super::NativeConstruct();
	if (UDLInventoryComponent* Inv = Inventory.Get())
	{
		Inv->OnLootRollStarted.AddUniqueDynamic(this, &UDLRoyalLootRoll::OnStarted);
		Inv->OnLootRollFinished.AddUniqueDynamic(this, &UDLRoyalLootRoll::OnFinished);
	}
	if (Cards) Cards->ClearChildren();   // the layout may hold a preview card
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void UDLRoyalLootRoll::NativeDestruct()
{
	if (UDLInventoryComponent* Inv = Inventory.Get())
	{
		Inv->OnLootRollStarted.RemoveDynamic(this, &UDLRoyalLootRoll::OnStarted);
		Inv->OnLootRollFinished.RemoveDynamic(this, &UDLRoyalLootRoll::OnFinished);
	}
	Open.Reset();
	Super::NativeDestruct();
}

void UDLRoyalLootRoll::OnStarted(const FDLLootRollView& Roll)
{
	if (!Cards || !WidgetTree) return;
	FCard& C = Open.AddDefaulted_GetRef();
	C.View = Roll;
	// card = rounded backing (copied from the layout's CardTemplate brush when present) + content
	UOverlay* Card = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	if (const UImage* Back = Cast<UImage>(GetWidgetFromName(TEXT("CardBackTemplate"))))
	{
		UImage* B = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		B->SetBrush(Back->GetBrush());
		if (UOverlaySlot* OS = Card->AddChildToOverlay(B)) { OS->SetHorizontalAlignment(HAlign_Fill); OS->SetVerticalAlignment(VAlign_Fill); }
	}
	const UTextBlock* NameT = Cast<UTextBlock>(GetWidgetFromName(TEXT("CardNameTemplate")));
	const UTextBlock* SmallT = Cast<UTextBlock>(GetWidgetFromName(TEXT("CardSmallTemplate")));
	const UButton* BtnT = Cast<UButton>(GetWidgetFromName(TEXT("CardButtonTemplate")));
	const UTextBlock* BtnTextT = Cast<UTextBlock>(GetWidgetFromName(TEXT("CardButtonTextTemplate")));
	const UImage* BarT = Cast<UImage>(GetWidgetFromName(TEXT("CardTimerTemplate")));

	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	if (UOverlaySlot* OS = Card->AddChildToOverlay(Col)) OS->SetPadding(FMargin(18, 12));
	UHorizontalBox* Top = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UDLRoyalItemSlot* S = CreateWidget<UDLRoyalItemSlot>(GetOwningPlayer(), SlotClass()))
	{
		S->SetEntry(Roll.Entry, FDLItemRef(), nullptr);
		Top->AddChildToHorizontalBox(S);
	}
	UVerticalBox* Info = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	const FLinearColor RC = RarityColor(UDLInventoryRules::GetEntryRarity(Roll.Entry));
	Info->AddChildToVerticalBox(MakeText(WidgetTree, NameT, EntryName(Roll.Entry), &RC));
	Info->AddChildToVerticalBox(MakeText(WidgetTree, SmallT, Roll.SourceName));
	UTextBlock* Status = MakeText(WidgetTree, SmallT, FText::GetEmpty());
	Info->AddChildToVerticalBox(Status);
	if (UHorizontalBoxSlot* HS = Top->AddChildToHorizontalBox(Info)) { HS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); HS->SetPadding(FMargin(10, 0, 0, 0)); }
	Col->AddChildToVerticalBox(Top);

	UImage* Timer = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	if (BarT) Timer->SetBrush(BarT->GetBrush());
	Timer->SetDesiredSizeOverride(FVector2D(480.f, 6.f));
	Timer->SetRenderTransformPivot(FVector2D(0.f, 0.5f));
	if (UVerticalBoxSlot* VS = Col->AddChildToVerticalBox(Timer)) { VS->SetPadding(FMargin(0, 8)); VS->SetHorizontalAlignment(HAlign_Left); }
	UTextBlock* TimerText = MakeText(WidgetTree, SmallT, FText::GetEmpty());

	UHorizontalBox* Buttons = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const FText Labels[3] = { LOCTEXT("Need", "NEED"), LOCTEXT("Greed", "GREED"), LOCTEXT("Pass", "PASS") };
	for (int32 i = 0; i < 3; ++i)
	{
		UButton* B = MakeButton(WidgetTree, BtnT, BtnTextT, Labels[i]);
		B->OnClicked.AddUniqueDynamic(this, &UDLRoyalLootRoll::OnCardButton);
		if (UHorizontalBoxSlot* HS = Buttons->AddChildToHorizontalBox(B)) HS->SetPadding(FMargin(0, 0, 8, 0));
		C.Buttons.Add(B);
	}
	if (UHorizontalBoxSlot* HS = Buttons->AddChildToHorizontalBox(TimerText)) { HS->SetVerticalAlignment(VAlign_Center); HS->SetPadding(FMargin(8, 0, 0, 0)); }
	Col->AddChildToVerticalBox(Buttons);

	if (UVerticalBoxSlot* VS = Cards->AddChildToVerticalBox(Card)) VS->SetPadding(FMargin(0, 0, 0, 10));
	C.Root = Card;
	C.TimerFill = Timer;
	C.TimerText = TimerText;
	C.StatusText = Status;
	SetVisibleCards();
}

void UDLRoyalLootRoll::OnCardButton()
{
	// UButton::OnClicked has no sender: find the hovered button of an open card
	for (FCard& C : Open)
	{
		for (int32 i = 0; i < C.Buttons.Num(); ++i)
		{
			if (C.Buttons[i].IsValid() && C.Buttons[i]->IsHovered())
			{
				ChooseCard(C, i == 0 ? EDLRollChoice::Need : i == 1 ? EDLRollChoice::Greed : EDLRollChoice::Pass);
				return;
			}
		}
	}
}

void UDLRoyalLootRoll::ChooseCard(FCard& Card, EDLRollChoice Choice)
{
	if (Card.Chosen != EDLRollChoice::None || Card.ResultLeft >= 0.f) return;
	Card.Chosen = Choice;
	Super::Choose(Card.View.RollId, Choice);
	const int32 Pick = Choice == EDLRollChoice::Need ? 0 : Choice == EDLRollChoice::Greed ? 1 : 2;
	for (int32 i = 0; i < Card.Buttons.Num(); ++i)
	{
		if (!Card.Buttons[i].IsValid()) continue;
		Card.Buttons[i]->SetIsEnabled(false);
		Card.Buttons[i]->SetRenderOpacity(i == Pick ? 1.f : 0.35f);
	}
}

bool UDLRoyalLootRoll::HasPendingChoice() const
{
	for (const FCard& C : Open)
	{
		if (C.Chosen == EDLRollChoice::None && C.ResultLeft < 0.f) return true;
	}
	return false;
}

void UDLRoyalLootRoll::ChooseOldest(EDLRollChoice Choice)
{
	for (FCard& C : Open)
	{
		if (C.Chosen == EDLRollChoice::None && C.ResultLeft < 0.f) { ChooseCard(C, Choice); return; }
	}
}

void UDLRoyalLootRoll::OnFinished(const FDLLootRollResult& Result)
{
	for (FCard& C : Open)
	{
		if (C.View.RollId != Result.RollId) continue;
		C.ResultLeft = ResultSeconds;
		FString Line;
		for (const FDLLootRollLine& L : Result.Lines)
		{
			// localization_sk: roll choice words through LOCTEXT (native localization).
			const FString Ch = (L.Choice == EDLRollChoice::Need ? LOCTEXT("RollNeed", "Need") : L.Choice == EDLRollChoice::Greed ? LOCTEXT("RollGreed", "Greed") : LOCTEXT("RollPass", "Pass")).ToString();
			Line += FString::Printf(TEXT("%s%s %s %d"), Line.IsEmpty() ? TEXT("") : TEXT(" · "), *L.PlayerName, *Ch, L.Roll);
		}
		const FText Head = Result.WinnerName.IsEmpty() ? LOCTEXT("AllPassed", "Everyone passed: free for the group")
			: FText::Format(LOCTEXT("WonBy", "WON BY {0}"), FText::FromString(Result.WinnerName.ToUpper()));
		if (C.StatusText.IsValid()) C.StatusText->SetText(FText::Format(LOCTEXT("ResultLine", "{0}\n{1}"), Head, FText::FromString(Line)));
		for (TWeakObjectPtr<UButton>& B : C.Buttons) if (B.IsValid()) B->SetVisibility(ESlateVisibility::Collapsed);
		if (C.TimerFill.IsValid()) C.TimerFill->SetVisibility(ESlateVisibility::Collapsed);
		if (C.TimerText.IsValid()) C.TimerText->SetText(FText::GetEmpty());
	}
}

void UDLRoyalLootRoll::NativeTick(const FGeometry& Geo, float DeltaTime)
{
	Super::NativeTick(Geo, DeltaTime);
	bool bChanged = false;
	for (int32 i = Open.Num() - 1; i >= 0; --i)
	{
		FCard& C = Open[i];
		if (C.ResultLeft >= 0.f)
		{
			if ((C.ResultLeft -= DeltaTime) < 0.f)
			{
				if (C.Root.IsValid()) C.Root->RemoveFromParent();
				Open.RemoveAt(i);
				bChanged = true;
			}
			continue;
		}
		const float Left = GetSecondsLeft(C.View);
		const float Frac = C.View.Duration > 0.f ? FMath::Clamp(Left / C.View.Duration, 0.f, 1.f) : 0.f;
		if (C.TimerFill.IsValid()) C.TimerFill->SetRenderScale(FVector2D(Frac, 1.f));
		if (C.TimerText.IsValid()) C.TimerText->SetText(FText::Format(LOCTEXT("Secs", "{0}s"), FText::AsNumber(FMath::CeilToInt(Left))));
	}
	if (bChanged) SetVisibleCards();
}

void UDLRoyalLootRoll::SetVisibleCards()
{
	// newest at the bottom, at most MaxVisible
	const int32 First = FMath::Max(0, Open.Num() - FMath::Max(1, MaxVisible));
	for (int32 i = 0; i < Open.Num(); ++i)
	{
		if (Open[i].Root.IsValid()) Open[i].Root->SetVisibility(i >= First ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	}
}

// ================================================================================================ trade
void UDLRoyalTradeWindow::NativeConstruct()
{
	Super::NativeConstruct();
	if (UDLTradeComponent* T = GetTrade())
	{
		T->OnTradeRequested.AddUniqueDynamic(this, &UDLRoyalTradeWindow::OnRequested);
		T->OnTradeUpdated.AddUniqueDynamic(this, &UDLRoyalTradeWindow::OnUpdated);
		T->OnTradeEnded.AddUniqueDynamic(this, &UDLRoyalTradeWindow::OnEnded);
		bOpen = T->IsTrading();
		if (bOpen) OnUpdated(T->GetView());
	}
	if (AcceptButton) AcceptButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalTradeWindow::OnAccept);
	if (DeclineButton) DeclineButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalTradeWindow::OnDecline);
	if (LockButton) LockButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalTradeWindow::OnLock);
	if (ConfirmButton) ConfirmButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalTradeWindow::OnConfirm);
	if (CancelButton) CancelButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalTradeWindow::OnCancel);
	if (MyGoldBox) MyGoldBox->OnTextCommitted.AddUniqueDynamic(this, &UDLRoyalTradeWindow::OnGoldCommitted);
	ShowPanels();
}

void UDLRoyalTradeWindow::NativeDestruct()
{
	if (UDLTradeComponent* T = GetTrade())
	{
		T->OnTradeRequested.RemoveDynamic(this, &UDLRoyalTradeWindow::OnRequested);
		T->OnTradeUpdated.RemoveDynamic(this, &UDLRoyalTradeWindow::OnUpdated);
		T->OnTradeEnded.RemoveDynamic(this, &UDLRoyalTradeWindow::OnEnded);
	}
	Super::NativeDestruct();
}

void UDLRoyalTradeWindow::ShowPanels()
{
	SetShown(RequestPanel, bRequest);
	if (TradePanel) TradePanel->SetVisibility(bOpen ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	SetVisibility(bRequest || bOpen || ToastLeft > 0.f ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
}

void UDLRoyalTradeWindow::OnRequested(const FString& FromName, APlayerState* From)
{
	bRequest = true;
	RequestLeft = 30.f;
	SetText(RequestText, FText::Format(LOCTEXT("TradeReq", "{0} wants to trade with you"), FText::FromString(FromName)));
	ShowPanels();
}

void UDLRoyalTradeWindow::OnAccept() { if (UDLTradeComponent* T = GetTrade()) T->Server_RespondToRequest(true); bRequest = false; ShowPanels(); }
void UDLRoyalTradeWindow::OnDecline() { if (UDLTradeComponent* T = GetTrade()) T->Server_RespondToRequest(false); bRequest = false; ShowPanels(); }
void UDLRoyalTradeWindow::OnLock() { if (UDLTradeComponent* T = GetTrade()) T->Server_Lock(); }
void UDLRoyalTradeWindow::OnConfirm() { if (UDLTradeComponent* T = GetTrade()) T->Server_Confirm(); }
void UDLRoyalTradeWindow::OnCancel() { if (UDLTradeComponent* T = GetTrade()) T->Server_Cancel(); }

void UDLRoyalTradeWindow::OnGoldCommitted(const FText& Text, ETextCommit::Type Method)
{
	if (Method == ETextCommit::OnCleared) return;
	const int64 Amount = FMath::Max<int64>(0, FCString::Atoi64(*Text.ToString().Replace(TEXT(","), TEXT(""))));
	if (UDLTradeComponent* T = GetTrade()) T->Server_OfferGold(Amount);
}

static FText TradeStateText(EDLTradeState S)
{
	switch (S)
	{
	case EDLTradeState::Locked: return LOCTEXT("Locked", "LOCKED");
	case EDLTradeState::Confirmed: return LOCTEXT("Confirmed", "CONFIRMED");
	default: return LOCTEXT("Editing", "editing");
	}
}

void UDLRoyalTradeWindow::FillLines(UVerticalBox* Box, const FDLTradeOffer& Offer, bool bMine)
{
	if (!Box || !WidgetTree) return;
	Box->ClearChildren();
	const UTextBlock* LineT = PartnerText;
	for (const FDLTradeOfferLine& L : Offer.Lines)
	{
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UDLRoyalItemSlot* S = CreateWidget<UDLRoyalItemSlot>(GetOwningPlayer(), SlotClass()))
		{
			S->SetEntry(L.Preview, FDLItemRef(), nullptr);
			if (bMine)
			{
				const FGuid Id = L.EntryId;
				TWeakObjectPtr<UDLTradeComponent> WT = GetTrade();
				S->OnClicked.BindLambda([WT, Id](UDLRoyalItemSlot*, const FPointerEvent& Mouse)
				{
					if (Mouse.GetEffectingButton() == EKeys::RightMouseButton && WT.IsValid()) WT->Server_OfferItem(Id, 0);   // take it back
				});
				S->SetToolTipText(LOCTEXT("TakeBack", "Right-click to take it back"));
			}
			Row->AddChildToHorizontalBox(S);
		}
		const FLinearColor RC = RarityColor(UDLInventoryRules::GetEntryRarity(L.Preview));
		const FText Name = L.Count > 1 ? FText::Format(LOCTEXT("NameCount", "{0} x{1}"), EntryName(L.Preview), FText::AsNumber(L.Count)) : EntryName(L.Preview);
		if (UHorizontalBoxSlot* HS = Row->AddChildToHorizontalBox(MakeText(WidgetTree, LineT, Name, &RC)))
		{
			HS->SetVerticalAlignment(VAlign_Center);
			HS->SetPadding(FMargin(10, 0, 0, 0));
		}
		if (UVerticalBoxSlot* VS = Box->AddChildToVerticalBox(Row)) VS->SetPadding(FMargin(0, 3));
	}
}

void UDLRoyalTradeWindow::OnUpdated(const FDLTradeView& View)
{
	bOpen = View.bActive;
	if (bOpen) bRequest = false;
	SetText(PartnerText, FText::Format(LOCTEXT("Partner", "Trading with {0} (level {1})"), FText::FromString(View.PartnerName), FText::AsNumber(View.PartnerLevel)));
	FillLines(MyLines, View.Mine, true);
	FillLines(TheirLines, View.Theirs, false);
	SetText(TheirGoldText, FText::Format(LOCTEXT("TheirGold", "{0} gold"), FText::AsNumber(View.Theirs.Gold)));
	if (MyGoldBox && !MyGoldBox->HasKeyboardFocus()) MyGoldBox->SetText(FText::AsNumber(View.Mine.Gold));
	SetText(MyStateText, TradeStateText(View.Mine.State));
	SetText(TheirStateText, TradeStateText(View.Theirs.State));
	if (LockButton) LockButton->SetIsEnabled(View.Mine.State == EDLTradeState::Open);
	ShowPanels();
}

void UDLRoyalTradeWindow::OnEnded(EDLTradeEndReason Reason)
{
	bOpen = false;
	bRequest = false;
	FText Msg;
	switch (Reason)
	{
	case EDLTradeEndReason::Completed: Msg = LOCTEXT("TradeDone", "Trade complete"); break;
	case EDLTradeEndReason::Declined: Msg = LOCTEXT("TradeDeclined", "Trade declined"); break;
	case EDLTradeEndReason::TimedOut: Msg = LOCTEXT("TradeTimeout", "Trade timed out"); break;
	case EDLTradeEndReason::TooFar: Msg = LOCTEXT("TradeFar", "Trade cancelled: too far apart"); break;
	case EDLTradeEndReason::Combat: Msg = LOCTEXT("TradeCombat", "Trade cancelled: combat"); break;
	case EDLTradeEndReason::Died: Msg = LOCTEXT("TradeDied", "Trade cancelled: someone died"); break;
	case EDLTradeEndReason::NoSpace: Msg = LOCTEXT("TradeSpace", "Trade failed: not enough bag space"); break;
	default: Msg = LOCTEXT("TradeCancelled", "Trade cancelled"); break;
	}
	SetText(ToastText, Msg);
	ToastLeft = 3.f;
	ShowPanels();
}

void UDLRoyalTradeWindow::NativeTick(const FGeometry& Geo, float DeltaTime)
{
	Super::NativeTick(Geo, DeltaTime);
	if (bRequest && (RequestLeft -= DeltaTime) <= 0.f) OnDecline();   // auto-decline after 30 s
	if (ToastLeft > 0.f && (ToastLeft -= DeltaTime) <= 0.f) { SetText(ToastText, FText::GetEmpty()); ShowPanels(); }
	if (bOpen)
	{
		const UDLTradeComponent* T = GetTrade();
		const bool bCan = T && T->CanConfirmNow();
		if (ConfirmButton) ConfirmButton->SetIsEnabled(bCan);
		const float Wait = GetConfirmSecondsLeft();
		SetText(ConfirmText, Wait > 0.f ? FText::Format(LOCTEXT("ConfirmWait", "TRADE ({0})"), FText::AsNumber(FMath::CeilToInt(Wait))) : LOCTEXT("ConfirmGo", "TRADE"));
	}
}

bool UDLRoyalTradeWindow::NativeOnDrop(const FGeometry& Geo, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	if (UDLItemDragOperation* Op = Cast<UDLItemDragOperation>(Operation))
	{
		if (bOpen) { OfferDragged(Op); return true; }
	}
	return Super::NativeOnDrop(Geo, Event, Operation);
}

// ================================================================================================ grave
void UDLRoyalGraveLoot::NativeConstruct()
{
	Super::NativeConstruct();
	if (LootAllButton) LootAllButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalGraveLoot::OnLootAll);
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalGraveLoot::OnClose);
}

void UDLRoyalGraveLoot::NativeDestruct()
{
	SetGrave(nullptr);
	Super::NativeDestruct();
}

ADLGraveActor* UDLRoyalGraveLoot::GetGrave() const { return Grave.Get(); }

void UDLRoyalGraveLoot::SetGrave(ADLGraveActor* InGrave)
{
	if (ADLGraveActor* Old = Grave.Get()) Old->OnClaimed.RemoveDynamic(this, &UDLRoyalGraveLoot::OnClaimed);
	Grave = InGrave;
	if (!InGrave) return;
	InGrave->OnClaimed.AddUniqueDynamic(this, &UDLRoyalGraveLoot::OnClaimed);
	SetText(TitleText, FText::Format(LOCTEXT("GraveOf", "Grave of {0}"), FText::FromString(InGrave->GetHeroName())));
	SetText(ItemCountText, FText::AsNumber(InGrave->GetItemCount()));
	SetText(GoldText, DLRoyalUI::GoldText(InGrave->GetGold()));
	OnClaimed(InGrave->GetClaimedBy());
}

void UDLRoyalGraveLoot::OnClaimed(APlayerState* ClaimedBy)
{
	const APlayerController* PC = GetOwningPlayer();
	const bool bOther = ClaimedBy && (!PC || ClaimedBy != PC->PlayerState);
	if (LootAllButton) LootAllButton->SetIsEnabled(!ClaimedBy);
	SetText(ClaimText, bOther ? FText::Format(LOCTEXT("ClaimedBy", "Claimed by {0}"), FText::FromString(ClaimedBy->GetPlayerName()))
		: LOCTEXT("FirstLoots", "Contents go to whoever loots first"));
	if (ClaimedBy) OnClose();   // spec: close on OnClaimed
}

void UDLRoyalGraveLoot::LootAll()
{
	ADLGraveActor* G = Grave.Get();
	const APlayerController* PC = GetOwningPlayer();
	if (!G || !PC) return;
	if (UDLDeathComponent* D = UDLDeathComponent::FindFor(PC->GetPawn() ? (const AActor*)PC->GetPawn() : (const AActor*)PC->PlayerState))
	{
		D->RequestLootGrave(G);
	}
}

void UDLRoyalGraveLoot::OnLootAll() { LootAll(); }
void UDLRoyalGraveLoot::OnClose() { if (UDLRoyalWindowSubsystem* W = RoyalWindows(this)) W->CloseWindow(this); else SetVisibility(ESlateVisibility::Collapsed); }

void UDLRoyalGraveLoot::NativeTick(const FGeometry& Geo, float DeltaTime)
{
	Super::NativeTick(Geo, DeltaTime);
	const ADLGraveActor* G = Grave.Get();
	if (!G) return;
	const int32 S = FMath::Max(0, FMath::CeilToInt(G->GetSecondsLeft()));
	SetText(TimeLeftText, FText::FromString(FString::Printf(TEXT("%d:%02d"), S / 60, S % 60)));
}

// ================================================================================================ opener
void UDLRoyalWindowSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UDLRoyalWindowSubsystem::Deinitialize()
{
	for (UUserWidget* W : { Inventory.Get(), Vendor.Get(), Grave.Get(), LootRoll.Get(), Trade.Get() })
	{
		if (W) W->RemoveFromParent();
	}
	Inventory = Vendor = Grave = LootRoll = Trade = nullptr;
	Stack.Reset();
	Super::Deinitialize();
}

TStatId UDLRoyalWindowSubsystem::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLRoyalWindowSubsystem, STATGROUP_Tickables); }

UWorld* UDLRoyalWindowSubsystem::GetTickableGameObjectWorld() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetWorld() : nullptr;
}

bool UDLRoyalWindowSubsystem::IsTickable() const
{
	return !HasAnyFlags(RF_ClassDefaultObject) && GetLocalPlayer() != nullptr && UDLRoyalUISettings::Get()->bEnabled && CVarDLRoyalUI.GetValueOnGameThread() != 0;
}

APlayerController* UDLRoyalWindowSubsystem::GetPC() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	UWorld* World = LP ? LP->GetWorld() : nullptr;
	return (LP && World) ? LP->GetPlayerController(World) : nullptr;
}

UUserWidget* UDLRoyalWindowSubsystem::Make(const TSoftClassPtr<UUserWidget>& Cls, int32 ZOrder)
{
	APlayerController* PC = GetPC();
	if (!PC) return nullptr;
	UClass* C = DLRoyalClassCache::Load(Cls);
	if (!C) return nullptr;
	UUserWidget* W = CreateWidget<UUserWidget>(PC, C);
	if (W)
	{
		W->AddToPlayerScreen(ZOrder);
		W->SetVisibility(ESlateVisibility::Collapsed);
	}
	return W;
}

bool UDLRoyalWindowSubsystem::IsShown(const UUserWidget* W) const
{
	return W && W->IsInViewport() && W->GetVisibility() != ESlateVisibility::Collapsed && W->GetVisibility() != ESlateVisibility::Hidden;
}

void UDLRoyalWindowSubsystem::Show(UUserWidget* W, bool bShow)
{
	if (!W) return;
	// g7 R5: window open / close sounds (audio pack UI slots). The loot roll card is not a window.
	if (W != LootRoll && IsShown(W) != bShow)
	{
		UDLSoundLibrary::PlayUISound(GetPC(), bShow ? (W == Inventory ? FName(TEXT("UI.Window.Inventory.Open")) : FName(TEXT("UI.Window.Open"))) : FName(TEXT("UI.Window.Close")));
	}
	// SelfHitTestInvisible: the full-screen root lets clicks through; the window's own panels take them
	W->SetVisibility(bShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	Stack.Remove(W);
	if (bShow) Stack.Add(W);
	UpdateInputMode();
}

void UDLRoyalWindowSubsystem::UpdateInputMode()
{
	APlayerController* PC = GetPC();
	if (!PC) return;
	Stack.RemoveAll([this](const TWeakObjectPtr<UUserWidget>& W) { return !IsShown(W.Get()); });
	const bool bAny = Stack.Num() > 0;
	if (bAny && !PC->bShowMouseCursor)
	{
		bCursorWasShown = false;
		PC->SetShowMouseCursor(true);
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		PC->SetInputMode(Mode);
	}
	else if (!bAny && PC->bShowMouseCursor && !bCursorWasShown)
	{
		PC->SetShowMouseCursor(false);
		PC->SetInputMode(FInputModeGameOnly());
		bCursorWasShown = true;   // only undo what we did once
	}
}

void UDLRoyalWindowSubsystem::EnsureAlwaysOn()
{
	const UDLRoyalUISettings* S = UDLRoyalUISettings::Get();
	if (!LootRoll) { LootRoll = Make(S->LootRollClass, 20); if (LootRoll) LootRoll->SetVisibility(ESlateVisibility::SelfHitTestInvisible); }
	if (!Trade) Trade = Make(S->TradeClass, 30);   // hidden until a request or an open trade (it shows itself)
}

void UDLRoyalWindowSubsystem::ToggleInventory()
{
	if (!Inventory) Inventory = Make(UDLRoyalUISettings::Get()->InventoryClass, 10);
	Show(Inventory, !IsShown(Inventory));
}

void UDLRoyalWindowSubsystem::OpenVendor(UDLVendorComponent* InVendor)
{
	if (!Vendor) Vendor = Make(UDLRoyalUISettings::Get()->VendorClass, 11);
	if (UDLRoyalVendorWindow* V = Cast<UDLRoyalVendorWindow>(Vendor)) V->SetVendor(InVendor);
	Show(Vendor, InVendor != nullptr);
	// the bag opens next to it, and RMB there sells
	if (InVendor)
	{
		if (!IsShown(Inventory)) ToggleInventory();
		if (UDLInventoryWidgetBase* Inv = Cast<UDLInventoryWidgetBase>(Inventory)) Inv->ActiveVendor = InVendor;
	}
}

void UDLRoyalWindowSubsystem::OpenGrave(ADLGraveActor* InGrave)
{
	if (!Grave) Grave = Make(UDLRoyalUISettings::Get()->GraveClass, 12);
	if (UDLRoyalGraveLoot* G = Cast<UDLRoyalGraveLoot>(Grave)) G->SetGrave(InGrave);
	Show(Grave, InGrave != nullptr);
}

void UDLRoyalWindowSubsystem::CloseWindow(UUserWidget* Window)
{
	if (!Window) return;
	if (Window == Vendor)
	{
		if (UDLRoyalVendorWindow* V = Cast<UDLRoyalVendorWindow>(Vendor)) V->SetVendor(nullptr);
		if (UDLInventoryWidgetBase* Inv = Cast<UDLInventoryWidgetBase>(Inventory)) Inv->ActiveVendor = nullptr;
	}
	Show(Window, false);
}

void UDLRoyalWindowSubsystem::CloseTop()
{
	while (Stack.Num() > 0)
	{
		UUserWidget* W = Stack.Last().Get();
		Stack.Pop();
		if (IsShown(W)) { CloseWindow(W); return; }
	}
}

bool UDLRoyalWindowSubsystem::FindInteractTarget(ADLGraveActor*& OutGrave, UDLVendorComponent*& OutVendor) const
{
	OutGrave = nullptr;
	OutVendor = nullptr;
	APlayerController* PC = GetPC();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	UWorld* World = Pawn ? Pawn->GetWorld() : nullptr;
	if (!World) return false;
	const FVector At = Pawn->GetActorLocation();
	// graves first (time limited)
	float BestD = UDLCoreSystemsSettings::Get()->GraveLootRange;
	for (TActorIterator<ADLGraveActor> It(World); It; ++It)
	{
		const float D = FVector::Dist(At, It->GetActorLocation());
		if (D <= BestD && It->CanBeLootedBy(Pawn)) { BestD = D; OutGrave = *It; }
	}
	if (OutGrave) return true;
	BestD = UDLRoyalUISettings::Get()->VendorRange;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (UDLVendorComponent* V = It->FindComponentByClass<UDLVendorComponent>())
		{
			const float D = FVector::Dist(At, It->GetActorLocation());
			if (D <= BestD) { BestD = D; OutVendor = V; }
		}
	}
	return OutVendor != nullptr;
}

bool UDLRoyalWindowSubsystem::TryInteract()
{
	ADLGraveActor* BestGrave = nullptr;
	UDLVendorComponent* BestVendor = nullptr;
	FindInteractTarget(BestGrave, BestVendor);
	if (BestGrave) { OpenGrave(BestGrave); return true; }
	// crafting_ui: a crafting NPC in range wins over a farther shop (same NPC: crafting window, SHOP button inside)
	if (UDLRoyalCraftUISubsystem* Craft = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UDLRoyalCraftUISubsystem>() : nullptr)
	{
		if (Craft->TryInteractStation(BestVendor)) return true;
	}
	if (BestVendor) { OpenVendor(BestVendor); return true; }
	return false;
}

bool UDLRoyalWindowSubsystem::HasOpenWindow() const
{
	for (const TWeakObjectPtr<UUserWidget>& W : Stack)
	{
		if (IsShown(W.Get())) return true;
	}
	return false;
}

bool UDLRoyalWindowSubsystem::IsLootRollAwaitingChoice() const
{
	const UDLRoyalLootRoll* LR = Cast<UDLRoyalLootRoll>(LootRoll);
	return LR && LR->HasPendingChoice();
}

void UDLRoyalWindowSubsystem::Tick(float DeltaTime)
{
	APlayerController* PC = GetPC();
	if (!PC || !PC->IsLocalController() || !PC->PlayerState) return;   // PlayerState: the inventory lives there
	if (BoundPC.Get() != PC)
	{
		// new PC after travel: old widgets belong to the old world
		for (UUserWidget* W : { Inventory.Get(), Vendor.Get(), Grave.Get(), LootRoll.Get(), Trade.Get() }) if (W) W->RemoveFromParent();
		Inventory = Vendor = Grave = LootRoll = Trade = nullptr;
		Stack.Reset();
		BoundPC = PC;
	}
	EnsureAlwaysOn();

	const UDLRoyalUISettings* S = UDLRoyalUISettings::Get();
	// A key set to None (EKeys::Invalid) is not polled: InteractKey defaults to None because the hero's F / Interact
	// routes to TryInteract itself (one press, one action).
	auto RoyalKeyPressed = [PC](const FKey& Key) { return Key.IsValid() && PC->WasInputKeyJustPressed(Key); };
	// ui_keys_rebind: the inventory key follows Settings > Keybinds > "Inventory" (UI.Inventory); InventoryKey is the fallback.
	FKey InvKey = S->InventoryKey;
	if (const ULocalPlayer* InvLP = PC->GetLocalPlayer())
	{
		if (const UDLKeybindSubsystem* InvKeys = InvLP->GetSubsystem<UDLKeybindSubsystem>())
		{
			const FKey Bound = InvKeys->GetKeyForDevice(TEXT("UI.Inventory"), false);
			if (Bound.IsValid()) InvKey = Bound;
		}
	}
	if (RoyalKeyPressed(InvKey)) ToggleInventory();
	if (RoyalKeyPressed(S->CloseKey)) CloseTop();
	if (RoyalKeyPressed(S->InteractKey)) TryInteract();
	UDLRoyalLootRoll* LR = Cast<UDLRoyalLootRoll>(LootRoll);
	if (LR && LR->HasPendingChoice())
	{
		// Roll keys only while a card waits and the hero is alive: G is also Interact / "Rise again" when downed.
		const APawn* RollPawn = PC->GetPawn();
		const UDLDeathComponent* RollDeath = RollPawn ? UDLDeathComponent::FindFor(RollPawn) : nullptr;
		if (!RollDeath || RollDeath->IsAliveState())
		{
			// N also declines a paired-ultimate invite (ADLHUD::DrawPairedInvite): the invite keeps N while one is pending.
			const UDLPairedUltimateComponent* RollPaired = RollPawn ? UDLPairedUltimateComponent::FindFor(RollPawn) : nullptr;
			const bool bInvitePending = RollPaired && RollPaired->HasIncomingInvite();
			if (!bInvitePending && RoyalKeyPressed(S->RollNeedKey)) LR->ChooseOldest(EDLRollChoice::Need);
			else if (RoyalKeyPressed(S->RollGreedKey)) LR->ChooseOldest(EDLRollChoice::Greed);
			else if (RoyalKeyPressed(S->RollPassKey)) LR->ChooseOldest(EDLRollChoice::Pass);
		}
	}
	// RMB in the bag offers into an open trade
	if (UDLInventoryWidgetBase* Inv = Cast<UDLInventoryWidgetBase>(Inventory))
	{
		const UDLRoyalTradeWindow* T = Cast<UDLRoyalTradeWindow>(Trade);
		Inv->bTradeOpen = T && T->IsTradeOpen();
	}
	// grave closes itself when out of range
	if (const UDLRoyalGraveLoot* G = Cast<UDLRoyalGraveLoot>(Grave))
	{
		const ADLGraveActor* GA = G->GetGrave();
		if (IsShown(Grave) && (!GA || !PC->GetPawn() || FVector::Dist(GA->GetActorLocation(), PC->GetPawn()->GetActorLocation()) > UDLCoreSystemsSettings::Get()->GraveLootRange * 1.5f))
		{
			CloseWindow(Grave);
		}
	}
}

// ================================================================================================ console
static FAutoConsoleCommandWithWorldAndArgs GDLUIOpenCmd(
	TEXT("DL.UI.Open"),
	TEXT("DL.UI.Open Inventory | Vendor | Grave | Close - opens a royal window for the first local player (vendor/grave: the nearest one)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		UDLRoyalWindowSubsystem* W = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
		if (!W) return;
		const FString What = Args.Num() > 0 ? Args[0] : TEXT("Inventory");
		if (What.Equals(TEXT("Inventory"), ESearchCase::IgnoreCase)) W->ToggleInventory();
		else if (What.Equals(TEXT("Close"), ESearchCase::IgnoreCase)) W->CloseTop();
		else W->TryInteract();
	}));

#undef LOCTEXT_NAMESPACE
