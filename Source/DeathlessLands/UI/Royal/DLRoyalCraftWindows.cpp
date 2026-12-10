// DeathlessLands - crafting_ui (6 Dec 2026): Royal UI logic for WBP_Blacksmith, WBP_Enchanter, WBP_GemSockets. See the header.
#include "DLRoyalCraftWindows.h"   // same folder: works with or without a Public/Private module layout
#include "DLRoyalWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Blueprint/DragDropOperation.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Engine/DataTable.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Crafting/DLCraftingComponent.h"
#include "Crafting/DLCraftingSettings.h"
#include "Crafting/DLCraftingStationComponent.h"
#include "Crafting/DLCraftingSubsystem.h"
#include "Crafting/DLSkillSupportComponent.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryRules.h"
#include "Inventory/DLInventoryWidgets.h"
#include "Inventory/DLVendorComponent.h"
#include "Loot/DLItemCompareLibrary.h"
#include "Loot/DLItemRarityLibrary.h"
#include "Loot/DLLootSettings.h"
#include "Loot/DLLootSubsystem.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "WorldSpawn/DLTownNPC.h"
#include "Audio/DLSoundLibrary.h"

#define LOCTEXT_NAMESPACE "DLRoyalCraftUI"

static TAutoConsoleVariable<int32> CVarDLRoyalCraftUI(TEXT("dl.UI.CraftEnabled"), 1,   // R6 PC fix: "dl.UI.Craft" clashed with the DL.UI.Craft command (names are case-insensitive) and crashed startup
	TEXT("1 = F at a Blacksmith / Enchanter NPC opens the Royal crafting windows, right-click a gem opens the gem window. 0 = off (F opens the shop as before)."));

// Click kinds (UDLRoyalCraftClick::Kind). One list for all three windows.
namespace DLRoyalCraftKind
{
	enum : int32
	{
		None = 0, Recipe, Target, AddMat, RemoveMat, Item, RefineAction, Affix, Spell, Essence, SalvageToggle, SalvageSelect,
		Defense, Stone, FuseLevel, GemKind, Socket, Pouch, LinkSkill, ClearSteering
	};
}

namespace DLRoyalCraftUIPrivate
{
	static FLinearColor Hex(uint8 R, uint8 G, uint8 B, float A = 1.f)
	{
		FLinearColor C = FLinearColor::FromSRGBColor(FColor(R, G, B));   // LINEAR, from Whitie's sRGB palette
		C.A = A;
		return C;
	}
	static const FLinearColor& Gold()   { static const FLinearColor C = Hex(0xE8, 0xC7, 0x7A); return C; }
	static const FLinearColor& Text()   { static const FLinearColor C = Hex(0xD9, 0xCF, 0xBF); return C; }
	static const FLinearColor& Dim()    { static const FLinearColor C = Hex(0x8F, 0x84, 0x74); return C; }
	static const FLinearColor& Good()   { static const FLinearColor C = Hex(0x6F, 0xD3, 0x6F); return C; }
	static const FLinearColor& Bad()    { static const FLinearColor C = Hex(0xE0, 0x41, 0x3B); return C; }
	static const FLinearColor& Violet() { static const FLinearColor C = Hex(0xB4, 0x7C, 0xF0); return C; }

	static UDataTable* Table(const TSoftObjectPtr<UDataTable>& Soft)
	{
		return Soft.IsNull() ? nullptr : Soft.LoadSynchronous();   // cached by the asset system after the first load
	}

	static FString Spaced(const FString& In)
	{
		// "AttackPower" -> "Attack Power", "Mat_WolfFang" -> "Wolf Fang"
		FString S = In;
		int32 Us = INDEX_NONE;
		if (S.FindChar(TEXT('_'), Us)) S = S.Mid(Us + 1);
		FString Out;
		for (int32 i = 0; i < S.Len(); ++i)
		{
			const TCHAR C = S[i];
			if (i > 0 && FChar::IsUpper(C) && !FChar::IsUpper(S[i - 1])) Out.AppendChar(TEXT(' '));
			Out.AppendChar(C == TEXT('_') ? TEXT(' ') : C);
		}
		return Out;
	}

	static FText Pct(float V01, int32 Digits = 1)
	{
		FNumberFormattingOptions O;
		O.MinimumFractionalDigits = 0;
		O.MaximumFractionalDigits = Digits;
		return FText::Format(LOCTEXT("PctFmt", "{0}%"), FText::AsNumber(V01 * 100.f, &O));
	}

	static UClass* SlotWidgetClass()
	{
		UClass* C = UDLRoyalUISettings::Get()->ItemSlotClass.LoadSynchronous();
		return (C && C->IsChildOf(UDLRoyalItemSlot::StaticClass())) ? C : UDLRoyalItemSlot::StaticClass();
	}

	static const FName SupportGemStack(TEXT("ITEM_SupportGem"));
	static const FName EliteSigil(TEXT("ITEM_EliteSigil"));
	static const TCHAR* StonePrefix = TEXT("ITEM_StoneOfEnchant_L");
}

using namespace DLRoyalCraftUIPrivate;

// ================================================================================================ click
void UDLRoyalCraftClick::Fire()
{
	if (UDLRoyalCraftWindowBase* W = Window.Get())
	{
		UDLSoundLibrary::PlayUISound(W, TEXT("UI.Click"));
		W->HandleClick(Kind, Index, Id);
	}
}

// ================================================================================================ base: lifetime
void UDLRoyalCraftWindowBase::NativeConstruct()
{
	Super::NativeConstruct();
	if (UDLInventoryComponent* Inv = GetInventory())
	{
		Inv->OnInventoryChanged.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleInvChanged);
		Inv->OnGoldChanged.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleInvGold);
	}
	if (UDLCraftingComponent* C = GetCraftingComponent()) C->OnCraftOutcome.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleRoyalOutcome);
	if (Tab0) Tab0->OnClicked.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleTab0);
	if (Tab1) Tab1->OnClicked.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleTab1);
	if (Tab2) Tab2->OnClicked.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleTab2);
	if (Tab3) Tab3->OnClicked.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleTab3);
	if (ExtraButton1) ExtraButton1->OnClicked.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleExtra1);
	if (ExtraButton2) ExtraButton2->OnClicked.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleExtra2);
	if (ActionButton) ActionButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleAction);
	if (CloseButton) CloseButton->OnClicked.AddUniqueDynamic(this, &UDLRoyalCraftWindowBase::HandleClose);
	if (ToastText) ToastText->SetText(FText::GetEmpty());
	bDirty = true;
}

void UDLRoyalCraftWindowBase::NativeDestruct()
{
	if (UDLInventoryComponent* Inv = GetInventory())
	{
		Inv->OnInventoryChanged.RemoveDynamic(this, &UDLRoyalCraftWindowBase::HandleInvChanged);
		Inv->OnGoldChanged.RemoveDynamic(this, &UDLRoyalCraftWindowBase::HandleInvGold);
	}
	if (UDLCraftingComponent* C = GetCraftingComponent()) C->OnCraftOutcome.RemoveDynamic(this, &UDLRoyalCraftWindowBase::HandleRoyalOutcome);
	Clicks.Reset();
	Super::NativeDestruct();
}

void UDLRoyalCraftWindowBase::NativeTick(const FGeometry& Geo, float DeltaTime)
{
	Super::NativeTick(Geo, DeltaTime);
	if (ToastLeft > 0.f)
	{
		ToastLeft -= DeltaTime;
		if (ToastLeft <= 0.f && ToastText) ToastText->SetText(FText::GetEmpty());
	}
	RebuildWait -= DeltaTime;
	if (bDirty && RebuildWait <= 0.f && GetVisibility() != ESlateVisibility::Collapsed)
	{
		bDirty = false;
		RebuildWait = 0.12f;   // inventory bursts (a salvage adds 4 stacks) redraw once
		Rebuild();
	}
}

bool UDLRoyalCraftWindowBase::NativeOnDrop(const FGeometry& Geo, const FDragDropEvent& Event, UDragDropOperation* Operation)
{
	if (const UDLItemDragOperation* Op = Cast<UDLItemDragOperation>(Operation))
	{
		OnDroppedEntry(Op->Entry);
		return true;
	}
	return Super::NativeOnDrop(Geo, Event, Operation);
}

void UDLRoyalCraftWindowBase::SetStation(UDLCraftingStationComponent* InStation)
{
	Station = InStation;
	FText Sub;
	if (const ADLTownNPC* NPC = InStation ? Cast<ADLTownNPC>(InStation->GetOwner()) : nullptr)
	{
		Sub = FText::FromString(NPC->GetSpawnLabel().ToUpper());
	}
	if (SubtitleText && !Sub.IsEmpty()) SubtitleText->SetText(Sub);
	bDirty = true;
}

void UDLRoyalCraftWindowBase::ShowToast(const FText& Text, bool bBad)
{
	if (!ToastText) return;
	ToastText->SetText(Text);
	ToastText->SetColorAndOpacity(FSlateColor(bBad ? Bad() : Gold()));
	ToastLeft = 4.f;
}

void UDLRoyalCraftWindowBase::HandleInvChanged() { bDirty = true; }
void UDLRoyalCraftWindowBase::HandleInvGold(int64) { bDirty = true; }

void UDLRoyalCraftWindowBase::HandleRoyalOutcome(const FDLCraftOutcome& Outcome)
{
	LastOutcome = Outcome;
	bHasOutcome = true;
	if (!Outcome.Ok())
	{
		ShowToast(Outcome.Message.IsEmpty() ? LOCTEXT("Failed", "That did not work.") : Outcome.Message, true);
	}
	OnRoyalOutcome(Outcome);
	bDirty = true;
}

void UDLRoyalCraftWindowBase::HandleTab0() { OnTabPressed(0); }
void UDLRoyalCraftWindowBase::HandleTab1() { OnTabPressed(1); }
void UDLRoyalCraftWindowBase::HandleTab2() { OnTabPressed(2); }
void UDLRoyalCraftWindowBase::HandleTab3() { OnTabPressed(3); }
void UDLRoyalCraftWindowBase::HandleExtra1() { OnExtraPressed(0); }
void UDLRoyalCraftWindowBase::HandleExtra2() { OnExtraPressed(1); }
void UDLRoyalCraftWindowBase::HandleAction() { OnActionPressed(); }

void UDLRoyalCraftWindowBase::HandleClose()
{
	const APlayerController* PC = GetOwningPlayer();
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	if (UDLRoyalWindowSubsystem* W = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr) W->CloseWindow(this);
	else SetVisibility(ESlateVisibility::Collapsed);
}

// ================================================================================================ base: builders
void UDLRoyalCraftWindowBase::BeginRebuild()
{
	Clicks.Reset();
	if (LeftList) LeftList->ClearChildren();
	if (CenterList) CenterList->ClearChildren();
	if (ResultList) ResultList->ClearChildren();
	if (GoldText) GoldText->SetText(FText::AsNumber(GetGold()));
	if (MaterialsText) MaterialsText->SetText(MaterialsSummary());
}

UTextBlock* UDLRoyalCraftWindowBase::MakeLine(const UTextBlock* Tpl, const FText& InText, const FLinearColor* Color, bool bWrap)
{
	UTextBlock* T = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	if (Tpl)
	{
		T->SetFont(Tpl->GetFont());
		T->SetColorAndOpacity(Tpl->GetColorAndOpacity());
		T->SetShadowOffset(Tpl->GetShadowOffset());
		T->SetShadowColorAndOpacity(Tpl->GetShadowColorAndOpacity());
	}
	if (Color) T->SetColorAndOpacity(FSlateColor(*Color));
	T->SetAutoWrapText(bWrap);
	T->SetText(InText);
	return T;
}

UButton* UDLRoyalCraftWindowBase::MakeClick(const UButton* Tpl, UWidget* Content, int32 Kind, int32 Index, FName Id, bool bEnabled)
{
	UButton* B = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	if (Tpl) B->SetStyle(Tpl->GetStyle());
	if (Content)
	{
		if (UButtonSlot* S = Cast<UButtonSlot>(B->AddChild(Content)))
		{
			S->SetHorizontalAlignment(HAlign_Fill);
			S->SetVerticalAlignment(VAlign_Center);
		}
	}
	UDLRoyalCraftClick* C = NewObject<UDLRoyalCraftClick>(this);
	C->Window = this;
	C->Kind = Kind;
	C->Index = Index;
	C->Id = Id;
	B->OnClicked.AddDynamic(C, &UDLRoyalCraftClick::Fire);
	Clicks.Add(C);
	B->SetIsEnabled(bEnabled);
	return B;
}

UButton* UDLRoyalCraftWindowBase::MakeChip(const FText& Label, bool bSelected, int32 Kind, int32 Index, FName Id, bool bEnabled, const FLinearColor* Color)
{
	const FLinearColor Col = Color ? *Color : (bSelected ? Gold() : Text());
	UTextBlock* T = MakeLine(TplChipText ? TplChipText.Get() : TplBody.Get(), Label, &Col, false);
	T->SetJustification(ETextJustify::Center);
	return MakeClick(bSelected ? TplChipSel.Get() : TplChip.Get(), T, Kind, Index, Id, bEnabled);
}

UButton* UDLRoyalCraftWindowBase::MakeRow(const FText& Name, const FText& Sub, const FLinearColor& NameColor, bool bSelected, int32 Kind, int32 Index, FName Id,
	const FDLInventoryEntry* IconEntry, bool bEnabled)
{
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (IconEntry)
	{
		if (UDLRoyalItemSlot* S = CreateWidget<UDLRoyalItemSlot>(GetOwningPlayer(), SlotWidgetClass()))
		{
			S->SetEntry(*IconEntry, FDLItemRef(), nullptr);
			S->SetVisibility(ESlateVisibility::HitTestInvisible);   // the row button takes the click
			if (UHorizontalBoxSlot* HS = Row->AddChildToHorizontalBox(S)) HS->SetVerticalAlignment(VAlign_Center);
		}
	}
	UVerticalBox* Col = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Col->AddChildToVerticalBox(MakeLine(TplName, Name, &NameColor));
	if (!Sub.IsEmpty()) Col->AddChildToVerticalBox(MakeLine(TplSmall, Sub));
	if (UHorizontalBoxSlot* CS = Row->AddChildToHorizontalBox(Col))
	{
		CS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		CS->SetVerticalAlignment(VAlign_Center);
		CS->SetPadding(FMargin(IconEntry ? 10.f : 4.f, 2.f, 4.f, 2.f));
	}
	return MakeClick(bSelected ? TplRowButtonSel.Get() : TplRowButton.Get(), Row, Kind, Index, Id, bEnabled);
}

UWidget* UDLRoyalCraftWindowBase::MakePanel(UWidget* Content)
{
	UBorder* B = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	if (TplPanel) B->SetBrush(TplPanel->GetBrush());
	else B->SetBrushColor(FLinearColor(0.02f, 0.005f, 0.04f, 0.5f));
	B->SetPadding(FMargin(14.f, 10.f));
	if (Content) B->SetContent(Content);
	return B;
}

