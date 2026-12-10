#include "UI/Loading/SDLLoadingScreen.h"

#include "UI/DLRoyalSlateStyle.h"

#include "Engine/Texture2D.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderTransform.h"
#include "Math/TransformCalculus2D.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Text/STextBlock.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"

namespace SDLLoadingScreenPrivate
{
	// Colours from LOADING_UMG_SPEC.md §5 (sRGB hex -> linear by FLinearColor(FColor); all <= 1.0, HDR rule).
	static FLinearColor Hex(uint8 R, uint8 G, uint8 B, float A = 1.f) { FLinearColor C(FColor(R, G, B)); C.A = A; return C; }
	static const FLinearColor Gold       = Hex(0xE8, 0xC7, 0x7A);
	static const FLinearColor GoldDeep   = Hex(0xA8, 0x7A, 0x34);
	static const FLinearColor Lilac      = Hex(0xCD, 0xB2, 0xF2);
	static const FLinearColor Parchment  = Hex(0xE9, 0xDF, 0xCF);
	static const FLinearColor TipInk     = Hex(0xE6, 0xDC, 0xCB);
	static const FLinearColor StatusInk  = Hex(0xCF, 0xC4, 0xB4);
	static const FLinearColor FooterInk  = Hex(0x75, 0x6B, 0x5E);
	static const FLinearColor ChipInk    = Hex(0xE2, 0xCC, 0xFF);
	static const FLinearColor Night      = Hex(0x05, 0x03, 0x08);

	static constexpr float RefW = 1920.f;
	static constexpr float RefH = 1080.f;
	static constexpr float ArtPushSeconds = 30.f;   // scale 1.00 -> 1.04 (spec)
	static constexpr float TipFadeHalf = 0.125f;    // 0.25 s cross-fade

	/** Spec scrim: black, alpha by height: 0.55 top, 0 from 16 % to 50 %, 0.72 at 78 %, 0.94 bottom. One gradient draw. */
	class SDLScrim : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDLScrim) {}
		SLATE_END_ARGS()
		void Construct(const FArguments&) {}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(RefW, RefH); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
			const FWidgetStyle& Style, bool) const override
		{
			const FVector2f Size = FVector2f(G.GetLocalSize());
			const float A = Style.GetColorAndOpacityTint().A;
			auto Stop = [&](float T, float Alpha)
			{
				// Both axes carry T, so the stop lands right whichever axis the gradient type reads.
				FLinearColor C = Night; C.A = Alpha * A;
				return FSlateGradientStop(FVector2f(Size.X * T, Size.Y * T), C);
			};
			TArray<FSlateGradientStop> Stops;
			Stops.Add(Stop(0.00f, 0.55f));
			Stops.Add(Stop(0.16f, 0.00f));
			Stops.Add(Stop(0.50f, 0.00f));
			Stops.Add(Stop(0.78f, 0.72f));
			Stops.Add(Stop(1.00f, 0.94f));
			// Orient_Horizontal = horizontal bands (colour changes top to bottom).
			FSlateDrawElement::MakeGradient(Out, Layer, G.ToPaintGeometry(), MoveTemp(Stops), Orient_Horizontal);
			return Layer;
		}
	};

	/** Header rule: a 14 px gem, then a gold line fading out to the right (640 px). */
	class SDLRule : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDLRule) : _Accent(Gold) {}
			SLATE_ARGUMENT(FLinearColor, Accent)
		SLATE_END_ARGS()
		void Construct(const FArguments& InArgs)
		{
			Accent = InArgs._Accent;
			Gem = FSlateRoundedBoxBrush(Hex(0x2A, 0x12, 0x40), 2.f, Gold, 1.5f);
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(640.f, 16.f); }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer,
			const FWidgetStyle& Style, bool) const override
		{
			const float A = Style.GetColorAndOpacityTint().A;
			const FVector2f Size = FVector2f(G.GetLocalSize());
			const float LineX = 22.f;
			const float LineW = FMath::Max(1.f, Size.X - LineX);
			FLinearColor C0 = Gold; C0.A = 0.95f * A;
			FLinearColor C1 = Accent; C1.A = 0.55f * A;
			FLinearColor C2 = Accent; C2.A = 0.f;
			TArray<FSlateGradientStop> Stops;
			Stops.Add(FSlateGradientStop(FVector2f(0.f, 0.f), C0));
			Stops.Add(FSlateGradientStop(FVector2f(LineW * 0.45f, 1.f), C1));
			Stops.Add(FSlateGradientStop(FVector2f(LineW, 2.f), C2));
			FSlateDrawElement::MakeGradient(Out, Layer, G.ToPaintGeometry(FVector2f(LineW, 2.f), FSlateLayoutTransform(FVector2f(LineX, Size.Y * 0.5f - 1.f))),
				MoveTemp(Stops), Orient_Vertical);
			// The gem: a 10 px square turned 45 degrees (about 14 px corner to corner).
			FLinearColor GemTint = FLinearColor::White; GemTint.A = A;
			FSlateDrawElement::MakeBox(Out, Layer + 1,
				G.ToPaintGeometry(FVector2f(10.f, 10.f), FSlateLayoutTransform(FVector2f(3.f, Size.Y * 0.5f - 5.f)),
					FSlateRenderTransform(FQuat2D(PI * 0.25f)), FVector2f(0.5f, 0.5f)),
				&Gem, ESlateDrawEffect::None, GemTint);
			return Layer + 1;
		}
	private:
		FSlateBrush Gem;
		FLinearColor Accent = Gold;
	};
}

