// DeathlessLands - see header.
#include "UI/DLDraftHost.h"
#include "Abilities/UI/DLCardDraftWidget.h"
#include "Abilities/UI/DLSkillLibrary.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/DLAbilitySettings.h"
#include "Input/DLKeybindSubsystem.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
// card_draft_royal: Royal card window in Slate + shell checks
#include "UI/DLRoyalSlateStyle.h"
#include "UI/DLShellFit.h"
#include "Framework/Application/SlateApplication.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Text/STextBlock.h"
#include "UObject/UnrealType.h"
#include "Panels/DLPanelsSubsystem.h"   // skills_ui: K opens the Skills window when no draft waits

#define LOCTEXT_NAMESPACE "DLDraftHost"

namespace DLDraftHostPrivate
{
	static void DLDraftHost_SetFontSize(UTextBlock* Text, int32 Size)
	{
		if (Text)
		{
			FSlateFontInfo Font = Text->GetFont();
			Font.Size = Size;
			Text->SetFont(Font);
		}
	}

	static const FLinearColor DLDraftHost_Parchment(0.85f, 0.80f, 0.70f, 1.f);
	static const FLinearColor DLDraftHost_Gold(0.91f, 0.78f, 0.48f, 1.f);
}

// ============================================================================ button proxy

void UDLDraftButtonProxy::HandleClicked()
{
	UDLSkillComponent* S = Skills.Get();
	if (!S)
	{
		return;
	}
	UDLDraftFallbackWidget* W = Window.Get();
	switch (Action)
	{
	case EDLDraftButtonAction::ChooseSkill:
		if (W && W->IsPickSent()) { return; }
		if (W) { W->MarkPickSent(); }
		S->Server_ChooseSkill(Index);
		break;
	case EDLDraftButtonAction::ChooseTarget:
		if (W) { W->ClearTargetsOverride(); }
		S->Server_ChooseTarget(Name);
		break;
	case EDLDraftButtonAction::PickCard:
		if (W && W->IsPickSent()) { return; }
		if (W) { W->MarkPickSent(); }
		S->Server_PickCard(Index);
		break;
	case EDLDraftButtonAction::Reroll:
		S->Server_Reroll();
		break;
	case EDLDraftButtonAction::Back:
		if (W) { W->ShowTargetsAgain(); }
		break;
	case EDLDraftButtonAction::Later:
		S->Server_CloseDraft();
		break;
	case EDLDraftButtonAction::OpenNext:
		S->RequestOpenNextDraft();
		break;
	}
}

// ============================================================================ Royal card draft window (card_draft_royal)

/** Everything one card tile shows (built per stage, not reflected). */
struct FDLDraftCardLook
{
	FVector2D Size = FVector2D(280.f, 420.f);
	FLinearColor Rim = FLinearColor::White;
	float Foil = 0.25f;
	float Rainbow = 0.f;
	bool bCursed = false;
	const FSlateBrush* Icon = nullptr;
	FText IconGlyph;
	FText Top;
	FText Name;
	FText Badge;
	FText Body;
	TArray<FDLSkillValueRow> Rows;
	FText Footer;
};

namespace DLDraftRoyalPrivate
{
	static double Now()
	{
		return FSlateApplication::IsInitialized() ? FSlateApplication::Get().GetCurrentTime() : 0.0;
	}

	static const FSlateBrush* RimBrush()
	{
		// Outline only: the glass slab under it stays see-through (a filled rim would flood the glass with colour).
		static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, 18.f, FLinearColor::White, 3.5f);
		return &Brush;
	}

	// Thick glass (Whitie 7 Dec: "glass like, thick and shiny"): white rounded shapes tinted per layer.
	static const FSlateBrush* GlassBrush(float Radius)
	{
		static const FSlateRoundedBoxBrush R22(FLinearColor::White, 22.f);
		static const FSlateRoundedBoxBrush R15(FLinearColor::White, 15.f);
		static const FSlateRoundedBoxBrush R12(FLinearColor::White, 12.f);
		return Radius > 18.f ? &R22 : (Radius > 13.f ? &R15 : &R12);
	}

	static const FSlateBrush* HaloBrush()
	{
		// Glow ring around the rim only (a filled halo would tint the see-through glass).
		static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, 22.f, FLinearColor::White, 6.f);
		return &Brush;
	}

	static const FSlateBrush* FrostEdgeBrush()
	{
		// Wide soft inner band = frosted ice edge (the middle stays clearer so the text reads).
		static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, 15.f, FLinearColor::White, 12.f);
		return &Brush;
	}

	static const FSlateBrush* BevelBrush()
	{
		// Bright inner edge = the cut edge of a thick glass slab.
		static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, 13.f, FLinearColor::White, 1.5f); // tinted per card
		return &Brush;
	}

	static const FSlateBrush* InnerShadeBrush()
	{
		// Darker second edge just inside the bevel: gives the slab depth.
		static const FSlateRoundedBoxBrush Brush(FLinearColor::Transparent, 11.f, FLinearColor(0.f, 0.f, 0.f, 0.38f), 2.f);
		return &Brush;
	}

	static const FSlateBrush* IconRingBrush()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor(0.004f, 0.002f, 0.008f, 1.f), 44.f, DLRoyalSlate::PurpleDim(), 2.f);
		return &Brush;
	}

	static const FButtonStyle& CardButtonStyle()
	{
		static const FButtonStyle Style = FButtonStyle()
			.SetNormal(FSlateNoResource())
			.SetHovered(FSlateNoResource())
			.SetPressed(FSlateNoResource())
			.SetDisabled(FSlateNoResource())
			.SetNormalPadding(FMargin(0.f))
			.SetPressedPadding(FMargin(0.f));
		return Style;
	}

	static FLinearColor RowColour(int32 Direction)
	{
		if (Direction > 0) { return FLinearColor(0.20f, 0.72f, 0.26f, 1.f); }
		if (Direction < 0) { return FLinearColor(0.80f, 0.16f, 0.12f, 1.f); }
		return DLRoyalSlate::Parchment();
	}

	static const FLinearColor CursedRed(0.78f, 0.10f, 0.12f, 1.f);
	static const FLinearColor CursedTeal(0.10f, 0.55f, 0.45f, 1.f);
}

