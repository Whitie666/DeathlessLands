#include "CharacterCreator/SDLCreator.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "CharacterCreator/DLCreatorSave.h"
#include "CharacterCreator/SDLXYPad.h"
#include "UI/DLRoyalSlateStyle.h"   // royal creator look
#include "Core/DLGameData.h"
#include "Game/DLPlayerController.h"
#include "Misc/PackageName.h"
#include "Framework/Application/SlateApplication.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBackgroundBlur.h"   // creator_mesh_hair: glass panels
#include "HAL/IConsoleManager.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Engine/Texture2D.h"   // creator_mesh_hair: hair preview pictures
#include "UnrealClient.h"                    // creator_mesh_hair v7: FScreenshotRequest
#include "Misc/Paths.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/MorphTarget.h"

#define LOCTEXT_NAMESPACE "DLCreator"

// ===================== Style (same palette as the main menu) =====================

namespace DLCreatorStyle
{
	// Royal look (7 Dec): same kit as the Slate menus (UI/DLRoyalSlateStyle.h) instead of the old brown/bronze one.
	const FLinearColor Gold = DLRoyalSlate::GoldBright();
	const FLinearColor Parchment = DLRoyalSlate::Parchment();
	const FLinearColor Dim = DLRoyalSlate::Dim();
	const FLinearColor Bronze = DLRoyalSlate::Purple();

	FSlateFontInfo Font(int32 Size, bool bBold = true, int32 LetterSpacing = 0)
	{
		// Big headings in the Royal title font (Cinzel), everything else in the body font.
		return Size >= 24 ? DLRoyalSlate::TitleFont(Size, LetterSpacing) : DLRoyalSlate::BodyFont(Size, bBold, LetterSpacing);
	}

	const FButtonStyle& Button()
	{
		static const FButtonStyle Style = []()
		{
			// Royal colours, but a tight radius: the creator packs many small buttons in a grid.
			FButtonStyle B;
			// creator_mesh_hair (8 Dec, Whitie "more translucent and modern, with hover effects, retained royal look"):
			// glass buttons. Idle = faint plum glass with a soft purple hairline; hover = lit purple glass with a
			// gold ring; pressed = deeper and brighter.
			B.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.035f, 0.016f, 0.075f, 0.42f), 9.f, DLRoyalSlate::Purple().CopyWithNewOpacity(0.38f), 1.f));
			B.SetHovered(FSlateRoundedBoxBrush(FLinearColor(0.16f, 0.07f, 0.36f, 0.62f), 9.f, Gold, 1.5f));
			B.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.26f, 0.12f, 0.52f, 0.78f), 9.f, FLinearColor(1.f, 0.9f, 0.6f, 1.f), 2.f));
			B.SetNormalPadding(FMargin(0.f));
			B.SetPressedPadding(FMargin(0.f, 1.f, 0.f, -1.f));
			return B;
		}();
		return Style;
	}

	const FButtonStyle& SwatchButton()
	{
		static const FButtonStyle Style = []()
		{
			FButtonStyle B;
			B.SetNormal(FSlateRoundedBoxBrush(FLinearColor::Transparent, 3.f, FLinearColor(0.f, 0.f, 0.f, 0.8f), 1.f));
			B.SetHovered(FSlateRoundedBoxBrush(FLinearColor::Transparent, 3.f, Gold, 2.f));
			B.SetPressed(FSlateRoundedBoxBrush(FLinearColor::Transparent, 3.f, FLinearColor::White, 2.f));
			B.SetNormalPadding(FMargin(2.f));
			B.SetPressedPadding(FMargin(2.f));
			return B;
		}();
		return Style;
	}

	const FSliderStyle& Slider()
	{
		static const FSliderStyle Style = []()
		{
			FSliderStyle S;
			const FSlateRoundedBoxBrush Bar(FLinearColor(0.05f, 0.022f, 0.10f, 0.55f), 2.f, DLRoyalSlate::Purple().CopyWithNewOpacity(0.35f), 1.f);
			const FSlateRoundedBoxBrush BarHot(FLinearColor(0.14f, 0.06f, 0.30f, 0.70f), 2.f, Gold.CopyWithNewOpacity(0.7f), 1.f);
			const FSlateRoundedBoxBrush Thumb(Gold, 7.f, DLRoyalSlate::Plum(), 1.5f, FVector2D(14.f, 14.f));
			const FSlateRoundedBoxBrush ThumbHot(FLinearColor(1.f, 0.9f, 0.6f, 1.f), 7.f, FLinearColor::White, 1.5f, FVector2D(14.f, 14.f));
			S.SetNormalBarImage(Bar);
			S.SetHoveredBarImage(BarHot);
			S.SetDisabledBarImage(Bar);
			S.SetNormalThumbImage(Thumb);
			S.SetHoveredThumbImage(ThumbHot);
			S.SetDisabledThumbImage(Thumb);
			S.SetBarThickness(4.f);
			return S;
		}();
		return Style;
	}

	const FSlateBrush* Panel()
	{
		// Royal window panel (plum fill, purple ring, rounded), slightly see-through so the stage shows behind.
		// creator_mesh_hair: glass. The fill is thin (the stage and the backdrop show through, blurred by Glass()),
		// the royal purple ring stays but as a fine line.
		static const FSlateRoundedBoxBrush Brush(FLinearColor(0.022f, 0.010f, 0.045f, 0.50f), 18.f, DLRoyalSlate::Purple().CopyWithNewOpacity(0.75f), 1.5f);
		return &Brush;
	}

	const FSlateBrush* Inset()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor(0.012f, 0.005f, 0.026f, 0.40f), 9.f, DLRoyalSlate::Purple().CopyWithNewOpacity(0.28f), 1.f);
		return &Brush;
	}

	const FSlateBrush* White() { return DLRoyalSlate::White(); }
	// creator_mesh_hair: the picked hairstyle's card in the preview pane.
	const FSlateBrush* SelectedFrame()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor(0.20f, 0.09f, 0.42f, 0.70f), 9.f, Gold, 2.f);
		return &Brush;
	}
	// A hairstyle card under the pointer.
	const FSlateBrush* HoverFrame()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor(0.12f, 0.05f, 0.27f, 0.55f), 9.f, Gold.CopyWithNewOpacity(0.75f), 1.5f);
		return &Brush;
	}
	// A glass panel: what is behind it is blurred (frosted), then the thin royal panel is drawn on top.
	// dl.Creator.GlassBlur = 0 turns the blur off (the panel alone is still see-through).
	static TAutoConsoleVariable<float> CVarGlassBlur(TEXT("dl.Creator.GlassBlur"), 14.f, TEXT("Blur strength behind the character creator's panels (0 = off)."));
	TSharedRef<SWidget> Glass(const FMargin& Pad, const TSharedRef<SWidget>& Content)
	{
		return SNew(SBackgroundBlur)
			.BlurStrength_Lambda([]() { return CVarGlassBlur.GetValueOnGameThread(); })
			.CornerRadius(FVector4(18.f, 18.f, 18.f, 18.f))
			.bApplyAlphaToBlur(true)
			.Padding(FMargin(0.f))
			[
				SNew(SBorder).BorderImage(Panel()).Padding(Pad)
				[
					Content
				]
			];
	}

	const FEditableTextBoxStyle& TextBox() { return DLRoyalSlate::TextBox(); }

	// Colour maths on the stored sRGB bytes (what the player sees), not on linear light.
	FVector ToHSV(const FColor& C)
	{
		const FLinearColor Hsv = FLinearColor(C.R / 255.f, C.G / 255.f, C.B / 255.f).LinearRGBToHSV();
		return FVector(Hsv.R, Hsv.G, Hsv.B);
	}

	FColor FromHSV(const FVector& Hsv)
	{
		const FLinearColor Rgb = FLinearColor((float)Hsv.X, (float)Hsv.Y, (float)Hsv.Z).HSVToLinearRGB();
		return FColor(
			(uint8)FMath::Clamp(FMath::RoundToInt(Rgb.R * 255.f), 0, 255),
			(uint8)FMath::Clamp(FMath::RoundToInt(Rgb.G * 255.f), 0, 255),
			(uint8)FMath::Clamp(FMath::RoundToInt(Rgb.B * 255.f), 0, 255));
	}

	FLinearColor Display(const FColor& C)
	{
		return FLinearColor::FromSRGBColor(C);
	}
}

using namespace DLCreatorStyle;

// ===================== Construction =====================

// ---------- creator_mesh_hair v7: in-game hair shots ----------
namespace DLHairShots
{
	TWeakPtr<SDLCreator> GCreator;
	FAutoConsoleCommand GCommand(TEXT("dl.Creator.HairShots"),
		TEXT("Creator open: screenshot every mesh hair (as made + with options) to Saved/HairShots. Arg: F, M or FM (default)."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (TSharedPtr<SDLCreator> Creator = GCreator.Pin())
			{
				Creator->StartHairShots(Args.Num() > 0 ? Args[0] : FString(TEXT("FM")));
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("MeshHairShot: open the character creator first"));
			}
		}));
}

void SDLCreator::StartHairShots(const FString& Sexes)
{
	if (HairShotTicker.IsValid())
	{
		return;
	}
	HairShotQueue.Reset();
	const TArray<DLCreator::FGroomStyle>& All = DLCreator::GetGroomStyles();
	for (const bool bFemale : { true, false })
	{
		if (!Sexes.Contains(bFemale ? TEXT("F") : TEXT("M")))
		{
			continue;
		}
		for (int32 i = 0; i < All.Num(); ++i)
		{
			if (All[i].IsMeshHair() && !All[i].bHidden)
			{
				HairShotQueue.Add({ i, bFemale, false });
				HairShotQueue.Add({ i, bFemale, true });
			}
		}
	}
	HairShotSaved = Working;
	HairShotIndex = 0;
	bHairShotArmed = false;
	HairShotWait = 0.5f;
	if (Stage.IsValid())
	{
		Stage->SetView(EDLCreatorView::Face);
	}
	UE_LOG(LogTemp, Display, TEXT("MeshHairShot: %d shots to %s"), HairShotQueue.Num(), *(FPaths::ProjectSavedDir() / TEXT("HairShots")));
	HairShotTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SDLCreator::TickHairShots), 0.f);
}

bool SDLCreator::TickHairShots(float DeltaTime)
{
	if (HairShotWait > 0.f)
	{
		HairShotWait -= DeltaTime;
		return true;
	}
	if (!HairShotQueue.IsValidIndex(HairShotIndex))
	{
		Working = HairShotSaved;
		Refresh(EDLCreatorChange::All);
		HairShotTicker.Reset();
		UE_LOG(LogTemp, Display, TEXT("MeshHairShot: DONE"));
		return false;
	}
	const FHairShot& Shot = HairShotQueue[HairShotIndex];
	const TArray<DLCreator::FGroomStyle>& All = DLCreator::GetGroomStyles();
	if (!bHairShotArmed)
	{
		if (Working.bFemale != Shot.bFemale)
		{
			Working.bFemale = Shot.bFemale;
			Refresh(EDLCreatorChange::All);
		}
		ApplyHairStyle(Shot.Style);
		if (Shot.bOptions)
		{
			for (uint8& Length : Working.HairPartLength)
			{
				Length = 90;   // ~40%
			}
			Working.HairThickness = 255;
			Working.HairPartsHidden = 1;   // first part (usually the fringe)
			Working.SetHairPartColor(1, FColor(200, 30, 30));
			Refresh(EDLCreatorChange::Hair);
			Refresh(EDLCreatorChange::Colors);
		}
		if (Stage.IsValid())
		{
			Stage->SetView(EDLCreatorView::Face);
		}
		bHairShotArmed = true;
		HairShotWait = 1.2f;   // load, stream textures, settle the camera
		return true;
	}
	const FString Name = All.IsValidIndex(Shot.Style) && All[Shot.Style].Name ? All[Shot.Style].Name : TEXT("?");
	const FString File = FPaths::ProjectSavedDir() / TEXT("HairShots") / FString::Printf(TEXT("%s_%s%s.png"), *Name, Shot.bFemale ? TEXT("F") : TEXT("M"), Shot.bOptions ? TEXT("_opt") : TEXT(""));
	FScreenshotRequest::RequestScreenshot(File, false, false);
	if (!Shot.bOptions && Stage.IsValid())
	{
		TArray<USkeletalMeshComponent*> Comps;
		Stage->GetComponents(Comps);
		for (const USkeletalMeshComponent* Comp : Comps)
		{
			if (Comp && Comp->ComponentHasTag(TEXT("DLMeshHair")))
			{
				const USkeletalMesh* Asset = Comp->GetSkeletalMeshAsset();
				int32 NumLen = 0;
				bool bVolume = false;
				if (Asset)
				{
					for (const UMorphTarget* MT : Asset->GetMorphTargets())
					{
						const FString MN = MT ? MT->GetName() : FString();
						NumLen += MN.StartsWith(TEXT("DLH_Len_")) ? 1 : 0;
						bVolume |= MN == TEXT("DLH_Volume");
					}
				}
				UE_LOG(LogTemp, Display, TEXT("MeshHairShot %s %s: mesh %s, %d morph targets, %d length, volume %s, %d slots, LOD %d"),
					*Name, Shot.bFemale ? TEXT("F") : TEXT("M"), Asset ? *Asset->GetName() : TEXT("NONE"), Asset ? Asset->GetMorphTargets().Num() : 0,
					NumLen, bVolume ? TEXT("yes") : TEXT("NO"), Comp->GetNumMaterials(), Comp->GetPredictedLODLevel());
			}
		}
	}
	bHairShotArmed = false;
	++HairShotIndex;
	HairShotWait = 0.4f;
	return true;
}

