// DeathlessLands - map_journal pack. See header.
#include "Quests/DLQuestJournalFill.h"
#include "Quests/DLQuestWidgets.h"
#include "Quests/DLDialogueComponent.h"
#include "Map/DLMapData.h"
#include "UI/DLRoyalSlateStyle.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "GameFramework/PlayerController.h"

#define LOCTEXT_NAMESPACE "DLQuestJournalFill"

namespace DLJournalFillPrivate
{
	static FLinearColor Glow(const FDLQuestJournalEntry& E, double Time)
	{
		bool bGlow = false; FLinearColor Base, Shine; float ShineP = 3.f, PulseP = 2.f, Flicker = 0.f;
		UDLQuestUILibrary::GetGlowParams(E.Marker, bGlow, Base, Shine, ShineP, PulseP, Flicker);
		if (!bGlow || !E.bGlowText) return E.Colour;
		float A = 0.5f + 0.5f * FMath::Sin(float(Time) * UE_TWO_PI / FMath::Max(0.1f, PulseP));
		if (Flicker > 0.f) A *= 0.85f + 0.15f * FMath::Sin(float(Time) * 37.f) * FMath::Sin(float(Time) * 11.f);
		return FMath::Lerp(Base, Shine, A * 0.55f);
	}

	static FText StateSuffix(EDLQuestState S)
	{
		switch (S)
		{
		case EDLQuestState::ReadyToTurnIn: return LOCTEXT("Ready", "  (turn in)");
		case EDLQuestState::LockedByLevel: return LOCTEXT("Locked", "  (locked)");
		default: return FText::GetEmpty();
		}
	}

	static FText ObjectiveLine(const FDLQuestObjectiveView& O)
	{
		const FString T = O.Text.ToString();
		if (O.Required > 1 && !T.Contains(TEXT("/")))
		{
			return FText::Format(LOCTEXT("ObjCount", "{0}  {1}/{2}"), O.Text, FText::AsNumber(O.Current), FText::AsNumber(O.Required));
		}
		return O.Text;
	}
}
using namespace DLJournalFillPrivate;

// ================================================================================================ journal

UTextBlock* UDLQuestJournalFill::MakeText(const FText& T, const FSlateFontInfo& F, const FLinearColor& C, bool bWrap)
{
	UDLQuestJournalWidgetBase* W = Owner.Get();
	UTextBlock* Tb = W->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Tb->SetText(T);
	Tb->SetFont(F);
	Tb->SetColorAndOpacity(FSlateColor(C));
	Tb->SetAutoWrapText(bWrap);
	return Tb;
}

UButton* UDLQuestJournalFill::MakeButton(const FText& Label, int32 FontSize, bool bFlat)
{
	UDLQuestJournalWidgetBase* W = Owner.Get();
	UButton* B = W->WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	FButtonStyle Style = DLRoyalSlate::SmallButton();
	if (bFlat)
	{
		// list rows: no frame until hovered
		Style.Normal.DrawAs = ESlateBrushDrawType::NoDrawType;
		Style.Normal.TintColor = FSlateColor(FLinearColor(0, 0, 0, 0));
	}
	B->SetStyle(Style);
	UTextBlock* T = MakeText(Label, DLRoyalSlate::BodyFont(FontSize, true), DLRoyalSlate::Gold());
	T->SetJustification(bFlat ? ETextJustify::Left : ETextJustify::Center);
	B->AddChild(T);
	return B;
}

void UDLQuestJournalFill::Init(UDLQuestJournalWidgetBase* InOwner, UVerticalBox* InBody, UTextBlock* InTitle, UButton* InClose)
{
	Owner = InOwner;
	Body = InBody;
	Title = InTitle;
	if (InTitle) InTitle->SetText(LOCTEXT("Title", "QUEST JOURNAL"));
	if (InClose) InClose->OnClicked.AddUniqueDynamic(this, &UDLQuestJournalFill::OnClose);
}