// ---------------------------------------------------------------------------------------------------------------------
// FDLLoadingProgress

void FDLLoadingProgress::Ease(float From, float To, float ExpectedSeconds)
{
	EaseFrom = FMath::Clamp(From, 0.f, 1.f);
	EaseTo = FMath::Clamp(To, 0.f, 1.f);
	EaseSeconds = FMath::Max(0.5f, ExpectedSeconds);
	EaseStart = FPlatformTime::Seconds();
	bEase = true;
}

float FDLLoadingProgress::ComputeTarget(double Now) const
{
	if (!bEase)
	{
		return Target;
	}
	const float T = static_cast<float>(Now - EaseStart.load()) / FMath::Max(0.5f, EaseSeconds.load());
	const float From = EaseFrom;
	return From + (EaseTo - From) * (1.f - FMath::Exp(-3.f * FMath::Max(0.f, T)));
}

float FDLLoadingProgress::Advance(double Now, float DeltaSeconds)
{
	const float Want = ComputeTarget(Now);
	float Cur = Shown;
	if (Want > Cur)
	{
		// Quick but smooth: about 0.35 s to close most of a gap, and at least 4 % per second so it never stalls visually.
		Cur = FMath::Min(Want, Cur + FMath::Max((Want - Cur) * FMath::Min(1.f, DeltaSeconds * 6.f), 0.04f * DeltaSeconds));
		Shown = Cur;
	}
	return Cur;
}

// ---------------------------------------------------------------------------------------------------------------------
// SDLLoadingBar

void SDLLoadingBar::Construct(const FArguments& InArgs)
{
	using namespace SDLLoadingScreenPrivate;
	Accent = InArgs._Accent;
	TrackBrush = FSlateRoundedBoxBrush(Hex(0x14, 0x0A, 0x1C, 0.85f), 8.f, Hex(0x8A, 0x5C, 0xD6, 0.9f), 1.5f);
	GemBrush = FSlateRoundedBoxBrush(Gold, 3.f, GoldDeep, 1.5f);
	GemCoreBrush = FSlateRoundedBoxBrush(Hex(0x7A, 0x3F, 0xB5), 2.f);
	WhiteBrush = FSlateRoundedBoxBrush(FLinearColor::White, 11.f);
}