void SDLCreator::Construct(const FArguments& InArgs)
{
	DLHairShots::GCreator = SharedThis(this);   // creator_mesh_hair v7: dl.Creator.HairShots
	Owner = InArgs._Owner;
	Stage = InArgs._Stage;
	Mode = InArgs._Mode;
	WaitSeconds = InArgs._WaitSeconds;
	OpenedAt = FPlatformTime::Seconds();

	const UDLCreatorSave* Save = DLCreator::GetSave();
	if (IsMirror() && InArgs._StartLook.IsSet())
	{
		// The mirror shows the hero as they stand in town.
		Working = InArgs._StartLook.GetValue();
		Original = Working;
	}
	else
	{
		// Open with the last look that was edited, so making the next hero after a death is quick.
		if (!Save || !FDLAppearance::Decode(Save->LastEditedEncoded, Working))
		{
			Working = FDLAppearance::MakeDefault(true);
		}
		if (Mode == EDLCreatorMode::NewHero || (Save && !Save->bCurrentAlive))
		{
			Working.Name.Reset(); // the dead keep their names
		}
	}
	// MetaHuman hero bodies have strand beards; the older bodies keep the beard and mustache pieces.
	bHumanBodies = FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(FString(DLCreator::GetHumanBodyMeshPath(true))));

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.f, 22.f, 0.f, 0.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text(IsMirror() ? LOCTEXT("MirrorTitle", "THE MIRROR")
					: (Mode == EDLCreatorMode::NewHero ? LOCTEXT("NewHeroTitle", "A NEW HERO RISES") : LOCTEXT("Title", "FORGE YOUR HERO")))
				.Font(Font(26, true, 320))
				.ColorAndOpacity(Gold)
				.ShadowOffset(FVector2D(2.f, 2.f))
				.ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.9f))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 4.f, 0.f, 0.f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { return GetSubtitle(); })
				.Font(Font(10, false, 200))
				.ColorAndOpacity(Dim)
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Fill).Padding(28.f, 28.f, 0.f, 28.f)
		[
			SNew(SBox).Visibility_Lambda([this]() { return bUIHidden ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible; })
			[
				BuildLeftPanel()
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(0.f, 0.f, 28.f, 0.f)
		[
			SNew(SBox).Visibility_Lambda([this]() { return bUIHidden ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible; })
			[
				BuildRightPanel()
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, 28.f)
		[
			SNew(SBox).Visibility_Lambda([this]() { return bUIHidden ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible; })
			[
				BuildBottomBar()
			]
		]
		// HIDE UI: only this small button stays (any key brings the panels back too).
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(28.f, 0.f, 0.f, 28.f)
		[
			SNew(SBox).Visibility_Lambda([this]() { return bUIHidden ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				Button(LOCTEXT("ShowUI", "SHOW UI"), [this]() { bUIHidden = false; }, nullptr, 9, FMargin(10.f, 6.f))
			]
		]
	];

	Working.Accessories = 0; // older saved looks and presets: accessories are Helmet items now
	Refresh(EDLCreatorChange::All);
	// Undo / redo: the look as opened is the first step; settled changes are added by TickHistory.
	ResetHistory();
	RegisterActiveTimer(0.1f, FWidgetActiveTimerDelegate::CreateSP(this, &SDLCreator::TickHistory));
	if (IsMirror())
	{
		ShowTab(TabHair);
	}
}

FText SDLCreator::GetSubtitle() const
{
	if (IsMirror())
	{
		return LOCTEXT("MirrorSub", "Hair, beard, brows, eyes and makeup. The rest of you is set in stone.");
	}
	if (Mode == EDLCreatorMode::NewHero && WaitSeconds > 0.f)
	{
		const int32 Left = FMath::Max(0, FMath::CeilToInt(WaitSeconds - (float)(FPlatformTime::Seconds() - OpenedAt)));
		return FText::Format(LOCTEXT("NewHeroSub", "Death is permanent. Make this one count.   A random hero rises in {0} s."), FText::AsNumber(Left));
	}
	return LOCTEXT("Sub", "Death is permanent. Make this one count.");
}

void SDLCreator::Refresh(EDLCreatorChange Change)
{
	if (Stage.IsValid())
	{
		Stage->ShowAppearance(Working, Change);
	}
}

void SDLCreator::ShowTab(int32 Index)
{
	ActiveTab = Index;
	if (Tabs.IsValid())
	{
		Tabs->SetActiveWidgetIndex(Index);
	}
	if (Stage.IsValid())
	{
		// The mirror's eye tab (the skin tab without the skin) is a face view too, and so is makeup.
		const bool bFace = Index == TabFace || Index == TabHair || Index == TabMakeup || (IsMirror() && Index == TabSkin);
		Stage->SetView(bFace ? EDLCreatorView::Face : EDLCreatorView::Body);
	}
}

void SDLCreator::ScrollHairTab(float Offset)
{
	if (HairScroll.IsValid())
	{
		HairScroll->SetScrollOffset(Offset);
	}
}

// ===================== Building blocks =====================

TSharedRef<SWidget> SDLCreator::Button(const FText& Label, TFunction<void()> OnClick, TFunction<bool()> IsActive, int32 FontSize, FMargin Padding)
{
	// The style of a Slate button is fixed, so the "this is the current choice" look is a border drawn inside it.
	static const FSlateRoundedBoxBrush ActiveBrush(FLinearColor(0.20f, 0.09f, 0.42f, 0.72f), 9.f, Gold, 2.f);
	static const FSlateColorBrush NoBrush(FLinearColor::Transparent);
	// creator_mesh_hair: hover effect. The glass lights up (button style) and the label turns bright gold.
	// The label is built before the button exists, so it reads the button through a holder filled in afterwards.
	const TSharedRef<TWeakPtr<SButton>> Hot = MakeShared<TWeakPtr<SButton>>();
	const TSharedRef<SButton> Result = SNew(SButton)
		.ButtonStyle(&DLCreatorStyle::Button())
		.ContentPadding(FMargin(0.f))
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
		[
			SNew(SBorder)
			.BorderImage_Lambda([IsActive]() -> const FSlateBrush* { if (IsActive && IsActive()) { return &ActiveBrush; } return &NoBrush; })
			.Padding(Padding)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Label)
				.Font(Font(FontSize, true, 90))
				.ColorAndOpacity_Lambda([IsActive, Hot]()
				{
					if (IsActive && IsActive()) { return FSlateColor(FLinearColor::White); }
					const TSharedPtr<SButton> B = Hot->Pin();
					return FSlateColor((B.IsValid() && B->IsHovered()) ? FLinearColor(1.f, 0.88f, 0.55f, 1.f) : Parchment);
				})
			]
		];
	*Hot = Result;
	return Result;
}

TSharedRef<SWidget> SDLCreator::Header(const FString& Label)
{
	return SNew(SBox).Padding(FMargin(0.f, 12.f, 0.f, 5.f))
		[
			SNew(STextBlock)
			.Text(DLLoc::T(Label))   // localization_sk
			.Font(Font(10, true, 220))
			.ColorAndOpacity(Gold * FLinearColor(1.f, 1.f, 1.f, 0.85f))
		];
}

TSharedRef<SWidget> SDLCreator::SliderRow(const FString& Label, TFunction<float()> Get, TFunction<void(float)> Set, float Min, float Max)
{
	return SNew(SBox).Padding(FMargin(0.f, 2.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(128.f)
				[
					SNew(STextBlock)
					.Text(DLLoc::T(Label))   // localization_sk
					.Font(Font(10, false))
					.ColorAndOpacity(Parchment)
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(SSlider)
				.Style(&DLCreatorStyle::Slider())
				.MinValue(Min)
				.MaxValue(Max)
				.MouseUsesStep(false)
				.Value_Lambda([Get]() { return Get(); })
				.OnValueChanged_Lambda([Set](float V) { Set(V); })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(44.f).HAlign(HAlign_Right)
				[
					SNew(STextBlock)
					.Text_Lambda([Get, Min, Max]()
					{
						// Shown as 0..100 whatever the real range is.
						const float T = (Get() - Min) / FMath::Max(Max - Min, KINDA_SMALL_NUMBER);
						return FText::AsNumber(FMath::RoundToInt(T * 100.f));
					})
					.Font(Font(10))
					.ColorAndOpacity(Dim)
				]
			]
		];
}

TSharedRef<SWidget> SDLCreator::ByteSliderRow(const FString& Label, TFunction<uint8()> Get, TFunction<void(uint8)> Set)
{
	return SliderRow(Label,
		[Get]() { return (float)Get(); },
		[Get, Set](float V)
		{
			const uint8 Byte = (uint8)FMath::Clamp(FMath::RoundToInt(V), 0, 255);
			if (Byte != Get())
			{
				Set(Byte);
			}
		}, 0.f, 255.f);
}

TSharedRef<SWidget> SDLCreator::FacePad(EDLFaceSlider X, EDLFaceSlider Y, const FText& XCaption, const FText& YCaption)
{
	auto LabelOf = [](EDLFaceSlider Slider) -> FString
	{
		for (const DLCreator::FFaceSliderInfo& Info : DLCreator::GetFaceSliders())
		{
			if (Info.Slider == Slider)
			{
				return Info.Label;
			}
		}
		return FString();
	};
	// Shown 0..100 like the sliders.
	auto Percent = [this](EDLFaceSlider Slider) { return FText::AsNumber(FMath::RoundToInt((Working.GetFace(Slider) + 1.f) * 50.f)); };
	auto ValueLine = [Percent](const FText& Axis, const FString& Label, EDLFaceSlider Slider) -> TSharedRef<SWidget>
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(Axis).Font(Font(8, true, 120)).ColorAndOpacity(Dim)
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f)
				[
					SNew(STextBlock).Text(DLLoc::T(Label)).Font(Font(10, false)).ColorAndOpacity(Parchment)   // localization_sk
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(STextBlock).Text_Lambda([Percent, Slider]() { return Percent(Slider); }).Font(Font(10)).ColorAndOpacity(Dim)
				]
			];
	};

	return SNew(SBox).Padding(FMargin(0.f, 4.f, 0.f, 8.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
			[
				SNew(SDLXYPad)
				.Size(140.f)
				.ToolTipText(LOCTEXT("PadTip", "Drag the dot to change both at once. Double-click to centre it."))
				.ValueGetter([this, X, Y]() { return FVector2D(Working.GetFace(X), Working.GetFace(Y)); })
				.ValueSetter([this, X, Y](FVector2D V)
				{
					Working.SetFace(X, (float)V.X);
					Working.SetFace(Y, (float)V.Y);
					Refresh(EDLCreatorChange::Sliders);
				})
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(12.f, 0.f, 0.f, 0.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ ValueLine(XCaption, LabelOf(X), X) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)[ ValueLine(YCaption, LabelOf(Y), Y) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("PadHint", "Double-click the pad to centre."))
					.Font(Font(8, false))
					.ColorAndOpacity(Dim)
					.AutoWrapText(true)
				]
			]
		];
}

void SDLCreator::OnEyesChanged()
{
	Refresh(EDLCreatorChange::Colors);
	if (Stage.IsValid() && Stage->GetView() != EDLCreatorView::Face)
	{
		Stage->SetView(EDLCreatorView::Face); // eyes are too small to judge from the body view
	}
}