UWidget* UDLRoyalCraftWindowBase::MakeBar(const TArray<TPair<float, FLinearColor>>& Segments, float Height, float Total)
{
	USizeBox* Box = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Box->SetHeightOverride(Height);
	UOverlay* O = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
	Box->SetContent(O);
	UImage* Trough = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	if (TplTrough) Trough->SetBrush(TplTrough->GetBrush());
	else Trough->SetColorAndOpacity(FLinearColor(0.006f, 0.004f, 0.008f, 0.9f));
	if (UOverlaySlot* S = O->AddChildToOverlay(Trough)) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); }
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	float Used = 0.f;
	for (const TPair<float, FLinearColor>& Seg : Segments)
	{
		if (Seg.Key <= 0.0005f) continue;
		UImage* Fill = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		if (TplFill) Fill->SetBrush(TplFill->GetBrush());
		Fill->SetColorAndOpacity(Seg.Value);
		if (UHorizontalBoxSlot* HS = Row->AddChildToHorizontalBox(Fill))
		{
			FSlateChildSize Size(ESlateSizeRule::Fill);
			Size.Value = Seg.Key;
			HS->SetSize(Size);
			HS->SetPadding(FMargin(1.f, 2.f));
		}
		Used += Seg.Key;
	}
	if (Total - Used > 0.0005f)
	{
		USpacer* Rest = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass());
		if (UHorizontalBoxSlot* HS = Row->AddChildToHorizontalBox(Rest))
		{
			FSlateChildSize Size(ESlateSizeRule::Fill);
			Size.Value = Total - Used;
			HS->SetSize(Size);
		}
	}
	if (UOverlaySlot* S = O->AddChildToOverlay(Row)) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); }
	return Box;
}

UWrapBox* UDLRoyalCraftWindowBase::AddWrap(UPanelWidget* Parent)
{
	UWrapBox* W = WidgetTree->ConstructWidget<UWrapBox>(UWrapBox::StaticClass());
	W->SetInnerSlotPadding(FVector2D(6.f, 6.f));
	AddTo(Parent, W, FMargin(0.f, 4.f, 0.f, 8.f));
	return W;
}

void UDLRoyalCraftWindowBase::AddTo(UPanelWidget* Parent, UWidget* Child, const FMargin& Pad)
{
	if (!Parent || !Child) return;
	UPanelSlot* S = Parent->AddChild(Child);
	if (UVerticalBoxSlot* VS = Cast<UVerticalBoxSlot>(S)) { VS->SetPadding(Pad); VS->SetHorizontalAlignment(HAlign_Fill); }
	else if (UWrapBoxSlot* WS = Cast<UWrapBoxSlot>(S)) { WS->SetPadding(FMargin(0.f)); }
	else if (UHorizontalBoxSlot* HS = Cast<UHorizontalBoxSlot>(S)) { HS->SetPadding(Pad); HS->SetVerticalAlignment(VAlign_Center); }
}

void UDLRoyalCraftWindowBase::AddHead(UPanelWidget* Parent, const FText& InText)
{
	AddTo(Parent, MakeLine(TplHead, InText, nullptr, false), FMargin(2.f, 12.f, 0.f, 2.f));
}

void UDLRoyalCraftWindowBase::AddLine(UPanelWidget* Parent, const UTextBlock* Tpl, const FText& InText, const FLinearColor* Color)
{
	AddTo(Parent, MakeLine(Tpl, InText, Color), FMargin(2.f, 1.f));
}

void UDLRoyalCraftWindowBase::AddDivider(UPanelWidget* Parent)
{
	if (!TplDivider) return;
	UImage* D = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
	D->SetBrush(TplDivider->GetBrush());
	AddTo(Parent, D, FMargin(0.f, 6.f));
}

void UDLRoyalCraftWindowBase::AddItemCard(UPanelWidget* Parent, const FDLItemInstance& Item, int32 AffixClickKind, int32 SelectedAffix, int32 SpellClickKind, int32 SelectedSpell)
{
	if (!Parent || !Item.IsValid()) return;
	const FLinearColor RC = RarityLinear(Item.Rarity);
	AddTo(Parent, MakeLine(TplName, ItemName(Item), &RC), FMargin(2.f, 2.f));
	AddLine(Parent, TplSmall, ItemTypeLine(Item));
	AddDivider(Parent);
	const UWorld* World = GetWorld();
	const UDLLootSubsystem* Loot = World ? World->GetSubsystem<UDLLootSubsystem>() : nullptr;
	auto StatText = [Loot](const FDLRolledStat& S)
	{
		const FDLItemStatRow* Row = Loot ? Loot->FindStat(S.StatId) : nullptr;
		const FString Label = (Row && !Row->DisplayName.IsEmpty()) ? Row->DisplayName.ToString() : Spaced(S.StatId.ToString());
		return FText::Format(LOCTEXT("StatLine", "{0} {1}"), UDLItemCompareLibrary::FormatStat(S.StatId, S.Value, false), FText::FromString(Label));
	};
	for (const FDLRolledStat& S : Item.Implicits) AddLine(Parent, TplBody, StatText(S));
	if (AffixClickKind != 0)
	{
		UWrapBox* W = AddWrap(Parent);
		for (int32 i = 0; i < Item.Affixes.Num(); ++i)
		{
			const FLinearColor C = Violet();
			W->AddChildToWrapBox(MakeChip(StatText(Item.Affixes[i]), i == SelectedAffix, AffixClickKind, i, NAME_None, true, i == SelectedAffix ? nullptr : &C));
		}
	}
	else
	{
		for (const FDLRolledStat& S : Item.Affixes) AddLine(Parent, TplBody, StatText(S), &Violet());
	}
	const FLinearColor SpellC = Hex(0xFF, 0x8A, 0x3D);
	if (SpellClickKind != 0 && Item.GrantedSpells.Num())
	{
		AddLine(Parent, TplSmall, LOCTEXT("PickSpell", "Spells (pick one to swap):"));
		UWrapBox* W = AddWrap(Parent);
		for (int32 i = 0; i < Item.GrantedSpells.Num(); ++i)
		{
			W->AddChildToWrapBox(MakeChip(SkillName(Item.GrantedSpells[i]), i == SelectedSpell, SpellClickKind, i, NAME_None, true, i == SelectedSpell ? nullptr : &SpellC));
		}
	}
	else
	{
		for (const FName& Spell : Item.GrantedSpells) AddLine(Parent, TplBody, FText::Format(LOCTEXT("SpellLine", "Spell: {0}"), SkillName(Spell)), &SpellC);
	}
	if (!Item.LegendarySpell.IsNone())
	{
		const FLinearColor Leg = RarityLinear(EDLRarity::Legendary);
		AddLine(Parent, TplBody, FText::Format(LOCTEXT("LegSpellLine", "Legendary spell: {0}"), SkillName(Item.LegendarySpell)), &Leg);
	}
	if (!Item.SetId.IsNone())
	{
		const FLinearColor SetC = Hex(0x5F, 0xE0, 0xA0);
		AddLine(Parent, TplBody, FText::Format(LOCTEXT("SetLine", "Set: {0}"), FText::FromString(Spaced(Item.SetId.ToString()))), &SetC);
	}
	if (Item.SocketCount > 0)
	{
		FString Dots;
		for (int32 i = 0; i < Item.SocketCount; ++i) Dots += i < Item.Gems.Num() ? TEXT("◆") : TEXT("◇");
		AddLine(Parent, TplBody, FText::Format(LOCTEXT("SocketLine", "Sockets {0}  ({1}/{2})"), FText::FromString(Dots), FText::AsNumber(Item.Gems.Num()), FText::AsNumber(Item.SocketCount)));
	}
}

