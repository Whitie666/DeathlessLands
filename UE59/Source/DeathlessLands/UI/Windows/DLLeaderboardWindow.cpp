#include "UI/Windows/DLLeaderboardWindow.h"

#include "Game/DLLeaderboard.h"
#include "UI/Style/DLRoyalStyle.h"
#include "UI/Windows/DLWindowInk.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "Rendering/DrawElements.h"
#include "TimerManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

#define LOCTEXT_NAMESPACE "DLLeaderboard"

namespace DLLeaderboardUI
{
	static constexpr int32 PageSize = 8;
	static constexpr float RowHeight = 51.f;

	static int32 FinalPage(int32 Count)
	{
		return FMath::Max(Count - 1, 0) / PageSize;
	}

	static FText Field(const FString& Value)
	{
		// Plain text only. Player-supplied names cannot add another line to a row.
		FString Line = Value.TrimStartAndEnd();
		Line.ReplaceInline(TEXT("\r"), TEXT(" "));
		Line.ReplaceInline(TEXT("\n"), TEXT(" "));
		Line.ReplaceInline(TEXT("\t"), TEXT(" "));
		return Line.IsEmpty() ? LOCTEXT("Unknown", "\u2014") : FText::FromString(Line);
	}

	static FLinearColor Medal(int32 Rank)
	{
		if (Rank == 1) return DLRoyal::GoldBright();
		if (Rank == 2) return FLinearColor(0.73f, 0.79f, 0.94f);
		if (Rank == 3) return FLinearColor(0.91f, 0.43f, 0.21f);
		return DLWindowInk::Ash();
	}

	// A small open crown and a pointed shield around the podium rank.
	class SRankCrest final : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SRankCrest) {}
			SLATE_ARGUMENT(int32, Rank)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			Tint = Medal(Args._Rank);
			SetCanTick(false);
			SetVisibility(EVisibility::HitTestInvisible);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(44.f, 44.f); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&,
			FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool) const override
		{
			auto Line = [&](TArray<FVector2f> Points, float Alpha, float Width)
			{
				FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), MoveTemp(Points), ESlateDrawEffect::None,
					Tint.CopyWithNewOpacity(Alpha * Style.GetColorAndOpacityTint().A), true, Width);
			};
			Line({{9, 4}, {17, 8}, {22, 1}, {27, 8}, {35, 4}, {32, 11}, {12, 11}, {9, 4}}, 0.95f, 1.5f);
			Line({{6, 12}, {9, 29}, {13, 35}, {22, 41}, {31, 35}, {35, 29}, {38, 12}}, 0.75f, 1.4f);
			Line({{2, 15}, {4, 27}, {10, 36}}, 0.56f, 1.f);
			Line({{42, 15}, {40, 27}, {34, 36}}, 0.56f, 1.f);
			return Layer;
		}

	private:
		FLinearColor Tint;
	};

	static TSharedRef<SWidget> RankNumber(int32 Rank)
	{
		TSharedRef<SOverlay> Stamp = SNew(SOverlay);
		if (Rank <= 3)
		{
			Stamp->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)[SNew(SRankCrest).Rank(Rank)];
		}
		Stamp->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0.f, Rank <= 3 ? 3.f : 0.f, 0.f, 0.f)
		[
			SNew(STextBlock).Text(FText::AsNumber(Rank)).Font(DLRoyal::BodyFont(14, true)).ColorAndOpacity(Medal(Rank))
		];
		return Stamp;
	}

	// Header and data share the same column weights. Ellipses keep long labels
	// inside their own cells, with the full public field available on hover.
	static TSharedRef<SWidget> Line(int32 Rank, const FDLLeaderboardRow* Entry)
	{
		const bool Header = Entry == nullptr;
		const bool First = Rank == 1;
		const FLinearColor Ink = DLRoyal::Parchment();
		const FLinearColor Ash = DLWindowInk::Ash();
		const FLinearColor Gold = DLWindowInk::Brass();
		TSharedRef<SHorizontalBox> Columns = SNew(SHorizontalBox);
		auto Cell = [&](float Weight, const FText& Text, FLinearColor Tint, bool Bold = false,
			ETextJustify::Type Align = ETextJustify::Left)
		{
			Columns->AddSlot().FillWidth(Weight).VAlign(VAlign_Center).Padding(9.f, 0.f)
			[
				SNew(STextBlock).Text(Text).ToolTipText(Text)
				.Font(Header ? DLRoyal::TitleFont(13, 70) : DLRoyal::BodyFont(15, Bold))
				.ColorAndOpacity(Header ? Gold : Tint).Justification(Align)
				.Clipping(EWidgetClipping::ClipToBounds).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
			];
		};
		if (Header)
		{
			Cell(9, LOCTEXT("Rank", "RANK"), Gold, false, ETextJustify::Center);
		}
		else
		{
			Columns->AddSlot().FillWidth(9.f).VAlign(VAlign_Center).Padding(9.f, 0.f)[RankNumber(Rank)];
		}
		Cell(22, Header ? LOCTEXT("Hero", "CHARACTER") : Field(Entry->Character), First ? DLRoyal::GoldBright() : Ink, true);
		Cell(19, Header ? LOCTEXT("Account", "ACCOUNT") : Field(Entry->Account), Ash);
		Cell(8, Header ? LOCTEXT("Level", "LVL") : FText::AsNumber(Entry->Level), Gold, true, ETextJustify::Center);
		Cell(16, Header ? LOCTEXT("XP", "XP") : FText::AsNumber(Entry->XP), Ink, false, ETextJustify::Right);
		Cell(20, Header ? LOCTEXT("Weapon", "WEAPON") : Field(Entry->Weapon), Ink);
		const bool Fallen = Entry && Entry->bFallen;
		Cell(11, Header ? LOCTEXT("Status", "STATUS") : (Fallen ? LOCTEXT("Fallen", "Fallen") : LOCTEXT("Living", "Living")),
			Fallen ? FLinearColor(0.93f, 0.34f, 0.31f) : FLinearColor(0.38f, 0.84f, 0.63f), true, ETextJustify::Center);

		const FLinearColor Plate = Header ? FLinearColor(0.055f, 0.024f, 0.096f) :
			First ? FLinearColor(0.095f, 0.049f, 0.028f, 0.89f) :
			Rank % 2 ? FLinearColor(0.035f, 0.018f, 0.064f, 0.82f) : FLinearColor(0.015f, 0.009f, 0.029f, 0.72f);
		return SNew(SBox).HeightOverride(Header ? 38.f : RowHeight)
		[
			SNew(SBorder).BorderImage(DLRoyal::White()).BorderBackgroundColor(Plate).Padding(4.f, 0.f)
			[Columns]
		];
	}
}