TSharedRef<SWidget> SDLCreator::ColorEditor(TFunction<FColor()> Get, TFunction<void(FColor)> Set, const TArray<FColor>& Swatches)
{
	// Hue is kept here so it survives passing through grey or black.
	struct FState
	{
		FVector Hsv = FVector::ZeroVector;
		FColor Last = FColor(0, 0, 0, 0);
	};
	TSharedRef<FState> State = MakeShared<FState>();
	auto Sync = [State, Get]()
	{
		const FColor Now = Get();
		if (Now != State->Last)
		{
			State->Last = Now;
			State->Hsv = ToHSV(Now);
		}
	};
	auto Push = [State, Set]()
	{
		State->Last = FromHSV(State->Hsv);
		Set(State->Last);
	};

	TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4.f, 4.f));
	for (const FColor& Swatch : Swatches)
	{
		Wrap->AddSlot()
		[
			SNew(SButton)
			.ButtonStyle(&SwatchButton())
			.ContentPadding(FMargin(0.f))
			.OnClicked_Lambda([Set, Swatch]() { Set(Swatch); return FReply::Handled(); })
			[
				SNew(SBox).WidthOverride(26.f).HeightOverride(26.f)
				[
					SNew(SImage).Image(White()).ColorAndOpacity(Display(Swatch))
				]
			]
		];
	}

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 10.f, 0.f)
			[
				SNew(SBorder).BorderImage(Inset()).Padding(3.f)
				[
					SNew(SBox).WidthOverride(46.f).HeightOverride(46.f)
					[
						SNew(SImage).Image(White()).ColorAndOpacity_Lambda([Get]() { return FSlateColor(Display(Get())); })
					]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SliderRow(TEXT("Hue"), [State, Sync]() { Sync(); return (float)State->Hsv.X; }, [State, Sync, Push](float V) { Sync(); State->Hsv.X = V; Push(); }, 0.f, 359.f)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SliderRow(TEXT("Saturation"), [State, Sync]() { Sync(); return (float)State->Hsv.Y; }, [State, Sync, Push](float V) { Sync(); State->Hsv.Y = V; Push(); }, 0.f, 1.f)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SliderRow(TEXT("Brightness"), [State, Sync]() { Sync(); return (float)State->Hsv.Z; }, [State, Sync, Push](float V) { Sync(); State->Hsv.Z = V; Push(); }, 0.f, 1.f)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
		[
			Wrap
		];
}

// ===================== Panels =====================

TSharedRef<SWidget> SDLCreator::BuildLeftPanel()
{
	// Index = switcher slot (TabBody .. TabMakeup). MAKEUP is last so the older indices did not move.
	static const TCHAR* TabNames[] = { TEXT("BODY"), TEXT("FACE"), TEXT("HAIR"), TEXT("SKIN"), TEXT("WEAPON"), TEXT("PRESETS"), TEXT("MAKEUP") };
	// Seven tabs do not fit one row of the 450 wide panel: four per row.
	TSharedRef<SUniformGridPanel> TabGrid = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	int32 Cell = 0;
	for (int32 i = 0; i < UE_ARRAY_COUNT(TabNames); ++i)
	{
		if (IsMirror() && i != TabHair && i != TabSkin && i != TabMakeup)
		{
			continue; // the mirror: hair, eyes and makeup only
		}
		const FText Label = IsMirror() && i == TabSkin ? LOCTEXT("EyesTab", "EYES") : DLLoc::T(TabNames[i]);   // localization_sk
		TabGrid->AddSlot(Cell % 4, Cell / 4)
		[
			Button(Label, [this, i]() { ShowTab(i); }, [this, i]() { return ActiveTab == i; }, 10, FMargin(4.f, 8.f))
		];
		++Cell;
	}

	return SNew(SBox).WidthOverride(450.f)
		[
			Glass(FMargin(18.f, 16.f),
			
				SNew(SVerticalBox)
				// Sex (not at the mirror) and the light.
				+ SVerticalBox::Slot().AutoHeight()
				[
					BuildTopControls()
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 10.f)
				[
					TabGrid
				]
				+ SVerticalBox::Slot().FillHeight(1.f)
				[
					SAssignNew(Tabs, SWidgetSwitcher)
					+ SWidgetSwitcher::Slot()[ BuildBodyTab() ]
					+ SWidgetSwitcher::Slot()[ BuildFaceTab() ]
					+ SWidgetSwitcher::Slot()[ BuildHairTab() ]
					+ SWidgetSwitcher::Slot()[ BuildSkinTab() ]
					+ SWidgetSwitcher::Slot()[ BuildArchetypeTab() ]
					+ SWidgetSwitcher::Slot()[ BuildPresetsTab() ]
					+ SWidgetSwitcher::Slot()[ BuildMakeupTab() ]
				]
			)
		];
}

TSharedRef<SWidget> SDLCreator::BuildTopControls()
{
	// Lighting of the room: purely for looking, never saved.
	static const TCHAR* LightNames[ADLCreatorStage::NumLightPresets] = { TEXT("STUDIO"), TEXT("DUSK"), TEXT("MOON") };
	TSharedRef<SHorizontalBox> LightRow = SNew(SHorizontalBox);
	LightRow->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(2.f, 0.f, 8.f, 0.f)
	[
		SNew(STextBlock).Text(LOCTEXT("Light", "LIGHT")).Font(Font(9, true, 200)).ColorAndOpacity(Gold)
	];
	for (int32 i = 0; i < ADLCreatorStage::NumLightPresets; ++i)
	{
		LightRow->AddSlot().FillWidth(1.f).Padding(2.f, 0.f)
		[
			Button(DLLoc::T(LightNames[i]),   // localization_sk
				[this, i]() { if (Stage.IsValid()) { Stage->SetLightPreset(i); } },
				[this, i]() { return Stage.IsValid() && Stage->GetLightPreset() == i; }, 8, FMargin(2.f, 6.f))
		];
	}

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				.Visibility(IsMirror() ? EVisibility::Collapsed : EVisibility::Visible)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(2.f, 0.f)
				[
					Button(LOCTEXT("Female", "FEMALE"), [this]() { Working.bFemale = true; Refresh(EDLCreatorChange::All); }, [this]() { return Working.bFemale; }, 12, FMargin(8.f, 10.f))
				]
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(2.f, 0.f)
				[
					Button(LOCTEXT("Male", "MALE"), [this]() { Working.bFemale = false; Refresh(EDLCreatorChange::All); }, [this]() { return !Working.bFemale; }, 12, FMargin(8.f, 10.f))
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, IsMirror() ? 0.f : 10.f, 0.f, 0.f)
			[
				LightRow
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10.f, 0.f, 2.f, 0.f)
		[
			// Where the key light stands: drag around the hero, up and down. Double-click: back to the preset.
			SNew(SDLXYPad)
			.Size(90.f)
			.ToolTipText(LOCTEXT("LightTip", "Drag to move the light around the hero. Double-click to put it back."))
			.ValueGetter([this]() { return Stage.IsValid() ? Stage->GetLightOffset() : FVector2D::ZeroVector; })
			.ValueSetter([this](FVector2D V) { if (Stage.IsValid()) { Stage->SetLightOffset(V); } })
		];
}

TSharedRef<SWidget> SDLCreator::BuildBodyTab()
{
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	const TCHAR* LastGroup = nullptr;
	for (const DLCreator::FSliderInfo& Info : DLCreator::GetSliders())
	{
		if (Info.Slider == EDLBodySlider::Jiggle)
		{
			continue; // No jiggle slider in the creator; every hero uses the same fixed strength
		}
		if (!LastGroup || FCString::Strcmp(LastGroup, Info.Group) != 0)
		{
			Rows->AddSlot().AutoHeight()[ Header(Info.Group) ];
			LastGroup = Info.Group;
		}
		const EDLBodySlider Slider = Info.Slider;
		Rows->AddSlot().AutoHeight()
		[
			SliderRow(Info.Label,
				[this, Slider]() { return Working.GetSlider(Slider); },
				[this, Slider](float V) { Working.SetSlider(Slider, V); Refresh(EDLCreatorChange::Sliders); })
		];
	}
	Rows->AddSlot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)
	[
		Button(LOCTEXT("ResetBody", "RESET BODY"), [this]()
		{
			for (int32 i = 0; i < (int32)EDLBodySlider::Count; ++i)
			{
				Working.SetSlider((EDLBodySlider)i, 0.f);
			}
			Refresh(EDLCreatorChange::Sliders);
		})
	];
	return SNew(SScrollBox) + SScrollBox::Slot().Padding(FMargin(0.f, 0.f, 12.f, 0.f))[ Rows ];
}

TSharedRef<SWidget> SDLCreator::BuildFaceTab()
{
	// Pick a region, then sculpt it. Every slider is a morph baked from the MetaHuman face model, so they mix smoothly.
	TSharedRef<SUniformGridPanel> Regions = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	const TArray<const TCHAR*>& RegionNames = DLCreator::GetFaceRegions();
	for (int32 r = 0; r < RegionNames.Num(); ++r)
	{
		Regions->AddSlot(r % 4, r / 4)
		[
			Button(DLLoc::T(RegionNames[r]), [this, r]() { FaceRegion = r; }, [this, r]() { return FaceRegion == r; }, 9, FMargin(4.f, 7.f))   // localization_sk
		];
	}

	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	// Ready-made faces to start from.
	TSharedRef<SUniformGridPanel> Presets = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	const TArray<DLCreator::FFacePreset>& FacePresets = DLCreator::GetFacePresets();
	for (int32 p = 0; p < FacePresets.Num(); ++p)
	{
		Presets->AddSlot(p % 4, p / 4)
		[
			Button(DLLoc::T(FacePresets[p].Label), [this, p]()   // localization_sk
			{
				const TArray<DLCreator::FFacePreset>& All = DLCreator::GetFacePresets();
				if (!All.IsValidIndex(p))
				{
					return;
				}
				for (int32 i = 0; i < (int32)EDLFaceSlider::Count; ++i)
				{
					if (DLCreator::IsSculptFace(i))
					{
						Working.SetFace((EDLFaceSlider)i, 0.f);
					}
				}
				for (const TPair<EDLFaceSlider, float>& Value : All[p].Values)
				{
					Working.SetFace(Value.Key, Value.Value);
				}
				Refresh(EDLCreatorChange::Sliders);
			}, nullptr, 9, FMargin(4.f, 7.f))
		];
	}
	Rows->AddSlot().AutoHeight()[ Header(TEXT("PRESET FACES")) ];
	Rows->AddSlot().AutoHeight()[ Presets ];
	Rows->AddSlot().AutoHeight()[ Header(TEXT("REGION")) ];
	Rows->AddSlot().AutoHeight()[ Regions ];
	// Paired sliders that read best on one XY pad. The pad replaces their two sliders. Dot right / up raises the slider;
	// the captions say what that does to the face (low end first), since "up" on the pad is not always "up" on the face
	// (a longer nose or chin reaches down, a bigger ear just grows).
	struct FPadPair
	{
		const TCHAR* Region;
		EDLFaceSlider X;
		EDLFaceSlider Y;
		FText XCaption;
		FText YCaption;
	};
	const FPadPair PadPairs[] =
	{
		{ TEXT("EYES"),       EDLFaceSlider::EyeSpacing, EDLFaceSlider::EyeHeight,
			LOCTEXT("PadEyesX", "CLOSER - WIDER APART"), LOCTEXT("PadEyesY", "LOWER - HIGHER") },
		{ TEXT("BROWS"),      EDLFaceSlider::BrowAngle,  EDLFaceSlider::BrowHeight,
			LOCTEXT("PadBrowsX", "LESS - MORE ANGLE"), LOCTEXT("PadBrowsY", "LOWER - HIGHER") },
		{ TEXT("NOSE"),       EDLFaceSlider::NoseWidth,  EDLFaceSlider::NoseLength,
			LOCTEXT("PadNoseX", "NARROWER - WIDER"), LOCTEXT("PadNoseY", "SHORTER - LONGER") },
		{ TEXT("MOUTH"),      EDLFaceSlider::MouthWidth, EDLFaceSlider::MouthHeight,
			LOCTEXT("PadMouthX", "NARROWER - WIDER"), LOCTEXT("PadMouthY", "LOWER - HIGHER") },
		{ TEXT("JAW & CHIN"), EDLFaceSlider::ChinWidth,  EDLFaceSlider::ChinLength,
			LOCTEXT("PadChinX", "NARROWER - WIDER"), LOCTEXT("PadChinY", "SHORTER - LONGER") },
		{ TEXT("EARS"),       EDLFaceSlider::EarAngle,   EDLFaceSlider::EarSize,
			LOCTEXT("PadEarsX", "FLATTER - STICKING OUT"), LOCTEXT("PadEarsY", "SMALLER - BIGGER") },
	};
	for (int32 r = 0; r < RegionNames.Num(); ++r)
	{
		TSharedRef<SVerticalBox> Group = SNew(SVerticalBox).Visibility_Lambda([this, r]() { return FaceRegion == r ? EVisibility::Visible : EVisibility::Collapsed; });
		Group->AddSlot().AutoHeight()[ Header(RegionNames[r]) ];
		const FPadPair* Pad = nullptr;
		for (const FPadPair& Pair : PadPairs)
		{
			if (FCString::Strcmp(Pair.Region, RegionNames[r]) == 0)
			{
				Pad = &Pair;
				break;
			}
		}
		if (Pad)
		{
			Group->AddSlot().AutoHeight()[ FacePad(Pad->X, Pad->Y, Pad->XCaption, Pad->YCaption) ];
		}
		for (const DLCreator::FFaceSliderInfo& Info : DLCreator::GetFaceSliders())
		{
			if (FCString::Strcmp(Info.Region, RegionNames[r]) != 0)
			{
				continue;
			}
			if (Pad && (Info.Slider == Pad->X || Info.Slider == Pad->Y))
			{
				continue; // on the pad
			}
			const EDLFaceSlider Slider = Info.Slider;
			Group->AddSlot().AutoHeight()
			[
				SliderRow(Info.Label,
					[this, Slider]() { return Working.GetFace(Slider); },
					[this, Slider](float V) { Working.SetFace(Slider, V); Refresh(EDLCreatorChange::Sliders); })
			];
		}
		Rows->AddSlot().AutoHeight()[ Group ];
	}
	Rows->AddSlot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 2.f, 0.f)
		[
			Button(LOCTEXT("RandomFace", "RANDOM FACE"), [this]()
			{
				FRandomStream Stream(FMath::Rand());
				for (int32 i = 0; i < (int32)EDLFaceSlider::Count; ++i)
				{
					if (DLCreator::IsSculptFace(i))
					{
						Working.SetFace((EDLFaceSlider)i, (Stream.FRand() + Stream.FRand() - 1.f) * (Stream.FRand() < 0.15f ? 0.9f : 0.5f));
					}
				}
				Refresh(EDLCreatorChange::Sliders);
			})
		]
		+ SHorizontalBox::Slot().FillWidth(1.f).Padding(2.f, 0.f, 0.f, 0.f)
		[
			Button(LOCTEXT("ResetFace", "RESET FACE"), [this]()
			{
				for (int32 i = 0; i < (int32)EDLFaceSlider::Count; ++i)
				{
					if (DLCreator::IsSculptFace(i))
					{
						Working.SetFace((EDLFaceSlider)i, 0.f);
					}
				}
				Refresh(EDLCreatorChange::Sliders);
			})
		]
	];
	return SNew(SScrollBox) + SScrollBox::Slot().Padding(FMargin(0.f, 0.f, 12.f, 0.f))[ Rows ];
}

