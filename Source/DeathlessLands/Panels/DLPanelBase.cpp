// DeathlessLands - ui_panels pack. See header.
#include "Panels/DLPanelBase.h"
#include "Panels/DLPanelsSubsystem.h"
#include "UI/DLRoyalSlateStyle.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "Widgets/Input/SEditableTextBox.h"

#define LOCTEXT_NAMESPACE "DLPanels"

// ================================================================================================ action

void UDLPanelAction::Fire()
{
	if (Fn)
	{
		const TFunction<void()> Copy = Fn;   // the handler may clear the owner's action list
		Copy();
	}
}

// ================================================================================================ text input

TSharedRef<SWidget> UDLRoyalTextInput::RebuildWidget()
{
	Box = SNew(SEditableTextBox)
		.Style(&DLRoyalSlate::TextBox())
		.Font(DLRoyalSlate::BodyFont(FontSize, false))
		.HintText(Hint)
		.Text(FText::FromString(Pending))
		.SelectAllTextWhenFocused(false)
		.RevertTextOnEscape(false)
		.ClearKeyboardFocusOnCommit(true)
		.OnTextCommitted(FOnTextCommitted::CreateUObject(this, &UDLRoyalTextInput::HandleCommitted));
	return Box.ToSharedRef();
}

void UDLRoyalTextInput::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	if (Box.IsValid()) Pending = Box->GetText().ToString();
	Box.Reset();
}

void UDLRoyalTextInput::SetText(const FString& InText)
{
	Pending = InText;
	if (Box.IsValid()) Box->SetText(FText::FromString(InText));
}

FString UDLRoyalTextInput::GetText() const
{
	return Box.IsValid() ? Box->GetText().ToString() : Pending;
}

void UDLRoyalTextInput::BeginTyping(APlayerController* PC)
{
	TakeWidget();
	if (!Box.IsValid()) return;
	if (PC)
	{
		FInputModeUIOnly Mode;
		Mode.SetWidgetToFocus(Box);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
	if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetKeyboardFocus(Box, EFocusCause::SetDirectly);
}

void UDLRoyalTextInput::HandleCommitted(const FText& InText, ETextCommit::Type Type)
{
	if (Type == ETextCommit::Default) return;   // programmatic
	const bool bEnter = Type == ETextCommit::OnEnter;
	if (OnCommit) OnCommit(InText.ToString(), bEnter);
}

// ================================================================================================ window

void UDLPanelWindow::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildFrame();
	BuildTabs();
	SetTab(ActiveTab);
}

void UDLPanelWindow::NativeDestruct()
{
	if (UWorld* W = GetWorld()) W->GetTimerManager().ClearTimer(TickTimer);
	Super::NativeDestruct();
}