void UDLQuestJournalFill::Build()
{
	UDLQuestJournalWidgetBase* W = Owner.Get();
	UVerticalBox* B = Body.Get();
	if (bBuilt || !W || !B || !W->WidgetTree) return;
	bBuilt = true;
	B->ClearChildren();
	if (UVerticalBoxSlot* BS = Cast<UVerticalBoxSlot>(B->Slot)) { BS->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); BS->SetVerticalAlignment(VAlign_Fill); }

	// Tabs
	UHorizontalBox* Tabs = W->WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	const FText TabNames[3] = { LOCTEXT("TabActive", "Active"), LOCTEXT("TabNearby", "Available nearby"), LOCTEXT("TabDone", "Completed") };
	TabButtons.Reset();
	for (int32 i = 0; i < 3; ++i)
	{
		UButton* T = MakeButton(TabNames[i], 13, false);
		if (UHorizontalBoxSlot* S = Tabs->AddChildToHorizontalBox(T)) { S->SetPadding(FMargin(0, 0, 6, 0)); }
		TabButtons.Add(T);
	}
	TabButtons[0]->OnClicked.AddUniqueDynamic(this, &UDLQuestJournalFill::OnTabActive);
	TabButtons[1]->OnClicked.AddUniqueDynamic(this, &UDLQuestJournalFill::OnTabNearby);
	TabButtons[2]->OnClicked.AddUniqueDynamic(this, &UDLQuestJournalFill::OnTabDone);
	if (UVerticalBoxSlot* S = B->AddChildToVerticalBox(Tabs)) S->SetPadding(FMargin(0, 0, 0, 10));

	// List | details
	UHorizontalBox* Split = W->WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* S = B->AddChildToVerticalBox(Split)) S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	ListBox = W->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	FSlateChildSize ListSize(ESlateSizeRule::Fill);
	ListSize.Value = 0.42f;
	FSlateChildSize DetailSize(ESlateSizeRule::Fill);
	DetailSize.Value = 0.58f;
	if (UHorizontalBoxSlot* S = Split->AddChildToHorizontalBox(ListBox)) { S->SetSize(ListSize); S->SetPadding(FMargin(0, 0, 16, 0)); }
	DetailBox = W->WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	if (UHorizontalBoxSlot* S = Split->AddChildToHorizontalBox(DetailBox)) S->SetSize(DetailSize);
}

void UDLQuestJournalFill::Refresh(int32 InTab, const TArray<FDLQuestJournalEntry>& InEntries)
{
	Build();
	if (!bBuilt) return;
	if (InTab != Tab) { Selected = NAME_None; bConfirmAbandon = false; }
	Tab = InTab;
	Entries = InEntries;
	if (!Entries.ContainsByPredicate([this](const FDLQuestJournalEntry& E) { return E.QuestId == Selected; }))
	{
		Selected = Entries.Num() > 0 ? Entries[0].QuestId : NAME_None;
		bConfirmAbandon = false;
	}
	for (int32 i = 0; i < TabButtons.Num(); ++i)
	{
		if (UTextBlock* T = Cast<UTextBlock>(TabButtons[i]->GetChildAt(0)))
		{
			T->SetColorAndOpacity(FSlateColor(i == Tab ? DLRoyalSlate::GoldBright() : DLRoyalSlate::Dim() * FLinearColor(1.6f, 1.6f, 1.6f, 1.f)));
		}
	}
	BuildList();
	BuildDetails();
}