namespace
{
	// Colours that suit a makeup layer (its default first, then natural shades, then bold ones).
	TArray<FColor> MakeupSwatches(EDLMakeupLayer Layer, const FColor& Default)
	{
		TArray<FColor> Out = { Default };
		switch (Layer)
		{
		case EDLMakeupLayer::Lipstick:
			Out.Append({ FColor(180, 30, 40), FColor(120, 20, 32), FColor(200, 90, 104), FColor(176, 110, 92), FColor(112, 62, 50),
				FColor(220, 116, 84), FColor(96, 30, 80), FColor(36, 20, 28), FColor(60, 70, 150), FColor(232, 204, 212) });
			break;
		case EDLMakeupLayer::Blush:
			Out.Append({ FColor(226, 120, 120), FColor(236, 150, 124), FColor(206, 96, 108), FColor(242, 124, 100), FColor(170, 80, 92),
				FColor(196, 128, 90), FColor(232, 176, 176) });
			break;
		case EDLMakeupLayer::Eyeshadow:
			Out.Append({ FColor(92, 62, 50), FColor(150, 112, 76), FColor(204, 162, 92), FColor(220, 140, 90), FColor(168, 70, 82),
				FColor(112, 72, 142), FColor(62, 82, 144), FColor(60, 112, 82), FColor(30, 26, 30), FColor(192, 192, 204) });
			break;
		case EDLMakeupLayer::Eyeliner:
			Out.Append({ FColor(14, 12, 14), FColor(62, 40, 30), FColor(30, 40, 92), FColor(82, 30, 82), FColor(40, 82, 62),
				FColor(150, 20, 30), FColor(204, 162, 62), FColor(232, 232, 238) });
			break;
		case EDLMakeupLayer::Highlighter:
			Out.Append({ FColor(250, 242, 226), FColor(246, 216, 162), FColor(246, 202, 200), FColor(212, 232, 250), FColor(226, 212, 246),
				FColor(240, 240, 242) });
			break;
		case EDLMakeupLayer::Freckles:
			Out.Append({ FColor(132, 82, 52), FColor(102, 62, 42), FColor(162, 102, 72), FColor(82, 52, 36), FColor(176, 92, 60),
				FColor(60, 40, 30) });
			break;
		default:
			break;
		}
		return Out;
	}

	// The label of a part in the hairstyle that is on (null: the style has no such part).
	const TCHAR* HairPartLabel(const FDLAppearance& Look, int32 Part)
	{
		const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
		return Styles.IsValidIndex(Look.HairStyle) && Styles[Look.HairStyle].Name && Styles[Look.HairStyle].Parts.IsValidIndex(Part) ? Styles[Look.HairStyle].Parts[Part] : nullptr;
	}
}

bool SDLCreator::HasColorTarget(int32 Target) const
{
	if (Target == ColorTargetAll)
	{
		return true;
	}
	if (Target == ColorTargetBrows)
	{
		return bHumanBodies && Working.bBrows;
	}
	if (Target == ColorTargetBeard)
	{
		const TArray<DLCreator::FBeardStyle>& Beards = DLCreator::GetBeardStyles();
		return bHumanBodies && !Working.bFemale && Beards.IsValidIndex(Working.BeardStyle) && Beards[Working.BeardStyle].Name != nullptr;
	}
	return bHumanBodies && HairPartLabel(Working, Target) != nullptr;
}

FColor SDLCreator::GetTargetColor(int32 Target) const
{
	return Target == ColorTargetBrows ? Working.GetBrowColor() : Target == ColorTargetBeard ? Working.GetBeardColor()
		: Target == ColorTargetAll ? Working.HairColor : Working.GetHairPartColor(Target);
}

bool SDLCreator::TargetHasOwnColor(int32 Target) const
{
	return Target == ColorTargetBrows ? (Working.FacialOwnColor & FDLAppearance::BrowOwnColorBit) != 0
		: Target == ColorTargetBeard ? (Working.FacialOwnColor & FDLAppearance::BeardOwnColorBit) != 0
		: Target != ColorTargetAll && Working.HasHairPartColor(Target);
}

void SDLCreator::SetTargetColor(int32 Target, FColor Color)
{
	if (Target == ColorTargetBrows)
	{
		Working.SetBrowColor(Color);
	}
	else if (Target == ColorTargetBeard)
	{
		Working.SetBeardColor(Color);
	}
	else if (Target == ColorTargetAll)
	{
		Working.SetHairColor(Color);
		for (FDLHairPiece& Piece : Working.Hair)
		{
			Piece.Color = Color;
		}
	}
	else
	{
		Working.SetHairPartColor(Target, Color);
	}
	Refresh(EDLCreatorChange::Colors);
}

void SDLCreator::ClearTargetColor(int32 Target)
{
	if (Target == ColorTargetBrows)
	{
		Working.ClearBrowColor();
	}
	else if (Target == ColorTargetBeard)
	{
		Working.ClearBeardColor();
	}
	else if (Target == ColorTargetAll)
	{
		Working.ClearOwnHairColors();
	}
	else
	{
		Working.ClearHairPartColor(Target);
	}
	Refresh(EDLCreatorChange::Colors);
}