void UDLPanelWindow::BuildFrame()
{
	if (WidgetTree->RootWidget) return;
	const FVector2D Size = GetPanelSize();

	// Centered rounded plum panel (DLRoyalSlate::Panel) with a title row, tabs, a scrolling list and a footer.
	UBorder* Outer = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DLPanel_Outer"));
	Outer->SetBrushColor(FLinearColor(0, 0, 0, 0));
	Outer->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	USizeBox* SizeBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("DLPanel_Size"));
	SizeBox->SetWidthOverride(Size.X);
	SizeBox->SetHeightOverride(Size.Y);
	Outer->SetContent(SizeBox);
	if (UBorderSlot* S = Cast<UBorderSlot>(SizeBox->Slot)) { S->SetHorizontalAlignment(HAlign_Center); S->SetVerticalAlignment(VAlign_Center); }

	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("DLPanel_Panel"));
	Panel->SetBrush(*DLRoyalSlate::Panel());
	Panel->SetPadding(FMargin(28.f, 20.f));
	SizeBox->SetContent(Panel);

	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DLPanel_V"));
	Panel->SetContent(V);

	UHorizontalBox* Head = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	TitleText = Text(GetWindowTitle(), 18, DLRoyalSlate::Gold());
	TitleText->SetFont(DLRoyalSlate::TitleFont(18, 200));
	if (UHorizontalBoxSlot* S = Head->AddChildToHorizontalBox(TitleText)) { S->SetSize(FSlateChildSize(ESlateSizeRule::Fill)); S->SetVerticalAlignment(VAlign_Center); }
	CloseButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	CloseButton->SetStyle(DLRoyalSlate::SmallButton());
	UTextBlock* X = Text(FText::FromString(TEXT("x")), 13, DLRoyalSlate::Gold(), true);
	X->SetJustification(ETextJustify::Center);
	CloseButton->AddChild(X);
	CloseButton->OnClicked.AddUniqueDynamic(this, &UDLPanelWindow::OnCloseClicked);
	Head->AddChildToHorizontalBox(CloseButton);
	if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(Head)) S->SetPadding(FMargin(0, 0, 0, 8));

	Tabs = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DLPanel_Tabs"));
	if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(Tabs)) S->SetPadding(FMargin(0, 0, 0, 10));

	Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("DLPanel_Scroll"));
	if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(Scroll)) S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	List = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("DLPanel_List"));
	Scroll->AddChild(List);

	Footer = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("DLPanel_Footer"));
	if (UVerticalBoxSlot* S = V->AddChildToVerticalBox(Footer)) S->SetPadding(FMargin(0, 10, 0, 0));

	WidgetTree->RootWidget = Outer;
}

void UDLPanelWindow::OnShown(bool bInShown)
{
	bShown = bInShown;
	UWorld* W = GetWorld();
	if (!W) return;
	if (bShown)
	{
		bForce = true;
		Tick();
		const float Every = FMath::Max(0.1f, UDLPanelSettings::Get()->RefreshSeconds);
		W->GetTimerManager().SetTimer(TickTimer, FTimerDelegate::CreateUObject(this, &UDLPanelWindow::Tick), Every, true);
	}
	else
	{
		W->GetTimerManager().ClearTimer(TickTimer);
	}
}

void UDLPanelWindow::MarkDirty()
{
	bForce = true;
	if (UWorld* W = GetWorld()) W->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &UDLPanelWindow::Tick));
}

void UDLPanelWindow::Tick()
{
	if (!bShown) return;
	const FString Sig = GetSignature();
	if (!bForce && Sig == LastSignature) return;
	LastSignature = Sig;
	bForce = false;
	DoRebuild();
}

void UDLPanelWindow::DoRebuild()
{
	if (!List || !Footer) return;
	List->ClearChildren();
	Footer->ClearChildren();
	Actions.Reset();
	Rebuild();
}

UTextBlock* UDLPanelWindow::Text(const FText& T, int32 Size, const FLinearColor& Color, bool bBold, bool bWrap)
{
	UTextBlock* Tb = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
	Tb->SetText(T);
	Tb->SetFont(DLRoyalSlate::BodyFont(Size, bBold));
	Tb->SetColorAndOpacity(FSlateColor(Color));
	Tb->SetAutoWrapText(bWrap);
	return Tb;
}

UTextBlock* UDLPanelWindow::Heading(const FText& T)
{
	UTextBlock* Tb = Text(T, 13, DLRoyalSlate::Gold());
	Tb->SetFont(DLRoyalSlate::TitleFont(13, 160));
	return Tb;
}

UButton* UDLPanelWindow::Button(const FText& Label, TFunction<void()> OnClick, int32 Size, bool bEnabled)
{
	UButton* B = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	B->SetStyle(DLRoyalSlate::SmallButton());
	UTextBlock* T = Text(Label, Size, bEnabled ? DLRoyalSlate::Gold() : DLRoyalSlate::Dim(), true);
	T->SetJustification(ETextJustify::Center);
	B->AddChild(T);
	B->SetIsEnabled(bEnabled);
	if (OnClick)
	{
		UDLPanelAction* A = NewObject<UDLPanelAction>(this);
		A->Fn = MoveTemp(OnClick);
		Actions.Add(A);
		B->OnClicked.AddDynamic(A, &UDLPanelAction::Fire);
	}
	return B;
}