void UDLDraftSlateHost::SetContent(const TSharedRef<SWidget>& Content)
{
	Pending = Content;
	if (Box.IsValid())
	{
		Box->SetContent(Content);
	}
}

TSharedRef<SWidget> UDLDraftSlateHost::RebuildWidget()
{
	Box = SNew(SBox).Visibility(EVisibility::SelfHitTestInvisible);
	if (Pending.IsValid())
	{
		Box->SetContent(Pending.ToSharedRef());
	}
	return Box.ToSharedRef();
}

void UDLDraftSlateHost::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Box.Reset();
	if (bReleaseChildren)
	{
		Pending.Reset();
	}
}

bool UDLDraftFallbackWidget::Initialize()
{
	const bool bResult = Super::Initialize();
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return bResult;
	}
	Host = WidgetTree->ConstructWidget<UDLDraftSlateHost>(UDLDraftSlateHost::StaticClass(), TEXT("RoyalCardDraft"));
	Host->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = Host;
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	return bResult;
}

void UDLDraftFallbackWidget::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	IconBrushes.Reset();
	IconRefs.Reset();
}

const FSlateBrush* UDLDraftFallbackWidget::GetIconBrush(FName Skill, float Size)
{
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	if (!Data || Skill.IsNone())
	{
		return nullptr;
	}
	UTexture2D* Tex = Data->GetSkillIcon(Skill).LoadSynchronous(); // small UI texture, once per stage
	if (!Tex)
	{
		return nullptr;
	}
	IconRefs.Add(Tex);
	TSharedPtr<FSlateBrush> Brush = MakeShared<FSlateBrush>();
	Brush->DrawAs = ESlateBrushDrawType::Image;
	Brush->SetResourceObject(Tex);
	Brush->ImageSize = FVector2D(Size, Size);
	IconBrushes.Add(Brush);
	return Brush.Get();
}

void UDLDraftFallbackWidget::HandleAction(EDLDraftButtonAction Action, int32 Index, FName Name)
{
	UDLSkillComponent* S = BoundSkills.Get();
	if (!S)
	{
		return;
	}
	const bool bPick = Action == EDLDraftButtonAction::ChooseSkill || Action == EDLDraftButtonAction::PickCard || Action == EDLDraftButtonAction::ChooseTarget;
	if (bPick && DLDraftRoyalPrivate::Now() < StageOpenTime + UDLSkillUISettings::Get()->CardArmSeconds)
	{
		return; // the cards just appeared: no accidental pick
	}
	switch (Action)
	{
	case EDLDraftButtonAction::ChooseSkill:
		if (IsPickSent()) { return; }
		MarkPickSent();
		S->Server_ChooseSkill(Index);
		break;
	case EDLDraftButtonAction::ChooseTarget:
		ClearTargetsOverride();
		S->Server_ChooseTarget(Name);
		break;
	case EDLDraftButtonAction::PickCard:
		if (IsPickSent()) { return; }
		MarkPickSent();
		S->Server_PickCard(Index);
		break;
	case EDLDraftButtonAction::Reroll:
		S->Server_Reroll();
		break;
	case EDLDraftButtonAction::Back:
		ShowTargetsAgain();
		break;
	case EDLDraftButtonAction::Later:
		S->Server_CloseDraft();
		break;
	case EDLDraftButtonAction::OpenNext:
		S->RequestOpenNextDraft();
		break;
	}
}