TSharedRef<SWidget> SDLCreator::ColorTargetButton(int32 Target)
{
	static const FSlateRoundedBoxBrush ActiveBrush(FLinearColor(0.20f, 0.09f, 0.42f, 0.72f), 9.f, Gold, 2.f);
	static const FSlateColorBrush NoBrush(FLinearColor::Transparent);
	auto Active = [this, Target]() { return GetColorTarget() == Target; };
	return SNew(SBox)
		.Visibility_Lambda([this, Target]() { return HasColorTarget(Target) ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SButton)
			.ButtonStyle(&DLCreatorStyle::Button())
			.ContentPadding(FMargin(0.f))
			.OnClicked_Lambda([this, Target]() { HairColorTarget = Target; return FReply::Handled(); })
			[
				SNew(SBorder)
				.BorderImage_Lambda([Active]() -> const FSlateBrush* { if (Active()) { return &ActiveBrush; } return &NoBrush; })
				.Padding(FMargin(7.f, 6.f, 9.f, 6.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
					[
						SNew(SBox).WidthOverride(14.f).HeightOverride(14.f)
						[
							SNew(SImage).Image(White()).ColorAndOpacity_Lambda([this, Target]() { return FSlateColor(Display(GetTargetColor(Target))); })
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([this, Target]()
						{
							if (Target == ColorTargetAll) { return LOCTEXT("ColorAll", "ALL HAIR"); }
							if (Target == ColorTargetBrows) { return LOCTEXT("ColorBrows", "EYEBROWS"); }
							if (Target == ColorTargetBeard) { return LOCTEXT("ColorBeard", "BEARD"); }
							const TCHAR* Text = HairPartLabel(Working, Target);
							return DLLoc::T(Text ? FString(Text).ToUpper() : FString());   // localization_sk
						})
						.Font(Font(9, true, 90))
						.ColorAndOpacity_Lambda([Active]() { return FSlateColor(Active() ? FLinearColor::White : Parchment); })
					]
				]
			]
		];
}

TSharedRef<SWidget> SDLCreator::HairPartRow(int32 Part)
{
	static const FSlateRoundedBoxBrush ActiveBrush(FLinearColor(0.20f, 0.09f, 0.42f, 0.72f), 9.f, Gold, 2.f);
	static const FSlateColorBrush NoBrush(FLinearColor::Transparent);
	static const FSlateRoundedBoxBrush ChipBrush(FLinearColor::Transparent, 4.f, DLRoyalSlate::PurpleDim(), 1.5f);
	static const FSlateRoundedBoxBrush ChipActiveBrush(FLinearColor::Transparent, 2.f, Gold, 2.f);
	const uint8 Bit = (uint8)(1u << Part);
	// The label of this part in the hairstyle that is on now (null: the style has fewer parts).
	auto Label = [this, Part]() -> const TCHAR* { return HairPartLabel(Working, Part); };
	auto Shown = [this, Bit]() { return (Working.HairPartsHidden & Bit) == 0; };
	return SNew(SBox).Padding(FMargin(0.f, 2.f))
		.Visibility_Lambda([Label]() { return Label() ? EVisibility::Visible : EVisibility::Collapsed; })
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
			[
				SNew(SBox).WidthOverride(120.f)
				[
					SNew(SButton)
					.ButtonStyle(&DLCreatorStyle::Button())
					.ContentPadding(FMargin(0.f))
					.HAlign(HAlign_Fill)
					.VAlign(VAlign_Fill)
					.OnClicked_Lambda([this, Bit]() { Working.HairPartsHidden ^= Bit; Refresh(EDLCreatorChange::Hair); return FReply::Handled(); })
					[
						SNew(SBorder)
						.BorderImage_Lambda([Shown]() -> const FSlateBrush* { if (Shown()) { return &ActiveBrush; } return &NoBrush; })
						.Padding(FMargin(4.f, 6.f))
						.HAlign(HAlign_Center)
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text_Lambda([Label]() { const TCHAR* Text = Label(); return DLLoc::T(Text ? Text : TEXT("")); })   // localization_sk
							.Font(Font(9, true, 90))
							.ColorAndOpacity_Lambda([Shown]() { return FSlateColor(Shown() ? FLinearColor::White : Dim); })
						]
					]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(SSlider)
				.Style(&DLCreatorStyle::Slider())
				.MinValue(0.f)
				.MaxValue(255.f)
				.MouseUsesStep(false)
				.IsEnabled_Lambda([Shown]() { return Shown(); })
				.Value_Lambda([this, Part]() { return (float)Working.HairPartLength[Part]; })
				.OnValueChanged_Lambda([this, Part](float V)
				{
					Working.HairPartLength[Part] = (uint8)FMath::Clamp(FMath::RoundToInt(V), 0, 255);
					Refresh(EDLCreatorChange::Hair);
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(44.f).HAlign(HAlign_Right)
				[
					SNew(STextBlock)
					.Text_Lambda([this, Part]() { return FText::AsNumber(FMath::RoundToInt(Working.HairPartLength[Part] / 2.55f)); })
					.Font(Font(10))
					.ColorAndOpacity(Dim)
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f, 0.f, 0.f)
			[
				// The part's colour: click to pick this part in the colour editor below.
				SNew(SButton)
				.ButtonStyle(&SwatchButton())
				.ContentPadding(FMargin(0.f))
				.ToolTipText(LOCTEXT("PartColorTip", "Colour this part"))
				.OnClicked_Lambda([this, Part]() { HairColorTarget = Part; return FReply::Handled(); })
				[
					SNew(SBorder)
					.BorderImage_Lambda([this, Part]() -> const FSlateBrush* { if (GetColorTarget() == Part) { return &ChipActiveBrush; } return &ChipBrush; })
					.Padding(2.f)
					[
						SNew(SBox).WidthOverride(18.f).HeightOverride(18.f)
						[
							SNew(SImage).Image(White()).ColorAndOpacity_Lambda([this, Part]() { return FSlateColor(Display(Working.GetHairPartColor(Part))); })
						]
					]
				]
			]
		];
}

TSharedRef<SWidget> SDLCreator::BuildHairTab()
{
	static const TArray<FColor> HairSwatches = { FColor(14, 10, 8), FColor(38, 24, 16), FColor(74, 44, 22), FColor(120, 72, 32), FColor(170, 120, 60),
		FColor(214, 180, 110), FColor(236, 222, 180), FColor(150, 44, 20), FColor(196, 84, 30), FColor(120, 120, 126), FColor(206, 206, 212),
		FColor(244, 244, 248), FColor(120, 20, 40), FColor(214, 70, 130), FColor(110, 40, 160), FColor(40, 70, 170), FColor(40, 150, 170), FColor(50, 130, 60) };

	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);
	auto ToByte = [](float V) { return (uint8)FMath::Clamp(FMath::RoundToInt(V), 0, 255); };

	// creator_mesh_hair (Whitie 8 Dec): the hairstyle is picked in the preview pane on the RIGHT (BuildHairPreviewPane);
	// this side keeps the colouring (with the LIGHT presets and pad above it), lengths and parts.

	// The whole hairstyle: how long it is cut and how thick the strands are.
	auto Style = [this]() -> const DLCreator::FGroomStyle*
	{
		const TArray<DLCreator::FGroomStyle>& All = DLCreator::GetGroomStyles();
		return All.IsValidIndex(Working.HairStyle) && All[Working.HairStyle].Name ? &All[Working.HairStyle] : nullptr;
	};
	Rows->AddSlot().AutoHeight()
	[
		SNew(SVerticalBox)
		.Visibility_Lambda([Style]() { return Style() ? EVisibility::Visible : EVisibility::Collapsed; })
		+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("LENGTH & THICKNESS")) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SliderRow(TEXT("Length"), [this]() { return (float)Working.HairLength; },
				[this, ToByte](float V) { Working.HairLength = ToByte(V); Refresh(EDLCreatorChange::Hair); }, 0.f, 255.f)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SliderRow(TEXT("Thickness"), [this]() { return (float)Working.HairThickness; },
				[this, ToByte](float V) { Working.HairThickness = ToByte(V); Refresh(EDLCreatorChange::Hair); }, 0.f, 255.f)
		]
	];

	// The parts of the style: each one can be taken off, and cut to its own length.
	TSharedRef<SVerticalBox> Parts = SNew(SVerticalBox)
		.Visibility_Lambda([Style]() { const DLCreator::FGroomStyle* S = Style(); return S && S->Parts.Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed; });
	Parts->AddSlot().AutoHeight()[ Header(TEXT("PARTS  (click to take off or put back, slide to cut, square to colour)")) ];
	for (int32 Part = 0; Part < FDLAppearance::MaxHairParts; ++Part)
	{
		Parts->AddSlot().AutoHeight()[ HairPartRow(Part) ];
	}
	Rows->AddSlot().AutoHeight()[ Parts ];

	// Colour: the whole hair, or one part of the style, the eyebrows or the beard on its own.
	Rows->AddSlot().AutoHeight()[ Header(TEXT("HAIR COLOUR  (pick what to colour, then the colour)")) ];
	TSharedRef<SWrapBox> Targets = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4.f, 4.f));
	Targets->AddSlot()[ ColorTargetButton(ColorTargetAll) ];
	for (int32 Part = 0; Part < FDLAppearance::MaxHairParts; ++Part)
	{
		Targets->AddSlot()[ ColorTargetButton(Part) ];
	}
	Targets->AddSlot()[ ColorTargetButton(ColorTargetBrows) ];
	Targets->AddSlot()[ ColorTargetButton(ColorTargetBeard) ];
	Rows->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)[ Targets ];
	Rows->AddSlot().AutoHeight()
	[
		ColorEditor(
			[this]() { return GetTargetColor(GetColorTarget()); },
			[this](FColor C) { SetTargetColor(GetColorTarget(), C); },
			HairSwatches)
	];
	Rows->AddSlot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 6.f, 0.f)
		[
			// Gives the picked part the hair colour again.
			SNew(SBox)
			.Visibility_Lambda([this]() { const int32 T = GetColorTarget(); return T != ColorTargetAll && TargetHasOwnColor(T) ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				Button(LOCTEXT("ColorSame", "SAME AS HAIR"), [this]() { ClearTargetColor(GetColorTarget()); }, nullptr, 9, FMargin(10.f, 6.f))
			]
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SBox)
			.Visibility_Lambda([this]() { return Working.HasOwnHairColors() ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				Button(LOCTEXT("ColorOne", "ONE COLOUR FOR ALL"), [this]() { ClearTargetColor(ColorTargetAll); }, nullptr, 9, FMargin(10.f, 6.f))
			]
		]
	];

	// Beards (men with a MetaHuman body): strands grown on the hero's own face.
	TSharedRef<SVerticalBox> Beard = SNew(SVerticalBox)
		.Visibility_Lambda([this]() { return bHumanBodies && !Working.bFemale ? EVisibility::Visible : EVisibility::Collapsed; });
	Beard->AddSlot().AutoHeight()[ Header(TEXT("BEARD")) ];
	TSharedRef<SUniformGridPanel> BeardGrid = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	const TArray<DLCreator::FBeardStyle>& Beards = DLCreator::GetBeardStyles();
	for (int32 i = 0; i < Beards.Num(); ++i)
	{
		BeardGrid->AddSlot(i % 3, i / 3)
		[
			Button(DLLoc::T(Beards[i].Label), [this, i]() { Working.BeardStyle = (uint8)i; Working.RemoveHair(EDLHairPart::Beard); Working.RemoveHair(EDLHairPart::Mustache); Refresh(EDLCreatorChange::Hair); },   // localization_sk
				[this, i]() { return Working.BeardStyle == i; }, 9, FMargin(4.f, 7.f))
		];
	}
	Beard->AddSlot().AutoHeight()[ BeardGrid ];
	Beard->AddSlot().AutoHeight()
	[
		SNew(SBox)
		.Visibility_Lambda([this]()
		{
			const TArray<DLCreator::FBeardStyle>& All = DLCreator::GetBeardStyles();
			return All.IsValidIndex(Working.BeardStyle) && All[Working.BeardStyle].Name ? EVisibility::Visible : EVisibility::Collapsed;
		})
		[
			SliderRow(TEXT("Beard length"), [this]() { return (float)Working.BeardLength; },
				[this, ToByte](float V) { Working.BeardLength = ToByte(V); Refresh(EDLCreatorChange::Hair); }, 0.f, 255.f)
		]
	];
	Rows->AddSlot().AutoHeight()[ Beard ];

	// Beard and mustache pieces of the older bodies (the MetaHuman heroes have the strand beards above).
	TSharedRef<SVerticalBox> Pieces = SNew(SVerticalBox)
		.Visibility_Lambda([this]() { return bHumanBodies ? EVisibility::Collapsed : EVisibility::Visible; });
	Pieces->AddSlot().AutoHeight()[ Header(TEXT("FACIAL HAIR  (click to add, click again to remove)")) ];
	TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	int32 Cell = 0;
	for (const DLCreator::FHairPartInfo& Info : DLCreator::GetHairParts())
	{
		if (!Info.bFacial)
		{
			continue;
		}
		const EDLHairPart Part = Info.Part;
		Grid->AddSlot(Cell % 3, Cell / 3)
		[
			Button(DLLoc::T(Info.Label), [this, Part]()   // localization_sk
			{
				if (Working.FindHair(Part) && SelectedHair == Part)
				{
					Working.RemoveHair(Part);
				}
				else
				{
					Working.AddHair(Part).Color = Working.HairColor;
					SelectedHair = Part;
				}
				Refresh(EDLCreatorChange::Hair);
			}, [this, Part]() { return Working.FindHair(Part) != nullptr; }, 9, FMargin(4.f, 7.f))
		];
		++Cell;
	}
	Pieces->AddSlot().AutoHeight()[ Grid ];

	auto Piece = [this]() -> FDLHairPiece* { return Working.FindHair(SelectedHair); };
	auto ByteGet = [Piece](uint8 FDLHairPiece::* Field) { return [Piece, Field]() { FDLHairPiece* P = Piece(); return P ? (float)(P->*Field) : 128.f; }; };
	auto ByteSet = [this, Piece](uint8 FDLHairPiece::* Field)
	{
		return [this, Piece, Field](float V)
		{
			if (FDLHairPiece* P = Piece())
			{
				P->*Field = (uint8)FMath::Clamp(FMath::RoundToInt(V), 0, 255);
				Refresh(EDLCreatorChange::Hair);
			}
		};
	};
	Pieces->AddSlot().AutoHeight()
	[
		SNew(SVerticalBox)
		.Visibility_Lambda([Piece]() { return Piece() ? EVisibility::Visible : EVisibility::Collapsed; })
		+ SVerticalBox::Slot().AutoHeight()[ SliderRow(TEXT("Length"), ByteGet(&FDLHairPiece::Length), ByteSet(&FDLHairPiece::Length), 0.f, 255.f) ]
	];
	Rows->AddSlot().AutoHeight()[ Pieces ];

	// Accessories (circlet, earrings, ...) are Helmet items now, not a creator choice.

	return SAssignNew(HairScroll, SScrollBox) + SScrollBox::Slot().Padding(FMargin(0.f, 0.f, 12.f, 0.f))[ Rows ];
}

TSharedRef<SWidget> SDLCreator::BuildSkinTab()
{
	static const TArray<FColor> SkinSwatches = { FColor(246, 214, 196), FColor(236, 190, 164), FColor(222, 170, 138), FColor(204, 146, 112), FColor(176, 118, 84),
		FColor(146, 92, 62), FColor(112, 68, 44), FColor(84, 50, 34), FColor(58, 36, 26), FColor(40, 26, 20),
		FColor(196, 204, 214), FColor(120, 150, 200), FColor(90, 170, 150), FColor(130, 180, 100), FColor(190, 110, 110),
		FColor(160, 110, 180), FColor(90, 90, 110), FColor(60, 60, 66), FColor(214, 190, 120), FColor(236, 236, 240) };

	return SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(FMargin(0.f, 0.f, 12.f, 0.f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SVerticalBox)
				.Visibility(IsMirror() ? EVisibility::Collapsed : EVisibility::Visible)
				+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("SKIN COLOUR  (any colour you like)")) ]
				+ SVerticalBox::Slot().AutoHeight()
				[
					ColorEditor(
						[this]() { return Working.Skin; },
						[this](FColor C) { Working.Skin = C; Refresh(EDLCreatorChange::Colors); },
						SkinSwatches)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				BuildEyeSection()
			]
		];
}

