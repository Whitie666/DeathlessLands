#include "Voiceover/DLSubtitleWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Engine/World.h"

void UDLSubtitleWidget::BuildTree()
{
	if (!WidgetTree || WidgetTree->RootWidget) return;
	UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("DL_SubtitleRoot"));
	WidgetTree->RootWidget = Root;

	Box = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("SubtitleBox"));
	Box->SetBrushColor(FLinearColor(0.02f, 0.f, 0.04f, 0.55f));
	Box->SetPadding(FMargin(18.f, 8.f));
	Box->SetHorizontalAlignment(HAlign_Center);

	Line = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SubtitleLine"));
	FSlateFontInfo Font = Line->GetFont();
	Font.Size = 17;
	Font.OutlineSettings.OutlineSize = 1;
	Line->SetFont(Font);
	Line->SetColorAndOpacity(FSlateColor(FLinearColor(0.93f, 0.88f, 0.78f)));   // warm parchment, below HDR white
	Line->SetJustification(ETextJustify::Center);
	Line->SetAutoWrapText(true);
	Box->SetContent(Line);

	UCanvasPanelSlot* S = Root->AddChildToCanvas(Box);
	S->SetAnchors(FAnchors(0.5f, 1.f));
	S->SetAlignment(FVector2D(0.5f, 1.f));
	S->SetPosition(FVector2D(0.f, -150.f));   // above the skill bar
	S->SetAutoSize(true);

	SetVisibility(ESlateVisibility::Collapsed);
}

TSharedRef<SWidget> UDLSubtitleWidget::RebuildWidget()
{
	BuildTree();
	return Super::RebuildWidget();
}

void UDLSubtitleWidget::ShowLine(const FText& Speaker, const FText& Text, float Seconds)
{
	BuildTree();
	if (!Line) return;
	Line->SetText(Speaker.IsEmpty() ? Text : FText::Format(NSLOCTEXT("DLVoiceover", "SubtitleFmt", "{0}: {1}"), Speaker, Text));
	SetVisibility(ESlateVisibility::HitTestInvisible);
	if (const UWorld* W = GetWorld()) HideAt = W->GetTimeSeconds() + FMath::Max(1.5f, Seconds);
}

void UDLSubtitleWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const UWorld* W = GetWorld();
	if (W && HideAt > 0.0 && W->GetTimeSeconds() >= HideAt)
	{
		HideAt = 0.0;
		SetVisibility(ESlateVisibility::Collapsed);
	}
}