void UDLRoyalCraftWindowBase::SetTabLabels(const TArray<FText>& Labels, int32 Active)
{
	UButton* Tabs[4] = { Tab0, Tab1, Tab2, Tab3 };
	UTextBlock* Texts[4] = { Tab0Text, Tab1Text, Tab2Text, Tab3Text };
	for (int32 i = 0; i < 4; ++i)
	{
		if (Tabs[i]) Tabs[i]->SetVisibility(Labels.IsValidIndex(i) ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (Texts[i] && Labels.IsValidIndex(i))
		{
			Texts[i]->SetText(Labels[i]);
			Texts[i]->SetColorAndOpacity(FSlateColor(i == Active ? Gold() : Dim()));
		}
	}
}

void UDLRoyalCraftWindowBase::SetAction(const FText& Label, bool bEnabled)
{
	if (ActionText) ActionText->SetText(Label);
	if (ActionButton)
	{
		ActionButton->SetVisibility(Label.IsEmpty() ? ESlateVisibility::Hidden : ESlateVisibility::Visible);
		ActionButton->SetIsEnabled(bEnabled);
	}
}

void UDLRoyalCraftWindowBase::SetFee(int64 Gold, bool bAffordable)
{
	if (!FeeText) return;
	FeeText->SetText(Gold > 0 ? FText::Format(LOCTEXT("Fee", "Fee {0} gold"), FText::AsNumber(Gold)) : FText::GetEmpty());
	FeeText->SetColorAndOpacity(FSlateColor(bAffordable ? Text() : Bad()));
}

// ================================================================================================ base: data
UDLInventoryComponent* UDLRoyalCraftWindowBase::GetInventory() const
{
	const APlayerController* PC = GetOwningPlayer();
	return PC ? UDLInventoryComponent::FindFor(PC->PlayerState) : nullptr;
}

int32 UDLRoyalCraftWindowBase::GetHeroLevel() const
{
	const APlayerController* PC = GetOwningPlayer();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	const UDLWorldDirectorSubsystem* WD = GetWorld() ? GetWorld()->GetSubsystem<UDLWorldDirectorSubsystem>() : nullptr;
	return (Pawn && WD) ? FMath::Max(1, WD->GetHeroLevel(Pawn)) : 1;
}

int64 UDLRoyalCraftWindowBase::GetGold() const
{
	const UDLInventoryComponent* Inv = GetInventory();
	return Inv ? Inv->GetGoldAmount() : 0;
}

FString UDLRoyalCraftWindowBase::MaterialKind(FName MaterialId) const
{
	const UDataTable* T = Table(GetDefault<UDLLootSettings>()->Materials);
	const FDLMaterialRow* Row = T ? T->FindRow<FDLMaterialRow>(MaterialId, TEXT("DLRoyalCraft"), false) : nullptr;
	return Row ? Row->Kind : FString();
}

TArray<FDLStackDrop> UDLRoyalCraftWindowBase::StacksOfKind(const FString& Kind) const
{
	TMap<FName, int32> Sum;
	if (const UDLInventoryComponent* Inv = GetInventory())
	{
		for (const FDLInventoryEntry& E : Inv->GetEntries())
		{
			if (E.Kind == EDLEntryKind::Stack && !E.bTradeLocked && MaterialKind(E.StackId) == Kind) Sum.FindOrAdd(E.StackId) += E.Count;
		}
	}
	TArray<FDLStackDrop> Out;
	for (const TPair<FName, int32>& P : Sum) Out.Add(FDLStackDrop(P.Key, P.Value, -1));
	Out.Sort([](const FDLStackDrop& A, const FDLStackDrop& B) { return A.Count > B.Count; });
	return Out;
}

int32 UDLRoyalCraftWindowBase::CountKind(const FString& Kind) const
{
	int32 N = 0;
	for (const FDLStackDrop& S : StacksOfKind(Kind)) N += S.Count;
	return N;
}

int32 UDLRoyalCraftWindowBase::CountStack(FName StackId, int32 Level) const
{
	const UDLInventoryComponent* Inv = GetInventory();
	return Inv ? Inv->CountStackTotal(StackId, Level) : 0;
}

FText UDLRoyalCraftWindowBase::StackName(FName StackId, int32 Level) const
{
	const FText Name = UDLInventoryRules::GetEntryDisplayName(FDLInventoryEntry::MakeStack(StackId, 1, Level));
	return Name.IsEmpty() ? FText::FromString(Spaced(StackId.ToString())) : Name;
}

TArray<FDLInventoryEntry> UDLRoyalCraftWindowBase::GearEntries(bool bWorn, bool bBag) const
{
	TArray<FDLInventoryEntry> Out;
	const UDLInventoryComponent* Inv = GetInventory();
	if (!Inv) return Out;
	for (const FDLInventoryEntry& E : Inv->GetEntries())
	{
		if (E.Kind != EDLEntryKind::Gear || !E.Item.IsValid()) continue;
		if (E.IsEquipped() && E.GetEquipSlot() == EDLEquipSlot::Underwear) continue;   // base underwear is never crafted on
		if ((E.IsEquipped() && bWorn) || (!E.IsEquipped() && bBag)) Out.Add(E);
	}
	Out.Sort([](const FDLInventoryEntry& A, const FDLInventoryEntry& B)
	{
		if (A.IsEquipped() != B.IsEquipped()) return A.IsEquipped();
		if (A.IsEquipped()) return A.SlotIndex < B.SlotIndex;
		if (A.Item.Rarity != B.Item.Rarity) return A.Item.Rarity > B.Item.Rarity;
		return A.Item.ItemLevel > B.Item.ItemLevel;
	});
	return Out;
}

FText UDLRoyalCraftWindowBase::ItemName(const FDLItemInstance& Item) const
{
	return UDLItemCompareLibrary::GetItemDisplayName(Item);
}

bool UDLRoyalCraftWindowBase::IsWeapon(const FDLItemInstance& Item) const
{
	const UDLLootSubsystem* Loot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;
	const FDLItemBaseRow* Base = Loot ? Loot->FindBase(Item.BaseId) : nullptr;
	return Base && Base->Category == TEXT("Weapon");
}

FText UDLRoyalCraftWindowBase::ItemTypeLine(const FDLItemInstance& Item) const
{
	const UDLLootSubsystem* Loot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;
	const FDLItemBaseRow* Base = Loot ? Loot->FindBase(Item.BaseId) : nullptr;
	FString Kind = Base ? (Base->Category == TEXT("Weapon") ? FString::Printf(TEXT("%s %s"), Base->Hands >= 2 ? TEXT("Two-handed") : TEXT("One-handed"), *Base->WeaponType)
		: FString::Printf(TEXT("%s %s"), *Base->ArmorClass, *Base->Slot)) : FString();
	return FText::Format(LOCTEXT("TypeLine", "{0} · {1} · item level {2}"), UDLItemRarityLibrary::GetRarityName(Item.Rarity), FText::FromString(Kind), FText::AsNumber(Item.ItemLevel));
}

FText UDLRoyalCraftWindowBase::SkillName(FName Skill) const
{
	if (Skill.IsNone()) return FText::GetEmpty();
	if (const UDLSkillDataSubsystem* S = UDLSkillDataSubsystem::Get(this))
	{
		const FText N = S->GetSkillDisplayName(Skill);
		if (!N.IsEmpty()) return N;
	}
	return FText::FromString(Spaced(Skill.ToString()));
}

FText UDLRoyalCraftWindowBase::GemName(const FDLSocketedGem& Gem) const
{
	const UDLCraftingSubsystem* S = GetCrafting();
	const FDLSupportGemRow* Row = S ? S->FindGem(Gem.GemId) : nullptr;
	const FText Base = (Row && !Row->DisplayName.IsEmpty()) ? Row->DisplayName : FText::FromString(Spaced(Gem.GemId.ToString()));
	return Gem.Grade == EDLGemGrade::Greater ? FText::Format(LOCTEXT("GreaterGem", "Greater {0}"), Base) : Base;
}

FLinearColor UDLRoyalCraftWindowBase::RarityLinear(EDLRarity Rarity)
{
	return UDLItemRarityLibrary::GetRarityColor(Rarity);
}

FLinearColor UDLRoyalCraftWindowBase::GemColor(const FDLSocketedGem& Gem)
{
	switch (Gem.Grade)
	{
	case EDLGemGrade::Legendary: return RarityLinear(EDLRarity::Legendary);
	case EDLGemGrade::Greater:   return Hex(0xD8, 0xDE, 0xE8);   // silver
	default:                     return Violet();
	}
}

FText UDLRoyalCraftWindowBase::MaterialsSummary() const
{
	return FText::Format(LOCTEXT("MatSummary", "Scrap {0} · Family {1} · Essence {2} · Shards {3} · Cores {4} · Sigils {5}"),
		FText::AsNumber(CountKind(TEXT("Scrap"))), FText::AsNumber(CountKind(TEXT("Family"))), FText::AsNumber(CountKind(TEXT("Essence"))),
		FText::AsNumber(CountKind(TEXT("DungeonShard"))), FText::AsNumber(CountKind(TEXT("BossCore"))), FText::AsNumber(CountStack(EliteSigil)));
}

FText UDLRoyalCraftWindowBase::NeedsText(const FDLMaterialNeeds& Need, bool& bOutHaveAll) const
{
	bOutHaveAll = true;
	TArray<FString> Parts;
	auto Add = [&](int32 N, int32 Have, const FString& Label)
	{
		if (N <= 0) return;
		if (Have < N) bOutHaveAll = false;
		Parts.Add(FString::Printf(TEXT("%d %s (have %d)%s"), N, *Label, Have, Have < N ? TEXT(" ✖") : TEXT("")));
	};
	Add(Need.Scrap, CountKind(TEXT("Scrap")), TEXT("Scrap"));
	Add(Need.Family, CountKind(TEXT("Family")), TEXT("Family"));
	if (!Need.EssenceId.IsNone()) Add(Need.Essence, CountStack(Need.EssenceId), StackName(Need.EssenceId).ToString());
	else Add(Need.Essence, CountKind(TEXT("Essence")), TEXT("Essence"));
	Add(Need.DungeonShard, CountKind(TEXT("DungeonShard")), TEXT("Shards"));
	Add(Need.BossCore, CountKind(TEXT("BossCore")), TEXT("Boss Core"));
	Add(Need.EliteSigils, CountStack(EliteSigil), TEXT("Elite Sigils"));
	if (Need.Gold > GetGold()) bOutHaveAll = false;
	return Parts.Num() ? FText::FromString(FString::Join(Parts, TEXT("  ·  "))) : LOCTEXT("NoMats", "No materials needed");
}

bool UDLRoyalCraftWindowBase::StationOffers(EDLCraftStation Service) const
{
	const UDLCraftingStationComponent* S = Station.Get();
	return S && EnumHasAnyFlags(S->GetServices(), Service);
}

void UDLRoyalCraftWindowBase::OpenSibling(int32 Which)
{
	const APlayerController* PC = GetOwningPlayer();
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	if (!LP) return;
	UDLRoyalWindowSubsystem* Royal = LP->GetSubsystem<UDLRoyalWindowSubsystem>();
	UDLRoyalCraftUISubsystem* Craft = LP->GetSubsystem<UDLRoyalCraftUISubsystem>();
	switch (Which)
	{
	case 0:
		if (UDLVendorComponent* V = (Station.IsValid() && Station->GetOwner()) ? Station->GetOwner()->FindComponentByClass<UDLVendorComponent>() : nullptr)
		{
			if (Royal) Royal->OpenVendor(V);
		}
		break;
	case 1: case 2:
		if (Craft) Craft->OpenStationWindow(Station.Get(), Which);
		break;
	case 3:
		if (Craft) Craft->ToggleGemSockets();
		break;
	case 4:
		if (Royal) Royal->ToggleInventory();
		break;
	default: break;
	}
}

// ================================================================================================ blacksmith
void UDLRoyalBlacksmithWindow::OnOpened()
{
	Super::OnOpened();
	SalvagePick.Reset();
	SalvageQueue.Reset();
	bSalvageArmed = false;
	// a defence crafter (Services "DefenceCraft" without "Craft") opens on the Defenses tab
	if (const ADLTownNPC* NPC = Station.IsValid() ? Cast<ADLTownNPC>(Station->GetOwner()) : nullptr)
	{
		const FString Svc = NPC->GetServices();
		if (Svc.Contains(TEXT("DefenceCraft")) && !Svc.Replace(TEXT("DefenceCraft"), TEXT("")).Contains(TEXT("Craft"))) TabIndex = 3;
	}
}

void UDLRoyalBlacksmithWindow::ShowTab(int32 Index)
{
	TabIndex = FMath::Clamp(Index, 0, 3);
	bSalvageArmed = false;
	MarkDirty();
}

void UDLRoyalBlacksmithWindow::OnExtraPressed(int32 Index)
{
	if (Index == 0) OpenSibling(0);                         // SHOP
	else OpenSibling(StationOffers(EDLCraftStation::Enchanter) ? 2 : 3);   // ENCHANTER (or GEMS)
}

void UDLRoyalBlacksmithWindow::OnDroppedEntry(const FDLInventoryEntry& Entry)
{
	if (Entry.Kind == EDLEntryKind::Stack)
	{
		const FString Kind = MaterialKind(Entry.StackId);
		if (Kind == TEXT("Family") || Kind == TEXT("Essence"))
		{
			FDLStackDrop* Have = Steering.FindByPredicate([&](const FDLStackDrop& S) { return S.ItemId == Entry.StackId; });
			if (Have) Have->Count = FMath::Min(Have->Count + 1, CountStack(Entry.StackId));
			else Steering.Add(FDLStackDrop(Entry.StackId, 1, -1));
			ShowTab(0);
		}
		return;
	}
	if (Entry.Kind != EDLEntryKind::Gear) return;
	if (TabIndex == 2 && !Entry.IsEquipped())
	{
		SalvagePick.Add(Entry.Item.ItemId);
		MarkDirty();
		return;
	}
	RefineItem = Entry.Item.ItemId;
	AffixIndex = SpellIndex = -1;
	ShowTab(1);
}

TArray<FName> UDLRoyalBlacksmithWindow::ForgeTargets(bool bWeapons) const
{
	TArray<FName> Out;
	const UDataTable* Bases = Table(GetDefault<UDLLootSettings>()->ItemBases);
	if (!Bases) return Out;
	Bases->ForeachRow<FDLItemBaseRow>(TEXT("DLRoyalCraft"), [&](const FName&, const FDLItemBaseRow& Row)
	{
		if (Row.Category == TEXT("Weapon") && bWeapons && !Row.WeaponType.IsEmpty()) Out.AddUnique(FName(*Row.WeaponType));
		else if (Row.Category == TEXT("Armor") && !bWeapons && !Row.Slot.IsEmpty()) Out.AddUnique(FName(*Row.Slot));
	});
	if (bWeapons) Out.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	return Out;
}

FDLForgeRequest UDLRoyalBlacksmithWindow::MakeForgeRequest() const
{
	FDLForgeRequest R;
	R.RecipeId = RecipeId;
	R.Target = Target;
	R.Materials = Steering;
	return R;
}

void UDLRoyalBlacksmithWindow::HandleClick(int32 Kind, int32 Index, FName Id)
{
	switch (Kind)
	{
	case DLRoyalCraftKind::Recipe: RecipeId = Id; break;
	case DLRoyalCraftKind::Target: Target = Id; break;
	case DLRoyalCraftKind::AddMat:
	{
		FDLStackDrop* Have = Steering.FindByPredicate([&](const FDLStackDrop& S) { return S.ItemId == Id; });
		if (Have) Have->Count = FMath::Min(Have->Count + 1, CountStack(Id));
		else Steering.Add(FDLStackDrop(Id, 1, -1));
		break;
	}
	case DLRoyalCraftKind::RemoveMat:
		if (Steering.IsValidIndex(Index) && --Steering[Index].Count <= 0) Steering.RemoveAt(Index);
		break;
	case DLRoyalCraftKind::ClearSteering: Steering.Reset(); break;
	case DLRoyalCraftKind::Item:
		if (ListedItems.IsValidIndex(Index))
		{
			if (TabIndex == 2)
			{
				const FGuid G = ListedItems[Index];
				if (SalvagePick.Contains(G)) SalvagePick.Remove(G); else SalvagePick.Add(G);
				bSalvageArmed = false;
			}
			else
			{
				RefineItem = ListedItems[Index];
				AffixIndex = SpellIndex = -1;
			}
		}
		break;
	case DLRoyalCraftKind::RefineAction: RefineAction = static_cast<EDLCraftAction>(Index); break;
	case DLRoyalCraftKind::Affix: AffixIndex = Index; RefineAction = EDLCraftAction::RerollOneAffix; break;
	case DLRoyalCraftKind::Spell: SpellIndex = Index; RefineAction = EDLCraftAction::SwapWeaponSpell; break;
	case DLRoyalCraftKind::Essence: EssenceId = (EssenceId == Id) ? NAME_None : Id; break;
	case DLRoyalCraftKind::SalvageSelect:
	{
		SalvagePick.Reset();
		bSalvageArmed = false;
		if (Index > 0)
		{
			for (const FDLInventoryEntry& E : GearEntries(false, true))
			{
				if (E.bTradeLocked) continue;
				const bool bPick = Index == 3 ? E.bJunk : static_cast<int32>(E.Item.Rarity) < Index;   // 1 Common, 2 Common+Magic, 3 junk
				if (bPick) SalvagePick.Add(E.Item.ItemId);
			}
		}
		break;
	}
	case DLRoyalCraftKind::Defense: DefenseId = Id; break;
	default: break;
	}
	MarkDirty();
}

void UDLRoyalBlacksmithWindow::Rebuild()
{
	BeginRebuild();
	SetTabLabels({ LOCTEXT("TabForge", "Forge"), LOCTEXT("TabRefine", "Refine"), LOCTEXT("TabSalvage", "Salvage"), LOCTEXT("TabDefenses", "Defenses") }, TabIndex);
	if (ExtraButton1) ExtraButton1->SetVisibility(Station.IsValid() && Station->GetOwner() && Station->GetOwner()->FindComponentByClass<UDLVendorComponent>() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (ExtraButton2Text) ExtraButton2Text->SetText(StationOffers(EDLCraftStation::Enchanter) ? LOCTEXT("ToEnchanter", "ENCHANTER") : LOCTEXT("ToGems", "GEMS"));
	ListedItems.Reset();
	ListedNames.Reset();
	switch (TabIndex)
	{
	case 0: BuildForge(); break;
	case 1: BuildRefine(); break;
	case 2: BuildSalvage(); break;
	default: BuildDefenses(); break;
	}
	BuildResult();
}

void UDLRoyalBlacksmithWindow::BuildForge()
{
	UDLCraftingSubsystem* S = GetCrafting();
	if (LeftHeader) LeftHeader->SetText(LOCTEXT("Recipes", "RECIPES"));
	if (CenterHeader) CenterHeader->SetText(LOCTEXT("WhatToForge", "WHAT TO FORGE"));
	const int32 Hero = GetHeroLevel();
	const UDataTable* Recipes = Table(GetDefault<UDLCraftingSettings>()->ForgeRecipes);
	const FDLForgeRecipeRow* Sel = S ? S->FindRecipe(RecipeId) : nullptr;
	if (Recipes)
	{
		if (!Sel && Recipes->GetRowNames().Num()) { RecipeId = Recipes->GetRowNames()[0]; Sel = S ? S->FindRecipe(RecipeId) : nullptr; }
		Recipes->ForeachRow<FDLForgeRecipeRow>(TEXT("DLRoyalCraft"), [&](const FName& Key, const FDLForgeRecipeRow& Row)
		{
			TArray<FString> Cost;
			if (Row.Scrap) Cost.Add(FString::Printf(TEXT("%d Scrap"), Row.Scrap));
			if (Row.Family) Cost.Add(FString::Printf(TEXT("%d Family"), Row.Family));
			if (Row.Essence) Cost.Add(FString::Printf(TEXT("%d Essence"), Row.Essence));
			if (Row.DungeonShard) Cost.Add(FString::Printf(TEXT("%d Shards"), Row.DungeonShard));
			if (Row.BossCore) Cost.Add(FString::Printf(TEXT("%d Boss Core"), Row.BossCore));
			// best two odds as a hint ("Rare 49% · Legendary 3.3%")
			const TArray<float> Odds = S ? S->GetForgeOdds(Key) : TArray<float>();
			int32 Lo = -1, Hi = -1;
			for (int32 i = 0; i < Odds.Num(); ++i) if (Odds[i] > 0.0005f) { if (Lo < 0) Lo = i; Hi = i; }
			FString Hint = FString::Join(Cost, TEXT(" + "));
			if (Lo >= 0)
			{
				Hint += FString::Printf(TEXT("\n%s → %s %s"), *UDLItemRarityLibrary::GetRarityName((EDLRarity)Lo).ToString(),
					*UDLItemRarityLibrary::GetRarityName((EDLRarity)Hi).ToString(), *Pct(Odds[Hi]).ToString());
			}
			const bool bLevelOk = Hero >= Row.MinCharacterLevel;
			if (!bLevelOk) Hint += FString::Printf(TEXT("\nNeeds level %d"), Row.MinCharacterLevel);
			const FText Name = Row.DisplayName.IsEmpty() ? FText::FromName(Key) : Row.DisplayName;
			AddTo(LeftList, MakeRow(Name, FText::FromString(Hint), Key == RecipeId ? Gold() : Text(), Key == RecipeId, DLRoyalCraftKind::Recipe, 0, Key, nullptr, bLevelOk));
		});
	}
	if (!Sel || !S)
	{
		AddLine(CenterList, TplBody, LOCTEXT("NoRecipes", "The forge tables are not loaded (Project Settings > DeathlessLands Crafting)."), &Bad());
		SetAction(LOCTEXT("ActForge", "FORGE"), false);
		SetFee(0, true);
		return;
	}

	// what to forge
	if (Sel->SurpriseOnly) Target = NAME_None;
	const bool bSurprise = Target.IsNone();
	UWrapBox* Targets = AddWrap(CenterList);
	const FLinearColor Vi = Violet();
	Targets->AddChildToWrapBox(MakeChip(FText::Format(LOCTEXT("Surprise", "✦ Surprise me · materials ×{0}"),
		FText::AsNumber(S->GetGlobal(TEXT("ForgeAnyTargetCostMult"), 0.75f))), bSurprise, DLRoyalCraftKind::Target, 0, NAME_None, true, bSurprise ? nullptr : &Vi));
	if (!Sel->SurpriseOnly)
	{
		for (const FName& T : ForgeTargets(true)) Targets->AddChildToWrapBox(MakeChip(FText::FromString(Spaced(T.ToString())), T == Target, DLRoyalCraftKind::Target, 0, T));
		UWrapBox* Armor = AddWrap(CenterList);
		for (const FName& T : ForgeTargets(false)) Armor->AddChildToWrapBox(MakeChip(FText::FromName(T), T == Target, DLRoyalCraftKind::Target, 0, T));
	}
	else
	{
		AddLine(CenterList, TplSmall, LOCTEXT("SurpriseOnly", "This recipe always makes a random weapon or armor piece."));
	}

	// steering materials
	AddHead(CenterList, LOCTEXT("MatHead", "STEER WITH MATERIALS"));
	const FDLMaterialNeeds Need = S->GetForgeNeeds(RecipeId, bSurprise, Hero);
	UWrapBox* Chosen = AddWrap(CenterList);
	for (int32 i = 0; i < Steering.Num(); ++i)
	{
		Chosen->AddChildToWrapBox(MakeChip(FText::Format(LOCTEXT("Steer", "{0} ×{1}  ✕"), StackName(Steering[i].ItemId), FText::AsNumber(Steering[i].Count)), true, DLRoyalCraftKind::RemoveMat, i));
	}
	if (Steering.Num()) Chosen->AddChildToWrapBox(MakeChip(LOCTEXT("ClearSteer", "Clear"), false, DLRoyalCraftKind::ClearSteering, 0));
	else AddLine(CenterList, TplSmall, LOCTEXT("SteerHint", "Click an Essence or Family material below (or drag it from your bag) to steer the affixes."));
	UWrapBox* Owned = AddWrap(CenterList);
	for (const FString& Kind : { FString(TEXT("Essence")), FString(TEXT("Family")) })
	{
		int32 Shown = 0;
		for (const FDLStackDrop& St : StacksOfKind(Kind))
		{
			if (++Shown > 14) break;
			Owned->AddChildToWrapBox(MakeChip(FText::Format(LOCTEXT("Owned", "+ {0} ({1})"), StackName(St.ItemId), FText::AsNumber(St.Count)), false, DLRoyalCraftKind::AddMat, 0, St.ItemId));
		}
	}

	// lean hint
	const UDataTable* Leans = Table(GetDefault<UDLCraftingSettings>()->MaterialLean);
	if (Steering.Num() && Leans)
	{
		UVerticalBox* Hint = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		for (const FDLStackDrop& St : Steering)
		{
			const FDLMaterialLeanRow* L = Leans->FindRow<FDLMaterialLeanRow>(St.ItemId, TEXT("DLRoyalCraft"), false);
			if (!L) continue;
			const FString Lean = L->Element.IsEmpty() ? L->Lean : L->Element;
			const FText Line = L->Kind == TEXT("Essence")
				? FText::Format(LOCTEXT("LeanEss", "{0} guarantees a {1} affix."), StackName(St.ItemId), FText::FromString(Lean))
				: FText::Format(LOCTEXT("LeanFam", "{0}: {1} chance to lean to {2}."), StackName(St.ItemId), Pct(S->GetGlobal(TEXT("FamilyLeanChance"), 0.5f), 0), FText::FromString(Lean));
			Hint->AddChildToVerticalBox(MakeLine(TplBody, Line));
		}
		Hint->AddChildToVerticalBox(MakeLine(TplSmall, LOCTEXT("LeanRest", "Everything else stays random: base, stats, sockets, spells.")));
		AddTo(CenterList, MakePanel(Hint), FMargin(0.f, 6.f));
	}

	// odds
	AddHead(CenterList, LOCTEXT("OddsHead", "RARITY ODDS"));
	const TArray<float> Odds = S->GetForgeOdds(RecipeId);
	TArray<TPair<float, FLinearColor>> Segs;
	TArray<FString> Legend;
	for (int32 i = 0; i < Odds.Num(); ++i)
	{
		if (Odds[i] <= 0.0005f) continue;
		Segs.Emplace(Odds[i], RarityLinear((EDLRarity)i));
		Legend.Add(FString::Printf(TEXT("%s %s"), *UDLItemRarityLibrary::GetRarityName((EDLRarity)i).ToString(), *Pct(Odds[i]).ToString()));
	}
	AddTo(CenterList, MakeBar(Segs, 26.f), FMargin(0.f, 4.f));
	AddLine(CenterList, TplSmall, FText::FromString(FString::Join(Legend, TEXT("  ·  "))));
	AddLine(CenterList, TplSmall, FText::Format(LOCTEXT("Bonus", "✦ {0} Inspired: one rarity higher  ·  ✦ {1} Masterwork: +1 socket and one affix at its best roll"),
		Pct(S->GetGlobal(TEXT("ForgeInspiredChance"), 0.02f)), Pct(S->GetGlobal(TEXT("ForgeMasterworkChance"), 0.05f))));

	// costs
	AddHead(CenterList, LOCTEXT("CostHead", "COST"));
	bool bHave = false;
	AddLine(CenterList, TplBody, NeedsText(Need, bHave));
	AddLine(CenterList, TplSmall, FText::Format(LOCTEXT("ILvl", "Item level {0} (hero {1} + {2})"), FText::AsNumber(Hero + Sel->ILvlBonus), FText::AsNumber(Hero), FText::AsNumber(Sel->ILvlBonus)));
	const UDLInventoryComponent* Inv = GetInventory();
	const bool bRoom = Inv && Inv->GetFreeSlots(EDLBag::Gear) > 0;
	const bool bHere = IsStationInRange(EDLCraftStation::Blacksmith);
	if (!bRoom) AddLine(CenterList, TplBad, LOCTEXT("BagFull", "Your bag is full."));
	if (!bHere) AddLine(CenterList, TplBad, LOCTEXT("NotHereSmith", "Stand next to a Blacksmith to forge."));
	SetFee(Need.Gold, GetGold() >= Need.Gold);
	SetAction(LOCTEXT("ActForge", "FORGE"), bHave && bRoom && bHere && Hero >= Sel->MinCharacterLevel);
}

void UDLRoyalBlacksmithWindow::BuildRefine()
{
	UDLCraftingSubsystem* S = GetCrafting();
	if (LeftHeader) LeftHeader->SetText(LOCTEXT("YourGear", "YOUR GEAR"));
	if (CenterHeader) CenterHeader->SetText(LOCTEXT("RefineHead", "REFINE"));
	FDLInventoryEntry SelEntry;
	for (const FDLInventoryEntry& E : GearEntries(true, true))
	{
		const int32 I = ListedItems.Add(E.Item.ItemId);
		const bool bSel = E.Item.ItemId == RefineItem;
		if (bSel) SelEntry = E;
		AddTo(LeftList, MakeRow(ItemName(E.Item), E.IsEquipped() ? LOCTEXT("Worn", "worn") : UDLItemRarityLibrary::GetRarityName(E.Item.Rarity),
			RarityLinear(E.Item.Rarity), bSel, DLRoyalCraftKind::Item, I, NAME_None, &E));
	}
	if (!SelEntry.IsValid() || !S)
	{
		AddLine(CenterList, TplBody, LOCTEXT("PickItem", "Pick an item on the left, or drag one here from your bag."));
		SetAction(LOCTEXT("ActRefine", "REFINE"), false);
		SetFee(0, true);
		return;
	}
	const FDLItemInstance& It = SelEntry.Item;
	const bool bWeapon = IsWeapon(It);
	AddItemCard(CenterList, It, DLRoyalCraftKind::Affix, RefineAction == EDLCraftAction::RerollOneAffix ? AffixIndex : -1,
		bWeapon ? (int32)DLRoyalCraftKind::Spell : 0, RefineAction == EDLCraftAction::SwapWeaponSpell ? SpellIndex : -1);

	AddHead(CenterList, LOCTEXT("ActionsHead", "WHAT TO DO"));
	const int32 Hero = GetHeroLevel();
	const EDLCraftAction Acts[5] = { EDLCraftAction::RerollValues, EDLCraftAction::RerollOneAffix, EDLCraftAction::AddSocket, EDLCraftAction::SwapWeaponSpell, EDLCraftAction::RaiseRarity };
	for (const EDLCraftAction A : Acts)
	{
		if (A == EDLCraftAction::SwapWeaponSpell && !bWeapon) continue;
		const FDLCraftActionRow* Row = S->FindAction(A);
		const FDLMaterialNeeds Need = S->GetActionNeeds(A, It, Hero);
		bool bHave = false;
		FText Sub = NeedsText(Need, bHave);
		if (A == EDLCraftAction::AddSocket) Sub = FText::Format(LOCTEXT("SockChance", "{0}  ·  {1} chance"), Sub, Pct(S->GetGlobal(TEXT("AddSocketChance"), 0.3f), 0));
		if (A == EDLCraftAction::RaiseRarity && It.Rarity == EDLRarity::Legendary) Sub = LOCTEXT("AlreadyLeg", "Already Legendary.");
		const FText Name = (Row && !Row->DisplayName.IsEmpty()) ? Row->DisplayName : FText::FromString(Spaced(StaticEnum<EDLCraftAction>()->GetNameStringByValue((int64)A)));
		AddTo(CenterList, MakeRow(Name, Sub, A == RefineAction ? Gold() : Text(), A == RefineAction, DLRoyalCraftKind::RefineAction, (int32)A));
	}

	// essence choice for "re-roll one affix" (the Essence picks the new affix's element)
	if (RefineAction == EDLCraftAction::RerollOneAffix)
	{
		AddLine(CenterList, TplSmall, AffixIndex < 0 ? LOCTEXT("PickAffix", "Pick the affix to replace above.") : LOCTEXT("PickEssence", "Pick the Essence that decides the new affix (none = cheapest)."));
		UWrapBox* W = AddWrap(CenterList);
		for (const FDLStackDrop& St : StacksOfKind(TEXT("Essence")))
		{
			W->AddChildToWrapBox(MakeChip(FText::Format(LOCTEXT("EssOwned", "{0} ({1})"), StackName(St.ItemId), FText::AsNumber(St.Count)), St.ItemId == EssenceId, DLRoyalCraftKind::Essence, 0, St.ItemId));
		}
	}
	if (RefineAction == EDLCraftAction::SwapWeaponSpell && SpellIndex < 0) AddLine(CenterList, TplSmall, LOCTEXT("PickSpellHint", "Pick the spell to swap above."));

	const FDLMaterialNeeds Need = S->GetActionNeeds(RefineAction, It, Hero);
	bool bHave = false;
	NeedsText(Need, bHave);
	bool bReady = bHave && IsStationInRange(EDLCraftStation::Blacksmith);
	if (RefineAction == EDLCraftAction::RerollOneAffix && !It.Affixes.IsValidIndex(AffixIndex)) bReady = false;
	if (RefineAction == EDLCraftAction::SwapWeaponSpell && !It.GrantedSpells.IsValidIndex(SpellIndex)) bReady = false;
	if (RefineAction == EDLCraftAction::RaiseRarity && It.Rarity == EDLRarity::Legendary) bReady = false;
	if (RefineAction == EDLCraftAction::RerollValues && It.Affixes.Num() == 0) bReady = false;
	if (!IsStationInRange(EDLCraftStation::Blacksmith)) AddLine(CenterList, TplBad, LOCTEXT("NotHereSmith2", "Stand next to a Blacksmith to refine."));
	SetFee(Need.Gold, GetGold() >= Need.Gold);
	const FDLCraftActionRow* Row = S->FindAction(RefineAction);
	SetAction(Row && !Row->DisplayName.IsEmpty() ? FText::FromString(Row->DisplayName.ToString().ToUpper()) : LOCTEXT("ActRefine", "REFINE"), bReady && SelEntry.bTradeLocked == false);
}

void UDLRoyalBlacksmithWindow::BuildSalvage()
{
	if (LeftHeader) LeftHeader->SetText(LOCTEXT("BagGear", "YOUR BAG (CLICK TO PICK)"));
	if (CenterHeader) CenterHeader->SetText(LOCTEXT("SalvageHead", "SALVAGE"));
	UWrapBox* Quick = AddWrap(CenterList);
	Quick->AddChildToWrapBox(MakeChip(LOCTEXT("SelCommon", "All Common"), false, DLRoyalCraftKind::SalvageSelect, 1));
	Quick->AddChildToWrapBox(MakeChip(LOCTEXT("SelMagic", "Common + Magic"), false, DLRoyalCraftKind::SalvageSelect, 2));
	Quick->AddChildToWrapBox(MakeChip(LOCTEXT("SelJunk", "Marked junk"), false, DLRoyalCraftKind::SalvageSelect, 3));
	Quick->AddChildToWrapBox(MakeChip(LOCTEXT("SelNone", "Clear"), false, DLRoyalCraftKind::SalvageSelect, 0));

	const UDataTable* Yield = Table(GetDefault<UDLCraftingSettings>()->SalvageYield);
	int32 Picked = 0, Gems = 0;
	bool bEpic = false;
	TMap<int32, int32> PerRarity;
	for (const FDLInventoryEntry& E : GearEntries(false, true))
	{
		const int32 I = ListedItems.Add(E.Item.ItemId);
		const bool bSel = SalvagePick.Contains(E.Item.ItemId);
		if (bSel)
		{
			++Picked;
			Gems += E.Item.Gems.Num();
			PerRarity.FindOrAdd((int32)E.Item.Rarity)++;
			bEpic |= E.Item.Rarity >= EDLRarity::Epic;
		}
		AddTo(LeftList, MakeRow(ItemName(E.Item), bSel ? LOCTEXT("Picked", "✔ will be salvaged") : (E.bJunk ? LOCTEXT("JunkTag", "junk") : UDLItemRarityLibrary::GetRarityName(E.Item.Rarity)),
			RarityLinear(E.Item.Rarity), bSel, DLRoyalCraftKind::Item, I, NAME_None, &E, !E.bTradeLocked));
	}
	AddHead(CenterList, FText::Format(LOCTEXT("PickedHead", "{0} ITEMS PICKED"), FText::AsNumber(Picked)));
	for (int32 R = 0; R < 6; ++R)
	{
		const int32* N = PerRarity.Find(R);
		if (!N) continue;
		const FDLSalvageYieldRow* Y = Yield ? Yield->FindRow<FDLSalvageYieldRow>(FName(*StaticEnum<EDLRarity>()->GetNameStringByValue(R)), TEXT("DLRoyalCraft"), false) : nullptr;
		FString Line = FString::Printf(TEXT("%d × %s"), *N, *UDLItemRarityLibrary::GetRarityName((EDLRarity)R).ToString());
		if (Y)
		{
			Line += FString::Printf(TEXT(": Scrap %d-%d each"), Y->ScrapMin, Y->ScrapMax);
			if (Y->FamilyChance > 0.f) Line += FString::Printf(TEXT(" · %s family material"), *Pct(Y->FamilyChance, 0).ToString());
			if (Y->EssenceMax > 0) Line += FString::Printf(TEXT(" · Essence %d-%d"), Y->EssenceMin, Y->EssenceMax);
			if (Y->ShardChance > 0.f) Line += FString::Printf(TEXT(" · %s Shard"), *Pct(Y->ShardChance, 0).ToString());
			if (Y->SigilChance > 0.f) Line += FString::Printf(TEXT(" · %s Elite Sigil"), *Pct(Y->SigilChance, 0).ToString());
		}
		const FLinearColor C = RarityLinear((EDLRarity)R);
		AddLine(CenterList, TplBody, FText::FromString(Line), &C);
	}
	if (Gems > 0) AddLine(CenterList, TplSmall, FText::Format(LOCTEXT("GemsBack", "{0} socketed gems go back to your gem pouch."), FText::AsNumber(Gems)));
	AddLine(CenterList, TplSmall, LOCTEXT("EnchBack", "Enchanted items also return Stones of Enchantment (1 per 5 levels). Worn items are never offered here."));
	if (SalvageQueue.Num()) AddLine(CenterList, TplGood, FText::Format(LOCTEXT("Salvaging", "Salvaging… {0} left"), FText::AsNumber(SalvageQueue.Num())));
	const bool bHere = IsStationInRange(EDLCraftStation::Blacksmith);
	if (!bHere) AddLine(CenterList, TplBad, LOCTEXT("NotHereSmith3", "Stand next to a Blacksmith to salvage."));
	const bool bNeedConfirm = bEpic && UDLRoyalCraftUISettings::Get()->bConfirmEpicSalvage && !bSalvageArmed;
	if (bEpic) AddLine(CenterList, TplBad, bNeedConfirm ? LOCTEXT("EpicWarn", "Epic or better picked: press SALVAGE twice to confirm.") : LOCTEXT("EpicArmed", "Press again to salvage Epic and better items."));
	SetFee(0, true);
	SetAction(Picked == 0 ? LOCTEXT("ActSalvage", "SALVAGE") : (bNeedConfirm ? FText::Format(LOCTEXT("ActSalvageN", "SALVAGE {0}"), FText::AsNumber(Picked))
		: FText::Format(LOCTEXT("ActSalvageConfirm", "CONFIRM {0}"), FText::AsNumber(Picked))), Picked > 0 && bHere && SalvageQueue.Num() == 0);
}

void UDLRoyalBlacksmithWindow::BuildDefenses()
{
	UDLCraftingSubsystem* S = GetCrafting();
	if (LeftHeader) LeftHeader->SetText(LOCTEXT("DefHead", "TOWN DEFENSES"));
	if (CenterHeader) CenterHeader->SetText(LOCTEXT("DefRecipe", "RECIPE"));
	const UDataTable* Defs = Table(GetDefault<UDLCraftingSettings>()->TownDefenses);
	if (!Defs || !S)
	{
		AddLine(CenterList, TplBad, LOCTEXT("NoDefs", "DT_TownDefenses is not loaded."));
		SetAction(LOCTEXT("ActCraft", "CRAFT"), false);
		return;
	}
	if (DefenseId.IsNone() && Defs->GetRowNames().Num()) DefenseId = Defs->GetRowNames()[0];
	auto Owned = [this](FName Id) { int32 N = 0; for (int32 Q = 0; Q < 4; ++Q) N += CountStack(FName(*FString::Printf(TEXT("%s_Q%d"), *Id.ToString(), Q))); return N; };
	Defs->ForeachRow<FDLTownDefenseRow>(TEXT("DLRoyalCraft"), [&](const FName& Key, const FDLTownDefenseRow& Row)
	{
		const int32 N = Owned(Key);
		const FText Sub = FText::Format(LOCTEXT("DefSub", "{0} · you have {1}"), FText::FromString(Row.Kind), FText::AsNumber(N));
		AddTo(LeftList, MakeRow(Row.DisplayName.IsEmpty() ? FText::FromName(Key) : Row.DisplayName, Sub, Key == DefenseId ? Gold() : Text(), Key == DefenseId, DLRoyalCraftKind::Defense, 0, Key));
	});
	const FDLTownDefenseRow* D = S->FindDefense(DefenseId);
	if (!D) { SetAction(LOCTEXT("ActCraft", "CRAFT"), false); return; }
	const FLinearColor GoldC = Gold();
	AddTo(CenterList, MakeLine(TplName, D->DisplayName, &GoldC), FMargin(2.f, 2.f));
	AddLine(CenterList, TplBody, D->Effect);
	TArray<FString> Stats;
	if (D->BaseDamage > 0.f) Stats.Add(FString::Printf(TEXT("Damage %.0f"), D->BaseDamage));
	if (D->Radius_m > 0.f) Stats.Add(FString::Printf(TEXT("Radius %.1f m"), D->Radius_m));
	if (D->Interval_s > 0.f) Stats.Add(FString::Printf(TEXT("Every %.1f s"), D->Interval_s));
	if (D->Triggers > 0) Stats.Add(FString::Printf(TEXT("%d triggers"), D->Triggers));
	Stats.Add(D->Duration_s > 0.f ? FString::Printf(TEXT("Lasts %.0f s"), D->Duration_s) : FString(TEXT("Lasts until destroyed")));
	if (D->BaseHP > 0.f) Stats.Add(FString::Printf(TEXT("HP %.0f"), D->BaseHP));
	AddLine(CenterList, TplSmall, FText::FromString(FString::Join(Stats, TEXT("  ·  "))));
	AddLine(CenterList, TplSmall, FText::Format(LOCTEXT("DefScale", "Strength grows with your level ({0}). Each craft rolls a quality: Common, Magic, Rare or Epic."), FText::AsNumber(GetHeroLevel())));
	AddHead(CenterList, LOCTEXT("YouHave", "IN YOUR BAG"));
	UWrapBox* Q = AddWrap(CenterList);
	for (int32 i = 0; i < 4; ++i)
	{
		const FLinearColor C = RarityLinear((EDLRarity)i);
		const int32 N = CountStack(FName(*FString::Printf(TEXT("%s_Q%d"), *DefenseId.ToString(), i)));
		Q->AddChildToWrapBox(MakeLine(TplChipText ? TplChipText.Get() : TplBody.Get(), FText::Format(LOCTEXT("QualN", "{0} ×{1}   "), UDLItemRarityLibrary::GetRarityName((EDLRarity)i), FText::AsNumber(N)), &C, false));
	}
	AddHead(CenterList, LOCTEXT("CostHead2", "COST"));
	const FDLMaterialNeeds Need = S->GetActionNeeds(EDLCraftAction::CraftDefense, FDLItemInstance(), GetHeroLevel(), DefenseId);
	bool bHave = false;
	AddLine(CenterList, TplBody, NeedsText(Need, bHave));
	AddLine(CenterList, TplSmall, LOCTEXT("PlaceHint", "Place defenses during a town raid with the defense placement key."));
	const bool bHere = IsStationInRange(EDLCraftStation::Blacksmith);
	if (!bHere) AddLine(CenterList, TplBad, LOCTEXT("NotHereSmith4", "Stand next to a Blacksmith to craft defenses."));
	SetFee(Need.Gold, GetGold() >= Need.Gold);
	SetAction(LOCTEXT("ActCraft", "CRAFT"), bHave && bHere);
}

void UDLRoyalBlacksmithWindow::BuildResult()
{
	if (ResultHeader) ResultHeader->SetText(LOCTEXT("ResultHead", "RESULT"));
	if (!bHasOutcome)
	{
		AddLine(ResultList, TplSmall, LOCTEXT("NoResult", "Your last craft shows here."));
		return;
	}
	const FDLCraftOutcome& O = LastOutcome;
	const bool bOk = O.Result == EDLCraftResult::Success;
	FText Head;
	switch (O.Action)
	{
	case EDLCraftAction::Forge:     Head = bOk ? LOCTEXT("Forged", "FRESHLY FORGED") : LOCTEXT("ForgeFail", "FORGE FAILED"); break;
	case EDLCraftAction::Salvage:   Head = bOk ? LOCTEXT("Salvaged", "SALVAGED") : LOCTEXT("SalvageFail", "NOT SALVAGED"); break;
	case EDLCraftAction::AddSocket: Head = bOk ? LOCTEXT("SockOk", "SOCKET ADDED") : (O.Result == EDLCraftResult::RollFailed ? LOCTEXT("SockFail", "THE SOCKET CRACKED (SHARD USED)") : LOCTEXT("NotDone", "NOT DONE")); break;
	default:                        Head = bOk ? LOCTEXT("Done", "DONE") : LOCTEXT("NotDone", "NOT DONE"); break;
	}
	AddLine(ResultList, bOk ? TplGood : TplBad, Head);
	if (O.bInspired) AddLine(ResultList, TplGood, LOCTEXT("Inspired", "✦ INSPIRED: one rarity higher"));
	if (O.bMasterwork) AddLine(ResultList, TplGood, LOCTEXT("Masterwork", "✦ MASTERWORK: +1 socket, one affix at its best roll"));
	if (!O.Message.IsEmpty()) AddLine(ResultList, TplSmall, O.Message);
	if (O.Item.IsValid())
	{
		UVerticalBox* Card = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		AddItemCard(Card, O.Item);
		AddTo(ResultList, MakePanel(Card), FMargin(0.f, 6.f));
	}
	if (O.Gained.Num())
	{
		AddHead(ResultList, LOCTEXT("Gained", "YOU GOT"));
		for (const FDLStackDrop& G : O.Gained) AddLine(ResultList, TplBody, FText::Format(LOCTEXT("GainLine", "{0} ×{1}"), StackName(G.ItemId, G.Level), FText::AsNumber(G.Count)));
	}
	for (const FDLSocketedGem& G : O.GemsGained)
	{
		const FLinearColor C = GemColor(G);
		AddLine(ResultList, TplBody, FText::Format(LOCTEXT("GemBack", "{0} (level {1}) → gem pouch"), GemName(G), FText::AsNumber(G.Level)), &C);
	}
	if (O.GoldSpent > 0) AddLine(ResultList, TplSmall, FText::Format(LOCTEXT("Spent", "Paid {0} gold"), FText::AsNumber(O.GoldSpent)));
}

void UDLRoyalBlacksmithWindow::OnActionPressed()
{
	switch (TabIndex)
	{
	case 0:
		Forge(MakeForgeRequest());
		break;
	case 1:
	{
		FDLCraftRequest R;
		R.Action = RefineAction;
		R.ItemId = RefineItem;
		R.Index = RefineAction == EDLCraftAction::RerollOneAffix ? AffixIndex : (RefineAction == EDLCraftAction::SwapWeaponSpell ? SpellIndex : 0);
		if (RefineAction == EDLCraftAction::RerollOneAffix && !EssenceId.IsNone())
		{
			R.Id = EssenceId;
			R.Materials.Add(FDLStackDrop(EssenceId, CountStack(EssenceId), -1));
		}
		Craft(R);
		break;
	}
	case 2:
	{
		bool bEpic = false;
		for (const FDLInventoryEntry& E : GearEntries(false, true)) if (SalvagePick.Contains(E.Item.ItemId) && E.Item.Rarity >= EDLRarity::Epic) bEpic = true;
		if (bEpic && UDLRoyalCraftUISettings::Get()->bConfirmEpicSalvage && !bSalvageArmed)
		{
			bSalvageArmed = true;
			MarkDirty();
			return;
		}
		SalvageQueue = SalvagePick.Array();
		SalvagePick.Reset();
		bSalvageArmed = false;
		SendNextSalvage();
		break;
	}
	default:
	{
		FDLCraftRequest R;
		R.Action = EDLCraftAction::CraftDefense;
		R.Id = DefenseId;
		Craft(R);
		break;
	}
	}
	SetAction(ActionText ? ActionText->GetText() : FText::GetEmpty(), false);   // one press, one request: re-enabled by the answer
}

void UDLRoyalBlacksmithWindow::SendNextSalvage()
{
	// The server takes one request per 0.15 s (spam guard), so salvage goes one item at a time: the next leaves when the
	// answer for the previous one arrives (OnRoyalOutcome).
	if (SalvageQueue.Num() == 0) return;
	FDLCraftRequest R;
	R.Action = EDLCraftAction::Salvage;
	R.ItemId = SalvageQueue.Pop();
	Craft(R);
	MarkDirty();
}

void UDLRoyalBlacksmithWindow::OnRoyalOutcome(const FDLCraftOutcome& Outcome)
{
	if (Outcome.Action == EDLCraftAction::Forge && Outcome.Result == EDLCraftResult::Success)
	{
		const bool bBig = Outcome.Item.Rarity >= EDLRarity::Heroic || Outcome.bInspired || Outcome.bMasterwork;
		UDLSoundLibrary::PlayUISound(this, bBig ? FName(TEXT("UI.LevelUp")) : FName(TEXT("UI.Confirm")));
		ShowToast(FText::Format(LOCTEXT("ForgedToast", "Forged {0}"), ItemName(Outcome.Item)));
		Steering.Reset();   // the materials are spent; pick again for the next one
	}
	if (Outcome.Action == EDLCraftAction::Salvage)
	{
		if (Outcome.Ok()) SendNextSalvage();
		else SalvageQueue.Reset();   // stop on the first refusal (station out of range, pouch full...)
	}
	if (Outcome.Action == EDLCraftAction::RerollOneAffix && Outcome.Ok()) AffixIndex = -1;
	if (Outcome.Action == EDLCraftAction::SwapWeaponSpell && Outcome.Ok()) SpellIndex = -1;
}

// ================================================================================================ enchanter
void UDLRoyalEnchanterWindow::ShowTab(int32 Index)
{
	TabIndex = FMath::Clamp(Index, 0, 2);
	MarkDirty();
}

void UDLRoyalEnchanterWindow::OnExtraPressed(int32 Index)
{
	if (Index == 0) OpenSibling(0);
	else OpenSibling(StationOffers(EDLCraftStation::Blacksmith) ? 1 : 3);
}

void UDLRoyalEnchanterWindow::OnDroppedEntry(const FDLInventoryEntry& Entry)
{
	if (Entry.Kind == EDLEntryKind::Gear) { EnchantItem = Entry.Item.ItemId; ShowTab(0); }
	else if (Entry.Kind == EDLEntryKind::Gem && Entry.Gem.Grade == EDLGemGrade::Normal) { FuseGemId = Entry.Gem.GemId; ShowTab(2); }
	else if (Entry.Kind == EDLEntryKind::Stack && Entry.StackId.ToString().StartsWith(StonePrefix)) { FuseLevel = FMath::Max(1, Entry.StackLevel); StoneLevel = FuseLevel; MarkDirty(); }
}

TMap<int32, int32> UDLRoyalEnchanterWindow::StonesOwned() const
{
	TMap<int32, int32> Out;
	if (const UDLInventoryComponent* Inv = GetInventory())
	{
		for (const FDLInventoryEntry& E : Inv->GetEntries())
		{
			if (E.Kind != EDLEntryKind::Stack || E.bTradeLocked) continue;
			const FString Id = E.StackId.ToString();
			if (!Id.StartsWith(StonePrefix)) continue;
			const int32 Level = FCString::Atoi(*Id.Mid(FCString::Strlen(StonePrefix)));
			if (Level > 0) Out.FindOrAdd(Level) += E.Count;
		}
	}
	Out.KeySort([](int32 A, int32 B) { return A < B; });
	return Out;
}

TArray<int32> UDLRoyalEnchanterWindow::GemsToFuse(FName GemId) const
{
	TArray<TPair<int32, int32>> Found;   // pouch index, level
	if (const UDLInventoryComponent* Inv = GetInventory())
	{
		const TArray<FDLInventoryEntry> Pouch = Inv->GetBag(EDLBag::Gems);
		for (int32 i = 0; i < Pouch.Num(); ++i)
		{
			const FDLInventoryEntry& E = Pouch[i];
			if (!E.bTradeLocked && E.Gem.GemId == GemId && E.Gem.Grade == EDLGemGrade::Normal) Found.Emplace(i, E.Gem.Level);
		}
	}
	Found.Sort([](const TPair<int32, int32>& A, const TPair<int32, int32>& B) { return A.Value > B.Value; });
	TArray<int32> Out;
	for (const TPair<int32, int32>& P : Found) Out.Add(P.Key);
	return Out;
}

void UDLRoyalEnchanterWindow::HandleClick(int32 Kind, int32 Index, FName Id)
{
	switch (Kind)
	{
	case DLRoyalCraftKind::Item: if (ListedItems.IsValidIndex(Index)) EnchantItem = ListedItems[Index]; break;
	case DLRoyalCraftKind::Stone: StoneLevel = FMath::Max(1, Index); break;
	case DLRoyalCraftKind::FuseLevel: this->FuseLevel = FMath::Max(1, Index); break;
	case DLRoyalCraftKind::GemKind: FuseGemId = Id; break;
	default: break;
	}
	MarkDirty();
}

void UDLRoyalEnchanterWindow::Rebuild()
{
	BeginRebuild();
	SetTabLabels({ LOCTEXT("TabEnchant", "Enchant"), LOCTEXT("TabFuseStones", "Fuse Stones"), LOCTEXT("TabFuseGems", "Fuse Gems") }, TabIndex);
	if (ExtraButton1) ExtraButton1->SetVisibility(Station.IsValid() && Station->GetOwner() && Station->GetOwner()->FindComponentByClass<UDLVendorComponent>() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (ExtraButton2Text) ExtraButton2Text->SetText(StationOffers(EDLCraftStation::Blacksmith) ? LOCTEXT("ToSmith", "BLACKSMITH") : LOCTEXT("ToGems2", "GEMS"));
	ListedItems.Reset();
	switch (TabIndex)
	{
	case 0: BuildEnchant(); break;
	case 1: BuildFuseStones(); break;
	default: BuildFuseGems(); break;
	}
	BuildChanceTable();
}

void UDLRoyalEnchanterWindow::BuildEnchant()
{
	UDLCraftingSubsystem* S = GetCrafting();
	if (LeftHeader) LeftHeader->SetText(LOCTEXT("YourGear2", "YOUR GEAR"));
	if (CenterHeader) CenterHeader->SetText(LOCTEXT("EnchHead", "ENCHANT"));
	FDLInventoryEntry Sel;
	for (const FDLInventoryEntry& E : GearEntries(true, true))
	{
		const int32 I = ListedItems.Add(E.Item.ItemId);
		const bool bSel = E.Item.ItemId == EnchantItem;
		if (bSel) Sel = E;
		const FText Sub = E.Item.EnchantLevel > 0 ? FText::Format(LOCTEXT("EnchSub", "+{0}{1}"), FText::AsNumber(E.Item.EnchantLevel), E.IsEquipped() ? LOCTEXT("WornSuffix", " · worn") : FText::GetEmpty())
			: (E.IsEquipped() ? LOCTEXT("Worn2", "worn") : UDLItemRarityLibrary::GetRarityName(E.Item.Rarity));
		AddTo(LeftList, MakeRow(ItemName(E.Item), Sub, RarityLinear(E.Item.Rarity), bSel, DLRoyalCraftKind::Item, I, NAME_None, &E));
	}
	const TMap<int32, int32> Stones = StonesOwned();
	if (!Sel.IsValid() || !S)
	{
		AddLine(CenterList, TplBody, LOCTEXT("PickItem2", "Pick an item on the left, or drag one here from your bag."));
		SetAction(LOCTEXT("ActEnchant", "ENCHANT"), false);
		SetFee(0, true);
		return;
	}
	const FDLItemInstance& It = Sel.Item;
	const int32 L = It.EnchantLevel;
	const float PerLevel = S->GetGlobal(TEXT("EnchantStatPerLevel"), 0.05f);
	const FLinearColor RC = RarityLinear(It.Rarity);
	AddTo(CenterList, MakeLine(TplName, ItemName(It), &RC), FMargin(2.f, 2.f));
	AddLine(CenterList, TplSmall, FText::Format(LOCTEXT("EnchBonus", "+{0} · all item stats +{1} ({2} per level)"), FText::AsNumber(L), Pct(PerLevel * L, 0), Pct(PerLevel, 0)));
	const int32 Glow = (int32)S->GetGlobal(TEXT("EnchantGlowAt"), 5.f), Pulse = (int32)S->GetGlobal(TEXT("EnchantPulseAt"), 10.f), Trail = (int32)S->GetGlobal(TEXT("EnchantTrailAt"), 20.f);
	const FText Next = L < Glow ? FText::Format(LOCTEXT("NextGlow", "Glows from +{0}"), FText::AsNumber(Glow)) : L < Pulse ? FText::Format(LOCTEXT("NextPulse", "Glow pulses from +{0}"), FText::AsNumber(Pulse))
		: L < Trail ? FText::Format(LOCTEXT("NextTrail", "Particle trail from +{0}"), FText::AsNumber(Trail)) : LOCTEXT("AllLooks", "Every look unlocked: glow, pulse and trail");
	AddLine(CenterList, TplSmall, Next);

	// chance
	if (!Stones.Contains(StoneLevel) && Stones.Num()) { for (const TPair<int32, int32>& P : Stones) { StoneLevel = P.Key; break; } }
	const float Chance = S->GetEnchantChance(L);
	const int32 Loss = (int32)S->GetGlobal(TEXT("EnchantFailLoss"), 1.f);
	UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	UTextBlock* Big = MakeLine(TplBig, Pct(Chance, 0), nullptr, false);
	Big->SetJustification(ETextJustify::Center);
	Box->AddChildToVerticalBox(Big);
	UTextBlock* Cap = MakeLine(TplSmall, LOCTEXT("ChanceCap", "CHANCE TO SUCCEED"), nullptr, false);
	Cap->SetJustification(ETextJustify::Center);
	Box->AddChildToVerticalBox(Cap);
	if (UVerticalBoxSlot* VS = Box->AddChildToVerticalBox(MakeBar({ TPair<float, FLinearColor>(Chance, Violet()) }, 18.f)))
	{
		VS->SetPadding(FMargin(0.f, 8.f));
	}
	Box->AddChildToVerticalBox(MakeLine(TplGood, FText::Format(LOCTEXT("OnWin", "Success: +{0} → +{1}"), FText::AsNumber(StoneLevel), FText::AsNumber(L + StoneLevel))));
	Box->AddChildToVerticalBox(MakeLine(TplBad, FText::Format(LOCTEXT("OnFail", "Fail: −{0} → +{1}"), FText::AsNumber(Loss), FText::AsNumber(FMath::Max(0, L - Loss)))));
	Box->AddChildToVerticalBox(MakeLine(TplSmall, LOCTEXT("NeverBreaks", "The item never breaks.")));
	AddTo(CenterList, MakePanel(Box), FMargin(0.f, 8.f));

	// stone picker
	AddHead(CenterList, LOCTEXT("StonesHead", "STONE OF ENCHANTMENT"));
	if (Stones.Num() == 0) AddLine(CenterList, TplBad, LOCTEXT("NoStones", "You have no Stones of Enchantment. Enchanters and quartermasters sell level 1 stones; bosses drop more."));
	UWrapBox* W = AddWrap(CenterList);
	for (const TPair<int32, int32>& P : Stones)
	{
		W->AddChildToWrapBox(MakeChip(FText::Format(LOCTEXT("StoneChip", "Level {0}  ×{1}  (+{0} on success)"), FText::AsNumber(P.Key), FText::AsNumber(P.Value)), P.Key == StoneLevel, DLRoyalCraftKind::Stone, P.Key));
	}
	if (LastAttempts.Num())
	{
		AddHead(CenterList, LOCTEXT("LastHead", "LAST ATTEMPTS"));
		AddLine(CenterList, TplBody, FText::Join(LOCTEXT("AttemptSep", "   "), LastAttempts));
	}
	const int64 Fee = S->GetEnchantFee(It.ItemLevel);
	const bool bHere = IsStationInRange(EDLCraftStation::Enchanter);
	if (!bHere) AddLine(CenterList, TplBad, LOCTEXT("NotHereEnch", "Stand next to an Enchanter to enchant."));
	SetFee(Fee, GetGold() >= Fee);
	SetAction(LOCTEXT("ActEnchant", "ENCHANT"), bHere && Stones.Contains(StoneLevel) && GetGold() >= Fee && !Sel.bTradeLocked);
}

void UDLRoyalEnchanterWindow::BuildFuseStones()
{
	UDLCraftingSubsystem* S = GetCrafting();
	if (LeftHeader) LeftHeader->SetText(LOCTEXT("YourStones", "YOUR STONES"));
	if (CenterHeader) CenterHeader->SetText(LOCTEXT("FuseStonesHead", "FUSE STONES"));
	const TMap<int32, int32> Stones = StonesOwned();
	const int32 Need = S ? FMath::Max(2, (int32)S->GetGlobal(TEXT("StoneFuseCount"), 3.f)) : 3;
	for (const TPair<int32, int32>& P : Stones)
	{
		AddTo(LeftList, MakeRow(StackName(UDLCraftingSubsystem::GetStoneId(P.Key), P.Key), FText::Format(LOCTEXT("StoneHave", "you have {0}"), FText::AsNumber(P.Value)),
			P.Key == FuseLevel ? Gold() : Text(), P.Key == FuseLevel, DLRoyalCraftKind::FuseLevel, P.Key));
	}
	if (Stones.Num() == 0) AddLine(LeftList, TplSmall, LOCTEXT("NoStones2", "No stones yet."));
	const int32 Have = Stones.Contains(FuseLevel) ? Stones[FuseLevel] : 0;
	AddLine(CenterList, TplBody, FText::Format(LOCTEXT("FuseRule", "{0} × level {1}  →  1 × level {2}"), FText::AsNumber(Need), FText::AsNumber(FuseLevel), FText::AsNumber(FuseLevel + 1)));
	AddLine(CenterList, Have >= Need ? TplGood : TplBad, FText::Format(LOCTEXT("FuseHave", "You have {0} of level {1}."), FText::AsNumber(Have), FText::AsNumber(FuseLevel)));
	AddLine(CenterList, TplSmall, LOCTEXT("FuseAlways", "Fusing always succeeds. Higher stones add more levels on a successful enchant."));
	const int64 Fee = S ? (int64)S->GetGlobal(TEXT("StoneFuseFeePerLevel"), 200.f) * (FuseLevel + 1) : 0;
	const bool bHere = IsStationInRange(EDLCraftStation::Enchanter);
	if (!bHere) AddLine(CenterList, TplBad, LOCTEXT("NotHereEnch2", "Stand next to an Enchanter to fuse."));
	SetFee(Fee, GetGold() >= Fee);
	SetAction(LOCTEXT("ActFuse", "FUSE"), bHere && Have >= Need && GetGold() >= Fee);
}

void UDLRoyalEnchanterWindow::BuildFuseGems()
{
	UDLCraftingSubsystem* S = GetCrafting();
	if (LeftHeader) LeftHeader->SetText(LOCTEXT("NormalGems", "NORMAL GEMS"));
	if (CenterHeader) CenterHeader->SetText(LOCTEXT("FuseGemsHead", "FUSE GEMS"));
	const int32 Need = S ? FMath::Max(2, (int32)S->GetGlobal(TEXT("GemFuseCount"), 3.f)) : 3;
	TMap<FName, int32> Kinds;
	if (const UDLInventoryComponent* Inv = GetInventory())
	{
		for (const FDLInventoryEntry& E : Inv->GetBag(EDLBag::Gems)) if (E.Gem.Grade == EDLGemGrade::Normal && E.Gem.IsValid()) Kinds.FindOrAdd(E.Gem.GemId)++;
	}
	Kinds.ValueSort([](int32 A, int32 B) { return A > B; });
	for (const TPair<FName, int32>& K : Kinds)
	{
		FDLSocketedGem G;
		G.GemId = K.Key;
		AddTo(LeftList, MakeRow(GemName(G), FText::Format(LOCTEXT("GemCount", "×{0}{1}"), FText::AsNumber(K.Value), K.Value >= Need ? LOCTEXT("CanFuse", " · can fuse") : FText::GetEmpty()),
			K.Key == FuseGemId ? Gold() : Violet(), K.Key == FuseGemId, DLRoyalCraftKind::GemKind, 0, K.Key));
	}
	if (Kinds.Num() == 0) AddLine(LeftList, TplSmall, LOCTEXT("NoGems", "No Normal gems in your pouch."));
	const TArray<int32> Use = GemsToFuse(FuseGemId);
	FDLSocketedGem Result;
	if (const UDLInventoryComponent* Inv = GetInventory())
	{
		const TArray<FDLInventoryEntry> Pouch = Inv->GetBag(EDLBag::Gems);
		if (Use.Num() && Pouch.IsValidIndex(Use[0])) Result = Pouch[Use[0]].Gem;
	}
	AddLine(CenterList, TplBody, FText::Format(LOCTEXT("GemFuseRule", "{0} identical Normal gems → 1 Greater gem at the highest of their levels (×1.5 effect)."), FText::AsNumber(Need)));
	if (Result.IsValid())
	{
		Result.Grade = EDLGemGrade::Greater;
		const FLinearColor C = GemColor(Result);
		AddLine(CenterList, TplBody, FText::Format(LOCTEXT("GemResult", "Result: {0}, level {1}"), GemName(Result), FText::AsNumber(Result.Level)), &C);
		if (const UDLCraftingSubsystem* CS = GetCrafting()) AddLine(CenterList, TplSmall, CS->GetGemDescription(Result));
	}
	if (!FuseGemId.IsNone() && Use.Num() < Need) AddLine(CenterList, TplBad, FText::Format(LOCTEXT("GemNeedMore", "You have {0} of {1}."), FText::AsNumber(Use.Num()), FText::AsNumber(Need)));
	const int64 Fee = S ? (int64)S->GetGlobal(TEXT("GemFuseFeeBase"), 5000.f) : 0;
	const bool bHere = IsStationInRange(EDLCraftStation::Enchanter);
	if (!bHere) AddLine(CenterList, TplBad, LOCTEXT("NotHereEnch3", "Stand next to an Enchanter to fuse."));
	SetFee(Fee, GetGold() >= Fee);
	SetAction(LOCTEXT("ActFuseGems", "FUSE"), bHere && Use.Num() >= Need && GetGold() >= Fee);
}

void UDLRoyalEnchanterWindow::BuildChanceTable()
{
	UDLCraftingSubsystem* S = GetCrafting();
	if (ResultHeader) ResultHeader->SetText(LOCTEXT("ChanceHead", "CHANCE BY LEVEL"));
	if (!S) return;
	const int32 Max = FMath::Max(5, UDLRoyalCraftUISettings::Get()->ChanceTableMax);
	int32 Current = -1;
	for (const FDLInventoryEntry& E : GearEntries(true, true)) if (E.Item.ItemId == EnchantItem) { Current = E.Item.EnchantLevel; break; }
	for (int32 L = 0; L <= Max; L += 5)
	{
		const float C = S->GetEnchantChance(L);
		const bool bHere = Current >= L && Current < L + 5;
		const FLinearColor Col = bHere ? Gold() : Text();
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		if (UHorizontalBoxSlot* A = Row->AddChildToHorizontalBox(MakeLine(TplBody, FText::Format(LOCTEXT("LvlCol", "+{0}"), FText::AsNumber(L)), &Col, false)))
		{
			A->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		}
		Row->AddChildToHorizontalBox(MakeLine(TplBody, Pct(C, 0), &Col, false));
		AddTo(ResultList, Row, FMargin(4.f, 1.f));
	}
	AddLine(ResultList, TplSmall, LOCTEXT("ChanceRule", "Chance falls a little with every level and never reaches 0, so there is no cap."));
	if (bHasOutcome && LastOutcome.Action == EDLCraftAction::Enchant && LastOutcome.Item.IsValid())
	{
		AddHead(ResultList, LOCTEXT("LastEnchant", "LAST ENCHANT"));
		UVerticalBox* Card = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		AddItemCard(Card, LastOutcome.Item);
		AddTo(ResultList, MakePanel(Card), FMargin(0.f, 6.f));
	}
}

void UDLRoyalEnchanterWindow::OnActionPressed()
{
	FDLCraftRequest R;
	switch (TabIndex)
	{
	case 0: R.Action = EDLCraftAction::Enchant; R.ItemId = EnchantItem; R.Level = StoneLevel; break;
	case 1: R.Action = EDLCraftAction::FuseStones; R.Level = FuseLevel; break;
	default:
	{
		R.Action = EDLCraftAction::FuseGems;
		const int32 Need = GetCrafting() ? FMath::Max(2, (int32)GetCrafting()->GetGlobal(TEXT("GemFuseCount"), 3.f)) : 3;
		const TArray<int32> Use = GemsToFuse(FuseGemId);
		for (int32 i = 0; i < FMath::Min(Need, Use.Num()); ++i) R.GemIndices.Add(Use[i]);
		break;
	}
	}
	Craft(R);
	SetAction(ActionText ? ActionText->GetText() : FText::GetEmpty(), false);
}

void UDLRoyalEnchanterWindow::OnRoyalOutcome(const FDLCraftOutcome& Outcome)
{
	if (Outcome.Action == EDLCraftAction::Enchant && Outcome.Ok())
	{
		const bool bWin = Outcome.Result == EDLCraftResult::Success;
		LastAttempts.Insert(FText::Format(bWin ? LOCTEXT("AttWin", "✔ +{0}→+{1}") : LOCTEXT("AttFail", "✖ +{0}→+{1}"), FText::AsNumber(Outcome.EnchantBefore), FText::AsNumber(Outcome.EnchantAfter)), 0);
		if (LastAttempts.Num() > 6) LastAttempts.SetNum(6);
		UDLSoundLibrary::PlayUISound(this, bWin ? FName(TEXT("UI.Confirm")) : FName(TEXT("UI.Error")));
		ShowToast(bWin ? FText::Format(LOCTEXT("EnchWin", "Success! Now +{0}"), FText::AsNumber(Outcome.EnchantAfter))
			: FText::Format(LOCTEXT("EnchFail", "The stone cracked: +{0}. The item is safe."), FText::AsNumber(Outcome.EnchantAfter)), !bWin);
	}
	else if ((Outcome.Action == EDLCraftAction::FuseStones || Outcome.Action == EDLCraftAction::FuseGems) && Outcome.Ok())
	{
		ShowToast(Outcome.Action == EDLCraftAction::FuseStones ? LOCTEXT("StonesFused", "Stones fused.") : LOCTEXT("GemsFused", "Greater gem made."));
	}
}

// ================================================================================================ support gems
void UDLRoyalGemSocketsWindow::NativeConstruct()
{
	Super::NativeConstruct();
	if (UDLCraftingComponent* C = GetCraftingComponent()) C->OnGemLevelUps.AddUniqueDynamic(this, &UDLRoyalGemSocketsWindow::HandleGemLevelUps);
}

void UDLRoyalGemSocketsWindow::NativeDestruct()
{
	if (UDLCraftingComponent* C = GetCraftingComponent()) C->OnGemLevelUps.RemoveDynamic(this, &UDLRoyalGemSocketsWindow::HandleGemLevelUps);
	if (UDLSkillSupportComponent* Sup = BoundSupports.Get()) Sup->OnSupportsChanged.RemoveDynamic(this, &UDLRoyalGemSocketsWindow::HandleSupportsChanged);
	Super::NativeDestruct();
}

void UDLRoyalGemSocketsWindow::HandleGemLevelUps(const TArray<FDLGemLevelUp>& LevelUps)
{
	if (LevelUps.Num() == 0) return;
	FDLSocketedGem G;
	G.GemId = LevelUps.Last().GemId;
	ShowToast(FText::Format(LOCTEXT("GemUp", "{0} reached level {1}"), GemName(G), FText::AsNumber(LevelUps.Last().NewLevel)));
	MarkDirty();
}

void UDLRoyalGemSocketsWindow::HandleSupportsChanged() { MarkDirty(); }

void UDLRoyalGemSocketsWindow::FocusGemEntry(const FGuid& EntryId)
{
	FocusEntry = EntryId;
	MarkDirty();
}

void UDLRoyalGemSocketsWindow::OnExtraPressed(int32 Index)
{
	if (Index == 0)
	{
		if (UDLCraftingComponent* C = GetCraftingComponent()) C->RequestOpenGems();
	}
	else OpenSibling(4);
}

void UDLRoyalGemSocketsWindow::OnDroppedEntry(const FDLInventoryEntry& Entry)
{
	if (Entry.Kind == EDLEntryKind::Gear) { SelectedItem = Entry.Item.ItemId; MarkDirty(); }
	else if (Entry.Kind == EDLEntryKind::Gem) { FocusGemEntry(Entry.EntryId); }
}

void UDLRoyalGemSocketsWindow::HandleClick(int32 Kind, int32 Index, FName Id)
{
	switch (Kind)
	{
	case DLRoyalCraftKind::Item: if (ListedItems.IsValidIndex(Index)) SelectedItem = ListedItems[Index]; break;
	case DLRoyalCraftKind::Pouch: SelectedPouch = (SelectedPouch == Index) ? -1 : Index; FocusEntry.Invalidate(); break;
	case DLRoyalCraftKind::Socket:
	{
		// a filled socket: take the gem out (free, out of combat)
		FDLCraftRequest R;
		R.Action = EDLCraftAction::UnsocketGem;
		R.ItemId = SelectedItem;
		R.Index = Index;
		Craft(R);
		break;
	}
	case DLRoyalCraftKind::LinkSkill:
	{
		FDLCraftRequest R;
		R.Action = EDLCraftAction::LinkSkill;
		R.ItemId = SelectedItem;
		R.Id = Id;
		Craft(R);
		break;
	}
	default: break;
	}
	MarkDirty();
}

void UDLRoyalGemSocketsWindow::Rebuild()
{
	BeginRebuild();
	SetTabLabels({ LOCTEXT("TabSockets", "Sockets") }, 0);
	ListedItems.Reset();
	PouchEntryIds.Reset();
	const int32 Unopened = CountStack(SupportGemStack);
	if (ExtraButton1) ExtraButton1->SetVisibility(Unopened > 0 ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	if (ExtraButton1Text) ExtraButton1Text->SetText(FText::Format(LOCTEXT("OpenGemsN", "OPEN {0} GEMS"), FText::AsNumber(Unopened)));
	if (!BoundSupports.IsValid())
	{
		const APlayerController* PC = GetOwningPlayer();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (UDLSkillSupportComponent* Sup = Pawn ? Pawn->FindComponentByClass<UDLSkillSupportComponent>() : nullptr)
		{
			Sup->OnSupportsChanged.AddUniqueDynamic(this, &UDLRoyalGemSocketsWindow::HandleSupportsChanged);
			BoundSupports = Sup;
		}
	}

	// left: gear with sockets (worn first)
	FDLInventoryEntry Sel;
	bool bBagHead = false;
	for (const FDLInventoryEntry& E : GearEntries(true, true))
	{
		if (E.Item.SocketCount <= 0) continue;
		if (!E.IsEquipped() && !bBagHead) { AddHead(LeftList, LOCTEXT("InBag", "IN YOUR BAG")); bBagHead = true; }
		if (!SelectedItem.IsValid() && E.IsEquipped()) SelectedItem = E.Item.ItemId;
		const int32 I = ListedItems.Add(E.Item.ItemId);
		const bool bSel = E.Item.ItemId == SelectedItem;
		if (bSel) Sel = E;
		FString Dots;
		for (int32 i = 0; i < E.Item.SocketCount; ++i) Dots += i < E.Item.Gems.Num() ? TEXT("◆") : TEXT("◇");
		FText Sub = FText::FromString(Dots);
		if (!IsWeapon(E.Item)) Sub = FText::Format(LOCTEXT("LinkedSub", "{0}  ·  {1}"), Sub, E.Item.AssignedSkill.IsNone() ? LOCTEXT("NotLinked", "not linked") : SkillName(E.Item.AssignedSkill));
		AddTo(LeftList, MakeRow(ItemName(E.Item), Sub, RarityLinear(E.Item.Rarity), bSel, DLRoyalCraftKind::Item, I, NAME_None, &E));
	}
	if (ListedItems.Num() == 0) AddLine(LeftList, TplSmall, LOCTEXT("NoSockets", "None of your gear has sockets. The Blacksmith can add one."));

	// right: the pouch (index = order of GetBag(Gems) = the server's gem index)
	const UDLInventoryComponent* Inv = GetInventory();
	if (Inv)
	{
		const TArray<FDLInventoryEntry> PouchList = Inv->GetBag(EDLBag::Gems);
		if (ResultHeader) ResultHeader->SetText(FText::Format(LOCTEXT("PouchHead", "GEM POUCH  {0}/{1}"), FText::AsNumber(PouchList.Num()), FText::AsNumber(Inv->GetBagSize(EDLBag::Gems))));
		for (int32 i = 0; i < PouchList.Num(); ++i)
		{
			const FDLInventoryEntry& E = PouchList[i];
			PouchEntryIds.Add(E.EntryId);
			if (FocusEntry.IsValid() && E.EntryId == FocusEntry) SelectedPouch = i;
			const float Prog = GetGemProgress(E.Gem);
			const FText Sub = FText::Format(LOCTEXT("PouchSub", "Level {0} · {1} to next{2}"), FText::AsNumber(E.Gem.Level), Pct(Prog, 0),
				E.bTradeLocked ? LOCTEXT("InTrade", " · in a trade") : FText::GetEmpty());
			AddTo(ResultList, MakeRow(GemName(E.Gem), Sub, GemColor(E.Gem), i == SelectedPouch, DLRoyalCraftKind::Pouch, i, NAME_None, &E, !E.bTradeLocked));
		}
		if (PouchList.Num() == 0) AddLine(ResultList, TplSmall, LOCTEXT("EmptyPouch", "Your gem pouch is empty. Support gems drop from monsters; right-click an unopened gem to open it."));
		if (!PouchList.IsValidIndex(SelectedPouch)) SelectedPouch = -1;
	}

	// center: the item's sockets, link and the skill summary
	if (CenterHeader) CenterHeader->SetText(LOCTEXT("SocketsHead", "SOCKETS"));
	if (!Sel.IsValid())
	{
		AddLine(CenterList, TplBody, LOCTEXT("PickSocketItem", "Pick an item with sockets on the left."));
		SetAction(LOCTEXT("ActSocket", "SOCKET"), false);
		SetFee(0, true);
		return;
	}
	const FDLItemInstance& It = Sel.Item;
	const FLinearColor RC = RarityLinear(It.Rarity);
	AddTo(CenterList, MakeLine(TplName, ItemName(It), &RC), FMargin(2.f, 2.f));
	AddLine(CenterList, TplSmall, ItemTypeLine(It));
	UWrapBox* Sockets = AddWrap(CenterList);
	for (int32 i = 0; i < It.SocketCount; ++i)
	{
		if (It.Gems.IsValidIndex(i))
		{
			const FLinearColor C = GemColor(It.Gems[i]);
			Sockets->AddChildToWrapBox(MakeChip(FText::Format(LOCTEXT("SockFilled", "◆ {0} {1}  ✕"), GemName(It.Gems[i]), FText::AsNumber(It.Gems[i].Level)), false, DLRoyalCraftKind::Socket, i, NAME_None, true, &C));
		}
		else
		{
			const FLinearColor D = Dim();
			Sockets->AddChildToWrapBox(MakeChip(LOCTEXT("SockEmpty", "◇ empty socket"), false, DLRoyalCraftKind::None, i, NAME_None, false, &D));
		}
	}
	AddLine(CenterList, TplSmall, LOCTEXT("SockHint", "Click a gem to take it out. Pick a gem in the pouch and press SOCKET to put it in. Not while in combat."));
	if (IsWeapon(It))
	{
		AddHead(CenterList, LOCTEXT("SupportsHead", "SUPPORTS THIS WEAPON'S SPELLS"));
		TArray<FText> Names;
		for (const FName& Sp : It.GrantedSpells) Names.Add(SkillName(Sp));
		if (!It.LegendarySpell.IsNone()) Names.Add(SkillName(It.LegendarySpell));
		AddLine(CenterList, TplBody, Names.Num() ? FText::Join(LOCTEXT("SpellSep", ", "), Names) : LOCTEXT("NoSpells", "This weapon grants no spells."));
	}
	else
	{
		AddHead(CenterList, LOCTEXT("LinkHead", "LINKED SKILL"));
		UWrapBox* Links = AddWrap(CenterList);
		if (const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(GetOwningPlayer()))
		{
			TArray<FDLLearnedSkill> Bar = Skills->GetLearnedSkills();
			Bar.Sort([](const FDLLearnedSkill& A, const FDLLearnedSkill& B) { return A.Slot < B.Slot; });
			for (const FDLLearnedSkill& L : Bar)
			{
				if (L.Slot < 1 || L.Slot > 12 || L.Skill.IsNone()) continue;   // the 12 bar skills (weapon and relic spells link through their item)
				Links->AddChildToWrapBox(MakeChip(SkillName(L.Skill), L.Skill == It.AssignedSkill, DLRoyalCraftKind::LinkSkill, L.Slot, L.Skill));
			}
		}
		AddLine(CenterList, TplSmall, LOCTEXT("LinkHint", "Every gem in this piece supports the skill you link it to."));
	}
	BuildSkillSummary(CenterList, It);

	// action: socket the picked pouch gem
	const int32 Free = FirstFreeSocket(It);
	const FText Label = LOCTEXT("ActSocket", "SOCKET GEM");   // the picked gem is highlighted in the pouch (long names overflow the button)
	if (Free < 0) AddLine(CenterList, TplSmall, LOCTEXT("NoFree", "No free socket: take a gem out first."));
	SetFee(0, true);
	SetAction(Label, SelectedPouch >= 0 && Free >= 0 && !Sel.bTradeLocked);
}

void UDLRoyalGemSocketsWindow::BuildSkillSummary(UPanelWidget* Parent, const FDLItemInstance& Item)
{
	const APlayerController* PC = GetOwningPlayer();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	const UDLSkillSupportComponent* Sup = Pawn ? Pawn->FindComponentByClass<UDLSkillSupportComponent>() : nullptr;
	const UDLCraftingSubsystem* CS = GetCrafting();
	TArray<FName> Skills;
	if (IsWeapon(Item)) { Skills = Item.GrantedSpells; if (!Item.LegendarySpell.IsNone()) Skills.Add(Item.LegendarySpell); }
	else if (!Item.AssignedSkill.IsNone()) Skills.Add(Item.AssignedSkill);
	if (!Sup || !CS || Skills.Num() == 0) return;
	for (const FName& Skill : Skills)
	{
		FDLSkillSupportMods Mods;
		if (!Sup->GetSupports(Skill, Mods) || Mods.Gems.Num() == 0) continue;
		AddHead(Parent, FText::Format(LOCTEXT("SummaryHead", "{0} · ALL LINKED GEMS"), FText::FromString(SkillName(Skill).ToString().ToUpper())));
		UVerticalBox* Box = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		for (const FDLSocketedGem& G : Mods.Gems)
		{
			const FLinearColor C = GemColor(G);
			Box->AddChildToVerticalBox(MakeLine(TplBody, FText::Format(LOCTEXT("SumGem", "{0} (level {1})"), GemName(G), FText::AsNumber(G.Level)), &C));
			Box->AddChildToVerticalBox(MakeLine(TplSmall, CS->GetGemDescription(G)));
			if (UVerticalBoxSlot* VS = Box->AddChildToVerticalBox(MakeBar({ TPair<float, FLinearColor>(GetGemProgress(G), C) }, 6.f))) VS->SetPadding(FMargin(0.f, 2.f, 0.f, 6.f));
		}
		const float Mana = Sup->GetManaMultiplier(Skill);
		Box->AddChildToVerticalBox(MakeLine(Mana > 1.001f ? TplBad : TplGood, FText::Format(LOCTEXT("ManaMult", "Mana cost ×{0}"), FText::AsNumber(FMath::RoundToFloat(Mana * 100.f) / 100.f))));
		AddTo(Parent, MakePanel(Box), FMargin(0.f, 4.f));
	}
}

void UDLRoyalGemSocketsWindow::OnActionPressed()
{
	if (SelectedPouch < 0) return;
	FDLCraftRequest R;
	R.Action = EDLCraftAction::SocketGem;
	R.ItemId = SelectedItem;
	R.Index = SelectedPouch;
	Craft(R);
	SelectedPouch = -1;
	SetAction(ActionText ? ActionText->GetText() : FText::GetEmpty(), false);
}

void UDLRoyalGemSocketsWindow::OnRoyalOutcome(const FDLCraftOutcome& Outcome)
{
	if (!Outcome.Ok()) return;
	switch (Outcome.Action)
	{
	case EDLCraftAction::SocketGem:   ShowToast(LOCTEXT("Socketed", "Gem socketed.")); break;
	case EDLCraftAction::UnsocketGem: ShowToast(LOCTEXT("Unsocketed", "Gem back in your pouch.")); break;
	case EDLCraftAction::LinkSkill:   ShowToast(LOCTEXT("Linked", "Skill linked.")); break;
	case EDLCraftAction::IdentifyGems:
		ShowToast(FText::Format(LOCTEXT("Opened", "{0} gems opened."), FText::AsNumber(Outcome.GemsGained.Num())));
		break;
	default: break;
	}
}

// ================================================================================================ opener
void UDLRoyalCraftUISubsystem::Deinitialize()
{
	CloseAll();
	for (UUserWidget* W : { Blacksmith.Get(), Enchanter.Get(), GemSockets.Get() }) if (W) W->RemoveFromParent();
	Blacksmith = Enchanter = GemSockets = nullptr;
	Super::Deinitialize();
}

TStatId UDLRoyalCraftUISubsystem::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLRoyalCraftUISubsystem, STATGROUP_Tickables); }

UWorld* UDLRoyalCraftUISubsystem::GetTickableGameObjectWorld() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetWorld() : nullptr;
}

bool UDLRoyalCraftUISubsystem::IsActive() const
{
	return UDLRoyalCraftUISettings::Get()->bEnabled && CVarDLRoyalCraftUI.GetValueOnGameThread() != 0;
}

bool UDLRoyalCraftUISubsystem::IsTickable() const
{
	return !HasAnyFlags(RF_ClassDefaultObject) && GetLocalPlayer() != nullptr && IsActive();
}

APlayerController* UDLRoyalCraftUISubsystem::GetPC() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	UWorld* World = LP ? LP->GetWorld() : nullptr;
	return (LP && World) ? LP->GetPlayerController(World) : nullptr;
}

