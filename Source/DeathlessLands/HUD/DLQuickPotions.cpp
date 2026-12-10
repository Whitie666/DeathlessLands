// DeathlessLands - hud_round2. See header.
#include "HUD/DLQuickPotions.h"

#include "HUD/DLHUDSubsystem.h"
#include "Input/DLKeybindSubsystem.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryData.h"
#include "Inventory/DLInventoryTypes.h"
#include "UI/DLRoyalSlateStyle.h"
#include "UI/Royal/DLRoyalWidgets.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"   // R12 compile fix: PC->PlayerState must be a complete type for FindFor
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "DLQuickPotions"

namespace DLQuickPotionsPrivate
{
	static TAutoConsoleVariable<int32> CVarQuickPotions(TEXT("dl.HUD.QuickPotions"), 1,
		TEXT("hud_round2: 1 = two quick potion squares (Z / X) replace the old potion slot; 0 = old WBP_PotionSlot. Next HUD build."), ECVF_Default);

	static constexpr float SquareSize = 54.f;
	static const FName PotionGroup(TEXT("Potion"));

	/** Stack ids of a kind, the one to drink first first. */
	static const TArray<FName>& Family(EDLQuickPotionKind Kind)
	{
		static const TArray<FName> Heal = { TEXT("Potion_Health_L"), TEXT("Potion_Health_M"), TEXT("Potion_Health_S") };
		static const TArray<FName> Rejuv = { TEXT("Potion_Rejuvenation") };
		static const TArray<FName> Mana = { TEXT("Potion_Mana_L"), TEXT("Potion_Mana_M"), TEXT("Potion_Mana_S") };
		switch (Kind)
		{
		case EDLQuickPotionKind::Rejuvenation: return Rejuv;
		case EDLQuickPotionKind::Mana: return Mana;
		default: return Heal;
		}
	}

	static FText KindName(EDLQuickPotionKind Kind)
	{
		switch (Kind)
		{
		case EDLQuickPotionKind::Rejuvenation: return LOCTEXT("Rejuv", "Rejuvenation Elixir");
		case EDLQuickPotionKind::Mana: return LOCTEXT("Mana", "Mana Tonic");
		default: return LOCTEXT("Heal", "Healing Draught");
		}
	}

	static UDLInventoryComponent* InventoryOf(const APlayerController* PC)
	{
		if (!PC) return nullptr;
		if (UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(PC->PlayerState)) return Inv;
		return UDLInventoryComponent::FindFor(PC->GetPawn());
	}

	/** First entry to drink (bigger first) and the total of all sizes. */
	static const FDLInventoryEntry* FindBest(const UDLInventoryComponent* Inv, EDLQuickPotionKind Kind, int32& OutTotal)
	{
		OutTotal = 0;
		if (!Inv) return nullptr;
		const FDLInventoryEntry* Best = nullptr;
		int32 BestRank = MAX_int32;
		const TArray<FName>& Ids = Family(Kind);
		for (const FDLInventoryEntry& E : Inv->GetEntries())
		{
			if (E.Kind != EDLEntryKind::Stack || E.Count <= 0) continue;
			const int32 Rank = Ids.IndexOfByKey(E.StackId);
			if (Rank == INDEX_NONE) continue;
			OutTotal += E.Count;
			if (Rank < BestRank) { BestRank = Rank; Best = &E; }
		}
		return Best;
	}

	static FKey DefaultKey(int32 Slot) { return Slot == 0 ? EKeys::Z : EKeys::X; }
	static FName RowName(int32 Slot) { return Slot == 0 ? FName(TEXT("Potion1")) : FName(TEXT("Potion2")); }

	/** Key for a square: the keybind row when the table has one, else Z / X. */
	static FKey KeyFor(const APlayerController* PC, int32 Slot)
	{
		const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
		const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
		if (Keys && Keys->HasMappableRows())
		{
			const FKey K = Keys->GetKeyForDevice(RowName(Slot), false);
			if (K.IsValid()) return K;
		}
		return DefaultKey(Slot);
	}