TSharedRef<SWidget> SDLCreator::BuildEyeSection()
{
	// Natural eye colours first, then the fantasy ones.
	static const TArray<FColor> EyeSwatches = { FColor(52, 32, 20), FColor(96, 64, 40), FColor(122, 92, 48), FColor(150, 110, 40), FColor(104, 120, 60),
		FColor(88, 132, 96), FColor(84, 124, 150), FColor(70, 104, 170), FColor(120, 150, 180), FColor(120, 128, 136),
		FColor(190, 40, 40), FColor(230, 120, 30), FColor(214, 180, 40), FColor(60, 200, 120), FColor(40, 200, 220),
		FColor(140, 80, 190), FColor(214, 70, 150), FColor(230, 230, 236), FColor(20, 20, 24) };
	static const TArray<FColor> PupilSwatches = { FColor(8, 6, 6), FColor(26, 20, 18), FColor(60, 10, 12), FColor(30, 36, 80), FColor(70, 20, 90),
		FColor(20, 70, 46), FColor(200, 150, 40), FColor(230, 230, 236) };
	// Whites, ivory, pale blue, grey, black, crimson.
	static const TArray<FColor> ScleraSwatches = { FColor(204, 199, 194), FColor(236, 234, 230), FColor(226, 216, 190), FColor(212, 224, 238),
		FColor(150, 150, 156), FColor(90, 90, 96), FColor(18, 16, 18), FColor(150, 20, 30), FColor(200, 170, 60) };

	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);

	// Iris colour 1: the centre of the iris (the whole iris when it is one colour).
	Rows->AddSlot().AutoHeight()[ Header(TEXT("EYE COLOUR")) ];
	Rows->AddSlot().AutoHeight()
	[
		ColorEditor([this]() { return Working.EyeColor; }, [this](FColor C) { Working.EyeColor = C; OnEyesChanged(); }, EyeSwatches)
	];

	// IRIS: second colour toward the border, size, pattern.
	Rows->AddSlot().AutoHeight()[ Header(TEXT("IRIS")) ];
	Rows->AddSlot().AutoHeight()
	[
		ByteSliderRow(TEXT("Two-colour iris"), [this]() { return Working.IrisBlend; }, [this](uint8 V) { Working.IrisBlend = V; OnEyesChanged(); })
	];
	Rows->AddSlot().AutoHeight()
	[
		ByteSliderRow(TEXT("Iris size"), [this]() { return Working.IrisSize; }, [this](uint8 V) { Working.IrisSize = V; OnEyesChanged(); })
	];
	Rows->AddSlot().AutoHeight()[ Header(TEXT("IRIS BORDER COLOUR  (with two-colour iris)")) ];
	Rows->AddSlot().AutoHeight()
	[
		ColorEditor([this]() { return Working.EyeColor2; }, [this](FColor C) { Working.EyeColor2 = C; OnEyesChanged(); }, EyeSwatches)
	];
	Rows->AddSlot().AutoHeight()[ Header(TEXT("IRIS PATTERN")) ];
	TSharedRef<SUniformGridPanel> Patterns = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	const TArray<DLCreator::FLabelled>& PatternList = DLCreator::GetIrisPatterns();
	for (int32 i = 0; i < PatternList.Num(); ++i)
	{
		const EDLIrisPattern Pattern = (EDLIrisPattern)PatternList[i].Value;
		Patterns->AddSlot(i % 3, i / 3)
		[
			Button(DLLoc::T(PatternList[i].Label), [this, Pattern]() { Working.IrisPattern = Pattern; OnEyesChanged(); },   // localization_sk
				[this, Pattern]() { return Working.IrisPattern == Pattern; }, 9, FMargin(4.f, 7.f))
		];
	}
	Rows->AddSlot().AutoHeight()[ Patterns ];

	// PUPIL: shape, size, colour.
	Rows->AddSlot().AutoHeight()[ Header(TEXT("PUPIL")) ];
	TSharedRef<SUniformGridPanel> Shapes = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	const TArray<DLCreator::FLabelled>& ShapeList = DLCreator::GetPupilShapes();
	for (int32 i = 0; i < ShapeList.Num(); ++i)
	{
		const EDLPupilShape Shape = (EDLPupilShape)ShapeList[i].Value;
		Shapes->AddSlot(i % 4, i / 4)
		[
			Button(DLLoc::T(ShapeList[i].Label), [this, Shape]() { Working.PupilShape = Shape; OnEyesChanged(); },   // localization_sk
				[this, Shape]() { return Working.PupilShape == Shape; }, 8, FMargin(2.f, 7.f))
		];
	}
	Rows->AddSlot().AutoHeight()[ Shapes ];
	Rows->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
	[
		ByteSliderRow(TEXT("Pupil size"), [this]() { return Working.PupilSize; }, [this](uint8 V) { Working.PupilSize = V; OnEyesChanged(); })
	];
	Rows->AddSlot().AutoHeight()[ Header(TEXT("PUPIL COLOUR")) ];
	Rows->AddSlot().AutoHeight()
	[
		ColorEditor([this]() { return Working.PupilColor; }, [this](FColor C) { Working.PupilColor = C; OnEyesChanged(); }, PupilSwatches)
	];

	// SCLERA: the white of the eye and its veins.
	Rows->AddSlot().AutoHeight()[ Header(TEXT("SCLERA")) ];
	Rows->AddSlot().AutoHeight()
	[
		ColorEditor([this]() { return Working.ScleraColor; }, [this](FColor C) { Working.ScleraColor = C; OnEyesChanged(); }, ScleraSwatches)
	];
	Rows->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
	[
		ByteSliderRow(TEXT("Veins"), [this]() { return Working.ScleraVeins; }, [this](uint8 V) { Working.ScleraVeins = V; OnEyesChanged(); })
	];

	// GLOW: the iris lights up.
	Rows->AddSlot().AutoHeight()[ Header(TEXT("GLOW")) ];
	Rows->AddSlot().AutoHeight()
	[
		ByteSliderRow(TEXT("Eye glow"), [this]() { return Working.EyeGlow; }, [this](uint8 V) { Working.EyeGlow = V; OnEyesChanged(); })
	];

	// The other eye: its own iris colours.
	Rows->AddSlot().AutoHeight()[ Header(TEXT("RIGHT EYE")) ];
	Rows->AddSlot().AutoHeight()
	[
		Button(LOCTEXT("Heterochromia", "DIFFERENT RIGHT EYE"), [this]()
		{
			Working.bHeterochromia = !Working.bHeterochromia;
			const FDLAppearance Fresh;
			if (Working.bHeterochromia && Working.EyeColorRight == Fresh.EyeColorRight && Working.EyeColor2Right == Fresh.EyeColor2Right)
			{
				// Never picked: the right eye starts as the left one, so only what the player changes differs.
				Working.EyeColorRight = Working.EyeColor;
				Working.EyeColor2Right = Working.EyeColor2;
			}
			OnEyesChanged();
		}, [this]() { return Working.bHeterochromia; }, 9, FMargin(4.f, 7.f))
	];
	Rows->AddSlot().AutoHeight()
	[
		SNew(SVerticalBox)
		.Visibility_Lambda([this]() { return Working.bHeterochromia ? EVisibility::Visible : EVisibility::Collapsed; })
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("HeteroHelp", "The colours above are the left eye's. These are the right eye's."))
			.Font(Font(9, false))
			.ColorAndOpacity(Dim)
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("RIGHT EYE COLOUR")) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			ColorEditor([this]() { return Working.EyeColorRight; }, [this](FColor C) { Working.EyeColorRight = C; OnEyesChanged(); }, EyeSwatches)
		]
		+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("RIGHT IRIS BORDER COLOUR")) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			ColorEditor([this]() { return Working.EyeColor2Right; }, [this](FColor C) { Working.EyeColor2Right = C; OnEyesChanged(); }, EyeSwatches)
		]
	];
	return Rows;
}

TSharedRef<SWidget> SDLCreator::BuildMakeupTab()
{
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);

	// Ready-made looks: each one sets every layer (the layers it does not list go off).
	Rows->AddSlot().AutoHeight()[ Header(TEXT("MAKEUP PRESETS")) ];
	TSharedRef<SUniformGridPanel> Presets = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	const TArray<DLCreator::FMakeupPreset>& MakeupPresets = DLCreator::GetMakeupPresets();
	for (int32 p = 0; p < MakeupPresets.Num(); ++p)
	{
		Presets->AddSlot(p % 4, p / 4)
		[
			Button(DLLoc::T(MakeupPresets[p].Label), [this, p]()   // localization_sk
			{
				const TArray<DLCreator::FMakeupPreset>& All = DLCreator::GetMakeupPresets();
				if (!All.IsValidIndex(p))
				{
					return;
				}
				for (int32 l = 0; l < (int32)EDLMakeupLayer::Count; ++l)
				{
					Working.EditMakeup((EDLMakeupLayer)l).Amount = 0;
				}
				for (const TPair<EDLMakeupLayer, FDLMakeupLayer>& Layer : All[p].Layers)
				{
					Working.EditMakeup(Layer.Key) = Layer.Value;
				}
				Refresh(EDLCreatorChange::Colors);
			}, nullptr, 9, FMargin(4.f, 7.f))
		];
	}
	Rows->AddSlot().AutoHeight()[ Presets ];

	for (const DLCreator::FMakeupLayerInfo& Info : DLCreator::GetMakeupLayers())
	{
		const EDLMakeupLayer Layer = Info.Layer;
		Rows->AddSlot().AutoHeight()[ Header(FString(Info.Label).ToUpper()) ];

		// Style: picking one on a layer that is off puts it on at a middle amount, so the click shows.
		if (Info.Styles.Num() > 0)
		{
			TSharedRef<SUniformGridPanel> Styles = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
			for (int32 i = 0; i < Info.Styles.Num(); ++i)
			{
				Styles->AddSlot(i % 3, i / 3)
				[
					Button(DLLoc::T(Info.Styles[i]), [this, Layer, i]()   // localization_sk
					{
						FDLMakeupLayer& M = Working.EditMakeup(Layer);
						M.Style = (uint8)i;
						if (M.Amount == 0)
						{
							M.Amount = 160;
						}
						Refresh(EDLCreatorChange::Colors);
					}, [this, Layer, i]() { const FDLMakeupLayer& M = Working.GetMakeup(Layer); return M.Amount > 0 && M.Style == i; }, 9, FMargin(4.f, 7.f))
				];
			}
			Rows->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 4.f)[ Styles ];
		}
		Rows->AddSlot().AutoHeight()
		[
			ByteSliderRow(TEXT("Amount"), [this, Layer]() { return Working.GetMakeup(Layer).Amount; },
				[this, Layer](uint8 V) { Working.EditMakeup(Layer).Amount = V; Refresh(EDLCreatorChange::Colors); })
		];
		if (Info.bGloss)
		{
			Rows->AddSlot().AutoHeight()
			[
				ByteSliderRow(TEXT("Gloss"), [this, Layer]() { return Working.GetMakeup(Layer).Gloss; },
					[this, Layer](uint8 V) { Working.EditMakeup(Layer).Gloss = V; Refresh(EDLCreatorChange::Colors); })
			];
		}
		Rows->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
		[
			ColorEditor([this, Layer]() { return Working.GetMakeup(Layer).Color; },
				[this, Layer](FColor C) { C.A = 255; Working.EditMakeup(Layer).Color = C; Refresh(EDLCreatorChange::Colors); },
				MakeupSwatches(Layer, Info.DefaultColor))
		];
	}

	Rows->AddSlot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
	[
		Button(LOCTEXT("ClearMakeup", "CLEAR MAKEUP"), [this]()
		{
			for (int32 l = 0; l < (int32)EDLMakeupLayer::Count; ++l)
			{
				Working.EditMakeup((EDLMakeupLayer)l).Amount = 0;
			}
			Refresh(EDLCreatorChange::Colors);
		})
	];
	return SNew(SScrollBox) + SScrollBox::Slot().Padding(FMargin(0.f, 0.f, 12.f, 0.f))[ Rows ];
}

TSharedRef<SWidget> SDLCreator::BuildArchetypeTab()
{
	TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	int32 Cell = 0;
	auto AddChoice = [this, &Grid, &Cell](const FString& Label, EDLWeaponType Type)
	{
		Grid->AddSlot(Cell % 3, Cell / 3)
		[
			Button(DLLoc::T(Label), [this, Type]() { Working.Archetype = Type; }, [this, Type]() { return Working.Archetype == Type; }, 9, FMargin(4.f, 7.f))   // localization_sk
		];
		++Cell;
	};
	AddChoice(TEXT("RANDOM"), EDLWeaponType::None);
	for (const EDLWeaponType Type : DLCreator::GetArchetypes())
	{
		AddChoice(DLGameData::GetWeaponType(Type).DisplayName.ToUpper(), Type);
	}

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("STARTING WEAPON")) ]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SNew(SScrollBox) + SScrollBox::Slot().Padding(FMargin(0.f, 0.f, 12.f, 0.f))[ Grid ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
		[
			SNew(SBorder).BorderImage(Inset()).Padding(FMargin(12.f, 10.f))
			[
				SNew(SBox).MinDesiredHeight(150.f)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.Font(Font(10, false))
					.ColorAndOpacity(Parchment)
					.Text_Lambda([this]()
					{
						if (Working.Archetype == EDLWeaponType::None)
						{
							return LOCTEXT("RandomArchetype", "RANDOM\n\nFate picks your first weapon. Its spells come with it.\n\nEvery hero begins in Hearthmere with one weapon and the spells from that weapon's pool. Other weapons drop in the world, and spells can be swapped in town.");
						}
						const FDLWeaponTypeDef& Def = DLGameData::GetWeaponType(Working.Archetype);
						FString Spells;
						for (const FName& Id : Def.SpellPool)
						{
							const FDLSkillDef* Skill = DLGameData::FindSkill(Id);
							Spells += (Spells.IsEmpty() ? TEXT("") : TEXT(", ")) + (Skill ? Skill->DisplayName : Id.ToString());
						}
						const float AttacksPerSecond = DLGameData::BaseAttacksPerSecond * Def.SpeedMult;
						return DLLoc::T(FString::Printf(   // localization_sk
							TEXT("%s   (%s%s)\n\nDamage %.0f     Attacks %.2f /s     Crit %.0f%%     Reach %.1f m\n\nStarting spells are drawn from:\n%s"),
							*Def.DisplayName.ToUpper(), Def.bTwoHanded ? TEXT("two-handed") : TEXT("one-handed"), Def.bRanged ? TEXT(", ranged") : TEXT(""),
							Def.BaseDamage, AttacksPerSecond, Def.BaseCrit, Def.Reach / 100.f,
							Spells.IsEmpty() ? TEXT("-") : *Spells));
					})
				]
			]
		];
}

namespace
{
	// FDLCreatorPreset::Kind order: 0 full, 1 face, 2 eyes, 3 makeup.
	const TCHAR* const PresetKindNames[] = { TEXT("FULL"), TEXT("FACE"), TEXT("EYES"), TEXT("MAKEUP") };
}

TSharedRef<SWidget> SDLCreator::BuildPresetsTab()
{
	// What SAVE keeps: the whole look, or only the face, the eyes or the makeup.
	TSharedRef<SUniformGridPanel> PresetKindRow = SNew(SUniformGridPanel).SlotPadding(FMargin(2.f));
	for (int32 k = 0; k < UE_ARRAY_COUNT(PresetKindNames); ++k)
	{
		PresetKindRow->AddSlot(k, 0)
		[
			Button(DLLoc::T(PresetKindNames[k]), [this, k]() { PresetSaveKind = (uint8)k; }, [this, k]() { return PresetSaveKind == k; }, 9, FMargin(4.f, 7.f))   // localization_sk
		];
	}
	TSharedRef<SWidget> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("SAVED LOOKS")) ]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("PresetHelp", "Save this look and load it for your next hero. A full look keeps body, hair, skin and weapon choice; a face, eyes or makeup preset keeps only that part and loads onto any hero."))
			.Font(Font(10, false))
			.ColorAndOpacity(Dim)
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
		[
			PresetKindRow
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 10.f)
		[
			Button(LOCTEXT("SavePreset", "SAVE CURRENT LOOK"), [this]()
			{
				UDLCreatorSave* Save = DLCreator::GetSave();
				if (!Save)
				{
					return;
				}
				if (Save->Presets.Num() >= DLCreator::MaxPresets)
				{
					Status = LOCTEXT("PresetsFull", "Preset list is full. Delete one first.");
					return;
				}
				FDLCreatorPreset Preset;
				static const TCHAR* DefaultNames[] = { TEXT("Look"), TEXT("Face"), TEXT("Eyes"), TEXT("Makeup") };
				const int32 KindIndex = FMath::Clamp((int32)PresetSaveKind, 0, (int32)UE_ARRAY_COUNT(DefaultNames) - 1);
				Preset.Label = Working.Name.IsEmpty() ? FString::Printf(TEXT("%s %d"), DefaultNames[KindIndex], Save->Presets.Num() + 1) : Working.Name;
				Preset.Encoded = Working.Encode();
				Preset.Kind = (uint8)KindIndex;
				Save->Presets.Add(Preset);
				DLCreator::WriteSave();
				RebuildPresetList();
				Status = LOCTEXT("PresetSaved", "Look saved.");
			})
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SNew(SScrollBox) + SScrollBox::Slot().Padding(FMargin(0.f, 0.f, 12.f, 0.f))[ SAssignNew(PresetList, SVerticalBox) ]
		];
	RebuildPresetList();
	return Content;
}