UDLRoyalWindowSubsystem* UDLRoyalCraftUISubsystem::Royal() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
}

UUserWidget* UDLRoyalCraftUISubsystem::GetWindow(int32 Which) const
{
	return Which == 1 ? Blacksmith.Get() : Which == 2 ? Enchanter.Get() : Which == 3 ? GemSockets.Get() : nullptr;
}

UUserWidget* UDLRoyalCraftUISubsystem::Ensure(int32 Which)
{
	UDLRoyalWindowSubsystem* R = Royal();
	if (!R) return nullptr;
	const UDLRoyalCraftUISettings* S = UDLRoyalCraftUISettings::Get();
	TObjectPtr<UUserWidget>& Slot = Which == 1 ? Blacksmith : Which == 2 ? Enchanter : GemSockets;
	if (!Slot)
	{
		Slot = R->MakeWindow(Which == 1 ? S->BlacksmithClass : Which == 2 ? S->EnchanterClass : S->GemSocketsClass, 13 + Which);
	}
	return Slot;
}

UDLCraftingStationComponent* UDLRoyalCraftUISubsystem::FindStation(float* OutDistance) const
{
	APlayerController* PC = GetPC();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	UWorld* World = Pawn ? Pawn->GetWorld() : nullptr;
	if (!World || !IsActive()) return nullptr;
	const FVector At = Pawn->GetActorLocation();
	float Best = UDLRoyalCraftUISettings::Get()->InteractRange;
	UDLCraftingStationComponent* Found = nullptr;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		UDLCraftingStationComponent* S = It->FindComponentByClass<UDLCraftingStationComponent>();
		if (!S || !S->IsOpen()) continue;
		const float D = FVector::Dist(At, It->GetActorLocation());
		if (D <= Best) { Best = D; Found = S; }
	}
	if (OutDistance) *OutDistance = Best;
	return Found;
}