int32 SDLLoadingBar::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& Style, bool bParentEnabled) const
{
	using namespace SDLLoadingScreenPrivate;
	const float A = Style.GetColorAndOpacityTint().A;
	const FVector2f Size = FVector2f(G.GetLocalSize());
	const FLinearColor Tint(1.f, 1.f, 1.f, A);
	int32 Layer = LayerId;

	// Track
	FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(), &TrackBrush, ESlateDrawEffect::None, Tint);

	// Fill: #5A2C8C -> #A35CFF -> #F3D9FF, ending at Fraction.
	const float Inset = 3.f;
	const float FillW = (Size.X - Inset * 2.f) * Fraction;
	const float FillH = FMath::Max(1.f, Size.Y - Inset * 2.f);
	if (FillW > 1.f)
	{
		++Layer;
		auto Stop = [&](float T, const FLinearColor& C) { FLinearColor X = C; X.A *= A; return FSlateGradientStop(FVector2f(FillW * T, FillH * T), X); };
		TArray<FSlateGradientStop> Stops;
		Stops.Add(Stop(0.f, Hex(0x5A, 0x2C, 0x8C)));
		Stops.Add(Stop(0.7f, Hex(0xA3, 0x5C, 0xFF)));
		Stops.Add(Stop(1.f, Hex(0xF3, 0xD9, 0xFF)));
		FSlateDrawElement::MakeGradient(Out, Layer, G.ToPaintGeometry(FVector2f(FillW, FillH), FSlateLayoutTransform(FVector2f(Inset, Inset))),
			MoveTemp(Stops), Orient_Vertical, ESlateDrawEffect::None, FVector4f(FillH * 0.5f, FillH * 0.5f, FillH * 0.5f, FillH * 0.5f));

		// A soft highlight travels along the fill every 2.2 s.
		const float Phase = static_cast<float>(FMath::Fmod(Seconds, 2.2) / 2.2);
		const float GlintW = FMath::Min(90.f, FillW);
		const float GlintX = (FillW - GlintW) * Phase;
		++Layer;
		FLinearColor G0(1.f, 1.f, 1.f, 0.f), G1(1.f, 0.95f, 1.f, 0.28f * A);
		TArray<FSlateGradientStop> GStops;
		GStops.Add(FSlateGradientStop(FVector2f(0.f, 0.f), G0));
		GStops.Add(FSlateGradientStop(FVector2f(GlintW * 0.5f, FillH * 0.5f), G1));
		GStops.Add(FSlateGradientStop(FVector2f(GlintW, FillH), G0));
		FSlateDrawElement::MakeGradient(Out, Layer, G.ToPaintGeometry(FVector2f(GlintW, FillH), FSlateLayoutTransform(FVector2f(Inset + GlintX, Inset))),
			MoveTemp(GStops), Orient_Vertical);
	}

	// Head: accent glow + a 26 px gold gem (18 px square turned 45 degrees) with an amethyst core.
	const float HeadX = Inset + FillW;
	const float MidY = Size.Y * 0.5f;
	++Layer;
	FLinearColor Glow = Accent; Glow.A = 0.30f * A;
	FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(FVector2f(44.f, 22.f), FSlateLayoutTransform(FVector2f(HeadX - 22.f, MidY - 11.f))),
		&WhiteBrush, ESlateDrawEffect::None, Glow);
	++Layer;
	FSlateDrawElement::MakeBox(Out, Layer,
		G.ToPaintGeometry(FVector2f(18.f, 18.f), FSlateLayoutTransform(FVector2f(HeadX - 9.f, MidY - 9.f)), FSlateRenderTransform(FQuat2D(PI * 0.25f)), FVector2f(0.5f, 0.5f)),
		&GemBrush, ESlateDrawEffect::None, Tint);
	++Layer;
	FSlateDrawElement::MakeBox(Out, Layer,
		G.ToPaintGeometry(FVector2f(8.f, 8.f), FSlateLayoutTransform(FVector2f(HeadX - 4.f, MidY - 4.f)), FSlateRenderTransform(FQuat2D(PI * 0.25f)), FVector2f(0.5f, 0.5f)),
		&GemCoreBrush, ESlateDrawEffect::None, Tint);
	return Layer;
}

// ---------------------------------------------------------------------------------------------------------------------
// SDLLoadingScreen