void SDLCreator::RebuildPresetList()
{
	if (!PresetList.IsValid())
	{
		return;
	}
	PresetList->ClearChildren();
	const UDLCreatorSave* Save = DLCreator::GetSave();
	if (!Save || Save->Presets.Num() == 0)
	{
		PresetList->AddSlot().AutoHeight()
		[
			SNew(STextBlock).Text(LOCTEXT("NoPresets", "No saved looks yet.")).Font(Font(10, false)).ColorAndOpacity(Dim)
		];
		return;
	}
	for (int32 i = 0; i < Save->Presets.Num(); ++i)
	{
		FDLAppearance Parsed;
		const bool bValid = FDLAppearance::Decode(Save->Presets[i].Encoded, Parsed);
		static const TCHAR* KindInfo[] = { TEXT("full look"), TEXT("face"), TEXT("eyes"), TEXT("makeup") };
		const uint8 Kind = Save->Presets[i].Kind;
		const TCHAR* KindText = Kind < UE_ARRAY_COUNT(KindInfo) ? KindInfo[Kind] : KindInfo[0];
		const FString Info = bValid ? FString::Printf(TEXT("%s, %s"), Parsed.bFemale ? TEXT("female") : TEXT("male"), KindText) : TEXT("unreadable");
		PresetList->AddSlot().AutoHeight().Padding(0.f, 2.f)
		[
			SNew(SBorder).BorderImage(Inset()).Padding(FMargin(10.f, 5.f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text(FText::FromString(FString::Printf(TEXT("%s   (%s)"), *Save->Presets[i].Label, *Info)))
					.Font(Font(11))
					.ColorAndOpacity(Parchment)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)
				[
					Button(LOCTEXT("Load", "LOAD"), [this, i]()
					{
						const UDLCreatorSave* S = DLCreator::GetSave();
						FDLAppearance Loaded;
						if (S && S->Presets.IsValidIndex(i) && FDLAppearance::Decode(S->Presets[i].Encoded, Loaded))
						{
							// A full look replaces everything but the name; a face, eyes or makeup preset only its part.
							FDLAppearance Result = Working;
							DLCreator::ApplyPartialPreset(Result, Loaded, S->Presets[i].Kind);
							// The name stays what the player typed for this hero.
							Result.Name = Working.Name;
							Result.Accessories = 0; // older presets: accessories are Helmet items now
							Working = Result;
							HairStyleIndex = -1;
							Refresh(EDLCreatorChange::All);
							Status = LOCTEXT("PresetLoaded", "Look loaded.");
						}
					}, nullptr, 9, FMargin(10.f, 5.f))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					Button(LOCTEXT("Delete", "X"), [this, i]()
					{
						UDLCreatorSave* S = DLCreator::GetSave();
						if (S && S->Presets.IsValidIndex(i))
						{
							S->Presets.RemoveAt(i);
							DLCreator::WriteSave();
							// Rebuilding now would destroy the button that is running this code.
							RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda([this](double, float)
							{
								RebuildPresetList();
								return EActiveTimerReturnType::Stop;
							}));
						}
					}, nullptr, 9, FMargin(9.f, 5.f))
				]
			]
		];
	}
}

