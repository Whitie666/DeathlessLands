// DeathlessLands - see header (fix pack hud_menus_help).

#include "HUD/SDLHUDEditPanel.h"
#include "HUD/DLHUDSubsystem.h"
#include "UI/DLRoyalSlateStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Images/SImage.h"

#define LOCTEXT_NAMESPACE "DLHUDEditPanel"

namespace DLHUDEditPanelPrivate
{
	// Same limits as FDLHUDElementLayout::Sanitize (DLHUDLayoutSettings.cpp).
	static constexpr float MinScale = 0.4f;
	static constexpr float MaxScale = 2.5f;
	static constexpr float ScaleStep = 0.05f;

	static FText AnchorName(EDLHUDAnchor A)
	{
		switch (A)
		{
		case EDLHUDAnchor::TopLeft:      return LOCTEXT("TL", "top left");
		case EDLHUDAnchor::TopCenter:    return LOCTEXT("TC", "top centre");
		case EDLHUDAnchor::TopRight:     return LOCTEXT("TR", "top right");
		case EDLHUDAnchor::CenterLeft:   return LOCTEXT("CL", "centre left");
		case EDLHUDAnchor::Center:       return LOCTEXT("C", "centre");
		case EDLHUDAnchor::CenterRight:  return LOCTEXT("CR", "centre right");
		case EDLHUDAnchor::BottomLeft:   return LOCTEXT("BL", "bottom left");
		case EDLHUDAnchor::BottomCenter: return LOCTEXT("BC", "bottom centre");
		default:                         return LOCTEXT("BR", "bottom right");
		}
	}
}

FDLHUDElementLayout SDLHUDEditPanel::Current() const
{
	const UDLHUDSubsystem* H = HUD.Get();
	return H ? H->GetLayout(H->GetSelectedElement()) : FDLHUDElementLayout();
}

void SDLHUDEditPanel::Modify(TFunctionRef<void(FDLHUDElementLayout&)> Fn) const
{
	UDLHUDSubsystem* H = HUD.Get();
	if (!H)
	{
		return;
	}
	const EDLHUDElement E = H->GetSelectedElement();
	FDLHUDElementLayout L = H->GetLayout(E);
	Fn(L);
	L.Sanitize();
	H->SetLayout(E, L, false);   // saved by SAVE (EndEditMode(true)); CANCEL restores the snapshot
}

TSharedRef<SWidget> SDLHUDEditPanel::SmallButton(const FText& Label, TFunction<void()> Action, const FText& Tip)
{
	return SNew(SButton)
		.ButtonStyle(&DLRoyalSlate::SmallButton())
		.IsFocusable(false)   // keyboard focus stays on the HUD root (arrows nudge, Tab cycles)
		.ContentPadding(FMargin(12.f, 4.f))
		.HAlign(HAlign_Center)
		.ToolTipText(Tip)
		.OnClicked_Lambda([Action]() { Action(); return FReply::Handled(); })
		[
			SNew(STextBlock)
			.Text(Label)
			.Font(DLRoyalSlate::BodyFont(11, true, 40))
			.ColorAndOpacity(DLRoyalSlate::Gold())
		];
}

TSharedRef<SWidget> SDLHUDEditPanel::Toggle(const FText& Label, const FText& Tip, bool FDLHUDElementLayout::* Member)
{
	return SNew(SCheckBox)
		.IsFocusable(false)
		.ToolTipText(Tip)
		.IsChecked_Lambda([this, Member]() { return (Current().*Member) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, Member](ECheckBoxState State)
		{
			const bool bOn = State == ECheckBoxState::Checked;
			Modify([Member, bOn](FDLHUDElementLayout& L) { L.*Member = bOn; });
		})
		[
			SNew(STextBlock)
			.Text(Label)
			.Font(DLRoyalSlate::BodyFont(11, false))
			.ColorAndOpacity(DLRoyalSlate::Parchment())
		];
}

