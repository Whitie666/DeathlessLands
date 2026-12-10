#include "UI/Loading/DLMenuModern.h"

#include "UI/DLRoyalSlateStyle.h"
#include "Audio/DLSoundLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "Components/BackgroundBlur.h"
#include "Components/ContentWidget.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Containers/Ticker.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Scalability.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBackgroundBlur.h"

namespace DLMenuModernPrivate
{
	static TAutoConsoleVariable<int32> CVarMenuModern(TEXT("dl.UI.MenuModern"), 1,
		TEXT("main_menu_modern: 1 = translucent glass main menu with hover effects, 0 = old opaque look. Read when a menu opens."));
	static TAutoConsoleVariable<float> CVarGlassOpacity(TEXT("dl.UI.MenuGlassOpacity"), 0.45f,
		TEXT("main_menu_modern: share of the plum panel fill that stays (0.2..1; 1 = old opaque panels)."));
	static TAutoConsoleVariable<float> CVarGlassBlur(TEXT("dl.UI.MenuGlassBlur"), 8.f,
		TEXT("main_menu_modern: background blur strength behind menu panels (0 = none). Halved on Medium, off on Low post process quality."));
	static TAutoConsoleVariable<int32> CVarHoverSound(TEXT("dl.UI.MenuHoverSound"), 1,
		TEXT("main_menu_modern: play UI.Hover when a menu button lights up."));

