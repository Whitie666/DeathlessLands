// DeathlessLands - loot_verify (8 Dec 2026). See DLLootFeed.h.
#include "Loot/DLLootFeed.h"
#include "Loot/DLLootSettings.h"
#include "Loot/DLItemRarityLibrary.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryRules.h"
#include "Panels/DLChat.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "UI/DLRoyalSlateStyle.h"

#define LOCTEXT_NAMESPACE "DLLootFeed"

namespace DLLootFeedPrivate
{
	static TAutoConsoleVariable<int32> CVarLootFeed(
		TEXT("dl.Loot.Feed"), 1,
		TEXT("Loot feed on the right of the screen (items and gold that went into your bags). 0 = off."));

	static FLinearColor LootFeedStackColor() { return FLinearColor(0.80f, 0.78f, 0.74f, 1.f); }
	static FLinearColor LootFeedGoldColor() { return FLinearColor(1.00f, 0.80f, 0.30f, 1.f); }

	static bool LootFeedEnabled()
	{
		return CVarLootFeed.GetValueOnGameThread() != 0 && GetDefault<UDLLootSettings>()->bLootFeed;
	}
}

using namespace DLLootFeedPrivate;

// ---------------------------------------------------------------------------------------------------------------------
// The overlay: one rounded glass row per line, rarity bar on the left, fades out over the last second.

class SDLLootFeed : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDLLootFeed) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&)
	{
		RowBrush = FSlateRoundedBoxBrush(FLinearColor(0.015f, 0.015f, 0.03f, 0.64f), 6.f, FLinearColor(1.f, 1.f, 1.f, 0.08f), 1.f);
		BarBrush = FSlateRoundedBoxBrush(FLinearColor::White, 1.5f);
		ChildSlot
		[
			SAssignNew(Box, SVerticalBox)
		];
	}

	void SetLines(const TArray<FDLLootFeedLine>& Lines)
	{
		Box->ClearChildren();
		for (const FDLLootFeedLine& L : Lines)
		{
			const double Expire = L.ExpireAt;
			auto Fade = [Expire]() -> float
			{
				const double Left = Expire - FPlatformTime::Seconds();
				return (float)FMath::Clamp(Left, 0.0, 1.0);
			};
			const FLinearColor C = L.Color;
			Box->AddSlot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			.Padding(0.f, 2.f)
			[
				SNew(SBorder)
				.BorderImage(&RowBrush)
				.Padding(FMargin(8.f, 3.f, 12.f, 3.f))
				.ColorAndOpacity_Lambda([Fade]() { return FLinearColor(1.f, 1.f, 1.f, Fade()); })
				.BorderBackgroundColor_Lambda([Fade]() { return FSlateColor(FLinearColor(1.f, 1.f, 1.f, Fade())); })
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Fill).Padding(0.f, 1.f, 8.f, 1.f)
					[
						SNew(SBox).WidthOverride(3.f)
						[
							SNew(SBorder).BorderImage(&BarBrush).BorderBackgroundColor(C)
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(L.Text)
						.Font(DLRoyalSlate::DefaultFontStyle("Bold", 12))
						.ColorAndOpacity(FSlateColor(C))
						.ShadowOffset(FVector2D(1.f, 1.f))
						.ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.85f))
					]
				]
			];
		}
	}

private:
	TSharedPtr<SVerticalBox> Box;
	FSlateRoundedBoxBrush RowBrush = FSlateRoundedBoxBrush(FLinearColor::Black, 6.f);
	FSlateRoundedBoxBrush BarBrush = FSlateRoundedBoxBrush(FLinearColor::White, 1.5f);
};

// ---------------------------------------------------------------------------------------------------------------------

bool UDLLootFeedSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE) && !IsRunningDedicatedServer();
}

void UDLLootFeedSubsystem::Deinitialize()
{
	if (UDLInventoryComponent* Inv = BoundInv.Get())
	{
		Inv->OnItemLooted.RemoveDynamic(this, &UDLLootFeedSubsystem::HandleLooted);
		Inv->OnGoldChanged.RemoveDynamic(this, &UDLLootFeedSubsystem::HandleGold);
	}
	BoundInv.Reset();
	RemoveWidget();
	Super::Deinitialize();
}

TStatId UDLLootFeedSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLLootFeedSubsystem, STATGROUP_Tickables);
}

void UDLLootFeedSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	BindToLocalInventory();

	const double Now = FPlatformTime::Seconds();
	const int32 Before = Lines.Num();
	Lines.RemoveAll([Now](const FDLLootFeedLine& L) { return L.ExpireAt <= Now; });
	if (Lines.Num() != Before) bDirty = true;

	if (!LootFeedEnabled())
	{
		if (Lines.Num() > 0) { Lines.Reset(); bDirty = true; }
	}
	if (bDirty)
	{
		bDirty = false;
		Rebuild();
	}
}

void UDLLootFeedSubsystem::BindToLocalInventory()
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController()) return;
	UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(PC->PlayerState);
	if (Inv == BoundInv.Get()) return;

	if (UDLInventoryComponent* Old = BoundInv.Get())
	{
		Old->OnItemLooted.RemoveDynamic(this, &UDLLootFeedSubsystem::HandleLooted);
		Old->OnGoldChanged.RemoveDynamic(this, &UDLLootFeedSubsystem::HandleGold);
	}
	BoundInv = Inv;
	if (!Inv) return;
	Inv->OnItemLooted.AddUniqueDynamic(this, &UDLLootFeedSubsystem::HandleLooted);
	Inv->OnGoldChanged.AddUniqueDynamic(this, &UDLLootFeedSubsystem::HandleGold);
	LastGold = Inv->GetGoldAmount();
	BoundAt = FPlatformTime::Seconds();
}