void SDLLoadingScreen::Construct(const FArguments& InArgs)
{
	using namespace SDLLoadingScreenPrivate;
	View = InArgs._View;
	Progress = InArgs._Progress.IsValid() ? InArgs._Progress : MakeShared<FDLLoadingProgress>();
	if (View.Tips.Num() == 0)
	{
		View.Tips.Add(FText::GetEmpty());
		View.TipKinds.Add(FText::GetEmpty());
	}
	while (View.TipKinds.Num() < View.Tips.Num())
	{
		View.TipKinds.Add(FText::GetEmpty());
	}
	Life = FMath::Max(0.f, View.StartLife);
	if (Life > 0.f && View.Tips.Num() > 1)
	{
		const float Period = FMath::Max(2.f, View.TipSeconds);
		TipIndex = FMath::FloorToInt(Life / Period) % View.Tips.Num();
		TipClock = FMath::Fmod(Life, Period);
	}
	Opacity = FMath::Clamp(View.StartOpacity, 0.f, 1.f);
	FadeTarget = 1.f;
	FadeSeconds = 0.35f;
	SetRenderOpacity(Opacity);

	BlackBrush = FSlateColorBrush(Night);
	SetArt(InArgs._Art);
	ChipBrush = FSlateRoundedBoxBrush(Hex(0x7A, 0x3F, 0xB5, 0.38f), 15.f, Hex(0xAA, 0x6E, 0xF0, 0.55f), 1.f);
	LevelChipBrush = FSlateRoundedBoxBrush(Hex(0x3C, 0x28, 0x0C, 0.55f), 15.f, Gold.CopyWithNewOpacity(0.6f), 1.f);
	GemBrush = FSlateRoundedBoxBrush(Hex(0x2A, 0x12, 0x40), 2.f, Gold, 1.5f);
	KeyBrush = FSlateRoundedBoxBrush(Hex(0x1A, 0x0F, 0x24, 0.9f), 6.f, Hex(0x8A, 0x5C, 0xD6), 1.f);
	CapBrush = FSlateBrush();
	const bool bCaps = InArgs._BarCap != nullptr;
	if (bCaps)
	{
		CapBrush.SetResourceObject(InArgs._BarCap);
		CapBrush.ImageSize = FVector2D(42.f, 42.f);
		CapBrush.DrawAs = ESlateBrushDrawType::Image;
	}

	TSharedRef<SWrapBox> Chips = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(10.f, 8.f));
	for (int32 i = 0; i < View.Chips.Num(); ++i)
	{
		const bool bLevel = i == View.LevelChipIndex;
		Chips->AddSlot()
		[
			SNew(SBorder)
			.BorderImage(bLevel ? &LevelChipBrush : &ChipBrush)
			.Padding(FMargin(15.f, 5.f))
			[
				SNew(STextBlock).Text(View.Chips[i]).ColorAndOpacity(bLevel ? Gold : ChipInk)
				.Font(DLRoyalSlate::BodyFont(15, true, 60))
			]
		];
	}

	const bool bHeader = !View.Region.IsEmpty();
	const bool bLongName = View.Region.ToString().Len() > 16;

	TSharedRef<SWidget> TipPanel = DLRoyalSlate::Frame(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 12.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 12.f, 0.f)
			[
				SNew(SBox).WidthOverride(9.f).HeightOverride(9.f).RenderTransformPivot(FVector2D(0.5f, 0.5f))
				.RenderTransform(FSlateRenderTransform(FQuat2D(PI * 0.25f)))
				[
					SNew(SBorder).BorderImage(&GemBrush).BorderBackgroundColor(View.Accent)
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(this, &SDLLoadingScreen::GetTipKind).ColorAndOpacity(Gold).Font(DLRoyalSlate::TitleFont(17, 300))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12.f, 0.f, 0.f, 0.f)
			[
				SNew(SBox).WidthOverride(9.f).HeightOverride(9.f).RenderTransformPivot(FVector2D(0.5f, 0.5f))
				.RenderTransform(FSlateRenderTransform(FQuat2D(PI * 0.25f)))
				[
					SNew(SBorder).BorderImage(&GemBrush).BorderBackgroundColor(View.Accent)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			SAssignNew(TipBody, STextBlock).Text(this, &SDLLoadingScreen::GetTipText).ColorAndOpacity(TipInk)
			.Justification(ETextJustify::Center).WrapTextAt(548.f).LineHeightPercentage(1.18f)
			.Font(DLRoyalSlate::BodyFont(21, false))
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0.f, 12.f, 0.f, 0.f)
		[
			SNew(SBorder).BorderImage(&KeyBrush).Padding(FMargin(10.f, 2.f))
			.Visibility(View.NextTipHint.IsEmpty() || View.Tips.Num() < 2 ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
			[
				SNew(STextBlock).Text(View.NextTipHint).ColorAndOpacity(StatusInk).Font(DLRoyalSlate::BodyFont(12, true, 120))
			]
		],
		FMargin(36.f, 24.f));

	ChildSlot
	[
		SAssignNew(Scaler, SDPIScaler)
		.DPIScale_Lambda([this]() { return LayoutScale; })
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SImage).Image(&BlackBrush)
			]
			+ SOverlay::Slot()
			[
				SNew(SScaleBox).Stretch(EStretch::ScaleToFill)
				[
					SAssignNew(ArtImage, SImage).Image(&ArtBrush).RenderTransformPivot(FVector2D(0.5f, 0.5f))
				]
			]
			+ SOverlay::Slot()
			[
				SNew(SDLScrim)
			]
			// Header: ENTERING / region / rule / chips / epigraph (bottom left)
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(104.f, 0.f, 0.f, 232.f))
			[
				SAssignNew(HeaderBox, SBox).WidthOverride(900.f).Visibility(bHeader ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock).Text(View.Entering).ColorAndOpacity(Lilac).Font(DLRoyalSlate::TitleFont(19, 470))
						.ShadowOffset(FVector2D(0.f, 2.f)).ShadowColorAndOpacity(Hex(0x3A, 0x12, 0x6A, 0.85f))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
					[
						SNew(STextBlock).Text(View.Region).ColorAndOpacity(Gold)
						.Font(DLRoyalSlate::TitleFont(bLongName ? 68 : 82, 25))
						.ShadowOffset(FVector2D(0.f, 3.f)).ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.85f))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 14.f)
					[
						SNew(SBox).WidthOverride(640.f).HeightOverride(16.f)
						[
							SNew(SDLLoadingScreenPrivate::SDLRule).Accent(View.Accent)
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 14.f)
					[
						Chips
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock).Text(View.Epigraph).ColorAndOpacity(Parchment).AutoWrapText(true)
						.Font(DLRoyalSlate::DefaultFontStyle("Italic", 24))
						.ShadowOffset(FVector2D(0.f, 2.f)).ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.8f))
					]
				]
			]
			// Tip panel (bottom right), Royal frame with braces
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 96.f, 212.f))
			[
				SNew(SBox).WidthOverride(640.f).MinDesiredHeight(190.f)
				[
					TipPanel
				]
			]
			// Progress bar with gold scroll caps outside each end (bar centre 116 px above the bottom)
			+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Bottom).Padding(FMargin(bCaps ? 62.f : 104.f, 0.f, bCaps ? 62.f : 104.f, 95.f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(42.f).HeightOverride(42.f).Visibility(bCaps ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
					[
						SNew(SImage).Image(&CapBrush)
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(SBox).HeightOverride(16.f)
					[
						SAssignNew(Bar, SDLLoadingBar).Accent(View.Accent)
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(42.f).HeightOverride(42.f).Visibility(bCaps ? EVisibility::HitTestInvisible : EVisibility::Collapsed)
					.RenderTransformPivot(FVector2D(0.5f, 0.5f)).RenderTransform(FSlateRenderTransform(FScale2D(-1.f, 1.f)))
					[
						SNew(SImage).Image(&CapBrush)
					]
				]
			]
			// Status (bottom left): turning gem + text
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(112.f, 0.f, 0.f, 62.f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 14.f, 0.f)
				[
					SAssignNew(Spinner, SBox).WidthOverride(12.f).HeightOverride(12.f).RenderTransformPivot(FVector2D(0.5f, 0.5f))
					[
						SNew(SBorder).BorderImage(&GemBrush).BorderBackgroundColor(View.Accent)
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text(this, &SDLLoadingScreen::GetStatusText).ColorAndOpacity(StatusInk).Font(DLRoyalSlate::BodyFont(18, false, 40))
				]
			]
			// Percent (bottom right)
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 112.f, 62.f))
			[
				SNew(STextBlock).Text(this, &SDLLoadingScreen::GetPercentText).ColorAndOpacity(Gold).Font(DLRoyalSlate::TitleFont(18, 120))
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 0.f, 24.f))
			[
				SNew(STextBlock).Text(View.Footer).ColorAndOpacity(FooterInk).Font(DLRoyalSlate::BodyFont(13, false, 230))
			]
		]
	];
}