	// ---------------------------------------------------------------- procedural textures (no new assets)
	// Small transient textures, made once and rooted (Slate brushes hold raw pointers GC does not see).
	// RGB is always white or black; only alpha varies, so they look the same in SDR and HDR.
	static UTexture2D* MakeAlphaTexture(int32 W, int32 H, uint8 Grey, TFunctionRef<float(float U, float V)> Alpha)
	{
		TArray64<uint8> Pixels;
		Pixels.SetNumUninitialized((int64)W * H * 4);
		for (int32 Y = 0; Y < H; ++Y)
		{
			for (int32 X = 0; X < W; ++X)
			{
				const float U = (X + 0.5f) / W;
				const float V = (Y + 0.5f) / H;
				uint8* P = Pixels.GetData() + ((int64)Y * W + X) * 4;
				P[0] = Grey; P[1] = Grey; P[2] = Grey;   // B G R
				P[3] = (uint8)FMath::Clamp(FMath::RoundToInt(FMath::Clamp(Alpha(U, V), 0.f, 1.f) * 255.f), 0, 255);
			}
		}
		UTexture2D* Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8, NAME_None, Pixels);
		if (!Tex)
		{
			return nullptr;
		}
		Tex->Filter = TF_Bilinear;
		Tex->LODGroup = TEXTUREGROUP_UI;
		Tex->UpdateResource();
		Tex->AddToRoot();
		return Tex;
	}

	static float Smooth(float E0, float E1, float X)
	{
		const float T = FMath::Clamp((X - E0) / (E1 - E0), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	static const FSlateBrush* TextureBrush(UTexture2D* Tex, FVector2D ImageSize, FLinearColor Tint = FLinearColor::White)
	{
		if (!Tex)
		{
			return nullptr;
		}
		FSlateBrush* B = new FSlateBrush();   // lives for the whole run, like the texture
		B->SetResourceObject(Tex);
		B->ImageSize = ImageSize;
		B->DrawAs = ESlateBrushDrawType::Image;
		B->TintColor = FSlateColor(Tint);
		return B;
	}

	/** Glass sheen: soft white light on the top ~45 % of a panel, fading out toward the sides and corners. */
	static UTexture2D* SheenTexture()
	{
		static UTexture2D* Tex = MakeAlphaTexture(64, 64, 255, [](float U, float V)
		{
			const float Top = FMath::Square(1.f - Smooth(0.f, 0.45f, V));
			const float Sides = Smooth(0.f, 0.18f, U) * Smooth(0.f, 0.18f, 1.f - U) * Smooth(0.f, 0.06f, V);
			return 0.085f * Top * Sides;
		});
		return Tex;
	}

	/** Shine sweep: a soft vertical light band (bright centre, transparent sides, fades at top/bottom). */
	static UTexture2D* ShineTexture()
	{
		static UTexture2D* Tex = MakeAlphaTexture(64, 32, 255, [](float U, float V)
		{
			const float Band = FMath::Square(FMath::Sin(U * PI));
			const float Edge = Smooth(0.f, 0.3f, V) * Smooth(0.f, 0.3f, 1.f - V);
			return Band * Band * Edge;
		});
		return Tex;
	}

	struct FHoverFx
	{
		TWeakObjectPtr<UCommonButtonBase> Button;
		TWeakObjectPtr<UWidget> Holder;      // the overlay that holds glow + shine + button (for its width)
		TWeakObjectPtr<UImage> Halo;
		TWeakObjectPtr<UImage> Glow;
		TWeakObjectPtr<UImage> Shine;
		TWeakObjectPtr<UTextBlock> Label;
		int32 BaseSpacing = 160;
		int32 LastSpacing = -1;
		float Hot = 0.f;        // 0..1 smoothed hover / focus
		float ShineT = -1.f;    // <0 idle, 0..1 sweeping
		bool bWasHot = false;
	};

	struct FEntrance
	{
		TWeakObjectPtr<UWidget> Widget;
		float FinalOpacity = 1.f;
	};

	struct FMenuFx
	{
		TWeakObjectPtr<UUserWidget> Menu;
		TArray<FHoverFx> Buttons;
		TArray<FEntrance> Entrance;
		float Age = 0.f;
		bool bEntranceDone = false;
	};

	static TArray<TSharedPtr<FMenuFx>> GMenus;
	static FTSTicker::FDelegateHandle GTickHandle;

	static TSharedPtr<FMenuFx> FindOrAdd(UUserWidget* Menu)
	{
		for (const TSharedPtr<FMenuFx>& M : GMenus)
		{
			if (M->Menu.Get() == Menu)
			{
				return M;
			}
		}
		TSharedPtr<FMenuFx> New = MakeShared<FMenuFx>();
		New->Menu = Menu;
		GMenus.Add(New);
		return New;
	}

	static void TickButton(FMenuFx& M, FHoverFx& B, float Dt)
	{
		UCommonButtonBase* Button = B.Button.Get();
		if (!Button)
		{
			return;
		}
		const bool bHot = Button->GetIsEnabled() && Button->IsVisible()
			&& (Button->IsHovered() || Button->HasAnyUserFocus() || Button->HasFocusedDescendants());
		B.Hot += ((bHot ? 1.f : 0.f) - B.Hot) * (1.f - FMath::Exp(-Dt * 13.f));
		if (FMath::Abs(B.Hot - (bHot ? 1.f : 0.f)) < 0.002f)
		{
			B.Hot = bHot ? 1.f : 0.f;
		}
		if (bHot && !B.bWasHot)
		{
			B.ShineT = 0.f;
			if (M.Age > 0.35f && CVarHoverSound.GetValueOnGameThread() != 0)
			{
				UDLSoundLibrary::PlayUISound(Button->GetOwningPlayer(), TEXT("UI.Hover"));
			}
		}
		B.bWasHot = bHot;

		const float H = B.Hot;
		Button->SetRenderScale(FVector2D(1.f + 0.035f * H, 1.f + 0.035f * H));
		if (UImage* Glow = B.Glow.Get())
		{
			Glow->SetRenderOpacity(H);
		}
		if (UImage* Halo = B.Halo.Get())
		{
			Halo->SetRenderOpacity(0.85f * H);
		}
		if (UTextBlock* Label = B.Label.Get())
		{
			Label->SetColorAndOpacity(FSlateColor(FMath::Lerp(DLRoyalSlate::Gold(), DLRoyalSlate::GoldBright(), H)));
			const int32 Spacing = B.BaseSpacing + FMath::RoundToInt(70.f * H);
			if (FMath::Abs(Spacing - B.LastSpacing) >= 4 || (H == 0.f && Spacing != B.LastSpacing))
			{
				FSlateFontInfo Font = Label->GetFont();
				Font.LetterSpacing = Spacing;
				Label->SetFont(Font);
				B.LastSpacing = Spacing;
			}
		}
		if (UImage* Shine = B.Shine.Get())
		{
			if (B.ShineT >= 0.f)
			{
				B.ShineT += Dt / 0.6f;
				const UWidget* Holder = B.Holder.Get();
				const float Width = Holder ? (float)Holder->GetCachedGeometry().GetLocalSize().X : 360.f;
				const float T = FMath::Clamp(B.ShineT, 0.f, 1.f);
				const float Eased = 1.f - FMath::Pow(1.f - T, 2.f);
				Shine->SetRenderTranslation(FVector2D(FMath::Lerp(-120.f, FMath::Max(Width, 120.f), Eased), 0.f));
				Shine->SetRenderOpacity(0.55f * FMath::Sin(T * PI));
				if (B.ShineT >= 1.f)
				{
					B.ShineT = -1.f;
					Shine->SetRenderOpacity(0.f);
				}
			}
		}
	}

	static bool TickAll(float DeltaTime)
	{
		const float Dt = FMath::Clamp(DeltaTime, 0.f, 0.05f);
		for (int32 i = GMenus.Num() - 1; i >= 0; --i)
		{
			FMenuFx& M = *GMenus[i];
			UUserWidget* Menu = M.Menu.Get();
			if (!Menu)
			{
				GMenus.RemoveAt(i);
				continue;
			}
			if (!Menu->IsInViewport())
			{
				continue;
			}
			M.Age += Dt;
			if (!M.bEntranceDone)
			{
				bool bAllDone = true;
				for (int32 E = 0; E < M.Entrance.Num(); ++E)
				{
					UWidget* W = M.Entrance[E].Widget.Get();
					if (!W)
					{
						continue;
					}
					const float T = FMath::Clamp((M.Age - 0.07f * E) / 0.45f, 0.f, 1.f);
					const float Ease = 1.f - FMath::Pow(1.f - T, 3.f);
					W->SetRenderOpacity(M.Entrance[E].FinalOpacity * Ease);
					W->SetRenderTranslation(FVector2D(0.f, 18.f * (1.f - Ease)));
					bAllDone &= (T >= 1.f);
				}
				M.bEntranceDone = bAllDone;
			}
			for (FHoverFx& B : M.Buttons)
			{
				TickButton(M, B, Dt);
			}
		}
		if (GMenus.Num() == 0)
		{
			GTickHandle.Reset();
			return false;   // stop ticking until the next menu
		}
		return true;
	}

	static void EnsureTicker()
	{
		if (!GTickHandle.IsValid())
		{
			GTickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickAll));
		}
	}

	static FSlateBrush RoundedBrush(const FLinearColor& Fill, float Radius, const FLinearColor& Outline = FLinearColor::Transparent, float OutlineWidth = 0.f)
	{
		FSlateRoundedBoxBrush Rounded(Fill, Radius, Outline, OutlineWidth);
		return FSlateBrush(Rounded);
	}

	/** Puts Replacement where Child is in Child's parent (content widget or any panel), keeping slot layout simple. */
	static bool ReplaceInParent(UWidget* Child, UWidget* Replacement)
	{
		UPanelWidget* Parent = Child ? Child->GetParent() : nullptr;
		if (!Parent || !Replacement)
		{
			return false;
		}
		if (UContentWidget* Content = Cast<UContentWidget>(Parent))
		{
			Content->SetContent(Replacement);   // the old content is removed by SetContent
			return true;
		}
		const int32 Index = Parent->GetChildIndex(Child);
		Parent->RemoveChildAt(Index);
		UPanelSlot* NewSlot = Parent->InsertChildAt(Index, Replacement);
		if (UVerticalBoxSlot* V = Cast<UVerticalBoxSlot>(NewSlot))
		{
			V->SetHorizontalAlignment(HAlign_Fill);
			V->SetVerticalAlignment(VAlign_Center);
			V->SetPadding(FMargin(0.f, 3.f, 0.f, 3.f));
		}
		return true;
	}

	/** Walks up from W to the direct child of Root. */
	static UWidget* TopLevelOf(UWidget* W, UWidget* Root)
	{
		while (W && W->GetParent() && W->GetParent() != Root)
		{
			W = W->GetParent();
		}
		return (W && W->GetParent() == Root) ? W : nullptr;
	}
}