UHorizontalBox* UDLPanelWindow::AddRow(float PadBottom)
{
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	AddLine(Row, PadBottom);
	return Row;
}

void UDLPanelWindow::AddToRow(UHorizontalBox* Row, UWidget* W, bool bFill, float PadRight)
{
	if (!Row || !W) return;
	if (UHorizontalBoxSlot* S = Row->AddChildToHorizontalBox(W))
	{
		S->SetVerticalAlignment(VAlign_Center);
		S->SetPadding(FMargin(0, 0, PadRight, 0));
		if (bFill) S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	}
}

void UDLPanelWindow::AddLine(UWidget* W, float PadBottom)
{
	if (!List || !W) return;
	if (UVerticalBoxSlot* S = List->AddChildToVerticalBox(W)) S->SetPadding(FMargin(0, 0, 0, PadBottom));
}

void UDLPanelWindow::AddLabelValue(const FText& Label, const FText& Value, const FLinearColor& ValueColor)
{
	UHorizontalBox* Row = AddRow(2.f);
	UTextBlock* L = Text(Label, 13, DLRoyalSlate::Parchment(), false);
	USizeBox* LBox = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	LBox->SetWidthOverride(300.f);
	LBox->SetContent(L);
	AddToRow(Row, LBox);
	AddToRow(Row, Text(Value, 13, ValueColor, true), true, 0.f);
}

void UDLPanelWindow::AddGap(float Height)
{
	USpacer* Sp = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass());
	Sp->SetSize(FVector2D(1.f, Height));
	AddLine(Sp, 0.f);
}

void UDLPanelWindow::AddFooter(UWidget* W)
{
	if (!Footer || !W) return;
	if (UHorizontalBoxSlot* S = Footer->AddChildToHorizontalBox(W)) { S->SetPadding(FMargin(0, 0, 10, 0)); S->SetVerticalAlignment(VAlign_Center); }
}

void UDLPanelWindow::AddTab(const FText& Label, int32 Index)
{
	if (!Tabs) return;
	UButton* B = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	B->SetStyle(DLRoyalSlate::SmallButton());
	UTextBlock* T = Text(Label, 12, DLRoyalSlate::Gold(), true);
	T->SetJustification(ETextJustify::Center);
	B->AddChild(T);
	UDLPanelAction* A = NewObject<UDLPanelAction>(this);
	TWeakObjectPtr<UDLPanelWindow> Self(this);
	A->Fn = [Self, Index]() { if (Self.IsValid()) Self->SetTab(Index); };
	TabActions.Add(A);
	TabLabels.Add(T);
	B->OnClicked.AddDynamic(A, &UDLPanelAction::Fire);
	if (UHorizontalBoxSlot* S = Tabs->AddChildToHorizontalBox(B)) S->SetPadding(FMargin(0, 0, 8, 0));
}

void UDLPanelWindow::SetTab(int32 Index)
{
	ActiveTab = Index;
	for (int32 i = 0; i < TabLabels.Num(); ++i)
	{
		if (TabLabels[i]) TabLabels[i]->SetColorAndOpacity(FSlateColor(i == Index ? DLRoyalSlate::GoldBright() : DLRoyalSlate::Dim() * FLinearColor(1.6f, 1.6f, 1.6f, 1.f)));
	}
	if (Scroll) Scroll->ScrollToStart();
	MarkDirty();
}

void UDLPanelWindow::OnCloseClicked()
{
	const ULocalPlayer* LP = GetOwningLocalPlayer();
	if (UDLPanelsSubsystem* S = LP ? LP->GetSubsystem<UDLPanelsSubsystem>() : nullptr) S->SetPanelOpen(Kind, false);
}

#undef LOCTEXT_NAMESPACE