TSharedRef<SWidget> UDLDraftFallbackWidget::MakeCard(int32 Index, const FDLDraftCardLook& Look, EDLDraftButtonAction Action, FName Name)
{
	using namespace DLDraftRoyalPrivate;
	TWeakObjectPtr<UDLDraftFallbackWidget> WeakThis(this);
	TSharedRef<TWeakPtr<SButton>> ButtonRef = MakeShared<TWeakPtr<SButton>>();
	const double T0 = StageOpenTime + 0.12 * Index;
	const bool bPickedState = bPickSent;

	auto Reveal = [T0]() { return FMath::Clamp(float((Now() - T0) / 0.28), 0.f, 1.f); };
	auto IsHovered = [ButtonRef]() { const TSharedPtr<SButton> B = ButtonRef->Pin(); return B.IsValid() && B->IsHovered() && B->IsEnabled(); };

	const FLinearColor Rim = Look.Rim;
	const float Foil = Look.Foil;
	const float Rainbow = Look.Rainbow;
	TAttribute<FSlateColor> RimColour = TAttribute<FSlateColor>::CreateLambda([Rim, Foil, Rainbow, Reveal, IsHovered, T0]()
	{
		const double T = Now();
		FLinearColor C = Rim;
		if (Rainbow > 0.f)
		{
			// Holo sweep on the top qualities: the rim drifts through the hues, never far from the quality colour.
			const FLinearColor Hue = FLinearColor::MakeFromHSV8(uint8(FMath::Fmod(T * 36.0, 256.0)), 170, 255);
			C = FMath::Lerp(Rim, Hue, 0.55f * FMath::Clamp(Rainbow, 0.f, 1.f));
		}
		else if (Rainbow < 0.f)
		{
			C = FMath::Lerp(Rim, CursedTeal, 0.35f * (0.5f + 0.5f * FMath::Sin(float(T) * 1.7f)));
		}
		const float Wave = 0.5f + 0.5f * FMath::Sin(float(T) * 2.4f + float(T0) * 3.f);
		const float Glow = IsHovered() ? 1.f : (0.55f + 0.40f * Foil * Wave);
		C = C * Glow;
		C.A = Reveal();
		return FSlateColor(C);
	});
	TAttribute<FLinearColor> ContentFade = TAttribute<FLinearColor>::CreateLambda([Reveal]() { return FLinearColor(1.f, 1.f, 1.f, Reveal()); });
	TAttribute<TOptional<FSlateRenderTransform>> Lift = TAttribute<TOptional<FSlateRenderTransform>>::CreateLambda([Reveal, IsHovered]()
	{
		const float Y = (1.f - Reveal()) * 36.f - (IsHovered() ? 12.f : 0.f);
		return TOptional<FSlateRenderTransform>(FSlateRenderTransform(FVector2f(0.f, Y)));
	});

	TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);
	// Quality line (and the cursed tag).
	Column->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 8.f)
	[
		SNew(STextBlock).Text(Look.Top).Font(DLRoyalSlate::TitleFont(12, 160)).ColorAndOpacity(FSlateColor(Look.bCursed ? CursedRed : Rim))
	];
	// Skill icon in a ring (or a glyph for General cards).
	TSharedPtr<SWidget> IconWidget;
	if (Look.Icon)
	{
		IconWidget = SNew(SImage).Image(Look.Icon);
	}
	else
	{
		IconWidget = SNew(STextBlock).Text(Look.IconGlyph).Font(DLRoyalSlate::TitleFont(30)).ColorAndOpacity(FSlateColor(DLRoyalSlate::Gold()));
	}
	Column->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 10.f)
	[
		SNew(SBorder).BorderImage(IconRingBrush()).Padding(8.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(72.f).HeightOverride(72.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				IconWidget.ToSharedRef()
			]
		]
	];
	Column->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 4.f)
	[
		SNew(STextBlock).Text(Look.Name).Font(DLRoyalSlate::TitleFont(17)).ColorAndOpacity(FSlateColor(DLRoyalSlate::GoldBright()))
			.Justification(ETextJustify::Center).AutoWrapText(true)
	];
	if (!Look.Badge.IsEmpty())
	{
		Column->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 4.f)
		[
			SNew(STextBlock).Text(Look.Badge).Font(DLRoyalSlate::BodyFont(10, true, 80)).ColorAndOpacity(FSlateColor(DLRoyalSlate::Dim()))
		];
	}
	Column->AddSlot().AutoHeight().Padding(18.f, 6.f)
	[
		SNew(SBox).HeightOverride(1.f)
		[
			SNew(SImage).Image(DLRoyalSlate::White()).ColorAndOpacity(FSlateColor(DLRoyalSlate::PurpleDim()))
		]
	];
	if (!Look.Body.IsEmpty())
	{
		Column->AddSlot().AutoHeight().Padding(2.f, 4.f)
		[
			SNew(STextBlock).Text(Look.Body).Font(DLRoyalSlate::BodyFont(13, false)).ColorAndOpacity(FSlateColor(DLRoyalSlate::Parchment()))
				.Justification(ETextJustify::Center).AutoWrapText(true)
		];
	}
	const FText Arrow = FText::FromString(FString(TEXT("  →  ")));
	for (int32 r = 0; r < Look.Rows.Num() && r < 4; ++r)
	{
		const FDLSkillValueRow& Row = Look.Rows[r];
		const FText Line = Row.Base.EqualTo(Row.Current) || Row.Base.IsEmpty()
			? FText::Format(LOCTEXT("RowSame", "{0}: {1}"), Row.Label, Row.Current)
			: FText::Format(LOCTEXT("RowDelta", "{0}: {1}{2}{3}"), Row.Label, Row.Base, Arrow, Row.Current);
		Column->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 2.f)
		[
			SNew(STextBlock).Text(Line).Font(DLRoyalSlate::BodyFont(12, true)).ColorAndOpacity(FSlateColor(RowColour(Row.Direction)))
		];
	}
	Column->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
	if (!Look.Footer.IsEmpty())
	{
		Column->AddSlot().AutoHeight().HAlign(HAlign_Center)
		[
			SNew(STextBlock).Text(Look.Footer).Font(DLRoyalSlate::BodyFont(11, true)).ColorAndOpacity(FSlateColor(Look.bCursed ? CursedRed : DLRoyalSlate::Dim()))
				.Justification(ETextJustify::Center).AutoWrapText(true)
		];
	}

	// Thick translucent ice (Whitie 7 Dec 21:31: "icy like translucent material with the shine and glow being of the
	// quality"): a dark see-through core so the text reads, a pale frost layer over it, a frosted inner edge, gloss bands,
	// bevel and the sweeping sheen all tinted with the quality colour; glow ring outside the rim; drop shadow.
	const FLinearColor CoreTint = Look.bCursed ? FLinearColor(0.05f, 0.004f, 0.010f, 1.f) : FLinearColor(0.008f, 0.014f, 0.030f, 1.f);
	const FLinearColor IceTint = FMath::Lerp(FLinearColor(0.55f, 0.72f, 0.90f, 1.f), Rim, 0.35f); // pale ice, leaning to the quality
	const FLinearColor ShineTint = FMath::Lerp(FLinearColor::White, Rim, 0.55f);                   // shine in the quality colour
	auto WithAlpha = [](FLinearColor C, float A) { C.A = A; return C; };
	TAttribute<FSlateColor> CoreColour = TAttribute<FSlateColor>::CreateLambda([CoreTint, Reveal]()
	{
		FLinearColor C = CoreTint;
		C.A = 0.55f * Reveal();
		return FSlateColor(C);
	});
	TAttribute<FSlateColor> FrostColour = TAttribute<FSlateColor>::CreateLambda([IceTint, Reveal, IsHovered]()
	{
		FLinearColor C = IceTint;
		C.A = (IsHovered() ? 0.20f : 0.15f) * Reveal();
		return FSlateColor(C);
	});
	TAttribute<FSlateColor> HaloColour = TAttribute<FSlateColor>::CreateLambda([RimColour, IsHovered]()
	{
		FLinearColor C = RimColour.Get().GetSpecifiedColor();
		C.A *= IsHovered() ? 0.50f : 0.26f;
		return FSlateColor(C);
	});
	TAttribute<FSlateColor> ShadowColour = TAttribute<FSlateColor>::CreateLambda([Reveal]() { return FSlateColor(FLinearColor(0.f, 0.f, 0.f, 0.5f * Reveal())); });
	const float CardW = Look.Size.X;
	TAttribute<TOptional<FSlateRenderTransform>> Sheen = TAttribute<TOptional<FSlateRenderTransform>>::CreateLambda([CardW, T0, IsHovered]()
	{
		const double Period = IsHovered() ? 1.6 : 4.5;
		const float Phase = float(FMath::Fmod(Now() - T0, Period) / Period); // 0..1
		const float X = FMath::Lerp(-CardW * 0.9f, CardW * 1.4f, FMath::Clamp(Phase * 1.6f, 0.f, 1.f)); // sweep, then rest
		return TOptional<FSlateRenderTransform>(FSlateRenderTransform(FQuat2f(FMath::DegreesToRadians(18.f)), FVector2f(X, -40.f)));
	});
	const float H = Look.Size.Y;

	TSharedRef<SWidget> Glass =
		SNew(SOverlay)
		+ SOverlay::Slot() // dark see-through core
		[
			SNew(SBorder).BorderImage(GlassBrush(15.f)).BorderBackgroundColor(CoreColour)
		]
		+ SOverlay::Slot() // pale ice layer
		[
			SNew(SBorder).BorderImage(GlassBrush(15.f)).BorderBackgroundColor(FrostColour)
		]
		+ SOverlay::Slot() // frosted inner edge
		[
			SNew(SBorder).BorderImage(FrostEdgeBrush()).BorderBackgroundColor(FSlateColor(WithAlpha(IceTint, 0.13f)))
		]
		+ SOverlay::Slot().VAlign(VAlign_Top) // gloss band 1 (top half), quality tinted
		[
			SNew(SBox).HeightOverride(H * 0.46f)
			[
				SNew(SBorder).BorderImage(GlassBrush(15.f)).BorderBackgroundColor(FSlateColor(WithAlpha(ShineTint, 0.07f)))
			]
		]
		+ SOverlay::Slot().VAlign(VAlign_Top).Padding(FMargin(5.f, 4.f, 5.f, 0.f)) // gloss band 2 (brighter, upper edge)
		[
			SNew(SBox).HeightOverride(H * 0.20f)
			[
				SNew(SBorder).BorderImage(GlassBrush(12.f)).BorderBackgroundColor(FSlateColor(WithAlpha(ShineTint, 0.09f)))
			]
		]
		+ SOverlay::Slot() // sweeping sheen in the quality colour, clipped to the card
		[
			SNew(SBox).Clipping(EWidgetClipping::ClipToBounds).HAlign(HAlign_Left).VAlign(VAlign_Top)
			[
				SNew(SBox).WidthOverride(46.f).HeightOverride(H + 120.f).RenderTransform(Sheen)
				[
					SNew(SImage).Image(DLRoyalSlate::White()).ColorAndOpacity(FSlateColor(WithAlpha(ShineTint, 0.14f)))
				]
			]
		]
		+ SOverlay::Slot().Padding(1.f) // bevel: bright cut edge, quality tinted
		[
			SNew(SBorder).BorderImage(BevelBrush()).BorderBackgroundColor(FSlateColor(WithAlpha(ShineTint, 0.45f)))
		]
		+ SOverlay::Slot().Padding(3.5f) // dark inner edge = thickness
		[
			SNew(SBorder).BorderImage(InnerShadeBrush())
		]
		+ SOverlay::Slot().Padding(FMargin(16.f, 14.f)) // content
		[
			SNew(SBorder).BorderImage(FCoreStyle::Get().GetBrush("NoBorder")).Padding(0.f).ColorAndOpacity(ContentFade)
			[
				Column
			]
		];

	TSharedPtr<SButton> Button;
	TSharedRef<SWidget> Card =
		SNew(SBox).WidthOverride(Look.Size.X).HeightOverride(Look.Size.Y)
		.RenderTransform(Lift)
		[
			SAssignNew(Button, SButton)
			.ButtonStyle(&CardButtonStyle())
			.ContentPadding(FMargin(0.f))
			.IsEnabled(!bPickedState)
			.ToolTipText(Look.Body)
			.OnClicked_Lambda([WeakThis, Action, Index, Name]()
			{
				if (UDLDraftFallbackWidget* W = WeakThis.Get()) { W->HandleAction(Action, Index, Name); }
				return FReply::Handled();
			})
			[
				SNew(SOverlay)
				+ SOverlay::Slot().Padding(FMargin(10.f, 14.f, 2.f, 0.f)) // drop shadow (down right)
				[
					SNew(SBorder).BorderImage(GlassBrush(22.f)).BorderBackgroundColor(ShadowColour)
				]
				+ SOverlay::Slot() // soft halo in the rim colour
				[
					SNew(SBorder).BorderImage(HaloBrush()).BorderBackgroundColor(HaloColour)
				]
				+ SOverlay::Slot().Padding(8.f) // the glass slab, inside the rim
				[
					Glass
				]
				+ SOverlay::Slot().Padding(5.f) // thick quality rim (outline) on top
				[
					SNew(SBorder).BorderImage(RimBrush()).BorderBackgroundColor(RimColour).Visibility(EVisibility::HitTestInvisible)
				]
			]
		];
	*ButtonRef = Button;
	return Card;
}