TSharedRef<SWidget> SDLCreator::BuildRightPanel()
{
	auto ViewButton = [this](const TCHAR* Label, EDLCreatorView View)
	{
		return Button(DLLoc::T(Label),   // localization_sk
			[this, View]() { if (Stage.IsValid()) { Stage->SetView(View); } },
			[this, View]() { return Stage.IsValid() && Stage->GetView() == View; }, 10, FMargin(8.f, 8.f));
	};

	// creator_mesh_hair: on the hair tab the right side is the hair preview pane instead.
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox)
			.Visibility_Lambda([this]() { return ActiveTab == TabHair ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed; })
			[
				BuildHairPreviewPane()
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
		SNew(SBox).WidthOverride(210.f)
		.Visibility_Lambda([this]() { return ActiveTab == TabHair ? EVisibility::Collapsed : EVisibility::SelfHitTestInvisible; })
		[
			Glass(FMargin(14.f, 12.f),
			
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("VIEW")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)[ ViewButton(TEXT("WHOLE BODY"), EDLCreatorView::Body) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)[ ViewButton(TEXT("HEAD"), EDLCreatorView::Face) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)[ ViewButton(TEXT("TORSO"), EDLCreatorView::Torso) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)[ ViewButton(TEXT("LEGS"), EDLCreatorView::Legs) ]
				+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("TRY IT")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
				[
					Button(LOCTEXT("Jump", "JUMP"), [this]() { if (Stage.IsValid()) { Stage->Bounce(); } }, nullptr, 10, FMargin(8.f, 8.f))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
				[
					Button(LOCTEXT("Spin", "TURN AROUND"), [this]() { if (Stage.IsValid()) { Stage->AddYaw(180.f); } }, nullptr, 10, FMargin(8.f, 8.f))
				]
				+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("QUICK")) ]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
				[
					SNew(SBox).Visibility(IsMirror() ? EVisibility::Visible : EVisibility::Collapsed)
					[
						Button(LOCTEXT("Undo", "UNDO CHANGES"), [this]()
						{
							Working = Original;
							HairStyleIndex = -1;
							Refresh(EDLCreatorChange::All);
						}, nullptr, 10, FMargin(8.f, 8.f))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
				[
					SNew(SBox).Visibility(IsMirror() ? EVisibility::Collapsed : EVisibility::Visible)
					[
						Button(LOCTEXT("Randomize", "RANDOMIZE"), [this]() { RandomizeAll(); }, nullptr, 10, FMargin(8.f, 8.f))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
				[
					SNew(SBox).Visibility(IsMirror() ? EVisibility::Collapsed : EVisibility::Visible)
					[
					Button(LOCTEXT("Reset", "START OVER"), [this]()
					{
						const FString KeepName = Working.Name;
						Working = FDLAppearance::MakeDefault(Working.bFemale);
						Working.Name = KeepName;
						HairStyleIndex = -1;
						Refresh(EDLCreatorChange::All);
					}, nullptr, 10, FMargin(8.f, 8.f))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 14.f, 0.f, 0.f)
				[
					SNew(STextBlock)
					.Text(LOCTEXT("Hint", "Drag to turn the hero.\nMouse wheel zooms."))
					.Font(Font(9, false))
					.ColorAndOpacity(Dim)
					.AutoWrapText(true)
				]
			)
		]
		];
}

// creator_mesh_hair (Whitie 8 Dec): "for hair selection make a preview pane instead of just text select on the right
// side". A picture of every style on a hero head (T_HairThumb_<Name>, rendered by Tools/creator/mesh_hair and imported by
// DLCreatorBuild -MeshHair); a style without a picture shows its name on a card. Click = wear it.
const FSlateBrush* SDLCreator::GetHairThumb(int32 StyleIndex)
{
	if (TSharedPtr<FSlateBrush>* Found = HairThumbBrushes.Find(StyleIndex))
	{
		return Found->Get();
	}
	const TArray<DLCreator::FGroomStyle>& All = DLCreator::GetGroomStyles();
	UTexture2D* Tex = All.IsValidIndex(StyleIndex)
		? Cast<UTexture2D>(StaticLoadObject(UTexture2D::StaticClass(), nullptr, *DLCreator::GetHairThumbPath(All[StyleIndex].Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
		: nullptr;
	TSharedPtr<FSlateBrush> Brush;
	if (Tex)
	{
		HairThumbTextures.Add(TStrongObjectPtr<UTexture2D>(Tex));
		Brush = MakeShared<FSlateBrush>();
		Brush->SetResourceObject(Tex);
		Brush->ImageSize = FVector2D(96.f, 96.f);
		Brush->DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush->OutlineSettings = FSlateBrushOutlineSettings(FVector4(8.f, 8.f, 8.f, 8.f), FSlateColor(FLinearColor::Transparent), 0.f);
	}
	HairThumbBrushes.Add(StyleIndex, Brush);
	return Brush.Get();
}

TSharedRef<SWidget> SDLCreator::BuildHairPreviewPane()
{
	auto ViewButton = [this](const TCHAR* Label, EDLCreatorView View)
	{
		return Button(DLLoc::T(Label),
			[this, View]() { if (Stage.IsValid()) { Stage->SetView(View); } },
			[this, View]() { return Stage.IsValid() && Stage->GetView() == View; }, 9, FMargin(6.f, 6.f));
	};
	const TArray<DLCreator::FGroomStyle>& All = DLCreator::GetGroomStyles();
	constexpr int32 Columns = 3;
	TSharedRef<SUniformGridPanel> Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(3.f));
	int32 Cell = 0;   // creator_mesh_hair_v6: hidden styles leave no gap in the grid
	for (int32 i = 0; i < All.Num(); ++i)
	{
		if (All[i].bHidden)
		{
			continue;   // creator_mesh_hair_v6: withdrawn style; heroes saved with it keep it, it is just not offered
		}
		const FText Label = DLLoc::T(All[i].Label);   // localization_sk
		const TSharedRef<TWeakPtr<SButton>> HotCard = MakeShared<TWeakPtr<SButton>>();   // hover frame, filled in below
		TSharedPtr<SButton> Card;
		Grid->AddSlot(Cell % Columns, Cell / Columns)
		[
			SAssignNew(Card, SButton)
			.ButtonStyle(&DLCreatorStyle::Button())
			.ContentPadding(FMargin(3.f))
			.ToolTipText(Label)
			.OnClicked_Lambda([this, i]() { ApplyHairStyle(i); return FReply::Handled(); })
			[
				SNew(SBorder)
				.BorderImage_Lambda([this, i, HotCard]()
				{
					if (Working.HairStyle == i) { return DLCreatorStyle::SelectedFrame(); }
					const TSharedPtr<SButton> C = HotCard->Pin();
					return (C.IsValid() && C->IsHovered()) ? DLCreatorStyle::HoverFrame() : DLCreatorStyle::Inset();
				})
				.Padding(FMargin(2.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
					[
						SNew(SBox).WidthOverride(92.f).HeightOverride(92.f)
						[
							SNew(SOverlay)
							+ SOverlay::Slot()
							[
								SNew(SImage)
								.Image_Lambda([this, i]() { const FSlateBrush* B = GetHairThumb(i); return B ? B : DLCreatorStyle::Inset(); })
							]
							// no picture yet: the name on the card
							+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(4.f)
							[
								SNew(STextBlock)
								.Visibility_Lambda([this, i]() { return GetHairThumb(i) ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
								.Text(Label)
								.Font(Font(9, true))
								.ColorAndOpacity(Parchment)
								.Justification(ETextJustify::Center)
								.AutoWrapText(true)
							]
						]
					]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 2.f, 0.f, 0.f)
					[
						SNew(SBox).WidthOverride(92.f)
						[
							SNew(STextBlock)
							.Text(Label)
							.Font(Font(8, false))
							.ColorAndOpacity_Lambda([this, i]() { return FSlateColor(Working.HairStyle == i ? Gold : Dim); })
							.Justification(ETextJustify::Center)
							.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						]
					]
				]
			]
		];
		*HotCard = Card;
		++Cell;
	}
	return SNew(SBox).WidthOverride(350.f)
		[
			Glass(FMargin(12.f, 10.f),
			
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 3.f, 0.f)[ ViewButton(TEXT("HEAD"), EDLCreatorView::Face) ]
					+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 3.f, 0.f)[ ViewButton(TEXT("WHOLE BODY"), EDLCreatorView::Body) ]
					+ SHorizontalBox::Slot().FillWidth(1.f)
					[
						Button(LOCTEXT("SpinHair", "TURN AROUND"), [this]() { if (Stage.IsValid()) { Stage->AddYaw(180.f); } }, nullptr, 9, FMargin(6.f, 6.f))
					]
				]
				+ SVerticalBox::Slot().AutoHeight()[ Header(TEXT("HAIRSTYLE")) ]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).MaxDesiredHeight(560.f)
					[
						SNew(SScrollBox)
						+ SScrollBox::Slot()[ Grid ]
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
				[
					Button(LOCTEXT("Brows", "EYEBROWS"), [this]() { Working.bBrows = !Working.bBrows; Refresh(EDLCreatorChange::Hair); }, [this]() { return Working.bBrows; }, 9, FMargin(4.f, 7.f))
				]
			)
		];
}

TSharedRef<SWidget> SDLCreator::BuildBottomBar()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 6.f)
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { return Status; })
			.Font(Font(10, false))
			.ColorAndOpacity(FLinearColor(0.5f, 0.9f, 0.55f))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			Glass(FMargin(14.f, 10.f),
			
				SNew(SHorizontalBox)
				// After a death: leave the game for the main menu (the next Play opens the creator again, with this look).
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, Mode == EDLCreatorMode::NewHero ? 10.f : 0.f, 0.f)
				[
					SNew(SBox).Visibility(Mode == EDLCreatorMode::NewHero ? EVisibility::Visible : EVisibility::Collapsed)
					[
						Button(LOCTEXT("MainMenu", "MAIN MENU"), [this]() { LeaveToMainMenu(); }, nullptr, 12, FMargin(20.f, 10.f))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					Button(IsMirror() ? LOCTEXT("Cancel", "CANCEL")
						: (Mode == EDLCreatorMode::NewHero ? LOCTEXT("RandomHero", "RANDOM HERO") : LOCTEXT("Back", "BACK")),
						[this]() { Close(false); }, nullptr, 12, FMargin(20.f, 10.f))
				]
				// Undo / redo of the look (Ctrl+Z, Ctrl+Y), and the panels out of the way (H).
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(14.f, 0.f, 0.f, 0.f)
				[
					SNew(SBox).IsEnabled_Lambda([this]() { return CanUndo(); }).ToolTipText(LOCTEXT("UndoTip", "Undo (Ctrl+Z)"))
					[
						Button(LOCTEXT("UndoStep", "UNDO"), [this]() { Undo(); }, nullptr, 9, FMargin(9.f, 9.f))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.f, 0.f, 0.f, 0.f)
				[
					SNew(SBox).IsEnabled_Lambda([this]() { return CanRedo(); }).ToolTipText(LOCTEXT("RedoTip", "Redo (Ctrl+Y)"))
					[
						Button(LOCTEXT("RedoStep", "REDO"), [this]() { Redo(); }, nullptr, 9, FMargin(9.f, 9.f))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.f, 0.f, 0.f, 0.f)
				[
					SNew(SBox).ToolTipText(LOCTEXT("HideTip", "Hide the panels (H). Any key brings them back."))
					[
						Button(LOCTEXT("HideUI", "HIDE UI"), [this]()
						{
							bUIHidden = true;
							// The keys must reach this screen while the panels are gone.
							FSlateApplication::Get().SetKeyboardFocus(SharedThis(this), EFocusCause::SetDirectly);
						}, nullptr, 9, FMargin(9.f, 9.f))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(18.f, 0.f, 8.f, 0.f)
				[
					SNew(STextBlock).Text(LOCTEXT("Name", "NAME")).Font(Font(10, true, 200)).ColorAndOpacity(Gold)
					.Visibility(IsMirror() ? EVisibility::Collapsed : EVisibility::Visible)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).WidthOverride(240.f)
					.Visibility(IsMirror() ? EVisibility::Collapsed : EVisibility::Visible)
					[
						SAssignNew(NameBox, SEditableTextBox)
						.Style(&DLCreatorStyle::TextBox())
						.Font(Font(13))
						.HintText(LOCTEXT("NameHint", "name your hero"))
						.Text_Lambda([this]() { return FText::FromString(Working.Name); })
						.OnTextChanged_Lambda([this](const FText& Text) { Working.Name = Text.ToString().Left(FDLAppearance::MaxNameLength); })
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6.f, 0.f, 18.f, 0.f)
				[
					SNew(SBox).Visibility(IsMirror() ? EVisibility::Collapsed : EVisibility::Visible)
					[
						Button(LOCTEXT("RandomName", "RANDOM NAME"), [this]()
						{
							FRandomStream Stream(FMath::Rand());
							Working.Name = FDLAppearance::RandomName(Stream, Working.bFemale);
						}, nullptr, 9, FMargin(10.f, 9.f))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(IsMirror() ? 18.f : 0.f, 0.f, 0.f, 0.f)
				[
					Button(IsMirror() ? LOCTEXT("Done", "DONE") : LOCTEXT("Create", "CREATE HERO"), [this]() { CreateHero(); }, []() { return true; }, 13, FMargin(26.f, 11.f))
				]
			)
		];
}

// ===================== Actions =====================

void SDLCreator::ApplyHairStyle(int32 StyleIndex)
{
	const int32 Num = DLCreator::GetGroomStyles().Num();
	if (Num == 0)
	{
		return;
	}
	const uint8 NewStyle = (uint8)(((StyleIndex % Num) + Num) % Num);
	if (NewStyle != Working.HairStyle)
	{
		// The parts of one style are not the parts of the next: start it whole and in the one hair colour (brows
		// and beard keep theirs).
		Working.HairPartsHidden = 0;
		for (uint8& Part : Working.HairPartLength)
		{
			Part = 255;
		}
		for (int32 Part = 0; Part < FDLAppearance::MaxHairParts; ++Part)
		{
			Working.ClearHairPartColor(Part);
		}
	}
	Working.HairStyle = NewStyle;
	Refresh(EDLCreatorChange::Hair);
}

void SDLCreator::RandomizeAll()
{
	const EDLWeaponType KeepArchetype = Working.Archetype;
	FRandomStream Stream(FMath::Rand());
	Working = FDLAppearance::MakeRandom(Stream, true);
	Working.Archetype = KeepArchetype;
	HairStyleIndex = -1;
	if (Working.Hair.Num() > 0)
	{
		SelectedHair = Working.Hair[0].Part;
	}
	Refresh(EDLCreatorChange::All);
}

void SDLCreator::CreateHero()
{
	Working.Sanitize();
	Working.Accessories = 0; // headgear items now
	if (IsMirror())
	{
		// Only the mirror's part of the look leaves this screen; the server takes the rest from the hero.
		if (Owner.IsValid())
		{
			Owner->SubmitMirrorLook(Working);
		}
		Close(true);
		return;
	}
	if (Working.Name.IsEmpty())
	{
		FRandomStream Stream(FMath::Rand());
		Working.Name = FDLAppearance::RandomName(Stream, Working.bFemale);
	}
	if (Mode == EDLCreatorMode::NewHero)
	{
		// The server may already have given up waiting: the hero that really rises is saved locally when it does
		// (ADLPlayerController::Client_OnNewHeroRisen). Keep this look as the work in progress meanwhile.
		if (UDLCreatorSave* Save = DLCreator::GetSave())
		{
			Save->LastEditedEncoded = Working.Encode();
			DLCreator::WriteSave();
		}
		if (Owner.IsValid())
		{
			Owner->SubmitNewHero(Working.Encode());
		}
		Close(true);
		return;
	}
	DLCreator::SetCurrentHero(Working);
	Close(true);
}

void SDLCreator::LeaveToMainMenu()
{
	// Keep the work in progress: the next Play opens the creator with it (the dead hero is already marked dead).
	if (UDLCreatorSave* Save = DLCreator::GetSave())
	{
		Save->LastEditedEncoded = Working.Encode();
		DLCreator::WriteSave();
	}
	if (Owner.IsValid())
	{
		Owner->LeaveCreatorToMainMenu();
	}
}

void SDLCreator::Close(bool bCreated)
{
	if (!bCreated && Mode == EDLCreatorMode::NewHero && Owner.IsValid())
	{
		// RANDOM HERO: the server rolls one now instead of waiting.
		Owner->SubmitNewHero(FString());
	}
	if (!bCreated && !IsMirror())
	{
		// Keep the work in progress for next time.
		if (UDLCreatorSave* Save = DLCreator::GetSave())
		{
			Save->LastEditedEncoded = Working.Encode();
			DLCreator::WriteSave();
		}
	}
	if (Owner.IsValid())
	{
		Owner->CloseCharacterCreator(bCreated);
	}
}

// ===================== Undo / redo =====================

FString SDLCreator::MakeSnapshot() const
{
	// The name is not part of the history: typing it is not a step, and undo keeps it.
	FDLAppearance Copy = Working;
	Copy.Name.Reset();
	return Copy.Encode();
}

void SDLCreator::ResetHistory()
{
	History.Reset();
	History.Add(MakeSnapshot());
	HistoryIndex = 0;
	LastSeenSnapshot = History[0];
	LastChangeTime = FPlatformTime::Seconds();
	bHistoryPending = false;
}

void SDLCreator::CommitHistory(const FString& Snapshot)
{
	bHistoryPending = false;
	if (History.IsValidIndex(HistoryIndex) && History[HistoryIndex] == Snapshot)
	{
		return;
	}
	// A new step drops the steps that were undone.
	if (HistoryIndex < History.Num() - 1)
	{
		History.RemoveAt(HistoryIndex + 1, History.Num() - HistoryIndex - 1);
	}
	History.Add(Snapshot);
	while (History.Num() > MaxHistory)
	{
		History.RemoveAt(0);
	}
	HistoryIndex = History.Num() - 1;
}

void SDLCreator::RestoreHistory()
{
	FDLAppearance Loaded;
	if (!History.IsValidIndex(HistoryIndex) || !FDLAppearance::Decode(History[HistoryIndex], Loaded))
	{
		return;
	}
	Loaded.Name = Working.Name;
	Working = Loaded;
	HairStyleIndex = -1;
	// Decoding may tidy the look a little: the step is what Working is now, so the next tick sees no new change.
	History[HistoryIndex] = MakeSnapshot();
	LastSeenSnapshot = History[HistoryIndex];
	LastChangeTime = FPlatformTime::Seconds();
	bHistoryPending = false;
	Refresh(EDLCreatorChange::All);
}

bool SDLCreator::Undo()
{
	// A change that has not settled yet is a step of its own: undo goes back to before it.
	const FString Now = MakeSnapshot();
	if (History.IsValidIndex(HistoryIndex) && Now != History[HistoryIndex])
	{
		CommitHistory(Now);
	}
	if (HistoryIndex <= 0)
	{
		return false;
	}
	--HistoryIndex;
	RestoreHistory();
	return true;
}

bool SDLCreator::Redo()
{
	const FString Now = MakeSnapshot();
	if (History.IsValidIndex(HistoryIndex) && Now != History[HistoryIndex])
	{
		CommitHistory(Now); // changed since the undo: there is nothing to redo any more
		return false;
	}
	if (HistoryIndex >= History.Num() - 1)
	{
		return false;
	}
	++HistoryIndex;
	RestoreHistory();
	return true;
}

EActiveTimerReturnType SDLCreator::TickHistory(double InCurrentTime, float InDeltaTime)
{
	const double Now = FPlatformTime::Seconds();
	const FString Snapshot = MakeSnapshot();
	if (Snapshot != LastSeenSnapshot)
	{
		LastSeenSnapshot = Snapshot;
		LastChangeTime = Now;
	}
	bHistoryPending = History.IsValidIndex(HistoryIndex) && Snapshot != History[HistoryIndex];
	// Settled: 0.35 s without a new change and no button held (a slider or pad drag ends with the release).
	const bool bMouseHeld = FSlateApplication::IsInitialized() && FSlateApplication::Get().GetPressedMouseButtons().Num() > 0;
	if (bHistoryPending && !bMouseHeld && Now - LastChangeTime >= 0.35)
	{
		CommitHistory(Snapshot);
	}
	return EActiveTimerReturnType::Continue;
}

// ===================== Input =====================

FReply SDLCreator::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	// Letters typed into the name box bubble up here when the box does not use them: they are not shortcuts.
	const bool bTyping = !bUIHidden && NameBox.IsValid() && NameBox->HasKeyboardFocus();
	if (!bTyping && InKeyEvent.IsControlDown() && !InKeyEvent.IsAltDown())
	{
		if (Key == EKeys::Z)
		{
			if (InKeyEvent.IsShiftDown())
			{
				Redo();
			}
			else
			{
				Undo();
			}
			return FReply::Handled();
		}
		if (Key == EKeys::Y)
		{
			Redo();
			return FReply::Handled();
		}
	}
	if (bUIHidden && !Key.IsModifierKey())
	{
		// Any key brings the panels back (Esc too: it does not leave from the hidden view).
		bUIHidden = false;
		return FReply::Handled();
	}
	if (!bTyping && Key == EKeys::H && !InKeyEvent.IsControlDown() && !InKeyEvent.IsAltDown())
	{
		bUIHidden = true;
		// As the HIDE UI button: a focused child in the panels is about to collapse, so the keys must come here.
		return FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::SetDirectly);
	}
	if (Key == EKeys::Escape)
	{
		// After a death Esc does nothing: one slip must not throw the new hero away (RANDOM HERO is a button).
		if (Mode != EDLCreatorMode::NewHero)
		{
			Close(false);
		}
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

FReply SDLCreator::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bDragging = true;
		return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this), EFocusCause::Mouse);
	}
	return FReply::Unhandled();
}

FReply SDLCreator::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (bDragging && MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bDragging = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply SDLCreator::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (bDragging && Stage.IsValid())
	{
		Stage->AddYaw(-MouseEvent.GetCursorDelta().X * 0.45f);
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SDLCreator::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (Stage.IsValid())
	{
		Stage->AddZoom(MouseEvent.GetWheelDelta());
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

#undef LOCTEXT_NAMESPACE