void SDLHUDEditPanel::Construct(const FArguments& InArgs)
{
	using namespace DLHUDEditPanelPrivate;
	HUD = InArgs._HUD;
	OnCycle = InArgs._OnCycle;
	NameOf = InArgs._NameOf;

	auto Label = [](const FText& T)
	{
		return SNew(STextBlock).Text(T).Font(DLRoyalSlate::BodyFont(11, true, 60)).ColorAndOpacity(DLRoyalSlate::Gold());
	};
	auto Line = []()
	{
		return SNew(SBox).HeightOverride(1.f).Padding(0.f)
			[
				SNew(SImage).Image(DLRoyalSlate::White()).ColorAndOpacity(DLRoyalSlate::PurpleDim())
			];
	};

	TSharedRef<SVerticalBox> Body = SNew(SVerticalBox)
		// ---- title
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("Title", "EDIT HUD"))
			.Font(DLRoyalSlate::TitleFont(20, 240))
			.ColorAndOpacity(DLRoyalSlate::GoldBright())
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f)[ Line() ]
		// ---- selected part: < name >
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()[ SmallButton(FText::FromString(TEXT("<")), [this]() { if (OnCycle) OnCycle(-1); }, LOCTEXT("PrevTip", "Previous HUD part (Shift+Tab)")) ]
			+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Font(DLRoyalSlate::TitleFont(14, 120))
				.ColorAndOpacity(DLRoyalSlate::Gold())
				.Text_Lambda([this]()
				{
					const UDLHUDSubsystem* H = HUD.Get();
					return (H && NameOf) ? NameOf(H->GetSelectedElement()) : FText::GetEmpty();
				})
			]
			+ SHorizontalBox::Slot().AutoWidth()[ SmallButton(FText::FromString(TEXT(">")), [this]() { if (OnCycle) OnCycle(1); }, LOCTEXT("NextTip", "Next HUD part (Tab)")) ]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 2.f, 0.f, 8.f)
		[
			SNew(STextBlock)
			.Font(DLRoyalSlate::BodyFont(10, false))
			.ColorAndOpacity(DLRoyalSlate::Dim())
			.Text_Lambda([this]()
			{
				const FDLHUDElementLayout L = Current();
				return FText::Format(LOCTEXT("Pos", "X {0}   Y {1}   from {2}"),
					FText::AsNumber(FMath::RoundToInt(L.Position.X)), FText::AsNumber(FMath::RoundToInt(L.Position.Y)), AnchorName(L.Anchor));
			})
		]
		// ---- size
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(SBox).WidthOverride(74.f)[ Label(LOCTEXT("Size", "SIZE")) ]
			]
			+ SHorizontalBox::Slot().AutoWidth()[ SmallButton(FText::FromString(TEXT("-")), [this]() { Modify([](FDLHUDElementLayout& L) { L.Scale -= ScaleStep; }); }) ]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(6.f, 0.f)
			[
				SNew(SSlider)
				.IsFocusable(false)
				.MinValue(MinScale)
				.MaxValue(MaxScale)
				.StepSize(0.01f)
				.SliderBarColor(DLRoyalSlate::PurpleDim())
				.SliderHandleColor(DLRoyalSlate::Gold())
				.Value_Lambda([this]() { return Current().Scale; })
				.OnValueChanged_Lambda([this](float V) { Modify([V](FDLHUDElementLayout& L) { L.Scale = V; }); })
			]
			+ SHorizontalBox::Slot().AutoWidth()[ SmallButton(FText::FromString(TEXT("+")), [this]() { Modify([](FDLHUDElementLayout& L) { L.Scale += ScaleStep; }); }) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(SBox).WidthOverride(48.f)
				[
					SNew(STextBlock)
					.Font(DLRoyalSlate::BodyFont(11, false))
					.ColorAndOpacity(DLRoyalSlate::Parchment())
					.Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("%d %%"), FMath::RoundToInt(Current().Scale * 100.f))); })
				]
			]
		]
		// ---- opacity
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(SBox).WidthOverride(74.f)[ Label(LOCTEXT("Opacity", "OPACITY")) ]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(6.f, 0.f)
			[
				SNew(SSlider)
				.IsFocusable(false)
				.MinValue(0.2f)
				.MaxValue(1.f)
				.StepSize(0.01f)
				.SliderBarColor(DLRoyalSlate::PurpleDim())
				.SliderHandleColor(DLRoyalSlate::Gold())
				.Value_Lambda([this]() { return Current().Opacity; })
				.OnValueChanged_Lambda([this](float V) { Modify([V](FDLHUDElementLayout& L) { L.Opacity = V; }); })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(SBox).WidthOverride(48.f)
				[
					SNew(STextBlock)
					.Font(DLRoyalSlate::BodyFont(11, false))
					.ColorAndOpacity(DLRoyalSlate::Parchment())
					.Text_Lambda([this]() { return FText::FromString(FString::Printf(TEXT("%d %%"), FMath::RoundToInt(Current().Opacity * 100.f))); })
				]
			]
		]
		// ---- options
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 2.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)[ Toggle(LOCTEXT("Show", "Show"), LOCTEXT("ShowTip", "Off hides this part (it stays faded here so you can turn it back on)."), &FDLHUDElementLayout::bVisible) ]
			+ SHorizontalBox::Slot().FillWidth(1.f)[ Toggle(LOCTEXT("Lock", "Lock in place"), LOCTEXT("LockTip", "A locked part cannot be dragged by accident."), &FDLHUDElementLayout::bLocked) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)[ Toggle(LOCTEXT("Combat", "Only in combat"), LOCTEXT("CombatTip", "Hidden while you are out of combat."), &FDLHUDElementLayout::bHideOutOfCombat) ]
			+ SHorizontalBox::Slot().FillWidth(1.f)[ Toggle(LOCTEXT("Frame", "Frame"), LOCTEXT("FrameTip", "The royal frame behind this part."), &FDLHUDElementLayout::bShowFrame) ]
		]
		// ---- reset
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 2.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 4.f, 0.f)
			[
				SmallButton(LOCTEXT("ResetPart", "RESET PART"), [this]() { if (UDLHUDSubsystem* H = HUD.Get()) { H->ResetElement(H->GetSelectedElement()); } })
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(4.f, 0.f)
			[
				SmallButton(LOCTEXT("ResetAll", "RESET ALL"), [this]() { if (UDLHUDSubsystem* H = HUD.Get()) { H->ResetAll(); } })
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(4.f, 0.f, 0.f, 0.f)
			[
				SmallButton(LOCTEXT("MovePanel", "MOVE PANEL"), [this]() { bOnRight = !bOnRight; }, LOCTEXT("MovePanelTip", "Put this panel on the other side of the screen."))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 4.f)[ Line() ]
		// ---- help
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 8.f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Font(DLRoyalSlate::BodyFont(10, false))
			.ColorAndOpacity(DLRoyalSlate::Parchment())
			.Text(LOCTEXT("Help", "Click a part to select it, drag it to move it. Drag its corner gem or use the mouse wheel to resize. Arrows nudge 1 px (Shift: 20 px), Tab picks the next part. Esc saves and closes."))
		]
		// ---- save / cancel
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SButton)
				.ButtonStyle(&DLRoyalSlate::Button())
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ContentPadding(FMargin(14.f, 7.f))
				.OnClicked_Lambda([this]() { if (UDLHUDSubsystem* H = HUD.Get()) { H->EndEditMode(true); } return FReply::Handled(); })
				[
					SNew(STextBlock).Text(LOCTEXT("Save", "SAVE")).Font(DLRoyalSlate::TitleFont(13, 160)).ColorAndOpacity(DLRoyalSlate::GoldBright())
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(4.f, 0.f, 0.f, 0.f)
			[
				SNew(SButton)
				.ButtonStyle(&DLRoyalSlate::Button())
				.IsFocusable(false)
				.HAlign(HAlign_Center)
				.ContentPadding(FMargin(14.f, 7.f))
				.OnClicked_Lambda([this]() { if (UDLHUDSubsystem* H = HUD.Get()) { H->EndEditMode(false); } return FReply::Handled(); })
				[
					SNew(STextBlock).Text(LOCTEXT("Cancel", "CANCEL")).Font(DLRoyalSlate::TitleFont(13, 160)).ColorAndOpacity(DLRoyalSlate::Gold())
				]
			]
		];

	// Panel on the left or right edge, vertically centred; everything around it lets clicks through to the HUD parts.
	ChildSlot
	[
		SNew(SHorizontalBox)
		.Visibility(EVisibility::SelfHitTestInvisible)
		+ SHorizontalBox::Slot()
		.FillWidth(TAttribute<float>::CreateLambda([this]() { return bOnRight ? 1.f : 0.f; }))
		[
			SNew(SSpacer).Visibility(EVisibility::HitTestInvisible)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(40.f, 0.f)
		[
			SNew(SBox)
			.WidthOverride(420.f)
			[
				DLRoyalSlate::Frame(Body, FMargin(28.f, 22.f))
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(TAttribute<float>::CreateLambda([this]() { return bOnRight ? 0.f : 1.f; }))
		[
			SNew(SSpacer).Visibility(EVisibility::HitTestInvisible)
		]
	];
}

#undef LOCTEXT_NAMESPACE