	static FSlateBrush SquareBrush(bool bReady)
	{
		FSlateBrush B;
		B.DrawAs = ESlateBrushDrawType::RoundedBox;
		B.TintColor = FSlateColor(FLinearColor(0.018f, 0.007f, 0.035f, 0.92f));
		B.OutlineSettings = FSlateBrushOutlineSettings(FVector4(12.f, 12.f, 12.f, 12.f),
			FSlateColor(bReady ? DLRoyalSlate::Gold() : DLRoyalSlate::PurpleDim()), bReady ? 2.f : 1.5f);
		B.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		return B;
	}
}
using namespace DLQuickPotionsPrivate;

// ============================================================================= settings

EDLQuickPotionKind UDLQuickPotionSettings::GetKind(int32 Slot)
{
	const UDLQuickPotionSettings* S = GetDefault<UDLQuickPotionSettings>();
	const uint8 V = S->SlotKinds.IsValidIndex(Slot) ? S->SlotKinds[Slot] : (Slot == 0 ? 0 : 2);
	return V < static_cast<uint8>(EDLQuickPotionKind::MAX) ? static_cast<EDLQuickPotionKind>(V) : EDLQuickPotionKind::Heal;
}

void UDLQuickPotionSettings::CycleKind(int32 Slot)
{
	UDLQuickPotionSettings* S = GetMutableDefault<UDLQuickPotionSettings>();
	while (S->SlotKinds.Num() <= Slot) S->SlotKinds.Add(static_cast<uint8>(S->SlotKinds.Num() == 0 ? 0 : 2));
	S->SlotKinds[Slot] = static_cast<uint8>((static_cast<int32>(GetKind(Slot)) + 1) % static_cast<int32>(EDLQuickPotionKind::MAX));
	S->SaveConfig();
}

// ============================================================================= use

bool UDLQuickPotionsWidget::IsEnabled()
{
	return CVarQuickPotions.GetValueOnGameThread() != 0;
}

bool UDLQuickPotionsWidget::UseSlot(APlayerController* PC, int32 SlotIndex)
{
	UDLInventoryComponent* Inv = InventoryOf(PC);
	if (!Inv || SlotIndex < 0 || SlotIndex >= NumSlots) return false;
	if (Inv->GetCooldownRemaining(PotionGroup) > 0.f) return false;
	int32 Total = 0;
	const FDLInventoryEntry* Best = FindBest(Inv, UDLQuickPotionSettings::GetKind(SlotIndex), Total);
	if (!Best) return false;
	Inv->Server_Use(Best->EntryId);   // server checks alive / combat / cooldown / curse again
	return true;
}

void UDLQuickPotionsWidget::PollKeys(APlayerController* PC)
{
	if (!PC || !IsEnabled()) return;
	for (int32 SlotIndex = 0; SlotIndex < NumSlots; ++SlotIndex)
	{
		const FKey K = KeyFor(PC, SlotIndex);
		if (K.IsValid() && PC->WasInputKeyJustPressed(K)) UseSlot(PC, SlotIndex);
	}
}

// ============================================================================= widget

void UDLQuickPotionsWidget::NativeOnInitialized()
{
	Element = EDLHUDElement::PotionSlot;
	DisplayName = LOCTEXT("PartName", "Potions");
	Build();
	Super::NativeOnInitialized();
}