FText UDLLeaderboardWindow::GetTitle() const
{
	return LOCTEXT("Title", "SERVER LEADERBOARD");
}

FText UDLLeaderboardWindow::GetSubTitle() const
{
	return LOCTEXT("Sort", "Ranked by level, then XP");
}

TSharedRef<SWidget> UDLLeaderboardWindow::BuildContent()
{
	TWeakObjectPtr<UDLLeaderboardWindow> WeakThis(this);
	auto Button = [WeakThis](TSharedPtr<SButton>& Target, const FText& Label, int32 Direction)
	{
		return SAssignNew(Target, SButton)
			.ButtonStyle(&DLWindowInk::Tab()).ContentPadding(FMargin(18.f, 7.f))
			.OnClicked_Lambda([WeakThis, Direction]()
			{
				if (WeakThis.IsValid()) WeakThis->TurnPage(Direction);
				return FReply::Handled();
			})
			[SNew(STextBlock).Text(Label).Font(DLRoyal::BodyFont(14, true)).ColorAndOpacity(DLRoyal::Parchment())];
	};
	TSharedRef<SWidget> Board = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(DLWindowInk::Panel()).Padding(3.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[DLLeaderboardUI::Line(0, nullptr)]
				+ SVerticalBox::Slot().AutoHeight()[SAssignNew(Standings, SVerticalBox)]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(2.f, 12.f, 2.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[SAssignNew(Range, STextBlock).Font(DLRoyal::BodyFont(14)).ColorAndOpacity(DLWindowInk::Ash())]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SAssignNew(Pager, SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[Button(Previous, LOCTEXT("Previous", "Previous"), -1)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(8.f, 0.f, 0.f, 0.f)[Button(Next, LOCTEXT("Next", "Next"), 1)]
			]
		];
	ShownPage = INDEX_NONE;
	Refresh();
	return Board;
}

void UDLLeaderboardWindow::NativeOnActivated()
{
	Super::NativeOnActivated();
	Page = 0;
	Refresh();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RefreshTimer, this, &UDLLeaderboardWindow::Refresh, 0.35f, true);
	}
}