void UDLQuestJournalFill::BuildList()
{
	ListBox->ClearChildren();
	EntryButtons.Reset();
	if (Entries.Num() == 0)
	{
		const FText Empty = Tab == 0 ? LOCTEXT("NoActive", "No active quests. Look for ! above townsfolk.")
			: (Tab == 1 ? LOCTEXT("NoNearby", "No quests offered nearby.") : LOCTEXT("NoDone", "Nothing completed yet."));
		ListBox->AddChild(MakeText(Empty, DLRoyalSlate::BodyFont(13, false), DLRoyalSlate::Parchment(), true));
		return;
	}
	const double Now = FPlatformTime::Seconds();
	FString LastGroup;
	for (const FDLQuestJournalEntry& E : Entries)
	{
		if (E.Group.ToString() != LastGroup)
		{
			LastGroup = E.Group.ToString();
			UTextBlock* H = MakeText(FText::FromString(LastGroup.ToUpper()), DLRoyalSlate::TitleFont(12, 160), DLRoyalSlate::Gold());
			UVerticalBox* Wrap = Owner->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
			if (UVerticalBoxSlot* S = Wrap->AddChildToVerticalBox(H)) S->SetPadding(FMargin(4, 10, 0, 4));
			ListBox->AddChild(Wrap);
		}
		const FText Label = FText::Format(LOCTEXT("Row", "{0}   Lv {1}{2}"), E.Name, FText::AsNumber(E.Level), StateSuffix(E.State));
		UButton* B = MakeButton(Label, 14, true);
		if (UTextBlock* T = Cast<UTextBlock>(B->GetChildAt(0)))
		{
			FLinearColor C = Glow(E, Now);
			if (E.QuestId != Selected) C *= FLinearColor(0.85f, 0.85f, 0.85f, 1.f);
			T->SetColorAndOpacity(FSlateColor(C));
			if (E.QuestId == Selected) T->SetFont(DLRoyalSlate::BodyFont(15, true));
		}
		B->OnClicked.AddUniqueDynamic(this, &UDLQuestJournalFill::OnEntryClicked);
		EntryButtons.Add(B, E.QuestId);
		ListBox->AddChild(B);
	}
}