TSharedRef<SWidget> UDLDraftFallbackWidget::MakeFooterButton(const FText& Label, EDLDraftButtonAction Action, bool bEnabled)
{
	TWeakObjectPtr<UDLDraftFallbackWidget> WeakThis(this);
	return SNew(SBox).Padding(FMargin(8.f, 0.f))
	[
		SNew(SButton)
		.ButtonStyle(&DLRoyalSlate::Button())
		.ContentPadding(FMargin(26.f, 9.f))
		.IsEnabled(bEnabled)
		.OnClicked_Lambda([WeakThis, Action]()
		{
			if (UDLDraftFallbackWidget* W = WeakThis.Get()) { W->HandleAction(Action, INDEX_NONE, NAME_None); }
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Text(Label).Font(DLRoyalSlate::TitleFont(14, 60)).ColorAndOpacity(FSlateColor(DLRoyalSlate::Gold()))
		]
	];
}

TSharedRef<SWidget> UDLDraftFallbackWidget::BuildStage(UDLSkillComponent* Skills, const FDLDraftState& D, EDLDraftStage Stage, FText& OutTitle, FText& OutSubtitle)
{
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	auto SkillName = [Data](FName Skill) { return Data ? Data->GetSkillDisplayName(Skill) : FText::FromName(Skill); };
	OutTitle = FText::Format(LOCTEXT("RTitle", "LEVEL {0}"), D.Level);

	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	switch (Stage)
	{
	case EDLDraftStage::ChooseNewSkill:
	{
		OutSubtitle = LOCTEXT("RSubNew", "Learn a new spell");
		for (int32 i = 0; i < D.SkillChoices.Num(); ++i)
		{
			const FName Skill = D.SkillChoices[i];
			FDLDraftCardLook Look;
			Look.Size = FVector2D(280.f, 400.f);
			Look.Rim = DLRoyalSlate::Purple();
			Look.Foil = 0.5f;
			Look.Top = LOCTEXT("RNewSpell", "NEW SPELL");
			Look.Icon = GetIconBrush(Skill, 72.f);
			Look.IconGlyph = FText::FromString(TEXT("?"));
			Look.Name = SkillName(Skill);
			Look.Badge = UDLSkillLibrary::GetElementBadge(Skills, Skill);
			Look.Rows = UDLSkillLibrary::GetSkillPreviewValues(Skills, Skill);
			Row->AddSlot().AutoWidth().Padding(12.f, 0.f)[ MakeCard(i, Look, EDLDraftButtonAction::ChooseSkill, Skill) ];
		}
		if (D.SkillChoices.Num() == 0)
		{
			// skills_ui: never an empty window. The server found no spell to offer (all pools learned or the skill
			// tables are missing in this build): say so; Later keeps the draft.
			UE_LOG(LogTemp, Warning, TEXT("DLDraftHost: level %d spell draft has no choices (skill tables cooked? pools empty?)."), D.Level);
			Row->AddSlot().AutoWidth().Padding(12.f, 40.f)
			[
				SNew(STextBlock).Text(LOCTEXT("RNoChoices", "No new spell can be offered right now. Press Later; the draft stays stored."))
					.Font(DLRoyalSlate::BodyFont(15, false)).ColorAndOpacity(FSlateColor(DLRoyalSlate::Parchment()))
			];
		}
		break;
	}
	case EDLDraftStage::ChooseTargetSpell:
	{
		OutSubtitle = LOCTEXT("RSubTarget", "Choose the spell to upgrade");
		TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).PreferredSize(1060.f);
		int32 TileIndex = 0;
		auto AddTile = [&](const FDLDraftCardLook& Look, FName Skill)
		{
			Wrap->AddSlot().Padding(8.f)[ MakeCard(TileIndex, Look, EDLDraftButtonAction::ChooseTarget, Skill) ];
			++TileIndex;
		};
		for (int32 i = 0; i < D.SkillChoices.Num(); ++i)
		{
			FDLDraftCardLook Look;
			Look.Size = FVector2D(170.f, 210.f);
			Look.Rim = DLRoyalSlate::Purple();
			Look.Foil = 0.3f;
			Look.Icon = GetIconBrush(D.SkillChoices[i], 64.f);
			Look.IconGlyph = FText::FromString(TEXT("?"));
			Look.Name = SkillName(D.SkillChoices[i]);
			AddTile(Look, D.SkillChoices[i]);
		}
		if (UDLAbilitySettings::Get()->bOfferGeneralCards)
		{
			FDLDraftCardLook Look;
			Look.Size = FVector2D(170.f, 210.f);
			Look.Rim = DLRoyalSlate::Gold();
			Look.Foil = 0.3f;
			Look.IconGlyph = FText::FromString(TEXT("*"));
			Look.Name = LOCTEXT("RGeneral", "General");
			Look.Badge = LOCTEXT("RGeneralSub", "hero-wide cards");
			AddTile(Look, NAME_None);
		}
		return Wrap;
	}
	case EDLDraftStage::ChooseCard:
	{
		const FText Target = D.TargetSkill.IsNone() ? LOCTEXT("RGeneralShort", "General") : SkillName(D.TargetSkill);
		OutSubtitle = D.bRerollUsed
			? FText::Format(LOCTEXT("RSubCardRerolled", "Choose a card for {0}  (rerolled)"), Target)
			: FText::Format(LOCTEXT("RSubCard", "Choose a card for {0}"), Target);
		const FSlateBrush* TargetIcon = GetIconBrush(D.TargetSkill, 72.f);
		for (int32 i = 0; i < D.Cards.Num(); ++i)
		{
			const FDLCardOffer& C = D.Cards[i];
			const FDLCardView V = UDLSkillLibrary::MakeOfferView(this, C, D.TargetSkill);
			FDLDraftCardLook Look;
			Look.bCursed = C.bCursed || C.Quality == EDLCardQuality::Cursed || C.Table == 2;
			Look.Rim = V.QualityColour;
			float Sparkle = 0.f;
			UDLSkillLibrary::GetHoloPreset(Look.bCursed ? EDLCardQuality::Cursed : C.Quality, Look.Foil, Sparkle, Look.Rainbow);
			Look.Top = Look.bCursed
				? FText::Format(LOCTEXT("RTopCursed", "{0}  -  CURSED"), V.QualityName.ToUpper())
				: V.QualityName.ToUpper();
			Look.Icon = TargetIcon;
			Look.IconGlyph = FText::FromString(TEXT("*"));
			Look.Name = V.Name;
			Look.Badge = V.SkillName;
			Look.Body = V.Body;
			if (!D.TargetSkill.IsNone())
			{
				Look.Rows = UDLSkillLibrary::GetCardDeltaValues(Skills, D.TargetSkill, C);
			}
			if (Look.bCursed)
			{
				Look.Footer = C.OwnedStacks > 0
					? FText::Format(LOCTEXT("RFootCursedOwned", "Cursed: optional pick, power with a price. Owned x{0}"), C.OwnedStacks)
					: LOCTEXT("RFootCursed", "Cursed: optional pick, power with a price.");
			}
			else if (C.OwnedStacks > 0)
			{
				Look.Footer = FText::Format(LOCTEXT("RFootOwned", "Owned x{0}  -  this one makes x{1}"), C.OwnedStacks, C.OwnedStacks + 1);
			}
			Row->AddSlot().AutoWidth().Padding(12.f, 0.f)[ MakeCard(i, Look, EDLDraftButtonAction::PickCard, C.CardRow) ];
		}
		break;
	}
	default:
		OutSubtitle = LOCTEXT("RSubNone", "Card draft");
		break;
	}
	return Row;
}

