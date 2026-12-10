#include "UI/DLRoyalSlateStyle.h"
#include "UI/Modern/DLUIModern.h"   // ui_modern: modern glass look when dl.UI.Modern is on

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Engine/Texture2D.h"
#include "Engine/Font.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Images/SImage.h"
#include "Math/TransformCalculus2D.h"
#include "Rendering/SlateRenderTransform.h"

namespace DLRoyalSlatePrivate
{
	// Loaded once and rooted: Slate brushes/fonts hold raw pointers that GC does not see.
	static UObject* LoadRooted(const TCHAR* Path)
	{
		UObject* Obj = LoadObject<UObject>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Obj && !Obj->IsRooted())
		{
			Obj->AddToRoot();
		}
		return Obj;
	}

	// game_font pack (8 Dec 2026): Deathless Royal / Deathless Text composite fonts, imported by Tools/game_font.
	static TAutoConsoleVariable<int32> CVarGameFont(TEXT("dl.UI.GameFont"), 1,
		TEXT("1 = Deathless Royal/Text fonts in Slate menus and HUD text (default), 0 = old Cinzel + engine Roboto (text built after the change)."));
	static TAutoConsoleVariable<int32> CVarTitleCutMin(TEXT("dl.UI.TitleCutMinSize"), 26,
		TEXT("Slate titles from this size up use the blade-cut Deathless Royal face; smaller ones the uncut Royal Small face."));

	static bool GameFontsOn() { return CVarGameFont.GetValueOnAnyThread() != 0; }
	static int32 TitleCutMinSize() { return FMath::Max(1, CVarTitleCutMin.GetValueOnAnyThread()); }

	static UObject* RoyalFont()
	{
		static UObject* Font = LoadRooted(TEXT("/Game/UI/Fonts/Deathless/F_DeathlessRoyal.F_DeathlessRoyal"));
		return Font;
	}

	static UObject* TextFont()
	{
		static UObject* Font = LoadRooted(TEXT("/Game/UI/Fonts/Deathless/F_DeathlessText.F_DeathlessText"));
		return Font;
	}

	// Royal borders v3 (7 Dec): one amethyst in a gothic setting in the middle of the left and right side.
	static const FSlateBrush* SideGem()
	{
		static FSlateBrush Brush;
		static bool bTried = false;
		static bool bOk = false;
		if (!bTried)
		{
			bTried = true;
			if (UObject* Tex = LoadRooted(TEXT("/Game/UI/Frames/T_UI_Gem_Side.T_UI_Gem_Side")))
			{
				Brush.SetResourceObject(Tex);
				Brush.ImageSize = FVector2D(22.f, 33.f);
				Brush.DrawAs = ESlateBrushDrawType::Image;
				bOk = true;
			}
		}
		return bOk ? &Brush : nullptr;
	}
}