void UDLLeaderboardWindow::NativeOnDeactivated()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(RefreshTimer);
	Super::NativeOnDeactivated();
}

void UDLLeaderboardWindow::Refresh()
{
	if (!Standings.IsValid()) return;
	ADLLeaderboardState* State = GetWorld() ? GetWorld()->GetGameState<ADLLeaderboardState>() : nullptr;
	const int32 Current = State ? State->GetRevision() : INDEX_NONE;
	if (ShownPage == Page && LastState.Get() == State && Revision == Current) return;
	LastState = State;
	Revision = Current;

	const int32 Count = State ? State->GetRankings().Num() : 0;
	LastPage = DLLeaderboardUI::FinalPage(Count);
	Page = FMath::Clamp(Page, 0, LastPage);
	ShownPage = Page;
	Pager->SetVisibility(LastPage > 0 ? EVisibility::Visible : EVisibility::Collapsed);
	Previous->SetEnabled(Page > 0);
	Next->SetEnabled(Page < LastPage);
	Standings->ClearChildren();
	if (Count == 0)
	{
		Range->SetText(FText::GetEmpty());
		Standings->AddSlot().AutoHeight()
		[
			SNew(SBox).HeightOverride(104.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Font(DLRoyal::BodyFont(16)).ColorAndOpacity(DLWindowInk::Ash())
				.Text(State ? LOCTEXT("Empty", "No characters have been ranked yet.") : LOCTEXT("Loading", "Waiting for server rankings\u2026"))
			]
		];
		return;
	}

	const TArray<FDLLeaderboardRow>& Rows = State->GetRankings();
	const int32 Start = Page * DLLeaderboardUI::PageSize;
	const int32 End = FMath::Min(Start + DLLeaderboardUI::PageSize, Count);
	for (int32 Index = Start; Index < End; ++Index)
	{
		Standings->AddSlot().AutoHeight()[DLLeaderboardUI::Line(Index + 1, &Rows[Index])];
	}
	// Keep the navigation buttons stationary on a short final page.
	if (LastPage > 0 && End - Start < DLLeaderboardUI::PageSize)
	{
		const float Space = (DLLeaderboardUI::PageSize - End + Start) * DLLeaderboardUI::RowHeight;
		Standings->AddSlot().AutoHeight()[SNew(SBox).HeightOverride(Space)];
	}
	Range->SetText(LastPage > 0
		? FText::Format(LOCTEXT("Ranks", "Ranks {0}\u2013{1} of {2}"), Start + 1, End, Count)
		: FText::Format(LOCTEXT("Count", "{0} {0}|plural(one=character,other=characters)"), Count));
}

void UDLLeaderboardWindow::TurnPage(int32 Direction)
{
	Page = FMath::Clamp(Page + Direction, 0, LastPage);
	Refresh();
}

FReply UDLLeaderboardWindow::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	if (Key == EKeys::PageUp || Key == EKeys::PageDown)
	{
		TurnPage(Key == EKeys::PageUp ? -1 : 1);
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(Geometry, Event);
}

FReply UDLLeaderboardWindow::NativeOnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!FMath::IsNearlyZero(Event.GetWheelDelta())) TurnPage(Event.GetWheelDelta() > 0 ? -1 : 1);
	return FReply::Handled();
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDLLeaderboardWindowTest, "DeathlessLands.UI.Leaderboard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDLLeaderboardWindowTest::RunTest(const FString& Parameters)
{
	using namespace DLLeaderboardUI;
	TestEqual(TEXT("No negative page on empty server"), FinalPage(0), 0);
	TestEqual(TEXT("A full page has no extra page"), FinalPage(PageSize), 0);
	TestEqual(TEXT("One additional row opens a new page"), FinalPage(PageSize + 1), 1);
	TestEqual(TEXT("Final page starts at rank 97"), FinalPage(100) * PageSize + 1, 97);
	TestEqual(TEXT("Player names occupy one line"), Field(TEXT("  Ember\nAsh  ")).ToString(), FString(TEXT("Ember Ash")));
	return true;
}
#endif

#undef LOCTEXT_NAMESPACE