namespace DLMenuModern
{
	using namespace DLMenuModernPrivate;

	bool IsEnabled()
	{
		return CVarMenuModern.GetValueOnGameThread() != 0;
	}

	float GlassOpacity()
	{
		return FMath::Clamp(CVarGlassOpacity.GetValueOnGameThread(), 0.2f, 1.f);
	}

	float GlassBlur()
	{
		float Blur = FMath::Max(0.f, CVarGlassBlur.GetValueOnGameThread());
		const int32 PP = Scalability::GetQualityLevels().PostProcessQuality;
		if (PP <= 0)
		{
			Blur = 0.f;          // Low: no blur pass at all (fill alone, a bit denser below)
		}
		else if (PP == 1)
		{
			Blur *= 0.5f;        // Medium: cheaper kernel
		}
		return Blur;
	}

	const FSlateBrush* VignetteBrush()
	{
		// Radial vignette, stronger at the bottom (footer) and corners. Black, alpha only.
		static const FSlateBrush* Brush = TextureBrush(MakeAlphaTexture(128, 128, 0, [](float U, float V)
		{
			const float DX = (U - 0.5f) * 1.6f;
			const float DY = (V - 0.45f) * 1.9f;
			const float D = FMath::Sqrt(DX * DX + DY * DY);
			return 0.62f * Smooth(0.45f, 1.25f, D) + 0.28f * Smooth(0.78f, 1.f, V);
		}), FVector2D(8.f, 8.f));
		return Brush;
	}