namespace DLRoyalSlate
{
	const FButtonStyle& Button()
	{
		if (DLUIModern::IsEnabled()) return DLUIModern::PillButton();   // ui_modern
		static const FButtonStyle Style = []()
		{
			FButtonStyle B;
			B.SetNormal(FSlateRoundedBoxBrush(Plum().CopyWithNewOpacity(0.88f), 22.f, PurpleDim(), 1.5f));
			B.SetHovered(FSlateRoundedBoxBrush(FLinearColor(0.043f, 0.014f, 0.107f, 0.95f), 22.f, GoldBright(), 2.f));
			B.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.070f, 0.025f, 0.160f, 1.f), 22.f, GoldBright(), 2.f));
			B.SetDisabled(FSlateRoundedBoxBrush(Plum().CopyWithNewOpacity(0.5f), 22.f, PurpleDim().CopyWithNewOpacity(0.5f), 1.f));
			B.SetNormalPadding(FMargin(0.f));
			B.SetPressedPadding(FMargin(0.f, 1.f, 0.f, -1.f));
			return B;
		}();
		return Style;
	}

	const FButtonStyle& SmallButton()
	{
		if (DLUIModern::IsEnabled()) return DLUIModern::SmallButton();   // ui_modern
		static const FButtonStyle Style = []()
		{
			FButtonStyle B;
			B.SetNormal(FSlateRoundedBoxBrush(Plum().CopyWithNewOpacity(0.90f), 12.f, PurpleDim(), 1.f));
			B.SetHovered(FSlateRoundedBoxBrush(FLinearColor(0.043f, 0.014f, 0.107f, 0.96f), 12.f, GoldBright(), 1.5f));
			B.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.070f, 0.025f, 0.160f, 1.f), 12.f, GoldBright(), 1.5f));
			B.SetDisabled(FSlateRoundedBoxBrush(Plum().CopyWithNewOpacity(0.5f), 12.f, PurpleDim().CopyWithNewOpacity(0.5f), 1.f));
			B.SetNormalPadding(FMargin(0.f));
			B.SetPressedPadding(FMargin(0.f, 1.f, 0.f, -1.f));
			return B;
		}();
		return Style;
	}

	const FSlateBrush* Panel()
	{
		if (DLUIModern::IsEnabled()) return DLUIModern::GlassPanel();   // ui_modern
		static const FSlateRoundedBoxBrush Brush(Plum().CopyWithNewOpacity(0.94f), 22.f, Purple(), 2.f);
		return &Brush;
	}

	const FSlateBrush* Halo(int32 Ring)
	{
		if (DLUIModern::IsEnabled()) return DLUIModern::SoftHalo();   // ui_modern
		// Two faint purple rings outside the panel: the edge fades out instead of ending in a hard line.
		static const FSlateRoundedBoxBrush Outer(Purple().CopyWithNewOpacity(0.06f), 34.f);
		static const FSlateRoundedBoxBrush Inner(Purple().CopyWithNewOpacity(0.12f), 28.f);
		return Ring <= 0 ? &Outer : &Inner;
	}

	const FEditableTextBoxStyle& TextBox()
	{
		if (DLUIModern::IsEnabled()) return DLUIModern::TextBox();   // ui_modern
		static const FEditableTextBoxStyle Style = []()
		{
			FEditableTextBoxStyle S = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			const FSlateRoundedBoxBrush Normal(Plum(), 14.f, PurpleDim(), 1.5f);
			const FSlateRoundedBoxBrush Focused(FLinearColor(0.020f, 0.008f, 0.040f, 1.f), 14.f, GoldBright(), 2.f);
			S.SetBackgroundImageNormal(Normal);
			S.SetBackgroundImageHovered(Focused);
			S.SetBackgroundImageFocused(Focused);
			S.SetForegroundColor(Parchment());
			S.SetFocusedForegroundColor(FLinearColor::White);
			S.SetBackgroundColor(FLinearColor::White);
			S.SetPadding(FMargin(14.f, 8.f));
			return S;
		}();
		return Style;
	}

	const FSlateBrush* White()
	{
		static const FSlateColorBrush Brush(FLinearColor::White);
		return &Brush;
	}

	const FSlateBrush* BraceCorner()
	{
		// Royal borders fix (7 Dec): braces are one 9-slice (T_UI_Brace_Frame_Slate, 128 px, 1 texel = 1 Slate unit)
		// drawn over the whole frame, so they sit exactly on the panel's rounded corners at any size and never
		// reach outside the frame. Falls back to no braces if the texture is not imported yet.
		static FSlateBrush Brush;
		static bool bTried = false;
		static bool bOk = false;
		if (!bTried)
		{
			bTried = true;
			if (UObject* Tex = DLRoyalSlatePrivate::LoadRooted(TEXT("/Game/UI/Frames/T_UI_Brace_Frame_Slate.T_UI_Brace_Frame_Slate")))
			{
				Brush.SetResourceObject(Tex);
				Brush.ImageSize = FVector2D(128.f, 128.f);
				Brush.DrawAs = ESlateBrushDrawType::Box;
				Brush.Margin = FMargin(0.375f);
				bOk = true;
			}
		}
		return bOk ? &Brush : nullptr;
	}

	FSlateFontInfo TitleFont(int32 Size, int32 LetterSpacing)
	{
		FSlateFontInfo Info;
		if (UObject* Royal = DLRoyalSlatePrivate::GameFontsOn() ? DLRoyalSlatePrivate::RoyalFont() : nullptr)
		{
			// The blade cut reads well only at title sizes; smaller labels get the uncut Royal Small face.
			Info = FSlateFontInfo(Royal, Size, FName(Size >= DLRoyalSlatePrivate::TitleCutMinSize() ? TEXT("Title") : TEXT("Regular")));
		}
		else
		{
			static UObject* Cinzel = DLRoyalSlatePrivate::LoadRooted(TEXT("/Game/UI/Fonts/F_Cinzel.F_Cinzel"));
			Info = Cinzel ? FSlateFontInfo(Cinzel, Size, FName(TEXT("Regular"))) : FCoreStyle::GetDefaultFontStyle("Bold", Size);
		}
		Info.LetterSpacing = LetterSpacing;
		return Info;
	}

	FSlateFontInfo BodyFont(int32 Size, bool bBold, int32 LetterSpacing)
	{
		FSlateFontInfo Info = DefaultFontStyle(bBold ? FName(TEXT("Bold")) : FName(TEXT("Regular")), Size);
		Info.LetterSpacing = LetterSpacing;
		return Info;
	}

	FSlateFontInfo DefaultFontStyle(const FName InTypefaceFontName, const float InSize, const FFontOutlineSettings& InOutlineSettings)
	{
		static const FName MonoName(TEXT("Mono"));
		if (InTypefaceFontName != MonoName && DLRoyalSlatePrivate::GameFontsOn())
		{
			if (UObject* Text = DLRoyalSlatePrivate::TextFont())
			{
				return FSlateFontInfo(Text, InSize, InTypefaceFontName, InOutlineSettings);
			}
		}
		return FCoreStyle::GetDefaultFontStyle(InTypefaceFontName, InSize, InOutlineSettings);
	}

	TSharedRef<SWidget> Frame(const TSharedRef<SWidget>& Content, const FMargin& Padding)
	{
		if (DLUIModern::IsEnabled()) return DLUIModern::Frame(Content, Padding);   // ui_modern: glass, hairline, corner accents
		TSharedRef<SOverlay> Root = SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SBorder)
				.BorderImage(Halo(0))
				.Padding(5.f)
				[
					SNew(SBorder)
					.BorderImage(Halo(1))
					.Padding(4.f)
					[
						SNew(SBorder)
						.BorderImage(Panel())
						.Padding(Padding)
						[
							Content
						]
					]
				]
			];

		if (const FSlateBrush* Brace = BraceCorner())
		{
			// One layer over the whole frame (same rectangle as the halo + panel): the 9-slice keeps the braces on
			// the corners; nothing is drawn outside the frame, so neighbouring panels are never overlapped.
			Root->AddSlot()
				.HAlign(HAlign_Fill)
				.VAlign(VAlign_Fill)
				[
					SNew(SImage)
					.Image(Brace)
					.Visibility(EVisibility::HitTestInvisible)
				];
		}
		if (const FSlateBrush* Gem = DLRoyalSlatePrivate::SideGem())
		{
			// Centred on the panel outline (10 units in from the frame edge), inside the frame rectangle.
			for (const EHorizontalAlignment H : { HAlign_Left, HAlign_Right })
			{
				Root->AddSlot()
					.HAlign(H)
					.VAlign(VAlign_Center)
					.Padding(H == HAlign_Left ? FMargin(-1.f, 0.f, 0.f, 0.f) : FMargin(0.f, 0.f, -1.f, 0.f))
					[
						SNew(SImage)
						.Image(Gem)
						.Visibility(EVisibility::HitTestInvisible)
					];
			}
		}
		return Root;
	}
}