void UDLQuestJournalFill::BuildDetails()
{
	DetailBox->ClearChildren();
	AbandonButton = nullptr;
	const FDLQuestJournalEntry* E = Entries.FindByPredicate([this](const FDLQuestJournalEntry& X) { return X.QuestId == Selected; });
	if (!E) return;
	UWidgetTree* Tree = Owner->WidgetTree;
	auto Add = [this](UWidget* W, const FMargin& Pad) { DetailBox->AddChild(W); if (UPanelSlot* S = W->Slot) { if (UScrollBoxSlot* SS = Cast<UScrollBoxSlot>(S)) SS->SetPadding(Pad); } };

	Add(MakeText(E->Name, DLRoyalSlate::TitleFont(20, 60), Glow(*E, FPlatformTime::Seconds()), true), FMargin(0, 0, 0, 4));
	TArray<FString> Meta;
	if (!E->Group.IsEmpty()) Meta.Add(E->Group.ToString());
	Meta.Add(FText::Format(LOCTEXT("Level", "Level {0}"), FText::AsNumber(E->Level)).ToString());
	if (E->PartySize > 1) Meta.Add(FText::Format(LOCTEXT("Party", "Group of {0}+"), FText::AsNumber(E->PartySize)).ToString());
	if (!E->GiverName.IsEmpty()) Meta.Add(FText::Format(LOCTEXT("Giver", "From {0}"), E->GiverName).ToString());
	if (!E->Region.IsNone())
	{
		Meta.Add(UDLQuestUILibrary::GetDisplayName(Owner.Get(), E->Region).ToString());
	}
	Add(MakeText(FText::FromString(FString::Join(Meta, TEXT("  ·  "))), DLRoyalSlate::BodyFont(12, false), DLRoyalSlate::Dim() * FLinearColor(1.7f, 1.7f, 1.7f, 1.f), true), FMargin(0, 0, 0, 12));
	if (!E->Summary.IsEmpty())
	{
		Add(MakeText(E->Summary, DLRoyalSlate::BodyFont(14, false), DLRoyalSlate::Parchment(), true), FMargin(0, 0, 0, 14));
	}

	if (E->Objectives.Num() > 0)
	{
		Add(MakeText(LOCTEXT("Objectives", "OBJECTIVES"), DLRoyalSlate::TitleFont(12, 160), DLRoyalSlate::Gold()), FMargin(0, 0, 0, 6));
		for (const FDLQuestObjectiveView& O : E->Objectives)
		{
			const FString Mark = O.bDone ? TEXT("✓  ") : (O.bActive ? TEXT("▸  ") : TEXT("·  "));
			const FLinearColor C = O.bDone ? DLRoyalSlate::Dim() * FLinearColor(1.5f, 1.5f, 1.5f, 1.f) : (O.bActive ? DLRoyalSlate::Parchment() : DLRoyalSlate::Dim() * FLinearColor(2.f, 2.f, 2.f, 1.f));
			Add(MakeText(FText::FromString(Mark + ObjectiveLine(O).ToString()), DLRoyalSlate::BodyFont(14, O.bActive), C, true), FMargin(6, 0, 0, 4));
		}
		if (E->State == EDLQuestState::ReadyToTurnIn && !E->GiverName.IsEmpty())
		{
			Add(MakeText(FText::Format(LOCTEXT("TurnIn", "▸  Return to {0}"), E->GiverName), DLRoyalSlate::BodyFont(14, true), DLRoyalSlate::GoldBright(), true), FMargin(6, 0, 0, 4));
		}
	}

	// Rewards
	Add(MakeText(LOCTEXT("Rewards", "REWARDS"), DLRoyalSlate::TitleFont(12, 160), DLRoyalSlate::Gold()), FMargin(0, 12, 0, 6));
	TArray<FString> Rew;
	FNumberFormattingOptions TwoDigits;
	TwoDigits.SetMaximumFractionalDigits(2);
	if (E->RewardXP > 0)
	{
		Rew.Add(E->RewardLevels > 0.f
			? FText::Format(LOCTEXT("XPLv", "{0} XP  (+{1} lvl)"), FText::AsNumber(E->RewardXP), FText::AsNumber(E->RewardLevels, &TwoDigits)).ToString()
			: FText::Format(LOCTEXT("XP", "{0} XP"), FText::AsNumber(E->RewardXP)).ToString());
	}
	if (E->GoldMax > 0)
	{
		Rew.Add(E->GoldMin == E->GoldMax ? FText::Format(LOCTEXT("Gold1", "{0} gold"), FText::AsNumber(E->GoldMax)).ToString()
			: FText::Format(LOCTEXT("Gold2", "{0} - {1} gold"), FText::AsNumber(E->GoldMin), FText::AsNumber(E->GoldMax)).ToString());
	}
	if (!E->LootTable.IsNone()) Rew.Add(LOCTEXT("Loot", "random loot").ToString());
	if (E->bRepeatable) Rew.Add(LOCTEXT("Daily", "repeatable daily").ToString());
	Add(MakeText(Rew.Num() ? FText::FromString(FString::Join(Rew, TEXT("  ·  "))) : LOCTEXT("NoRew", "-"), DLRoyalSlate::BodyFont(14, false), DLRoyalSlate::Parchment(), true), FMargin(0, 0, 0, 16));

	// Buttons (active quests only)
	const bool bActive = E->State == EDLQuestState::Active || E->State == EDLQuestState::ReadyToTurnIn;
	if (Tab == 0 && bActive)
	{
		UHorizontalBox* Btns = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UButton* Track = MakeButton(E->bTracked ? LOCTEXT("Untrack", "Stop tracking") : LOCTEXT("Track", "Track"), 13, false);
		Track->OnClicked.AddUniqueDynamic(this, &UDLQuestJournalFill::OnTrack);
		if (UHorizontalBoxSlot* S = Btns->AddChildToHorizontalBox(Track)) S->SetPadding(FMargin(0, 0, 8, 0));
		UButton* Share = MakeButton(LOCTEXT("Share", "Share with party"), 13, false);
		Share->OnClicked.AddUniqueDynamic(this, &UDLQuestJournalFill::OnShare);
		if (UHorizontalBoxSlot* S = Btns->AddChildToHorizontalBox(Share)) S->SetPadding(FMargin(0, 0, 8, 0));
		if (E->bCanAbandon)
		{
			AbandonButton = MakeButton(bConfirmAbandon ? LOCTEXT("AbandonSure", "Click again to abandon") : LOCTEXT("Abandon", "Abandon"), 13, false);
			if (UTextBlock* T = Cast<UTextBlock>(AbandonButton->GetChildAt(0)))
			{
				T->SetColorAndOpacity(FSlateColor(FLinearColor(0.85f, 0.30f, 0.25f)));
			}
			AbandonButton->OnClicked.AddUniqueDynamic(this, &UDLQuestJournalFill::OnAbandon);
			Btns->AddChildToHorizontalBox(AbandonButton);
		}
		Add(Btns, FMargin(0, 4, 0, 0));
	}
}