void UDLDraftFallbackWidget::Refresh(UDLSkillComponent* Skills)
{
	if (!Skills || !Host)
	{
		return;
	}
	const FDLDraftState& D = Skills->GetDraft();
	const bool bTargets = bShowTargets && D.Stage == EDLDraftStage::ChooseCard && !D.bRerollUsed;
	FString Sig = FString::Printf(TEXT("%d|%d|%s|%d|%d|%d|"), (int32)D.Stage, D.Level, *D.TargetSkill.ToString(), D.bRerollUsed ? 1 : 0, Skills->GetRerollCrystals(), bTargets ? 1 : 0);
	for (const FName& N : D.SkillChoices) { Sig += N.ToString(); Sig += TEXT(","); }
	for (const FDLCardOffer& C : D.Cards) { Sig += FString::Printf(TEXT("%s:%d:%d:%d:%d;"), *C.CardRow.ToString(), (int32)C.Quality, (int32)C.Table, C.bCursed ? 1 : 0, C.OwnedStacks); }
	if (Sig == Signature && BoundSkills.Get() == Skills)
	{
		return;
	}
	const bool bSameStage = Signature.Len() > 0 && Sig.Left(Sig.Find(TEXT("|"))) == Signature.Left(Signature.Find(TEXT("|")));
	Signature = Sig;
	BoundSkills = Skills;
	bPickSent = false;
	if (!bTargets) { bShowTargets = false; }
	// New cards reveal again; a crystal count change alone (same stage) does not replay the reveal.
	if (!bSameStage || StageOpenTime <= 0.0 || D.Stage == EDLDraftStage::ChooseCard)
	{
		StageOpenTime = DLDraftRoyalPrivate::Now();
	}

	// Keep the old brushes alive until the new tree replaced the old one.
	TArray<TSharedPtr<FSlateBrush>> OldBrushes = MoveTemp(IconBrushes);
	TArray<TObjectPtr<UTexture2D>> OldRefs = MoveTemp(IconRefs);
	IconBrushes.Reset();
	IconRefs.Reset();

	const EDLDraftStage Stage = bTargets ? EDLDraftStage::ChooseTargetSpell : D.Stage;
	FText Title, Subtitle;
	TSharedRef<SWidget> Cards = BuildStage(Skills, D, Stage, Title, Subtitle);

	TSharedRef<SHorizontalBox> Footer = SNew(SHorizontalBox);
	if (Stage == EDLDraftStage::ChooseCard)
	{
		const int32 Crystals = Skills->GetRerollCrystals();
		Footer->AddSlot().AutoWidth()[ MakeFooterButton(FText::Format(LOCTEXT("RReroll", "Reroll  ({0} crystals)"), Crystals), EDLDraftButtonAction::Reroll, !D.bRerollUsed && Crystals > 0) ];
		Footer->AddSlot().AutoWidth()[ MakeFooterButton(LOCTEXT("RBack", "Back"), EDLDraftButtonAction::Back, !D.bRerollUsed) ]; // the reroll locks the target
	}
	Footer->AddSlot().AutoWidth()[ MakeFooterButton(LOCTEXT("RLater", "Later"), EDLDraftButtonAction::Later, true) ];

	TWeakObjectPtr<UDLSkillComponent> WeakSkills(Skills);
	TAttribute<FText> Info = TAttribute<FText>::CreateLambda([WeakSkills]()
	{
		UDLSkillComponent* S = WeakSkills.Get();
		const float Left = S ? S->GetDraftWindowTimeLeft() : 0.f;
		return Left > 0.f
			? FText::Format(LOCTEXT("RInfoCombat", "In combat: this window closes in {0}s. The draft stays stored."), FText::AsNumber(FMath::CeilToInt(Left)))
			: LOCTEXT("RInfo", "The world keeps moving. Later keeps this draft stored with the same offers.");
	});
	TAttribute<FSlateColor> InfoColour = TAttribute<FSlateColor>::CreateLambda([WeakSkills]()
	{
		UDLSkillComponent* S = WeakSkills.Get();
		return FSlateColor((S && S->GetDraftWindowTimeLeft() > 0.f) ? FLinearColor(0.85f, 0.35f, 0.22f, 1.f) : DLRoyalSlate::Dim());
	});

	TSharedRef<SVerticalBox> Column = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			SNew(STextBlock).Text(Title).Font(DLRoyalSlate::TitleFont(30, 220)).ColorAndOpacity(FSlateColor(DLRoyalSlate::GoldBright()))
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 2.f, 0.f, 4.f)
		[
			SNew(STextBlock).Text(Subtitle).Font(DLRoyalSlate::TitleFont(16, 60)).ColorAndOpacity(FSlateColor(DLRoyalSlate::Parchment()))
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 18.f)
		[
			SNew(STextBlock).Text(Info).Font(DLRoyalSlate::BodyFont(12, false)).ColorAndOpacity(InfoColour)
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 14.f, 0.f, 0.f) // room for the hover lift
		[
			Cards
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 22.f, 0.f, 0.f)
		[
			Footer
		];

	const float Scrim = UDLSkillUISettings::Get()->ScrimAlpha;
	FLinearColor ScrimColour = DLRoyalSlate::Scrim();
	ScrimColour.A = Scrim;
	TSharedRef<SWidget> Root =
		SNew(SOverlay).Visibility(EVisibility::SelfHitTestInvisible)
		+ SOverlay::Slot()
		[
			// Light dim; clicks pass through to the game (no pause, drafts are allowed in combat).
			SNew(SImage).Image(DLRoyalSlate::White()).ColorAndOpacity(FSlateColor(ScrimColour)).Visibility(EVisibility::HitTestInvisible)
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 0.f, 60.f))
		[
			DLRoyalSlate::Frame(Column, FMargin(36.f, 26.f, 36.f, 26.f))
		];
	Host->SetContent(Root);
}