bool UDLRoyalCraftUISubsystem::PrefersStationOver(const UDLVendorComponent* Vendor) const
{
	float StationDist = 0.f;
	const UDLCraftingStationComponent* S = FindStation(&StationDist);
	if (!S) return false;
	if (!Vendor || !Vendor->GetOwner()) return true;
	if (Vendor->GetOwner() == S->GetOwner()) return true;   // same NPC: crafting window, SHOP button inside
	const APlayerController* PC = GetPC();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	return !Pawn || StationDist <= FVector::Dist(Pawn->GetActorLocation(), Vendor->GetOwner()->GetActorLocation());
}

bool UDLRoyalCraftUISubsystem::TryInteractStation(UDLVendorComponent* Vendor)
{
	if (!IsActive() || !PrefersStationOver(Vendor)) return false;
	UDLCraftingStationComponent* S = FindStation();
	if (!S) return false;
	OpenStationWindow(S, EnumHasAnyFlags(S->GetServices(), EDLCraftStation::Blacksmith) ? 1 : 2);
	return true;
}

void UDLRoyalCraftUISubsystem::OpenStationWindow(UDLCraftingStationComponent* Station, int32 Which, int32 Tab)
{
	UDLRoyalWindowSubsystem* R = Royal();
	if (!R) return;
	if (!Station) Station = FindStation();
	// one station window at a time (Blacksmith <-> Enchanter buttons swap them)
	for (int32 Other : { 1, 2 })
	{
		if (Other != Which && R->IsWindowShown(GetWindow(Other))) R->CloseWindow(GetWindow(Other));
	}
	UDLRoyalCraftWindowBase* W = Cast<UDLRoyalCraftWindowBase>(Ensure(Which));
	if (!W) return;
	W->SetStation(Station);
	W->OnOpened();
	if (Tab > 0)
	{
		if (UDLRoyalBlacksmithWindow* B = Cast<UDLRoyalBlacksmithWindow>(W)) B->ShowTab(Tab);
		if (UDLRoyalEnchanterWindow* E = Cast<UDLRoyalEnchanterWindow>(W)) E->ShowTab(Tab);
	}
	R->ShowWindow(W, true);
	// the bag opens next to it so items and materials can be dragged in
	if (!R->IsInventoryShown()) R->ToggleInventory();
}