void UDLLootFeedSubsystem::HandleLooted(const FDLInventoryEntry& Entry, int32 Count)
{
	if (!LootFeedEnabled()) return;
	const bool bStack = Entry.Kind == EDLEntryKind::Stack;
	const EDLRarity Rarity = UDLInventoryRules::GetEntryRarity(Entry);
	const FLinearColor Color = bStack ? LootFeedStackColor() : UDLItemRarityLibrary::GetRarityColor(Rarity);
	FText Name = UDLInventoryRules::GetEntryDisplayName(Entry);
	if (Name.IsEmpty()) Name = LOCTEXT("SomeItem", "Item");
	const FText Line = (bStack && Count > 1) ? FText::Format(LOCTEXT("StackLine", "{0} x{1}"), Name, FText::AsNumber(Count)) : Name;
	PushLine(Line, Color);

	// Rare and better gear / mounts / relics: one gold line in the chat box too (the feed fades, the chat stays).
	if (!bStack && Rarity >= EDLRarity::Rare && GetDefault<UDLLootSettings>()->bLootChatLines)
	{
		UWorld* World = GetWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (UDLChatComponent* Chat = PC ? PC->FindComponentByClass<UDLChatComponent>() : nullptr)
		{
			Chat->AddSystemLine(FText::Format(LOCTEXT("ChatLooted", "Looted: [{0}] {1}"), UDLItemRarityLibrary::GetRarityName(Rarity), Name).ToString());
		}
	}
}

void UDLLootFeedSubsystem::HandleGold(int64 NewGold)
{
	const int64 Delta = NewGold - LastGold;
	LastGold = NewGold;
	// The first replication after joining sets the whole purse: not loot.
	if (FPlatformTime::Seconds() - BoundAt < 3.0) return;
	if (Delta > 0 && LootFeedEnabled()) PushGold(Delta);
}

void UDLLootFeedSubsystem::PushLine(const FText& Text, const FLinearColor& Color)
{
	const UDLLootSettings* S = GetDefault<UDLLootSettings>();
	FDLLootFeedLine L;
	L.Text = Text;
	L.Color = Color;
	L.ExpireAt = FPlatformTime::Seconds() + FMath::Max(1.f, S->LootFeedSeconds);
	Lines.Add(MoveTemp(L));
	const int32 Max = FMath::Clamp(S->LootFeedMaxLines, 1, 16);
	while (Lines.Num() > Max) Lines.RemoveAt(0);
	bDirty = true;
}

void UDLLootFeedSubsystem::PushGold(int64 Amount)
{
	const double Now = FPlatformTime::Seconds();
	const UDLLootSettings* S = GetDefault<UDLLootSettings>();
	// Gold split + personal bonus of one kill arrive as two changes: add up within 1.5 s.
	for (int32 i = Lines.Num() - 1; i >= 0; --i)
	{
		FDLLootFeedLine& L = Lines[i];
		if (L.bGold && L.ExpireAt - FMath::Max(1.f, S->LootFeedSeconds) > Now - 1.5)
		{
			L.GoldAmount += Amount;
			L.Text = FText::Format(LOCTEXT("GoldLine", "+{0} gold"), FText::AsNumber(L.GoldAmount));
			bDirty = true;
			return;
		}
	}
	PushLine(FText::Format(LOCTEXT("GoldLine", "+{0} gold"), FText::AsNumber(Amount)), LootFeedGoldColor());
	Lines.Last().bGold = true;
	Lines.Last().GoldAmount = Amount;
}

void UDLLootFeedSubsystem::EnsureWidget()
{
	if (Widget.IsValid()) return;
	UWorld* World = GetWorld();
	UGameViewportClient* VP = World ? World->GetGameViewport() : nullptr;
	if (!VP) return;
	const FVector2D Off = GetDefault<UDLLootSettings>()->LootFeedOffset;
	TSharedRef<SDLLootFeed> Feed = SNew(SDLLootFeed);
	TSharedRef<SWidget> Container =
		SNew(SOverlay)
		.Visibility(EVisibility::HitTestInvisible)
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Center)
		.Padding(FMargin(0.f, FMath::Max(0.f, (float)Off.Y) * 2.f, FMath::Max(0.f, (float)Off.X), 0.f))
		[
			Feed
		];
	VP->AddViewportWidgetContent(Container, 8);
	Widget = Feed;
	WidgetContainer = Container;
}

void UDLLootFeedSubsystem::RemoveWidget()
{
	if (WidgetContainer.IsValid())
	{
		UWorld* World = GetWorld();
		if (UGameViewportClient* VP = World ? World->GetGameViewport() : nullptr)
		{
			VP->RemoveViewportWidgetContent(WidgetContainer.ToSharedRef());
		}
	}
	Widget.Reset();
	WidgetContainer.Reset();
}

void UDLLootFeedSubsystem::Rebuild()
{
	if (Lines.Num() == 0)
	{
		if (Widget.IsValid()) Widget->SetLines(Lines);
		return;
	}
	EnsureWidget();
	if (Widget.IsValid()) Widget->SetLines(Lines);
}

#undef LOCTEXT_NAMESPACE
