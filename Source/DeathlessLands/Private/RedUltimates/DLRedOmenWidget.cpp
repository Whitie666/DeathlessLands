#include "RedUltimates/DLRedOmenWidget.h"
#include "RedUltimates/DLRedUltimateComponent.h"
#include "RedUltimates/DLRedUltimateLibrary.h"
#include "UI/DLRoyalSlateStyle.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "TimerManager.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"

#define LOCTEXT_NAMESPACE "DLRedOmen"

namespace DLRedOmenUI
{
	TSharedRef<SWidget> Line(const FText& Text, const FSlateFontInfo& Font, const FLinearColor& Color, bool bWrap = true)
	{
		return SNew(STextBlock).Text(Text).Font(Font).ColorAndOpacity(Color).AutoWrapText(bWrap);
	}

	TSharedRef<SWidget> Divider()
	{
		return SNew(SBox).Padding(FMargin(0.f, 6.f))
			[SNew(SBox).HeightOverride(1.f)[SNew(SImage).Image(DLRoyalSlate::White()).ColorAndOpacity(DLRoyalSlate::PurpleDim())]];
	}
}

void UDLRedOmenWidget::Bind(UDLRedUltimateComponent* Component)
{
	if (Bound.Get() == Component) { Refresh(); return; }
	if (UDLRedUltimateComponent* Old = Bound.Get()) { Old->OnWindowsChanged.RemoveDynamic(this, &UDLRedOmenWidget::HandleChanged); }
	Bound = Component;
	if (Component) { Component->OnWindowsChanged.AddUniqueDynamic(this, &UDLRedOmenWidget::HandleChanged); }
	if (UWorld* W = GetWorld())
	{
		// Window timers count down: 2 Hz while open.
		W->GetTimerManager().SetTimer(TickTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { if (IsInViewport()) { Refresh(); } }), 0.5f, true);
	}
	Refresh();
}

void UDLRedOmenWidget::HandleChanged()
{
	Refresh();
}

void UDLRedOmenWidget::Refresh()
{
	if (Body.IsValid()) { Body->SetContent(BuildContent()); }
}

void UDLRedOmenWidget::Close()
{
	RemoveFromParent();
}

void UDLRedOmenWidget::NativeDestruct()
{
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(TickTimer); }
	if (UDLRedUltimateComponent* Old = Bound.Get()) { Old->OnWindowsChanged.RemoveDynamic(this, &UDLRedOmenWidget::HandleChanged); }
	Bound.Reset();
	Super::NativeDestruct();
}

void UDLRedOmenWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Body.Reset();
}

TSharedRef<SWidget> UDLRedOmenWidget::RebuildWidget()
{
	TWeakObjectPtr<UDLRedOmenWidget> WeakThis(this);
	TSharedRef<SWidget> Panel = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[DLRedOmenUI::Line(LOCTEXT("Title", "RED OMEN"), DLRoyalSlate::TitleFont(22, 200), UDLRedUltimateLibrary::GetRedUltimateColor(), false)]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SButton).ButtonStyle(&DLRoyalSlate::SmallButton())
				.OnClicked_Lambda([WeakThis]() { if (WeakThis.IsValid()) { WeakThis->Close(); } return FReply::Handled(); })
				[DLRedOmenUI::Line(LOCTEXT("Close", "Close"), DLRoyalSlate::BodyFont(12), DLRoyalSlate::Gold(), false)]
			]
		]
		+ SVerticalBox::Slot().FillHeight(1.f).Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()[SAssignNew(Body, SBox)[BuildContent()]]
		];

	return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(560.f).MaxDesiredHeight(720.f)
			[DLRoyalSlate::Frame(Panel, FMargin(26.f, 20.f))]
		];
}