void UDLQuestJournalFill::OnEntryClicked()
{
	for (const TPair<TObjectPtr<UButton>, FName>& P : EntryButtons)
	{
		if (P.Key && P.Key->IsHovered())
		{
			if (Selected != P.Value) bConfirmAbandon = false;
			Selected = P.Value;
			break;
		}
	}
	BuildList();
	BuildDetails();
}

void UDLQuestJournalFill::OnTabActive() { if (Owner.IsValid()) Owner->SetTab(0); }
void UDLQuestJournalFill::OnTabNearby() { if (Owner.IsValid()) Owner->SetTab(1); }
void UDLQuestJournalFill::OnTabDone() { if (Owner.IsValid()) Owner->SetTab(2); }

void UDLQuestJournalFill::OnTrack()
{
	const FDLQuestJournalEntry* E = Entries.FindByPredicate([this](const FDLQuestJournalEntry& X) { return X.QuestId == Selected; });
	if (E && Owner.IsValid()) Owner->Track(Selected, !E->bTracked);   // the log refreshes when the server answers
}

void UDLQuestJournalFill::OnShare()
{
	if (Owner.IsValid() && !Selected.IsNone()) Owner->Share(Selected);
}

void UDLQuestJournalFill::OnAbandon()
{
	if (!bConfirmAbandon)
	{
		bConfirmAbandon = true;
		BuildDetails();
		return;
	}
	bConfirmAbandon = false;
	if (Owner.IsValid() && !Selected.IsNone()) Owner->Abandon(Selected);
}

void UDLQuestJournalFill::OnClose()
{
	UDLQuestJournalWidgetBase* W = Owner.Get();
	APlayerController* PC = W ? W->GetOwningPlayer() : nullptr;
	if (UDLDialogueComponent* D = PC ? PC->FindComponentByClass<UDLDialogueComponent>() : nullptr)
	{
		D->ToggleQuestJournal();   // same path as J (Royal window stack, cursor)
	}
	else if (W)
	{
		W->SetVisibility(ESlateVisibility::Collapsed);
	}
}

// ================================================================================================ tracker

void UDLQuestTrackerFill::Init(UDLQuestTrackerWidget* InOwner, UVerticalBox* InRows)
{
	Owner = InOwner;
	Rows = InRows;
	if (InRows) InRows->ClearChildren();
}

UDLQuestTrackerFill::FRow& UDLQuestTrackerFill::EnsureRow(int32 Index)
{
	while (RowWidgets.Num() <= Index)
	{
		UDLQuestTrackerWidget* W = Owner.Get();
		UWidgetTree* Tree = W->WidgetTree;
		FRow R;
		UVerticalBox* Box = Tree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
		UTextBlock* Name = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Name->SetFont(DLRoyalSlate::BodyFont(15, true));
		Name->SetShadowOffset(FVector2D(1, 1));
		Name->SetShadowColorAndOpacity(FLinearColor(0, 0, 0, 0.8f));
		if (UVerticalBoxSlot* S = Box->AddChildToVerticalBox(Name)) S->SetPadding(FMargin(0, 6, 0, 1));

		UHorizontalBox* Line = Tree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
		UTextBlock* Obj = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Obj->SetFont(DLRoyalSlate::BodyFont(13, false));
		Obj->SetColorAndOpacity(FSlateColor(DLRoyalSlate::Parchment()));
		Obj->SetAutoWrapText(true);
		Obj->SetShadowOffset(FVector2D(1, 1));
		Obj->SetShadowColorAndOpacity(FLinearColor(0, 0, 0, 0.8f));
		if (UHorizontalBoxSlot* S = Line->AddChildToHorizontalBox(Obj)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetPadding(FMargin(10, 0, 8, 0)); }
		UImage* Arrow = Tree->ConstructWidget<UImage>(UImage::StaticClass());
		Arrow->SetDesiredSizeOverride(FVector2D(13, 13));
		Arrow->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		if (UDLMapDataSubsystem* MD = UDLMapDataSubsystem::Get(W)) Arrow->SetBrushFromTexture(MD->GetArrowTexture(), false);
		Arrow->SetColorAndOpacity(DLRoyalSlate::GoldBright());
		if (UHorizontalBoxSlot* S = Line->AddChildToHorizontalBox(Arrow)) { S->SetVerticalAlignment(VAlign_Center); S->SetPadding(FMargin(0, 0, 4, 0)); }
		UTextBlock* Dist = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Dist->SetFont(DLRoyalSlate::BodyFont(12, true));
		Dist->SetColorAndOpacity(FSlateColor(DLRoyalSlate::Gold()));
		Dist->SetShadowOffset(FVector2D(1, 1));
		if (UHorizontalBoxSlot* S = Line->AddChildToHorizontalBox(Dist)) S->SetVerticalAlignment(VAlign_Center);
		Box->AddChildToVerticalBox(Line);

		Rows->AddChildToVerticalBox(Box);
		Keep.Append({ Box, Name, Line, Obj, Arrow, Dist });
		R.Box = Box; R.Name = Name; R.Objective = Obj; R.Distance = Dist; R.Arrow = Arrow;
		RowWidgets.Add(R);
	}
	return RowWidgets[Index];
}