void UDLRoyalCraftUISubsystem::ToggleGemSockets(const FGuid& FocusEntry)
{
	UDLRoyalWindowSubsystem* R = Royal();
	if (!R) return;
	UDLRoyalGemSocketsWindow* W = Cast<UDLRoyalGemSocketsWindow>(Ensure(3));
	if (!W) return;
	const bool bShown = R->IsWindowShown(W);
	if (bShown && !FocusEntry.IsValid()) { R->CloseWindow(W); return; }
	W->OnOpened();
	if (FocusEntry.IsValid()) W->FocusGemEntry(FocusEntry);
	R->ShowWindow(W, true);
}

void UDLRoyalCraftUISubsystem::CloseAll()
{
	UDLRoyalWindowSubsystem* R = Royal();
	for (UUserWidget* W : { Blacksmith.Get(), Enchanter.Get(), GemSockets.Get() })
	{
		if (W && R && R->IsWindowShown(W)) R->CloseWindow(W);
	}
}

void UDLRoyalCraftUISubsystem::HandleNeedsUI(FName Effect, const FGuid& EntryId)
{
	if (Effect == FName(TEXT("GemSockets")) && IsActive()) ToggleGemSockets(EntryId.IsValid() ? EntryId : FGuid(0, 0, 0, 1));
}