TSharedRef<SWidget> UDLRedOmenWidget::BuildContent() const
{
	using namespace DLRedOmenUI;
	const UDLRedUltimateComponent* C = Bound.Get();
	const FDLRedUltimateView V = UDLRedUltimateLibrary::GetRedUltimateView(C ? C->GetOwner() : nullptr);
	const FLinearColor Red = UDLRedUltimateLibrary::GetRedUltimateColor();
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	auto Add = [&Box](const TSharedRef<SWidget>& W, float Top = 2.f) { Box->AddSlot().AutoHeight().Padding(0.f, Top, 0.f, 0.f)[W]; };

	if (!V.bHasUltimate)
	{
		Add(Line(LOCTEXT("None", "No red ultimate yet. Sister Veil gives the first Red Omen at level 24."), DLRoyalSlate::BodyFont(13, false), DLRoyalSlate::Parchment()));
	}
	else
	{
		Add(Line(V.DisplayName, DLRoyalSlate::TitleFont(18), DLRoyalSlate::GoldBright()));
		if (!V.BossName.IsEmpty()) { Add(Line(FText::Format(LOCTEXT("TakenFrom", "Taken from {0}"), V.BossName), DLRoyalSlate::BodyFont(11, false), DLRoyalSlate::Dim())); }
		if (!V.Description.IsEmpty()) { Add(Line(V.Description, DLRoyalSlate::BodyFont(12, false), DLRoyalSlate::Parchment()), 6.f); }
		if (!V.SignatureText.IsEmpty()) { Add(Line(FText::Format(LOCTEXT("Sig", "Signature: {0}"), V.SignatureText), DLRoyalSlate::BodyFont(12), Red), 6.f); }
		Add(Line(FText::Format(LOCTEXT("Meter", "Meter {0}%   Upgrades {1} / 5"), FText::AsNumber(FMath::RoundToInt(V.Meter * 100.f)), FText::AsNumber(V.Upgrades.Num())),
			DLRoyalSlate::BodyFont(12), DLRoyalSlate::Gold()), 6.f);
	}

	Add(Divider(), 8.f);
	Add(Line(LOCTEXT("Tiers", "OMENS"), DLRoyalSlate::TitleFont(14, 120), DLRoyalSlate::Gold()));
	for (const FDLRedOmenTier& T : V.Tiers)
	{
		FText State;
		FLinearColor Col = DLRoyalSlate::Dim();
		if (!T.Chosen.IsNone()) { State = T.ChosenName; Col = DLRoyalSlate::GoldBright(); }
		else if (T.bQuestActive) { State = LOCTEXT("Hunting", "hunting"); Col = Red; }
		else if (T.bQuestDone) { State = LOCTEXT("Done", "done, choose in the draft"); Col = DLRoyalSlate::Parchment(); }
		else if (!T.QuestId.IsNone()) { State = LOCTEXT("Offered", "offered by Sister Veil"); Col = DLRoyalSlate::Parchment(); }
		else { State = LOCTEXT("Locked", "not yet"); }
		const FText Who = T.BossName.IsEmpty() ? FText::FromName(T.ThemeKey) : T.BossName;
		const FText Theme = T.ThemeText.IsEmpty() ? FText::GetEmpty() : FText::Format(LOCTEXT("ThemeFmt", " ({0})"), T.ThemeText);
		Add(Line(FText::Format(LOCTEXT("TierFmt", "Lv {0}  {1}{2}: {3}"), FText::AsNumber(T.Level),
			T.ThemeKey.IsNone() ? LOCTEXT("Unknown", "?") : Who, Theme, State), DLRoyalSlate::BodyFont(12, false), Col), 3.f);
		if (!T.ChosenText.IsEmpty()) { Add(Line(T.ChosenText, DLRoyalSlate::BodyFont(11, false), DLRoyalSlate::Dim()), 0.f); }
	}

	if (V.Windows.Num() > 0)
	{
		Add(Divider(), 8.f);
		Add(Line(LOCTEXT("Running", "RUNNING"), DLRoyalSlate::TitleFont(14, 120), DLRoyalSlate::Gold()));
		const UWorld* W = C ? C->GetWorld() : nullptr;
		const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
		const float SNow = GS ? float(GS->GetServerWorldTimeSeconds()) : (W ? W->GetTimeSeconds() : 0.f);
		for (const FDLRedUltWindow& Win : V.Windows)
		{
			const float Left = FMath::Max(0.f, Win.EndServerTime - SNow);
			const FText Name = UDLRedUltimateLibrary::GetRowDisplayName(C, Win.Source);
			Add(Line(FText::Format(LOCTEXT("WinFmt", "{0}  {1}s"), Name, FText::AsNumber(FMath::CeilToInt(Left))), DLRoyalSlate::BodyFont(12), Red), 3.f);
		}
	}
	return Box;
}

#undef LOCTEXT_NAMESPACE