void UDLQuestTrackerFill::Refresh(const TArray<FDLQuestTrackerEntry>& InEntries)
{
	if (!Owner.IsValid() || !Rows.IsValid() || !Owner->WidgetTree) return;
	Shown = InEntries;
	if (!EmptyText)
	{
		EmptyText = Owner->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		EmptyText->SetFont(DLRoyalSlate::BodyFont(12, false));
		EmptyText->SetColorAndOpacity(FSlateColor(DLRoyalSlate::Dim() * FLinearColor(2.f, 2.f, 2.f, 0.9f)));
		EmptyText->SetText(LOCTEXT("TrackerEmpty", "No tracked quests  (J: quest journal)"));
		Rows->AddChildToVerticalBox(EmptyText);
	}
	EmptyText->SetVisibility(Shown.Num() == 0 ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	for (int32 i = 0; i < Shown.Num(); ++i)
	{
		FRow& R = EnsureRow(i);
		const FDLQuestTrackerEntry& E = Shown[i];
		if (R.Box.IsValid()) R.Box->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (R.Name.IsValid()) R.Name->SetText(E.Quest.Name);
		if (R.Objective.IsValid()) R.Objective->SetText(ObjectiveLine(E.Objective));
		if (R.Distance.IsValid())
		{
			FNumberFormattingOptions OneDigit;
			OneDigit.SetMaximumFractionalDigits(1);
			R.Distance->SetText(E.bHasDistance
				? (E.Distance_m >= 1000.f ? FText::Format(LOCTEXT("Km", "{0} km"), FText::AsNumber(E.Distance_m / 1000.f, &OneDigit))
					: FText::Format(LOCTEXT("M", "{0} m"), FText::AsNumber(FMath::RoundToInt(E.Distance_m))))
				: FText::GetEmpty());
		}
		if (R.Arrow.IsValid())
		{
			R.Arrow->SetVisibility(E.bHasDistance ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
			R.Arrow->SetRenderTransformAngle(E.ArrowAngle);
		}
	}
	for (int32 i = Shown.Num(); i < RowWidgets.Num(); ++i)
	{
		if (RowWidgets[i].Box.IsValid()) RowWidgets[i].Box->SetVisibility(ESlateVisibility::Collapsed);
	}
	TickGlow(FPlatformTime::Seconds());
}

void UDLQuestTrackerFill::TickGlow(double Time)
{
	for (int32 i = 0; i < Shown.Num() && i < RowWidgets.Num(); ++i)
	{
		if (RowWidgets[i].Name.IsValid()) RowWidgets[i].Name->SetColorAndOpacity(FSlateColor(Glow(Shown[i].Quest, Time)));
	}
}

#undef LOCTEXT_NAMESPACE