// ============================================================================ badge

bool UDLDraftBadgeWidget::Initialize()
{
	const bool bResult = Super::Initialize();
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return bResult;
	}
	using namespace DLDraftHostPrivate;
	UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Root"));
	Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	WidgetTree->RootWidget = Root;

	BadgeButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("BadgeButton"));
	BadgeButton->SetBackgroundColor(FLinearColor(0.45f, 0.32f, 0.10f, 1.f));
	BadgeText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("BadgeText"));
	BadgeText->SetColorAndOpacity(FSlateColor(DLDraftHost_Gold));
	DLDraftHost_SetFontSize(BadgeText, 15);
	BadgeButton->AddChild(BadgeText);
	BadgeButton->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* VS = Root->AddChildToVerticalBox(BadgeButton))
	{
		VS->SetHorizontalAlignment(HAlign_Center);
		VS->SetPadding(FMargin(0.f, UDLSkillUISettings::Get()->BadgeTopOffset, 0.f, 4.f));
	}
	BadgeProxy = NewObject<UDLDraftButtonProxy>(this);
	BadgeProxy->Action = EDLDraftButtonAction::OpenNext;
	BadgeButton->OnClicked.AddDynamic(BadgeProxy, &UDLDraftButtonProxy::HandleClicked);

	ToastText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ToastText"));
	ToastText->SetColorAndOpacity(FSlateColor(DLDraftHost_Parchment));
	ToastText->SetShadowOffset(FVector2D(1.f, 1.f));
	DLDraftHost_SetFontSize(ToastText, 14);
	ToastText->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* VS = Root->AddChildToVerticalBox(ToastText)) { VS->SetHorizontalAlignment(HAlign_Center); }
	return bResult;
}