void SDLLoadingScreen::SetArt(UTexture2D* InArt)
{
	if (InArt)
	{
		ArtBrush = FSlateBrush();
		ArtBrush.SetResourceObject(InArt);
		ArtBrush.ImageSize = FVector2D(InArt->GetSizeX(), InArt->GetSizeY());
		ArtBrush.DrawAs = ESlateBrushDrawType::Image;
	}
	else
	{
		ArtBrush = FSlateColorBrush(SDLLoadingScreenPrivate::Night);
		ArtBrush.ImageSize = FVector2D(2560.f, 1440.f);
	}
	if (ArtImage.IsValid())
	{
		ArtImage->SetImage(&ArtBrush);
		ArtImage->Invalidate(EInvalidateWidgetReason::Layout);
	}
}

void SDLLoadingScreen::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	using namespace SDLLoadingScreenPrivate;
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	const float Dt = FMath::Clamp(InDeltaTime, 0.f, 0.25f);
	Life += Dt;

	// Layout is authored at 1920x1080; scale by the shortest side (same rule as the UMG UI). In the viewport the size
	// is already DPI-scaled, on the MoviePlayer window it is raw pixels: both end up at the same look.
	const FVector2D Local = AllottedGeometry.GetLocalSize();
	if (Local.X > 1.f && Local.Y > 1.f)
	{
		LayoutScale = FMath::Clamp(FMath::Min(Local.X / RefW, Local.Y / RefH), 0.3f, 4.f);
	}

	// Whole widget fade (in on teleport/connect, out at the end of every flow).
	if (!FMath::IsNearlyEqual(Opacity, FadeTarget))
	{
		const float Step = Dt / FadeSeconds;
		Opacity = FadeTarget > Opacity ? FMath::Min(FadeTarget, Opacity + Step) : FMath::Max(FadeTarget, Opacity - Step);
		SetRenderOpacity(Opacity);
	}

	// Art push-in 1.00 -> 1.04 over 30 s.
	if (ArtImage.IsValid())
	{
		const float Push = 1.f + 0.04f * FMath::Min(1.f, Life / ArtPushSeconds);
		ArtImage->SetRenderTransform(FSlateRenderTransform(FScale2D(Push)));
	}
	// Header slides up 24 px and fades in (0.15 s delay, 0.4 s); tip panel fades in from 0.3 s.
	if (HeaderBox.IsValid())
	{
		const float H = FMath::Clamp((Life - 0.15f) / 0.4f, 0.f, 1.f);
		const float Ease = 1.f - FMath::Square(1.f - H);
		HeaderBox->SetRenderTransform(FSlateRenderTransform(FVector2f(0.f, 24.f * (1.f - Ease))));
		HeaderBox->SetRenderOpacity(Ease);
	}
	// Tip cross-fade.
	TipClock += Dt;
	if (!bTipSwitching && TipClock >= FMath::Max(2.f, View.TipSeconds) && View.Tips.Num() > 1)
	{
		NextTip();
	}
	if (bTipSwitching)
	{
		TipAlpha -= Dt / TipFadeHalf;
		if (TipAlpha <= 0.f)
		{
			TipAlpha = 0.f;
			TipIndex = (TipIndex + 1) % FMath::Max(1, View.Tips.Num());
			bTipSwitching = false;
		}
	}
	else if (TipAlpha < 1.f)
	{
		TipAlpha = FMath::Min(1.f, TipAlpha + Dt / TipFadeHalf);
	}
	if (TipBody.IsValid())
	{
		TipBody->SetRenderOpacity(TipAlpha * FMath::Clamp((Life - 0.3f) / 0.3f, 0.f, 1.f));
	}
	// Turning gem.
	if (Spinner.IsValid())
	{
		Spinner->SetRenderTransform(FSlateRenderTransform(FQuat2D(static_cast<float>(FMath::Fmod(InCurrentTime * 2.2, 2.0 * PI)))));
	}
	// Bar
	if (Bar.IsValid() && Progress.IsValid())
	{
		Bar->SetFraction(Progress->Advance(FPlatformTime::Seconds(), Dt));
		Bar->SetTime(InCurrentTime);
	}
}

FReply SDLLoadingScreen::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::SpaceBar || Key == EKeys::Enter || Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		NextTip();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

void SDLLoadingScreen::NextTip()
{
	TipClock = 0.f;
	if (View.Tips.Num() > 1 && !bTipSwitching)
	{
		bTipSwitching = true;
	}
}

FText SDLLoadingScreen::GetTipText() const
{
	return View.Tips.IsValidIndex(TipIndex) ? View.Tips[TipIndex] : FText::GetEmpty();
}

FText SDLLoadingScreen::GetTipKind() const
{
	return View.TipKinds.IsValidIndex(TipIndex) ? View.TipKinds[TipIndex] : FText::GetEmpty();
}

FText SDLLoadingScreen::GetPercentText() const
{
	// FromString only: safe on the MoviePlayer thread (no culture formatting there).
	const int32 Pct = Progress.IsValid() ? FMath::Clamp(FMath::FloorToInt(Progress->Shown.load() * 100.f), 0, 100) : 0;
	return FText::FromString(FString::FromInt(Pct) + View.PercentSuffix);
}