void UDLRoyalCraftUISubsystem::Tick(float DeltaTime)
{
	APlayerController* PC = GetPC();
	if (!PC || !PC->IsLocalController() || !PC->PlayerState) return;
	if (BoundPC.Get() != PC)
	{
		// new PC after travel: the old widgets belong to the old world
		for (UUserWidget* W : { Blacksmith.Get(), Enchanter.Get(), GemSockets.Get() }) if (W) W->RemoveFromParent();
		Blacksmith = Enchanter = GemSockets = nullptr;
		BoundPC = PC;
		BoundInventory.Reset();
	}
	UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(PC->PlayerState);
	if (Inv && BoundInventory.Get() != Inv)
	{
		if (UDLInventoryComponent* Old = BoundInventory.Get()) Old->OnConsumableNeedsUI.RemoveDynamic(this, &UDLRoyalCraftUISubsystem::HandleNeedsUI);
		Inv->OnConsumableNeedsUI.AddUniqueDynamic(this, &UDLRoyalCraftUISubsystem::HandleNeedsUI);
		BoundInventory = Inv;
	}
	const FKey& GemKey = UDLRoyalCraftUISettings::Get()->GemSocketsKey;
	if (GemKey.IsValid() && PC->WasInputKeyJustPressed(GemKey)) ToggleGemSockets();

	// station windows close themselves when the hero walks away (checked 4 times a second)
	RangeCheck -= DeltaTime;
	if (RangeCheck > 0.f) return;
	RangeCheck = 0.25f;
	UDLRoyalWindowSubsystem* R = Royal();
	const APawn* Pawn = PC->GetPawn();
	for (int32 Which : { 1, 2 })
	{
		UDLRoyalCraftWindowBase* W = Cast<UDLRoyalCraftWindowBase>(GetWindow(Which));
		if (!W || !R || !R->IsWindowShown(W)) continue;
		const UDLCraftingStationComponent* S = W->GetStation();
		const bool bFar = !Pawn || !S || !S->GetOwner() || !S->IsOpen()
			|| FVector::Dist(Pawn->GetActorLocation(), S->GetOwner()->GetActorLocation()) > UDLRoyalCraftUISettings::Get()->AutoCloseRange;
		if (bFar) R->CloseWindow(W);
		else W->MarkDirty();   // keeps "stand next to" lines and the action button honest (cheap: the lists are short)
	}
}

// ================================================================================================ console
static FAutoConsoleCommandWithWorldAndArgs GDLUICraftCmd(
	TEXT("DL.UI.Craft"),
	TEXT("DL.UI.Craft Blacksmith [tab 0-3] | Enchanter [tab 0-2] | Gems | Close - opens a Royal crafting window for the first local player (nearest station, or none: preview only)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		UDLRoyalCraftUISubsystem* C = LP ? LP->GetSubsystem<UDLRoyalCraftUISubsystem>() : nullptr;
		if (!C) return;
		const FString What = Args.Num() > 0 ? Args[0] : TEXT("Blacksmith");
		const int32 Tab = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 0;
		if (What.Equals(TEXT("Close"), ESearchCase::IgnoreCase)) C->CloseAll();
		else if (What.Equals(TEXT("Gems"), ESearchCase::IgnoreCase)) C->ToggleGemSockets();
		else if (What.Equals(TEXT("Enchanter"), ESearchCase::IgnoreCase)) C->OpenStationWindow(nullptr, 2, Tab);
		else C->OpenStationWindow(nullptr, 1, Tab);
	}));

#undef LOCTEXT_NAMESPACE