void UDLDraftBadgeWidget::SetBadge(int32 Count, const FText& KeyLabel, UDLSkillComponent* Skills)
{
	if (!BadgeButton || !BadgeText)
	{
		return;
	}
	if (BadgeProxy) { BadgeProxy->Skills = Skills; }
	if (Count <= 0)
	{
		if (ShownCount != 0) { BadgeButton->SetVisibility(ESlateVisibility::Collapsed); ShownCount = 0; }
		return;
	}
	BadgeButton->SetVisibility(ESlateVisibility::Visible);
	ShownCount = Count;
	BadgeText->SetText(Count > 1
		? FText::Format(LOCTEXT("BadgeN", "Card draft ready  x{0}   [{1}]"), Count, KeyLabel)
		: FText::Format(LOCTEXT("Badge1", "Card draft ready   [{0}]"), KeyLabel));
}

void UDLDraftBadgeWidget::SetToast(const FText& Text)
{
	if (ToastText)
	{
		ToastText->SetText(Text);
		ToastText->SetVisibility(Text.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

// ============================================================================ host

UDLDraftHostComponent::UDLDraftHostComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickInterval = 0.1f;
	SetIsReplicatedByDefault(false);
}

APlayerController* UDLDraftHostComponent::GetLocalPC() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	return (PC && PC->IsLocalController()) ? PC : nullptr;
}

UDLSkillComponent* UDLDraftHostComponent::GetSkills() const
{
	return UDLSkillComponent::FindFor(GetOwner());
}

FText UDLDraftHostComponent::GetOpenKeyLabel() const
{
	const APlayerController* PC = GetLocalPC();
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	if (const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr)
	{
		// skills_ui v2: the draft has its own key (V); K is the Skills and cards window.
		if (Keys->HasMappableRows() && Keys->GetKeyForDevice(TEXT("UI.CardDraft"), false).IsValid())
		{
			const FText Label = Keys->GetPromptText(TEXT("UI.CardDraft"), false);
			if (!Label.IsEmpty())
			{
				return Label;
			}
		}
	}
	const FKey Key = UDLSkillUISettings::Get()->CardDraftKey;
	return Key.IsValid() ? Key.GetDisplayName(false) : LOCTEXT("KeyV", "V");
}

void UDLDraftHostComponent::ShowToast(const FText& Text)
{
	if (Badge)
	{
		Badge->SetToast(Text);
	}
	const UWorld* World = GetWorld();
	ToastUntil = (World ? World->GetRealTimeSeconds() : 0.f) + UDLSkillUISettings::Get()->ToastSeconds;
}

void UDLDraftHostComponent::ToggleDraft()
{
	// skills_ui v2 (Whitie 8 Dec): "skills at K", "K should normally show entire card collection currently on character".
	// K only opens / closes the Skills and cards window; the card draft moved to its own key (ToggleCardDraft, V).
	if (UDLSkillComponent* S = GetSkills())
	{
		if (S->IsDraftOpen())
		{
			S->Server_CloseDraft(); // "Later": stays stored with the same offers (quest/NPC drafts refuse, as before)
		}
	}
	if (UDLPanelsSubsystem* Panels = UDLPanelsSubsystem::GetFor(GetLocalPC()))
	{
		Panels->TogglePanel(EDLPanel::Skills);
	}
}

void UDLDraftHostComponent::ToggleCardDraft()
{
	UDLSkillComponent* S = GetSkills();
	if (!S)
	{
		return;
	}
	if (S->IsDraftOpen())
	{
		S->Server_CloseDraft(); // "Later": the draft stays stored with the same offers
		return;
	}
	const bool bAnyStored = S->GetQueuedDraftCount() > 0 || S->GetPendingRewardCount() > 0;
	if (!bAnyStored)
	{
		ShowToast(LOCTEXT("NoDraft", "No card draft waiting."));
		return;
	}
	// The card window opens over the world: the Skills window steps aside.
	if (UDLPanelsSubsystem* Panels = UDLPanelsSubsystem::GetFor(GetLocalPC()))
	{
		Panels->SetPanelOpen(EDLPanel::Skills, false);
	}
	S->RequestOpenNextDraft(); // refused (combat cooldown, downed): OnDraftNotify shows why
}

void UDLDraftHostComponent::HandleDraftNotify(EDLDraftNotify Kind, int32 QueuedCount, float Seconds)
{
	const FText Key = GetOpenKeyLabel();
	const FText Secs = FText::AsNumber(FMath::CeilToInt(Seconds));
	switch (Kind)
	{
	case EDLDraftNotify::DraftQueued:              ShowToast(FText::Format(LOCTEXT("Queued", "New card draft stored. Press {0} to open it."), Key)); break;
	case EDLDraftNotify::CombatTimeLimit:          ShowToast(FText::Format(LOCTEXT("Limit", "In combat: the draft closes in {0}s."), Secs)); break;
	case EDLDraftNotify::ClosedByCombatLimit:      ShowToast(LOCTEXT("Closed", "Draft closed (combat). It stays stored with the same offers.")); break;
	case EDLDraftNotify::ReopenOnCooldown:         ShowToast(FText::Format(LOCTEXT("Cooldown", "In combat: a draft can open again in {0}s."), Secs)); break;
	case EDLDraftNotify::OpenRefused:              ShowToast(LOCTEXT("Refused", "No card draft can open now.")); break;
	case EDLDraftNotify::CombatEndedDraftsWaiting: ShowToast(FText::Format(LOCTEXT("Waiting", "Fight over: {0} card draft(s) waiting. Press {1}."), QueuedCount, Key)); break;
	default: break;
	}
}

void UDLDraftHostComponent::OpenWindow(UDLSkillComponent* Skills)
{
	APlayerController* PC = GetLocalPC();
	if (!PC || Window)
	{
		return;
	}
	if (!bWindowClassResolved)
	{
		bWindowClassResolved = true;
		const TSoftClassPtr<UUserWidget>& Soft = UDLSkillUISettings::Get()->CardDraftWidgetClass;
		// skills_ui: the WBP is opt-in (bUseCardDraftWBP); by default it is not even loaded.
		UClass* Loaded = (Soft.IsNull() || !UDLSkillUISettings::Get()->bUseCardDraftWBP) ? nullptr : Soft.LoadSynchronous();
		// card_draft_royal: a WBP is used only when it can draw cards (CardClass set). The Royal kit shell has none and
		// would show a full-screen panel with no cards: the C++ Royal card window is used instead.
		const UObject* CDO = Loaded ? Loaded->GetDefaultObject() : nullptr;
		const FObjectPropertyBase* CardProp = Loaded ? FindFProperty<FObjectPropertyBase>(Loaded, TEXT("CardClass")) : nullptr;
		const bool bDrawsCards = CDO && CardProp && CardProp->GetObjectPropertyValue_InContainer(CDO) != nullptr;
		if (Loaded && Loaded->IsChildOf(UDLCardDraftWidget::StaticClass()) && !Loaded->HasAnyClassFlags(CLASS_Abstract) && bDrawsCards)
		{
			WindowClass = Loaded;
		}
		else if (!Soft.IsNull() && UDLSkillUISettings::Get()->bUseCardDraftWBP)
		{
			UE_LOG(LogTemp, Log, TEXT("DLDraftHost: %s is missing, not a UDLCardDraftWidget child or has no CardClass; using the Royal C++ card window."), *Soft.ToString());
		}
	}
	if (WindowClass)
	{
		Window = CreateWidget<UUserWidget>(PC, WindowClass);
	}
	else
	{
		Window = CreateWidget<UDLDraftFallbackWidget>(PC, UDLDraftFallbackWidget::StaticClass());
		if (UDLDraftFallbackWidget* Fallback = Cast<UDLDraftFallbackWidget>(Window))
		{
			Fallback->Refresh(Skills);
		}
	}
	if (!Window)
	{
		return;
	}
	Window->AddToViewport(60);
	// Cards are picked with the mouse: show the cursor while the window is open (restored when it closes).
	if (!PC->bShowMouseCursor)
	{
		bCursorChanged = true;
		PC->SetShowMouseCursor(true);
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
}

void UDLDraftHostComponent::CloseWindow()
{
	if (Window)
	{
		Window->RemoveFromParent();
		Window = nullptr;
	}
	if (bCursorChanged)
	{
		bCursorChanged = false;
		if (APlayerController* PC = GetLocalPC())
		{
			PC->SetShowMouseCursor(false);
			PC->SetInputMode(FInputModeGameOnly());
		}
	}
}

void UDLDraftHostComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	APlayerController* PC = GetLocalPC();
	if (!PC)
	{
		CloseWindow();
		if (Badge) { Badge->SetBadge(0, FText::GetEmpty(), nullptr); }
		return;
	}
	UDLSkillComponent* S = GetSkills();
	if (S != BoundSkills.Get())
	{
		if (UDLSkillComponent* Old = BoundSkills.Get()) { Old->OnDraftNotify.RemoveDynamic(this, &UDLDraftHostComponent::HandleDraftNotify); }
		if (S) { S->OnDraftNotify.AddUniqueDynamic(this, &UDLDraftHostComponent::HandleDraftNotify); }
		BoundSkills = S;
	}
	if (!Badge)
	{
		Badge = CreateWidget<UDLDraftBadgeWidget>(PC, UDLDraftBadgeWidget::StaticClass());
		if (Badge)
		{
			Badge->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			Badge->AddToViewport(20);
		}
	}
	if (ToastUntil > 0.f && GetWorld() && GetWorld()->GetRealTimeSeconds() > ToastUntil)
	{
		ToastUntil = 0.f;
		if (Badge) { Badge->SetToast(FText::GetEmpty()); }
	}
	if (!S)
	{
		if (Badge) { Badge->SetBadge(0, FText::GetEmpty(), nullptr); }
		return;
	}
	const bool bOpen = S->IsDraftOpen();
	int32 Count = S->GetQueuedDraftCount();
	if (Count == 0 && !bOpen)
	{
		Count = S->GetPendingRewardCount();
	}
	if (Badge)
	{
		Badge->SetBadge((UDLSkillUISettings::Get()->bShowDraftBadge && !bOpen) ? Count : 0, GetOpenKeyLabel(), S);
	}
	if (bOpen && !Window)
	{
		OpenWindow(S);
	}
	else if (!bOpen && Window)
	{
		CloseWindow();
	}
	if (UDLDraftFallbackWidget* Fallback = Cast<UDLDraftFallbackWidget>(Window))
	{
		Fallback->Refresh(S);
	}
}

void UDLDraftHostComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	CloseWindow();
	if (Badge)
	{
		Badge->RemoveFromParent();
		Badge = nullptr;
	}
	if (UDLSkillComponent* Old = BoundSkills.Get())
	{
		Old->OnDraftNotify.RemoveDynamic(this, &UDLDraftHostComponent::HandleDraftNotify);
	}
	BoundSkills.Reset();
	Super::EndPlay(Reason);
}

#undef LOCTEXT_NAMESPACE