	const FSlateBrush* LeftShadeBrush()
	{
		// Left 55 % shade behind title + buttons, so lighter panels keep the gold text readable.
		static const FSlateBrush* Brush = TextureBrush(MakeAlphaTexture(256, 4, 0, [](float U, float)
		{
			return 0.46f * (1.f - Smooth(0.f, 0.55f, U));
		}), FVector2D(8.f, 8.f));
		return Brush;
	}

	void AddHoverFx(UUserWidget* Menu, UCommonButtonBase* Button)
	{
		if (!Menu || !Button || !Menu->WidgetTree || !IsEnabled())
		{
			return;
		}
		const FName FxName(*FString::Printf(TEXT("%s_Fx"), *Button->GetName()));
		if (Menu->GetWidgetFromName(FxName) || (Button->GetParent() && Button->GetParent()->GetFName() == FxName))
		{
			return;   // already done
		}
		UWidgetTree* Tree = Menu->WidgetTree;
		UOverlay* Fx = Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), FxName);
		if (!Fx || !ReplaceInParent(Button, Fx))
		{
			return;
		}
		Fx->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

		// 1) soft purple halo just outside the row (the "glow")
		UImage* Halo = Tree->ConstructWidget<UImage>(UImage::StaticClass());
		Halo->SetBrush(RoundedBrush(DLRoyalSlate::Purple().CopyWithNewOpacity(0.20f), 30.f));
		Halo->SetVisibility(ESlateVisibility::HitTestInvisible);
		Halo->SetRenderOpacity(0.f);
		if (UOverlaySlot* S = Fx->AddChildToOverlay(Halo))
		{
			S->SetHorizontalAlignment(HAlign_Fill);
			S->SetVerticalAlignment(VAlign_Fill);
			S->SetPadding(FMargin(-8.f, -5.f, -8.f, -5.f));
		}
		// 2) see-through plum pill with a thin gold rim
		UImage* Glow = Tree->ConstructWidget<UImage>(UImage::StaticClass());
		Glow->SetBrush(RoundedBrush(FLinearColor(0.060f, 0.020f, 0.150f, 0.50f), 24.f, DLRoyalSlate::GoldBright().CopyWithNewOpacity(0.80f), 1.5f));
		Glow->SetVisibility(ESlateVisibility::HitTestInvisible);
		Glow->SetRenderOpacity(0.f);
		if (UOverlaySlot* S = Fx->AddChildToOverlay(Glow))
		{
			S->SetHorizontalAlignment(HAlign_Fill);
			S->SetVerticalAlignment(VAlign_Fill);
		}
		// 3) light sweep, clipped to the row
		UImage* Shine = nullptr;
		if (UTexture2D* ShineTex = ShineTexture())
		{
			USizeBox* Clip = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
			Clip->SetClipping(EWidgetClipping::ClipToBounds);
			Clip->SetVisibility(ESlateVisibility::HitTestInvisible);
			Shine = Tree->ConstructWidget<UImage>(UImage::StaticClass());
			FSlateBrush ShineBrush;
			ShineBrush.SetResourceObject(ShineTex);
			ShineBrush.ImageSize = FVector2D(120.f, 8.f);
			ShineBrush.DrawAs = ESlateBrushDrawType::Image;
			ShineBrush.TintColor = FSlateColor(FLinearColor(1.f, 0.86f, 0.55f, 0.45f));   // warm gold light, linear <= 1
			Shine->SetBrush(ShineBrush);
			Shine->SetRenderOpacity(0.f);
			Shine->SetVisibility(ESlateVisibility::HitTestInvisible);
			if (USizeBoxSlot* CS = Cast<USizeBoxSlot>(Clip->AddChild(Shine)))
			{
				CS->SetHorizontalAlignment(HAlign_Left);
				CS->SetVerticalAlignment(VAlign_Fill);
			}
			if (UOverlaySlot* S = Fx->AddChildToOverlay(Clip))
			{
				S->SetHorizontalAlignment(HAlign_Fill);
				S->SetVerticalAlignment(VAlign_Fill);
				S->SetPadding(FMargin(6.f, 2.f, 6.f, 2.f));
			}
		}
		// 4) the button itself on top
		if (UOverlaySlot* S = Fx->AddChildToOverlay(Button))
		{
			S->SetHorizontalAlignment(HAlign_Fill);
			S->SetVerticalAlignment(VAlign_Fill);
		}
		Button->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));

		FHoverFx B;
		B.Button = Button;
		B.Holder = Fx;
		B.Halo = Halo;
		B.Glow = Glow;
		B.Shine = Shine;
		if (UTextBlock* Label = Cast<UTextBlock>(Button->GetWidgetFromName(TEXT("Label"))))
		{
			B.Label = Label;
			B.BaseSpacing = Label->GetFont().LetterSpacing;
			B.LastSpacing = B.BaseSpacing;
		}
		Button->OnClicked().AddWeakLambda(Button, [WeakButton = TWeakObjectPtr<UCommonButtonBase>(Button)]()
		{
			if (UCommonButtonBase* Btn = WeakButton.Get())
			{
				UDLSoundLibrary::PlayUISound(Btn->GetOwningPlayer(), TEXT("UI.Click"));
			}
		});
		FindOrAdd(Menu)->Buttons.Add(B);
		EnsureTicker();
	}

	void ApplyToRoyalMenu(UUserWidget* Menu)
	{
		if (!Menu || !Menu->WidgetTree || !IsEnabled())
		{
			return;
		}
		UWidgetTree* Tree = Menu->WidgetTree;
		UWidget* Root = Menu->GetRootWidget();

		// ---- 1) frosted glass panels: the plum fill becomes see-through, a blur sits under it, a sheen on top ----
		TArray<UImage*> Fills;
		TArray<UCommonButtonBase*> Buttons;
		Tree->ForEachWidget([&Fills, &Buttons](UWidget* W)
		{
			if (UImage* Img = Cast<UImage>(W))
			{
				const UObject* Res = Img->GetBrush().GetResourceObject();
				if (Res && Res->GetName().Contains(TEXT("Fill_9Slice")))
				{
					Fills.Add(Img);
				}
			}
			else if (UCommonButtonBase* Btn = Cast<UCommonButtonBase>(W))
			{
				Buttons.Add(Btn);
			}
		});
		const float Blur = GlassBlur();
		// Without blur a slightly denser fill keeps the text readable on Low.
		const float Opacity = Blur > 0.f ? GlassOpacity() : FMath::Min(1.f, GlassOpacity() + 0.15f);
		for (UImage* Fill : Fills)
		{
			Fill->SetColorAndOpacity(FLinearColor(1.f, 1.f, 1.f, Opacity));
			UOverlay* Frame = Cast<UOverlay>(Fill->GetParent());
			if (!Frame)
			{
				continue;
			}
			if (UTexture2D* SheenTex = SheenTexture())
			{
				UImage* Sheen = Tree->ConstructWidget<UImage>(UImage::StaticClass());
				FSlateBrush SheenBrush;
				SheenBrush.SetResourceObject(SheenTex);
				SheenBrush.ImageSize = FVector2D(8.f, 8.f);   // tiny desired size: never grows the panel
				SheenBrush.DrawAs = ESlateBrushDrawType::Image;
				Sheen->SetBrush(SheenBrush);
				Sheen->SetVisibility(ESlateVisibility::HitTestInvisible);
				if (UOverlaySlot* S = Cast<UOverlaySlot>(Frame->InsertChildAt(Frame->GetChildIndex(Fill) + 1, Sheen)))
				{
					S->SetHorizontalAlignment(HAlign_Fill);
					S->SetVerticalAlignment(VAlign_Fill);
					S->SetPadding(FMargin(12.f));
				}
			}
			if (Blur > 0.f)
			{
				UBackgroundBlur* Glass = Tree->ConstructWidget<UBackgroundBlur>(UBackgroundBlur::StaticClass());
				Glass->SetBlurStrength(Blur);
				Glass->SetCornerRadius(FVector4(20.f, 20.f, 20.f, 20.f));
				Glass->SetApplyAlphaToBlur(true);
				Glass->SetVisibility(ESlateVisibility::HitTestInvisible);
				// Inset to the inside of the ring: the 9-slice edge fades out, the blur must not show a hard edge there.
				if (UOverlaySlot* S = Cast<UOverlaySlot>(Frame->InsertChildAt(0, Glass)))
				{
					S->SetHorizontalAlignment(HAlign_Fill);
					S->SetVerticalAlignment(VAlign_Fill);
					S->SetPadding(FMargin(16.f));
				}
			}
		}

		// ---- 2) modern spacing: a little more air between rows ----
		for (UCommonButtonBase* Btn : Buttons)
		{
			UWidget* Row = Btn->GetParent();   // SizeBox "<name>_Row" from FitRoyalPanels
			if (Row && Cast<UVerticalBoxSlot>(Row->Slot))
			{
				Cast<UVerticalBoxSlot>(Row->Slot)->SetPadding(FMargin(0.f, 4.f, 0.f, 4.f));
			}
		}

		// ---- 3) hover effects on every Royal button (menu rows + language picker) ----
		for (UCommonButtonBase* Btn : Buttons)
		{
			AddHoverFx(Menu, Btn);
		}

		// ---- 4) entrance: title, button panel, right column, language picker, footer fade + rise in ----
		TSharedPtr<FMenuFx> Fx = FindOrAdd(Menu);
		auto AddEntrance = [&Fx, Root](UWidget* W, float FinalOpacity)
		{
			UWidget* Top = W ? TopLevelOf(W, Root) : nullptr;
			if (!Top)
			{
				return;
			}
			for (const FEntrance& E : Fx->Entrance)
			{
				if (E.Widget.Get() == Top)
				{
					return;
				}
			}
			Top->SetRenderOpacity(0.f);
			Fx->Entrance.Add({ Top, FinalOpacity });
		};
		AddEntrance(Menu->GetWidgetFromName(TEXT("Title")), 1.f);
		AddEntrance(Menu->GetWidgetFromName(TEXT("EnterButton")), 1.f);
		AddEntrance(Menu->GetWidgetFromName(TEXT("RightColumn")), 1.f);
		AddEntrance(Menu->GetWidgetFromName(TEXT("TidingsText")), 1.f);   // if the column was not built
		AddEntrance(Menu->GetWidgetFromName(TEXT("ServerText")), 1.f);
		AddEntrance(Menu->GetWidgetFromName(TEXT("LanguageBox")), 1.f);
		AddEntrance(Menu->GetWidgetFromName(TEXT("FooterText")), 0.72f);   // quieter footer
		EnsureTicker();
	}

	TSharedRef<SWidget> GlassFrame(const TSharedRef<SWidget>& Content, const FMargin& Padding)
	{
		const float Blur = GlassBlur();
		const float Opacity = Blur > 0.f ? GlassOpacity() : FMath::Min(1.f, GlassOpacity() + 0.15f);
		// Same shape and colours as DLRoyalSlate::Panel(), fill alpha scaled (brush rebuilt per frame build: cheap).
		TSharedRef<FSlateRoundedBoxBrush> PanelBrush = MakeShared<FSlateRoundedBoxBrush>(
			DLRoyalSlate::Plum().CopyWithNewOpacity(0.94f * Opacity), 22.f, DLRoyalSlate::Purple(), 2.f);
		static const FSlateBrush* Sheen = TextureBrush(SheenTexture(), FVector2D(8.f, 8.f));

		TSharedRef<SOverlay> Glass = SNew(SOverlay);
		if (Blur > 0.f)
		{
			Glass->AddSlot()
				.Padding(2.f)
				[
					SNew(SBackgroundBlur)
					.BlurStrength(Blur)
					.CornerRadius(FVector4(21.f, 21.f, 21.f, 21.f))
					.bApplyAlphaToBlur(true)
					.Visibility(EVisibility::HitTestInvisible)
				];
		}
		Glass->AddSlot()
			[
				// The brush is captured by the lambda so it lives as long as the widget.
				SNew(SImage)
				.Image_Lambda([PanelBrush]() -> const FSlateBrush* { return &PanelBrush.Get(); })
				.Visibility(EVisibility::HitTestInvisible)
			];
		if (Sheen)
		{
			Glass->AddSlot()
				.Padding(6.f)
				[
					SNew(SImage).Image(Sheen).Visibility(EVisibility::HitTestInvisible)
				];
		}
		Glass->AddSlot()
			[
				SNew(SBox).Padding(Padding)[ Content ]
			];

		TSharedRef<SOverlay> Root = SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SBorder)
				.BorderImage(DLRoyalSlate::Halo(0))
				.Padding(5.f)
				[
					SNew(SBorder)
					.BorderImage(DLRoyalSlate::Halo(1))
					.Padding(4.f)
					[
						Glass
					]
				]
			];
		if (const FSlateBrush* Brace = DLRoyalSlate::BraceCorner())
		{
			Root->AddSlot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
				[
					SNew(SImage).Image(Brace).Visibility(EVisibility::HitTestInvisible)
				];
		}
		static const FSlateBrush* Gem = []() -> const FSlateBrush*
		{
			UObject* Tex = LoadObject<UObject>(nullptr, TEXT("/Game/UI/Frames/T_UI_Gem_Side.T_UI_Gem_Side"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Tex)
			{
				return nullptr;
			}
			if (!Tex->IsRooted())
			{
				Tex->AddToRoot();
			}
			FSlateBrush* B = new FSlateBrush();
			B->SetResourceObject(Tex);
			B->ImageSize = FVector2D(22.f, 33.f);
			B->DrawAs = ESlateBrushDrawType::Image;
			return B;
		}();
		if (Gem)
		{
			for (const EHorizontalAlignment H : { HAlign_Left, HAlign_Right })
			{
				Root->AddSlot()
					.HAlign(H)
					.VAlign(VAlign_Center)
					.Padding(H == HAlign_Left ? FMargin(-1.f, 0.f, 0.f, 0.f) : FMargin(0.f, 0.f, -1.f, 0.f))
					[
						SNew(SImage).Image(Gem).Visibility(EVisibility::HitTestInvisible)
					];
			}
		}
		return Root;
	}

	TOptional<FSlateRenderTransform> HoverTransform(const TWeakPtr<SWidget>& Button, const TSharedRef<float>& State, float MaxScale)
	{
		const TSharedPtr<SWidget> Btn = Button.Pin();
		if (!Btn.IsValid() || !IsEnabled())
		{
			return TOptional<FSlateRenderTransform>();
		}
		const bool bHot = Btn->IsHovered() || Btn->HasAnyUserFocus().IsSet();
		const float Dt = FSlateApplication::IsInitialized() ? FMath::Clamp(FSlateApplication::Get().GetDeltaTime(), 0.f, 0.05f) : 0.016f;
		float& S = State.Get();
		S += ((bHot ? 1.f : 0.f) - S) * (1.f - FMath::Exp(-Dt * 13.f));
		return FSlateRenderTransform(FScale2f(1.f + (MaxScale - 1.f) * S));
	}
}