void UDLQuickPotionsWidget::Build()
{
	if (!WidgetTree || WidgetTree->RootWidget) return;

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("DL_Root"));
	WidgetTree->RootWidget = Root;

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DL_PotionRow"));
	if (UOverlaySlot* S = Root->AddChildToOverlay(Row)) { S->SetPadding(FMargin(4.f)); }

	for (int32 i = 0; i < NumSlots; ++i)
	{
		FSquare& Q = Squares[i];
		USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Size->SetWidthOverride(SquareSize);
		Size->SetHeightOverride(SquareSize);
		Q.Box = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Q.Box->SetBrush(SquareBrush(false));
		Q.Box->SetPadding(FMargin(0.f));
		Q.Box->SetVisibility(ESlateVisibility::Visible);   // takes clicks (use / cycle)
		Size->AddChild(Q.Box);

		UOverlay* Stack = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
		Q.Box->SetContent(Stack);

		Q.Icon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		Q.Icon->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UOverlaySlot* S = Stack->AddChildToOverlay(Q.Icon)) { S->SetPadding(FMargin(5.f)); S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); }

		Q.Veil = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass());
		FSlateBrush VeilBrush;
		VeilBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
		VeilBrush.TintColor = FSlateColor(FLinearColor(0.f, 0.f, 0.f, 0.62f));
		VeilBrush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(11.f, 11.f, 11.f, 11.f), FSlateColor(FLinearColor::Transparent), 0.f);
		VeilBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		Q.Veil->SetBrush(VeilBrush);
		Q.Veil->SetVisibility(ESlateVisibility::Collapsed);
		if (UOverlaySlot* S = Stack->AddChildToOverlay(Q.Veil)) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); }

		Q.Cooldown = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Q.Cooldown->SetFont(DLRoyalSlate::BodyFont(15, true));
		Q.Cooldown->SetColorAndOpacity(FSlateColor(DLRoyalSlate::Parchment()));
		Q.Cooldown->SetVisibility(ESlateVisibility::Collapsed);
		if (UOverlaySlot* S = Stack->AddChildToOverlay(Q.Cooldown)) { S->SetHorizontalAlignment(HAlign_Center); S->SetVerticalAlignment(VAlign_Center); }

		Q.Key = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Q.Key->SetFont(DLRoyalSlate::BodyFont(10, true));
		Q.Key->SetColorAndOpacity(FSlateColor(DLRoyalSlate::GoldBright()));
		Q.Key->SetShadowOffset(FVector2D(1.f, 1.f));
		Q.Key->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UOverlaySlot* S = Stack->AddChildToOverlay(Q.Key)) { S->SetHorizontalAlignment(HAlign_Left); S->SetVerticalAlignment(VAlign_Top); S->SetPadding(FMargin(5.f, 2.f, 0.f, 0.f)); }

		Q.Count = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Q.Count->SetFont(DLRoyalSlate::BodyFont(11, true));
		Q.Count->SetColorAndOpacity(FSlateColor(DLRoyalSlate::Parchment()));
		Q.Count->SetShadowOffset(FVector2D(1.f, 1.f));
		Q.Count->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UOverlaySlot* S = Stack->AddChildToOverlay(Q.Count)) { S->SetHorizontalAlignment(HAlign_Right); S->SetVerticalAlignment(VAlign_Bottom); S->SetPadding(FMargin(0.f, 0.f, 5.f, 2.f)); }

		if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(Size)) { S->SetPadding(FMargin(i == 0 ? 0.f : 6.f, 0.f, 0.f, 0.f)); }
		Keep.Add(Size); Keep.Add(Q.Box); Keep.Add(Stack); Keep.Add(Q.Icon); Keep.Add(Q.Veil); Keep.Add(Q.Cooldown); Keep.Add(Q.Key); Keep.Add(Q.Count);
	}

	// Edit-mode outline + name tag the base class shows / hides (same look as the generated parts).
	UBorder* Outline = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("EditOverlay"));
	FSlateBrush OutlineBrush;
	OutlineBrush.DrawAs = ESlateBrushDrawType::RoundedBox;
	OutlineBrush.TintColor = FSlateColor(FLinearColor::Transparent);
	OutlineBrush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(12.f, 12.f, 12.f, 12.f), FSlateColor(DLRoyalSlate::Gold()), 1.5f);
	OutlineBrush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
	Outline->SetBrush(OutlineBrush);
	Outline->SetVisibility(ESlateVisibility::Collapsed);
	Outline->SetHorizontalAlignment(HAlign_Left);
	Outline->SetVerticalAlignment(VAlign_Top);
	UTextBlock* Tag = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("EditNameText"));
	Tag->SetFont(DLRoyalSlate::BodyFont(10, true));
	Tag->SetColorAndOpacity(FSlateColor(DLRoyalSlate::GoldBright()));
	Outline->SetContent(Tag);
	Outline->SetPadding(FMargin(6.f, 0.f, 0.f, 0.f));
	if (UOverlaySlot* S = Root->AddChildToOverlay(Outline)) { S->SetHorizontalAlignment(HAlign_Fill); S->SetVerticalAlignment(VAlign_Fill); }
	EditOverlay = Outline;
	EditNameText = Tag;
	Keep.Add(Root); Keep.Add(Row); Keep.Add(Outline); Keep.Add(Tag);
}

void UDLQuickPotionsWidget::NativeConstruct()
{
	Super::NativeConstruct();
	Refresh();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RefreshTimer, FTimerDelegate::CreateUObject(this, &UDLQuickPotionsWidget::Refresh), 0.1f, true);
	}
}

void UDLQuickPotionsWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(RefreshTimer);
	Super::NativeDestruct();
}

void UDLQuickPotionsWidget::Refresh()
{
	APlayerController* PC = GetOwningPlayer();
	const UDLInventoryComponent* Inv = InventoryOf(PC);
	const float CD = Inv ? Inv->GetCooldownRemaining(PotionGroup) : 0.f;
	for (int32 i = 0; i < NumSlots; ++i)
	{
		FSquare& Q = Squares[i];
		if (!Q.Box) continue;
		const EDLQuickPotionKind Kind = UDLQuickPotionSettings::GetKind(i);
		int32 Total = 0;
		const FDLInventoryEntry* Best = FindBest(Inv, Kind, Total);
		if (Kind != Q.ShownKind || Total != Q.ShownCount)
		{
			// Icon of what will be drunk; when none is carried, the largest of the kind, dimmed.
			FDLInventoryEntry Sample;
			if (Best) { Sample = *Best; }
			else { Sample.Kind = EDLEntryKind::Stack; Sample.StackId = Family(Kind)[0]; Sample.Count = 1; }
			UTexture2D* Tex = DLRoyalUI::EntryIcon(this, Sample).LoadSynchronous();   // icons are small and few
			Q.Icon->SetBrushFromTexture(Tex);
			Q.Icon->SetColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, Total > 0 ? 1.f : 0.35f));
			Q.Count->SetText(Total > 0 ? FText::AsNumber(Total) : FText::GetEmpty());
			Q.Box->SetToolTipText(FText::Format(LOCTEXT("Tip", "{0}\nLeft-click or key: drink   Right-click: change potion"), KindName(Kind)));
			Q.ShownKind = Kind;
			Q.ShownCount = Total;
		}
		const FKey K = KeyFor(PC, i);
		Q.Key->SetText(K.IsValid() ? K.GetDisplayName(false) : FText::GetEmpty());
		const bool bCooling = CD > 0.05f && Total > 0;
		Q.Veil->SetVisibility(bCooling ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		Q.Cooldown->SetVisibility(bCooling ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (bCooling) Q.Cooldown->SetText(FText::AsNumber(FMath::CeilToInt(CD)));
		Q.Box->SetBrush(SquareBrush(Total > 0 && !bCooling));
	}
}

int32 UDLQuickPotionsWidget::SquareAt(const FVector2D& ScreenPos) const
{
	for (int32 i = 0; i < NumSlots; ++i)
	{
		if (Squares[i].Box && Squares[i].Box->GetCachedGeometry().IsUnderLocation(ScreenPos)) return i;
	}
	return INDEX_NONE;
}

FReply UDLQuickPotionsWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (IsEditing())
	{
		return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);   // move / resize like every part
	}
	const int32 Hit = SquareAt(MouseEvent.GetScreenSpacePosition());
	if (Hit == INDEX_NONE)
	{
		return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
	}
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		UseSlot(GetOwningPlayer(), Hit);
		return FReply::Handled();
	}
	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		UDLQuickPotionSettings::CycleKind(Hit);
		Refresh();
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
}

void UDLQuickPotionsWidget::NativeEditModeChanged(bool bEditing)
{
	Super::NativeEditModeChanged(bEditing);
	Refresh();
}

#undef LOCTEXT_NAMESPACE
