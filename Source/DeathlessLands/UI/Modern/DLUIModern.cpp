// DeathlessLands - fix pack ui_modern (8 Dec 2026). See header.
#include "UI/Modern/DLUIModern.h"

#include "UI/Modern/DLHeroPreview.h"
#include "UI/DLRoyalSlateStyle.h"
#include "Audio/DLSoundLibrary.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/BackgroundBlur.h"
#include "Components/Button.h"
#include "Components/ContentWidget.h"
#include "Components/EditableTextBox.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Scalability.h"
#include "Styling/CoreStyle.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"

#define LOCTEXT_NAMESPACE "DLUIModern"

namespace DLUIModernPrivate
{
	static TAutoConsoleVariable<int32> CVarModern(TEXT("dl.UI.Modern"), 1,
		TEXT("ui_modern: 1 = modern Royal glass look for windows, HUD, slots, tooltips, Slate menus and canvas nameplates. 0 = old Royal look (reopen windows / change map)."));
	static TAutoConsoleVariable<float> CVarOpacity(TEXT("dl.UI.ModernOpacity"), 0.78f,
		TEXT("ui_modern: window glass fill opacity (0.3..1). HUD panels use 85 % of it."));
	static TAutoConsoleVariable<float> CVarBlur(TEXT("dl.UI.ModernBlur"), 6.f,
		TEXT("ui_modern: background blur strength behind windows (0 = none). Halved on Medium, off on Low post process quality. HUD panels never blur."));
	static TAutoConsoleVariable<int32> CVarHoverSound(TEXT("dl.UI.ModernHoverSound"), 1,
		TEXT("ui_modern: play UI.Hover when a window button lights up (never for item slots)."));
	static TAutoConsoleVariable<float> CVarScanHz(TEXT("dl.UI.ModernScanHz"), 30.f,
		TEXT("ui_modern: how often (per second) new UI widgets are looked for and restyled."));

	static FAutoConsoleCommand CmdRefresh(TEXT("DL.UI.ModernRefresh"),
		TEXT("ui_modern: restyle every live UI widget again (after changing dl.UI.Modern* CVars)."),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			for (TObjectIterator<UDLUIModernSubsystem> It; It; ++It)
			{
				if (!It->HasAnyFlags(RF_ClassDefaultObject)) It->ForceRescan();
			}
		}));

	// ------------------------------------------------------------------ procedural textures (no new assets)
	// Small transient textures made once and rooted (Slate brushes hold raw pointers GC does not see).
	// RGB is white (or black); only alpha varies, tints are linear and <= 1, so SDR and HDR look the same.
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
		Tex->SRGB = true;
		Tex->UpdateResource();
		Tex->AddToRoot();
		return Tex;
	}

	static float Smooth(float E0, float E1, float X)
	{
		const float T = FMath::Clamp((X - E0) / (E1 - E0), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	/** Soft white light on the top ~40 % of a panel, fading toward the sides. */
	static UTexture2D* SheenTexture()
	{
		static UTexture2D* Tex = MakeAlphaTexture(64, 64, 255, [](float U, float V)
		{
			const float Top = FMath::Square(1.f - Smooth(0.f, 0.40f, V));
			const float Sides = Smooth(0.f, 0.12f, U) * Smooth(0.f, 0.12f, 1.f - U) * Smooth(0.f, 0.04f, V);
			return 0.075f * Top * Sides;
		});
		return Tex;
	}

	/** Light sweep band (slot hover). */
	static UTexture2D* ShineTexture()
	{
		static UTexture2D* Tex = MakeAlphaTexture(64, 64, 255, [](float U, float V)
		{
			// Diagonal band: bright along U - 0.35 V = const, soft edges.
			const float D = FMath::Abs((U - 0.5f) + (V - 0.5f) * 0.45f);
			return FMath::Square(1.f - Smooth(0.f, 0.22f, D));
		});
		return Tex;
	}

	/** Gold divider: a thin line fading out at both ends. */
	static UTexture2D* DividerTexture()
	{
		static UTexture2D* Tex = MakeAlphaTexture(256, 4, 255, [](float U, float V)
		{
			const float Ends = Smooth(0.f, 0.22f, U) * Smooth(0.f, 0.22f, 1.f - U);
			const float Line = 1.f - Smooth(0.25f, 0.5f, FMath::Abs(V - 0.5f));
			return Ends * Line;
		});
		return Tex;
	}

	/** Corner accent: a 2 px quarter-round "L" for the top-left corner (flipped for the others), fading along its arms. */
	static UTexture2D* CornerTexture(int32 Corner)   // 0 TL, 1 TR, 2 BR, 3 BL
	{
		static UTexture2D* Tex[4] = { nullptr, nullptr, nullptr, nullptr };
		Corner = FMath::Clamp(Corner, 0, 3);
		if (!Tex[Corner])
		{
			Tex[Corner] = MakeAlphaTexture(64, 64, 255, [Corner](float U, float V)
			{
				if (Corner == 1 || Corner == 2) U = 1.f - U;
				if (Corner == 2 || Corner == 3) V = 1.f - V;
				// Arc of radius 0.30 around (0.33, 0.33) for the corner, then straight arms along the edges.
				const float X = U * 64.f, Y = V * 64.f;   // texels
				const float R = 18.f, C = 3.f + R;        // arc centre (C, C), line 2.2 px wide 3 px in from the edge
				float Dist;
				if (X < C && Y < C)
				{
					Dist = FMath::Abs(FMath::Sqrt(FMath::Square(C - X) + FMath::Square(C - Y)) - R);
				}
				else if (X >= C && Y < C)
				{
					Dist = FMath::Abs(Y - 3.f);
				}
				else if (Y >= C && X < C)
				{
					Dist = FMath::Abs(X - 3.f);
				}
				else
				{
					return 0.f;
				}
				const float Line = 1.f - Smooth(0.6f, 1.6f, Dist);
				const float Fade = 1.f - Smooth(0.45f, 1.f, FMath::Max(U, V));   // arms fade toward the middle of the edge
				// small diamond stud on the arc's middle
				const float SX = C - R * 0.7071f, SY = C - R * 0.7071f;
				const float Stud = 1.f - Smooth(2.2f, 3.4f, FMath::Abs(X - SX) + FMath::Abs(Y - SY));
				return FMath::Max(Line * Fade, Stud);
			});
		}
		return Tex[Corner];
	}

	/** Anti-aliased disc for the canvas HUD (rounded bars and plates). */
	static UTexture2D* DiscTex()
	{
		static UTexture2D* Tex = MakeAlphaTexture(64, 64, 255, [](float U, float V)
		{
			const float D = FMath::Sqrt(FMath::Square(U - 0.5f) + FMath::Square(V - 0.5f)) * 64.f;
			return 1.f - Smooth(30.5f, 32.f, D);
		});
		return Tex;
	}

	static FSlateBrush TexBrush(UTexture2D* Tex, FVector2D Size, const FLinearColor& Tint)
	{
		FSlateBrush B;
		B.SetResourceObject(Tex);
		B.ImageSize = Size;
		B.DrawAs = ESlateBrushDrawType::Image;
		B.TintColor = FSlateColor(Tint);
		return B;
	}

	static FSlateBrush Rounded(const FLinearColor& Fill, float Radius, const FLinearColor& Outline = FLinearColor::Transparent, float Width = 0.f, FVector2D Size = FVector2D::ZeroVector)
	{
		FSlateBrush B = FSlateRoundedBoxBrush(Fill, Radius, Outline, Width);
		B.ImageSize = Size;
		return B;
	}

	static FSlateBrush Pill(const FLinearColor& Fill, const FLinearColor& Outline = FLinearColor::Transparent, float Width = 0.f, FVector2D Size = FVector2D::ZeroVector)
	{
		FSlateBrush B = Rounded(Fill, 8.f, Outline, Width, Size);
		B.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
		return B;
	}

	static FString ResName(const FSlateBrush& Brush)
	{
		const UObject* Res = Brush.GetResourceObject();
		return Res ? Res->GetName() : FString();
	}

	static bool IsHUDPart(const FString& ClassName)
	{
		static const TCHAR* Parts[] = {
			TEXT("Vitals"), TEXT("SkillBar"), TEXT("RelicBar"), TEXT("ActionSlot"), TEXT("RelicSlot"), TEXT("PotionSlot"),
			TEXT("Minimap"), TEXT("QuestTracker"), TEXT("DPSMeter"), TEXT("PartyFrames"), TEXT("PartyMember"),
			TEXT("AllianceFrames"), TEXT("TargetFrame"), TEXT("CastBar"), TEXT("BuffRow"), TEXT("DebuffRow"), TEXT("StatusIcon"),
			TEXT("Nameplate"), TEXT("QuestMarker"), TEXT("MapMarker"), TEXT("ProgressBar"), TEXT("DiscoveryToast"),
			TEXT("RequestToast"), TEXT("DuelBanner"), TEXT("ReviveCountdown"), TEXT("HUDRoot"), TEXT("HUDLayout"), TEXT("QuestName") };
		for (const TCHAR* P : Parts)
		{
			if (ClassName.Contains(P)) return true;
		}
		return false;
	}

	static bool IsSkipped(const FString& ClassName)
	{
		// The main menu has its own modern pack (main_menu_modern); splash / loading are full-screen art.
		static const TCHAR* Skip[] = { TEXT("WBP_MainMenu"), TEXT("WBP_RoyalButton"), TEXT("WBP_LoadingScreen"), TEXT("WBP_StudioLogo"), TEXT("WBP_Credits") };
		for (const TCHAR* S : Skip)
		{
			if (ClassName.StartsWith(S)) return true;
		}
		return false;
	}

	static UOverlaySlot* AsOverlaySlot(UWidget* W) { return W ? Cast<UOverlaySlot>(W->Slot) : nullptr; }

	static UTextBlock* FirstText(UWidget* W)
	{
		if (UTextBlock* T = Cast<UTextBlock>(W)) return T;
		if (UPanelWidget* P = Cast<UPanelWidget>(W))
		{
			for (int32 i = 0; i < P->GetChildrenCount(); ++i)
			{
				if (UTextBlock* T = FirstText(P->GetChildAt(i))) return T;
			}
		}
		return nullptr;
	}

	static UDLUIModernSubsystem* SubsystemFor(const UUserWidget* W)
	{
		const UWorld* World = W ? W->GetWorld() : nullptr;
		const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
		return GI ? GI->GetSubsystem<UDLUIModernSubsystem>() : nullptr;
	}

	// ------------------------------------------------------------------ button styles
	static FButtonStyle MakeStyle(const FSlateBrush& N, const FSlateBrush& H, const FSlateBrush& P, const FSlateBrush& D, const FButtonStyle* Keep)
	{
		FButtonStyle S = Keep ? *Keep : FButtonStyle();
		S.SetNormal(N);
		S.SetHovered(H);
		S.SetPressed(P);
		S.SetDisabled(D);
		return S;
	}

	static const FLinearColor Clear(0.f, 0.f, 0.f, 0.f);

	static FButtonStyle GhostStyle(const FButtonStyle& Old, bool bPill)
	{
		auto Shape = [bPill](const FLinearColor& F, const FLinearColor& O, float W) { return bPill ? Pill(F, O, W) : Rounded(F, 8.f, O, W); };
		return MakeStyle(
			Shape(FLinearColor(1.f, 1.f, 1.f, 0.04f), DLUIModern::Hairline(), 1.f),
			Shape(FLinearColor(0.12f, 0.05f, 0.40f, 0.30f), DLRoyalSlate::GoldBright().CopyWithNewOpacity(0.85f), 1.f),
			Shape(FLinearColor(0.16f, 0.07f, 0.50f, 0.42f), DLRoyalSlate::GoldBright(), 1.f),
			Shape(FLinearColor(1.f, 1.f, 1.f, 0.02f), FLinearColor(1.f, 1.f, 1.f, 0.06f), 1.f),
			&Old);
	}

	static FButtonStyle TabStyle(const FButtonStyle& Old)
	{
		return MakeStyle(
			Rounded(Clear, 6.f),
			Rounded(FLinearColor(1.f, 1.f, 1.f, 0.035f), 6.f),
			Rounded(FLinearColor(1.f, 1.f, 1.f, 0.06f), 6.f),
			Rounded(Clear, 6.f),
			&Old);
	}

	static FButtonStyle ChipStyle(const FButtonStyle& Old, bool bActive)
	{
		if (bActive)
		{
			return MakeStyle(
				Pill(FLinearColor(0.14f, 0.06f, 0.48f, 0.55f), DLUIModern::Lavender().CopyWithNewOpacity(0.55f), 1.f),
				Pill(FLinearColor(0.18f, 0.08f, 0.58f, 0.62f), DLUIModern::Lavender().CopyWithNewOpacity(0.75f), 1.f),
				Pill(FLinearColor(0.20f, 0.09f, 0.62f, 0.70f), DLRoyalSlate::GoldBright(), 1.f),
				Pill(FLinearColor(1.f, 1.f, 1.f, 0.02f), FLinearColor(1.f, 1.f, 1.f, 0.06f), 1.f),
				&Old);
		}
		return MakeStyle(
			Pill(FLinearColor(1.f, 1.f, 1.f, 0.045f), FLinearColor(1.f, 1.f, 1.f, 0.08f), 1.f),
			Pill(FLinearColor(0.12f, 0.05f, 0.40f, 0.28f), DLUIModern::Lavender().CopyWithNewOpacity(0.45f), 1.f),
			Pill(FLinearColor(0.16f, 0.07f, 0.50f, 0.40f), DLUIModern::Lavender().CopyWithNewOpacity(0.65f), 1.f),
			Pill(FLinearColor(1.f, 1.f, 1.f, 0.02f), FLinearColor(1.f, 1.f, 1.f, 0.06f), 1.f),
			&Old);
	}

	static FButtonStyle CloseStyle(const FButtonStyle& Old)
	{
		return MakeStyle(
			Pill(FLinearColor(1.f, 1.f, 1.f, 0.04f), DLUIModern::Hairline(), 1.f),
			Pill(FLinearColor(0.12f, 0.05f, 0.40f, 0.35f), DLUIModern::Lavender().CopyWithNewOpacity(0.7f), 1.f),
			Pill(FLinearColor(0.16f, 0.07f, 0.50f, 0.45f), DLRoyalSlate::GoldBright(), 1.f),
			Pill(Clear),
			&Old);
	}

	static FScrollBarStyle ThinScrollBar()
	{
		FScrollBarStyle S = FCoreStyle::Get().GetWidgetStyle<FScrollBarStyle>("ScrollBar");
		const FSlateBrush Track = Pill(FLinearColor(1.f, 1.f, 1.f, 0.04f));
		const FSlateBrush Thumb = Pill(DLUIModern::Violet().CopyWithNewOpacity(0.55f));
		const FSlateBrush ThumbHot = Pill(DLUIModern::Lavender().CopyWithNewOpacity(0.80f));
		S.SetVerticalBackgroundImage(Track);
		S.SetHorizontalBackgroundImage(Track);
		S.SetVerticalTopSlotImage(Rounded(Clear, 0.f));
		S.SetVerticalBottomSlotImage(Rounded(Clear, 0.f));
		S.SetHorizontalTopSlotImage(Rounded(Clear, 0.f));
		S.SetHorizontalBottomSlotImage(Rounded(Clear, 0.f));
		S.SetNormalThumbImage(Thumb);
		S.SetHoveredThumbImage(ThumbHot);
		S.SetDraggedThumbImage(ThumbHot);
		return S;
	}

	// ------------------------------------------------------------------ per-image rules
	struct FCtx
	{
		UUserWidget* Owner = nullptr;
		UWidgetTree* Tree = nullptr;
		UDLUIModernSubsystem* Sub = nullptr;
		bool bHUD = false;
		TMap<TPair<UPanelWidget*, int32>, TSharedPtr<UDLUIModernSubsystem::FGroup>> Groups;
	};

	static UImage* AddImage(FCtx& C, UOverlay* Frame, int32 Index, const FSlateBrush& Brush, const FMargin& Pad,
		EHorizontalAlignment H = HAlign_Fill, EVerticalAlignment V = VAlign_Fill)
	{
		UImage* Img = C.Tree->ConstructWidget<UImage>(UImage::StaticClass());
		Img->SetBrush(Brush);
		Img->SetVisibility(ESlateVisibility::HitTestInvisible);
		UPanelSlot* PS = Index >= 0 ? Frame->InsertChildAt(FMath::Min(Index, Frame->GetChildrenCount()), Img) : Frame->AddChild(Img);
		if (UOverlaySlot* S = Cast<UOverlaySlot>(PS))
		{
			S->SetHorizontalAlignment(H);
			S->SetVerticalAlignment(V);
			S->SetPadding(Pad);
		}
		return Img;
	}

	static void GlassFill(FCtx& C, UImage* Fill, bool bWindow)
	{
		const float Inset = bWindow ? 10.f : 6.f;
		const float Radius = bWindow ? 14.f : 10.f;
		const float Blur = (bWindow && !C.bHUD) ? DLUIModern::WindowBlur() : 0.f;
		float Opacity = DLUIModern::WindowOpacity();
		if (C.bHUD) Opacity *= 0.85f;
		if (Blur <= 0.f) Opacity = FMath::Min(1.f, Opacity + 0.08f);

		const FVector2D Size = FVector2D(Fill->GetBrush().ImageSize);   // keeps the panel's desired size as it was
		Fill->SetBrush(Rounded(DLUIModern::GlassTop().CopyWithNewOpacity(Opacity), Radius, FLinearColor::Transparent, 0.f, Size));
		Fill->SetColorAndOpacity(FLinearColor::White);
		if (UOverlaySlot* S = AsOverlaySlot(Fill)) S->SetPadding(FMargin(Inset));

		UOverlay* Frame = Cast<UOverlay>(Fill->GetParent());
		if (!Frame) return;
		const int32 FillIndex = Frame->GetChildIndex(Fill);
		// soft top sheen over the glass (white, alpha <= 0.075)
		if (UTexture2D* SheenTex = SheenTexture())
		{
			AddImage(C, Frame, FillIndex + 1, TexBrush(SheenTex, FVector2D(8.f, 8.f), FLinearColor::White), FMargin(Inset + 2.f));
		}
		if (Blur > 0.f)
		{
			UBackgroundBlur* Glass = C.Tree->ConstructWidget<UBackgroundBlur>(UBackgroundBlur::StaticClass());
			Glass->SetBlurStrength(Blur);
			Glass->SetCornerRadius(FVector4(Radius, Radius, Radius, Radius));
			Glass->SetApplyAlphaToBlur(true);
			Glass->SetVisibility(ESlateVisibility::HitTestInvisible);
			if (UOverlaySlot* S = Cast<UOverlaySlot>(Frame->InsertChildAt(FillIndex, Glass)))
			{
				S->SetHorizontalAlignment(HAlign_Fill);
				S->SetVerticalAlignment(VAlign_Fill);
				S->SetPadding(FMargin(Inset));
			}
		}
		// soft outer glow (purple, very faint) just outside the glass
		AddImage(C, Frame, 0, Rounded(DLUIModern::Violet().CopyWithNewOpacity(bWindow ? 0.07f : 0.05f), Radius + 6.f), FMargin(Inset - 6.f));
	}

	static void HairlineRing(FCtx& C, UImage* Ring, bool bWindow)
	{
		const float Inset = bWindow ? 10.f : 6.f;
		const float Radius = bWindow ? 14.f : 10.f;
		const FVector2D Size = FVector2D(Ring->GetBrush().ImageSize);
		Ring->SetBrush(Rounded(FLinearColor::Transparent, Radius, DLUIModern::Hairline(), 1.f, Size));
		Ring->SetColorAndOpacity(FLinearColor::White);
		if (UOverlaySlot* S = AsOverlaySlot(Ring)) S->SetPadding(FMargin(Inset));
		UOverlay* Frame = Cast<UOverlay>(Ring->GetParent());
		if (!Frame) return;
		const int32 Index = Frame->GetChildIndex(Ring) + 1;
		AddImage(C, Frame, Index, Rounded(FLinearColor::Transparent, Radius - 1.f, DLUIModern::InnerLine(), 1.f), FMargin(Inset + 1.f));
		if (bWindow && !C.bHUD)
		{
			// four small gold corner accents, 3 px outside the hairline
			const EHorizontalAlignment Hs[4] = { HAlign_Left, HAlign_Right, HAlign_Right, HAlign_Left };
			const EVerticalAlignment Vs[4] = { VAlign_Top, VAlign_Top, VAlign_Bottom, VAlign_Bottom };
			for (int32 i = 0; i < 4; ++i)
			{
				if (UTexture2D* Tex = CornerTexture(i))
				{
					AddImage(C, Frame, -1, TexBrush(Tex, FVector2D(30.f, 30.f), DLRoyalSlate::Gold().CopyWithNewOpacity(0.92f)),
						FMargin(Inset - 4.f), Hs[i], Vs[i]);
				}
			}
		}
	}

	static void StyleImage(FCtx& C, UImage* Img)
	{
		const FString N = ResName(Img->GetBrush());
		if (N.IsEmpty()) return;
		const FVector2D Size = FVector2D(Img->GetBrush().ImageSize);
		if (N.Contains(TEXT("Fill_9Slice")))
		{
			GlassFill(C, Img, !N.Contains(TEXT("Small")));
		}
		else if (N.Contains(TEXT("Ring_9Slice")))
		{
			HairlineRing(C, Img, !N.Contains(TEXT("Small")));
		}
		else if (N.StartsWith(TEXT("T_UI_Gem_Side")) || N.Contains(TEXT("Brace")) || N.StartsWith(TEXT("T_UI_Button_Hover_Gems")))
		{
			Img->SetVisibility(ESlateVisibility::Collapsed);
		}
		else if (N.StartsWith(TEXT("T_UI_Crest_Top")))
		{
			Img->SetRenderTransformPivot(FVector2D(0.5f, 0.f));
			Img->SetRenderScale(FVector2D(0.6f, 0.6f));
			Img->SetRenderTranslation(FVector2D(0.f, 6.f));
		}
		else if (N.StartsWith(TEXT("T_UI_Divider")))
		{
			if (UTexture2D* Tex = DividerTexture())
			{
				const bool bPurple = N.Contains(TEXT("Purple"));
				Img->SetBrush(TexBrush(Tex, FVector2D(Size.X, FMath::Max(1.5f, FMath::Min(Size.Y, 2.f))),
					bPurple ? DLUIModern::Lavender().CopyWithNewOpacity(0.45f) : DLRoyalSlate::Gold().CopyWithNewOpacity(0.55f)));
			}
		}
		else if (N.StartsWith(TEXT("T_UI_Slot_Base")))
		{
			Img->SetBrush(Rounded(DLUIModern::GlassBase().CopyWithNewOpacity(0.62f), 10.f, FLinearColor(1.f, 1.f, 1.f, 0.08f), 1.f, Size));
		}
		else if (N.StartsWith(TEXT("T_UI_Slot_Frame")))
		{
			Img->SetBrush(Rounded(FLinearColor::Transparent, 10.f, FLinearColor(1.f, 1.f, 1.f, 0.10f), 1.f, Size));
		}
		else if (N.StartsWith(TEXT("T_UI_Slot_RarityRim")))
		{
			// tint (ColorAndOpacity) is set by the slot code per rarity; the brush is a white rounded rim
			Img->SetBrush(Rounded(FLinearColor::Transparent, 10.f, FLinearColor::White, 1.5f, Size));
		}
		else if (N.StartsWith(TEXT("T_UI_Slot_Select")))
		{
			Img->SetBrush(Rounded(FLinearColor::Transparent, 11.f, DLRoyalSlate::GoldBright(), 2.f, Size));
		}
		else if (N.StartsWith(TEXT("T_UI_Slot_Glow")))
		{
			Img->SetBrush(Rounded(DLUIModern::Violet().CopyWithNewOpacity(0.25f), 12.f, DLUIModern::Lavender().CopyWithNewOpacity(0.6f), 1.5f, Size));
		}
		else if (N.StartsWith(TEXT("T_UI_Bar_Trough")))
		{
			Img->SetBrush(Pill(FLinearColor(0.004f, 0.002f, 0.008f, 0.72f), FLinearColor(1.f, 1.f, 1.f, 0.08f), 1.f, Size));
		}
		else if (N.StartsWith(TEXT("T_UI_Bar_Fill")))
		{
			FSlateBrush B = Img->GetBrush();          // keep the texture (its sheen) and tint, round the ends
			B.DrawAs = ESlateBrushDrawType::RoundedBox;
			B.OutlineSettings = FSlateBrushOutlineSettings(FVector4(4.f, 4.f, 4.f, 4.f));
			B.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
			Img->SetBrush(B);
		}
		else if (N.StartsWith(TEXT("T_UI_Relic_Base")))
		{
			Img->SetBrush(Pill(DLUIModern::GlassBase().CopyWithNewOpacity(0.62f), FLinearColor::Transparent, 0.f, Size));
		}
		else if (N.StartsWith(TEXT("T_UI_Relic_Frame")))
		{
			Img->SetBrush(Pill(FLinearColor::Transparent, DLUIModern::Hairline(), 1.5f, Size));
		}
		else if (N.StartsWith(TEXT("T_UI_KeyCap")))
		{
			Img->SetBrush(Rounded(FLinearColor(0.008f, 0.003f, 0.017f, 0.80f), 4.f, DLUIModern::Hairline(), 1.f, Size));
		}
	}

	// ------------------------------------------------------------------ buttons
	static void StyleButton(FCtx& C, UButton* Btn)
	{
		const FButtonStyle& Old = Btn->GetStyle();
		const FString N = ResName(Old.Normal);
		const FString Name = Btn->GetName();
		const bool bClose = Name.Contains(TEXT("Close"));
		const bool bRoyalArt = N.StartsWith(TEXT("T_UI_Button")) || N.StartsWith(TEXT("T_UI_Tab"));
		if (!bClose && !bRoyalArt) return;   // icon / invisible buttons keep their look

		UDLUIModernSubsystem::FButtonFx Fx;
		Fx.Button = Btn;
		Fx.Label = FirstText(Btn->GetContent());
		Fx.IdleColor = DLRoyalSlate::Gold();
		if (UTextBlock* L = Fx.Label.Get())
		{
			const FSlateColor Col = L->GetColorAndOpacity();
			if (Col.IsColorSpecified()) Fx.IdleColor = Col.GetSpecifiedColor();
		}
		Fx.HotColor = DLRoyalSlate::GoldBright();

		UPanelWidget* Row = Btn->GetParent();
		if (bClose)
		{
			Fx.Kind = 3;
			Btn->SetStyle(CloseStyle(Old));
			if (UTextBlock* L = Fx.Label.Get())
			{
				const FString T = L->GetText().ToString();
				if (T == TEXT("x") || T == TEXT("X")) L->SetText(FText::FromString(TEXT("×")));   // multiplication sign
			}
		}
		else if (Name.StartsWith(TEXT("Tab")))
		{
			Fx.Kind = 1;
			Btn->SetStyle(TabStyle(Old));
			Fx.IdleColor = DLUIModern::Mute();
			// underline under the label (gold, glowing) for the active tab
			UWidget* Content = Btn->GetContent();
			UOverlay* Wrap = C.Tree->ConstructWidget<UOverlay>(UOverlay::StaticClass());
			Wrap->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
			Btn->SetContent(Wrap);
			if (Content)
			{
				if (UOverlaySlot* S = Wrap->AddChildToOverlay(Content))
				{
					S->SetHorizontalAlignment(HAlign_Center);
					S->SetVerticalAlignment(VAlign_Center);
				}
			}
			if (UTexture2D* Tex = DividerTexture())
			{
				UImage* Line = AddImage(C, Wrap, -1, TexBrush(Tex, FVector2D(60.f, 2.f), DLRoyalSlate::GoldBright()), FMargin(-6.f, 0.f, -6.f, -5.f), HAlign_Fill, VAlign_Bottom);
				Line->SetRenderOpacity(0.f);
				Fx.Underline = Line;
			}
		}
		else if (Name.StartsWith(TEXT("Filter")) || N.StartsWith(TEXT("T_UI_Tab")))
		{
			Fx.Kind = 2;
			Btn->SetStyle(ChipStyle(Old, false));
			Fx.IdleColor = DLRoyalSlate::Parchment();
			Fx.HotColor = FLinearColor::White;
		}
		else
		{
			Fx.Kind = 0;
			Btn->SetStyle(GhostStyle(Old, N.Contains(TEXT("Pill"))));
		}

		if ((Fx.Kind == 1 || Fx.Kind == 2) && Row)
		{
			TSharedPtr<UDLUIModernSubsystem::FGroup>& G = C.Groups.FindOrAdd(TPair<UPanelWidget*, int32>(Row, Fx.Kind));
			if (!G.IsValid())
			{
				G = MakeShared<UDLUIModernSubsystem::FGroup>();
				G->Kind = Fx.Kind;
				G->Active = Btn;   // first one starts active (Gear bag, All filter, Buy tab)
			}
			G->Members.Add(Btn);
			Fx.Group = G;
		}
		Btn->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		if (C.Sub) C.Sub->AddButtonFx(Fx);
	}

	// ------------------------------------------------------------------ slots
	static bool IsSlotClass(const FString& ClassName)
	{
		return ClassName.Contains(TEXT("ItemSlot")) || ClassName.Contains(TEXT("ActionSlot")) || ClassName.Contains(TEXT("RelicSlot"))
			|| ClassName.Contains(TEXT("PotionSlot")) || ClassName.Contains(TEXT("ItemIcon"));
	}

	static void StyleSlot(FCtx& C, const FString& ClassName)
	{
		UUserWidget* W = C.Owner;
		UDLUIModernSubsystem::FSlotFx Fx;
		Fx.Cell = W;
		Fx.Rim = Cast<UImage>(W->GetWidgetFromName(TEXT("RarityRim")));
		if (!Fx.Rim.IsValid()) Fx.Rim = Cast<UImage>(W->GetWidgetFromName(TEXT("Rim")));
		Fx.RarityBG = Cast<UImage>(W->GetWidgetFromName(TEXT("RarityBG")));
		Fx.Icon = Cast<UImage>(W->GetWidgetFromName(TEXT("Icon")));
		Fx.bHover = ClassName.Contains(TEXT("ItemSlot")) || ClassName.Contains(TEXT("ItemIcon"));

		// The slot's overlay: parent of the icon (or the first overlay in the tree).
		UOverlay* Frame = Fx.Icon.IsValid() ? Cast<UOverlay>(Fx.Icon->GetParent()) : nullptr;
		if (!Frame)
		{
			C.Tree->ForEachWidget([&Frame](UWidget* X) { if (!Frame) Frame = Cast<UOverlay>(X); });
		}
		if (Frame)
		{
			// purple hover glow just outside the cell (behind everything)
			UImage* Glow = AddImage(C, Frame, 0, Rounded(DLUIModern::Violet().CopyWithNewOpacity(0.30f), 13.f, DLUIModern::Lavender().CopyWithNewOpacity(0.70f), 1.5f), FMargin(-3.f));
			Glow->SetRenderOpacity(0.f);
			Fx.Glow = Glow;
			// gold light sweep, clipped to the cell
			if (UTexture2D* ShineTex = ShineTexture())
			{
				USizeBox* Clip = C.Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
				Clip->SetClipping(EWidgetClipping::ClipToBounds);
				Clip->SetVisibility(ESlateVisibility::HitTestInvisible);
				UImage* Shine = C.Tree->ConstructWidget<UImage>(UImage::StaticClass());
				Shine->SetBrush(TexBrush(ShineTex, FVector2D(40.f, 40.f), FLinearColor(1.f, 0.86f, 0.55f, 0.55f)));
				Shine->SetVisibility(ESlateVisibility::HitTestInvisible);
				Shine->SetRenderOpacity(0.f);
				if (USizeBoxSlot* CS = Cast<USizeBoxSlot>(Clip->AddChild(Shine)))
				{
					CS->SetHorizontalAlignment(HAlign_Fill);
					CS->SetVerticalAlignment(VAlign_Fill);
				}
				const int32 After = Fx.Icon.IsValid() ? Frame->GetChildIndex(Fx.Icon.Get()) + 1 : Frame->GetChildrenCount();
				if (UOverlaySlot* S = Cast<UOverlaySlot>(Frame->InsertChildAt(After, Clip)))
				{
					S->SetHorizontalAlignment(HAlign_Fill);
					S->SetVerticalAlignment(VAlign_Fill);
					S->SetPadding(FMargin(2.f));
				}
				Fx.Shine = Shine;
			}
		}
		W->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
		if (C.Sub) C.Sub->AddSlotFx(Fx);
	}

	// ------------------------------------------------------------------ hero preview
	static void AddHeroPreview(FCtx& C)
	{
		UTextBlock* Placeholder = nullptr;
		C.Tree->ForEachWidget([&Placeholder](UWidget* W)
		{
			if (Placeholder) return;
			if (UTextBlock* T = Cast<UTextBlock>(W))
			{
				FString S = T->GetText().ToString();
				S.ReplaceInline(TEXT(" "), TEXT(""));
				if (S.Equals(TEXT("HERO"), ESearchCase::IgnoreCase) || S.Equals(TEXT("HRDINA"), ESearchCase::IgnoreCase)) Placeholder = T;
			}
		});
		UOverlay* Stage = Placeholder ? Cast<UOverlay>(Placeholder->GetParent()) : nullptr;
		if (!Stage) return;
		Placeholder->SetVisibility(ESlateVisibility::Collapsed);
		FVector2D Size(150.f, 420.f);
		if (const USizeBox* Box = Cast<USizeBox>(Stage->GetParent()))
		{
			if (Box->GetWidthOverride() > 1.f) Size.X = Box->GetWidthOverride();
			if (Box->GetHeightOverride() > 1.f) Size.Y = Box->GetHeightOverride();
		}
		UDLHeroPreviewWidget* Preview = C.Tree->ConstructWidget<UDLHeroPreviewWidget>(UDLHeroPreviewWidget::StaticClass(), TEXT("DL_HeroPreview"));
		Preview->PreviewSize = Size;
		Preview->SetVisibility(ESlateVisibility::Visible);   // takes the drag
		if (UOverlaySlot* S = Stage->AddChildToOverlay(Preview))
		{
			S->SetHorizontalAlignment(HAlign_Fill);
			S->SetVerticalAlignment(VAlign_Fill);
		}
		// floor glow + hint, drawn over the picture and never taking the mouse
		AddImage(C, Stage, -1, Rounded(DLUIModern::Violet().CopyWithNewOpacity(0.14f), 40.f), FMargin(18.f, 0.f, 18.f, 26.f), HAlign_Fill, VAlign_Bottom)
			->SetDesiredSizeOverride(FVector2D(Size.X - 36.f, 16.f));
		UTextBlock* Hint = C.Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Hint->SetText(LOCTEXT("HeroDragHint", "Drag to turn"));
		Hint->SetFont(DLRoyalSlate::BodyFont(10, false, 40));
		Hint->SetColorAndOpacity(FSlateColor(DLUIModern::Mute()));
		Hint->SetVisibility(ESlateVisibility::HitTestInvisible);
		if (UOverlaySlot* S = Stage->AddChildToOverlay(Hint))
		{
			S->SetHorizontalAlignment(HAlign_Center);
			S->SetVerticalAlignment(VAlign_Bottom);
			S->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		}
	}
}

// ================================================================================================ DLUIModern
namespace DLUIModern
{
	using namespace DLUIModernPrivate;

	bool IsEnabled()
	{
		return CVarModern.GetValueOnGameThread() != 0;
	}

	float WindowBlur()
	{
		float Blur = FMath::Max(0.f, CVarBlur.GetValueOnGameThread());
		const int32 PP = Scalability::GetQualityLevels().PostProcessQuality;
		if (PP <= 0) Blur = 0.f;          // Low: no blur pass at all
		else if (PP == 1) Blur *= 0.5f;   // Medium: cheaper kernel
		return Blur;
	}

	float WindowOpacity()
	{
		return FMath::Clamp(CVarOpacity.GetValueOnGameThread(), 0.3f, 1.f);
	}

	FLinearColor RarityColorByName(const FString& Name, bool* bFound)
	{
		// Whitie 4 Dec: Common white, Rare green, Magic blue, Heroic yellow, Legendary orange/red; Epic purple. Linear.
		struct FR { const TCHAR* Key; FLinearColor Col; };
		static const FR Table[] = {
			{ TEXT("Legendary"), FLinearColor(1.000f, 0.195f, 0.023f, 1.f) },   // #FF7A2A
			{ TEXT("Heroic"),    FLinearColor(1.000f, 0.644f, 0.042f, 1.f) },   // #FFD23A
			{ TEXT("Epic"),      FLinearColor(0.474f, 0.107f, 1.000f, 1.f) },   // #B65CFF
			{ TEXT("Magic"),     FLinearColor(0.078f, 0.266f, 1.000f, 1.f) },   // #4F8DFF
			{ TEXT("Rare"),      FLinearColor(0.051f, 0.624f, 0.144f, 1.f) },   // #3FCF6A
			{ TEXT("Common"),    FLinearColor(0.815f, 0.791f, 0.863f, 1.f) },   // #E9E6EF
		};
		for (const FR& R : Table)
		{
			if (Name.Contains(R.Key))
			{
				if (bFound) *bFound = true;
				return R.Col;
			}
		}
		if (bFound) *bFound = false;
		return FLinearColor::White;
	}

	const FButtonStyle& PillButton()
	{
		static const FButtonStyle Style = []()
		{
			FButtonStyle B = GhostStyle(FButtonStyle(), false);
			B.SetNormal(Rounded(FLinearColor(0.019f, 0.008f, 0.047f, 0.55f), 10.f, Hairline(), 1.f));
			B.SetNormalPadding(FMargin(0.f));
			B.SetPressedPadding(FMargin(0.f, 1.f, 0.f, -1.f));
			return B;
		}();
		return Style;
	}

	const FButtonStyle& SmallButton()
	{
		static const FButtonStyle Style = []()
		{
			FButtonStyle B = GhostStyle(FButtonStyle(), false);
			B.SetNormal(Rounded(FLinearColor(0.019f, 0.008f, 0.047f, 0.55f), 8.f, FLinearColor(1.f, 1.f, 1.f, 0.10f), 1.f));
			B.SetNormalPadding(FMargin(0.f));
			B.SetPressedPadding(FMargin(0.f, 1.f, 0.f, -1.f));
			return B;
		}();
		return Style;
	}

	const FEditableTextBoxStyle& TextBox()
	{
		static const FEditableTextBoxStyle Style = []()
		{
			FEditableTextBoxStyle S = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			const FSlateBrush Normal = Rounded(FLinearColor(0.003f, 0.001f, 0.007f, 0.62f), 8.f, DLRoyalSlate::Gold().CopyWithNewOpacity(0.28f), 1.f);
			const FSlateBrush Hover = Rounded(FLinearColor(0.006f, 0.002f, 0.012f, 0.70f), 8.f, DLRoyalSlate::Gold().CopyWithNewOpacity(0.50f), 1.f);
			const FSlateBrush Focus = Rounded(FLinearColor(0.010f, 0.004f, 0.022f, 0.78f), 8.f, DLRoyalSlate::GoldBright().CopyWithNewOpacity(0.85f), 1.5f);
			S.SetBackgroundImageNormal(Normal);
			S.SetBackgroundImageHovered(Hover);
			S.SetBackgroundImageFocused(Focus);
			S.SetBackgroundImageReadOnly(Normal);
			S.SetFont(DLRoyalSlate::BodyFont(13, false));
			S.SetForegroundColor(DLRoyalSlate::Parchment());
			S.SetFocusedForegroundColor(FLinearColor::White);
			S.SetBackgroundColor(FLinearColor::White);
			S.SetPadding(FMargin(12.f, 6.f));
			return S;
		}();
		return Style;
	}

	const FSlateBrush* GlassPanel()
	{
		static const FSlateBrush Brush = Rounded(GlassTop().CopyWithNewOpacity(0.86f), 14.f, Hairline(), 1.f);
		return &Brush;
	}

	const FSlateBrush* SoftHalo()
	{
		static const FSlateBrush Brush = Rounded(Violet().CopyWithNewOpacity(0.07f), 20.f);
		return &Brush;
	}

	UTexture2D* DiscTexture()
	{
		return DiscTex();
	}

	TSharedRef<SWidget> Frame(const TSharedRef<SWidget>& Content, const FMargin& Padding)
	{
		const float Blur = WindowBlur();
		static FSlateBrush Sheen;
		static FSlateBrush Corners[4];
		static bool bInit = false;
		if (!bInit)
		{
			bInit = true;
			if (UTexture2D* T = SheenTexture()) Sheen = TexBrush(T, FVector2D(8.f, 8.f), FLinearColor::White);
			for (int32 i = 0; i < 4; ++i)
			{
				if (UTexture2D* T = CornerTexture(i)) Corners[i] = TexBrush(T, FVector2D(30.f, 30.f), DLRoyalSlate::Gold().CopyWithNewOpacity(0.92f));
			}
		}
		// Glass when there is a blur pass; without one (Low) a denser fill keeps text readable.
		static const FSlateBrush InnerRing = Rounded(FLinearColor::Transparent, 13.f, InnerLine(), 1.f);
		static const FSlateBrush DenseGlass = Rounded(GlassTop().CopyWithNewOpacity(0.94f), 14.f, Hairline(), 1.f);
		TSharedRef<SOverlay> Inner = SNew(SOverlay);
		if (Blur > 0.f)
		{
			Inner->AddSlot()
			[
				SNew(SBackgroundBlur)
				.BlurStrength(Blur)
				.CornerRadius(FVector4(14.f, 14.f, 14.f, 14.f))
				.bApplyAlphaToBlur(true)
				.Visibility(EVisibility::HitTestInvisible)
			];
		}
		Inner->AddSlot()
		[
			SNew(SBorder)
			.BorderImage(Blur > 0.f ? GlassPanel() : &DenseGlass)
			.Padding(Padding)
			[
				Content
			]
		];
		Inner->AddSlot()
		.Padding(2.f)
		[
			SNew(SImage).Image(&Sheen).Visibility(EVisibility::HitTestInvisible)
		];
		Inner->AddSlot()
		.Padding(1.f)
		[
			SNew(SBorder)
			.BorderImage(&InnerRing)
			.Visibility(EVisibility::HitTestInvisible)
		];

		TSharedRef<SOverlay> Root = SNew(SOverlay)
			+ SOverlay::Slot()
			[
				SNew(SBorder)
				.BorderImage(SoftHalo())
				.Padding(6.f)
				[
					Inner
				]
			];
		const EHorizontalAlignment Hs[4] = { HAlign_Left, HAlign_Right, HAlign_Right, HAlign_Left };
		const EVerticalAlignment Vs[4] = { VAlign_Top, VAlign_Top, VAlign_Bottom, VAlign_Bottom };
		for (int32 i = 0; i < 4; ++i)
		{
			if (!Corners[i].GetResourceObject()) continue;
			Root->AddSlot()
				.HAlign(Hs[i])
				.VAlign(Vs[i])
				.Padding(2.f)
				[
					SNew(SImage).Image(&Corners[i]).Visibility(EVisibility::HitTestInvisible)
				];
		}
		return Root;
	}

	void ApplyToWidget(UUserWidget* Widget)
	{
		if (!Widget || !Widget->WidgetTree || !IsEnabled())
		{
			return;
		}
		const FString ClassName = Widget->GetClass()->GetName();
		FCtx C;
		C.Owner = Widget;
		C.Tree = Widget->WidgetTree;
		C.Sub = SubsystemFor(Widget);
		C.bHUD = IsHUDPart(ClassName);

		// Collect first: the rules add widgets to the tree.
		TArray<UImage*> Images;
		TArray<UButton*> Buttons;
		TArray<UEditableTextBox*> Boxes;
		TArray<UScrollBox*> Scrolls;
		TArray<UProgressBar*> Bars;
		C.Tree->ForEachWidget([&](UWidget* W)
		{
			if (UImage* I = Cast<UImage>(W)) Images.Add(I);
			else if (UButton* B = Cast<UButton>(W)) Buttons.Add(B);
			else if (UEditableTextBox* E = Cast<UEditableTextBox>(W)) Boxes.Add(E);
			else if (UScrollBox* S = Cast<UScrollBox>(W)) Scrolls.Add(S);
			else if (UProgressBar* P = Cast<UProgressBar>(W)) Bars.Add(P);
		});

		for (UImage* I : Images) StyleImage(C, I);
		for (UButton* B : Buttons) StyleButton(C, B);
		for (UEditableTextBox* E : Boxes)
		{
			E->SetWidgetStyle(TextBox());
			if (E->GetHintText().IsEmpty() && E->GetName().Contains(TEXT("Search")))
			{
				E->SetHintText(LOCTEXT("SearchHint", "Search items..."));
			}
		}
		if (Scrolls.Num() > 0)
		{
			static const FScrollBarStyle Thin = ThinScrollBar();
			for (UScrollBox* S : Scrolls)
			{
				S->SetWidgetBarStyle(Thin);
				S->SetScrollbarThickness(FVector2D(4.f, 4.f));
			}
		}
		for (UProgressBar* P : Bars)
		{
			FProgressBarStyle St = P->GetWidgetStyle();
			St.SetBackgroundImage(Pill(FLinearColor(0.004f, 0.002f, 0.008f, 0.72f), FLinearColor(1.f, 1.f, 1.f, 0.08f), 1.f));
			FSlateBrush Fill = St.FillImage;
			if (Fill.GetResourceObject() == nullptr || Cast<UTexture2D>(Fill.GetResourceObject()))
			{
				Fill.DrawAs = ESlateBrushDrawType::RoundedBox;
				Fill.OutlineSettings = FSlateBrushOutlineSettings(FVector4(4.f, 4.f, 4.f, 4.f));
				Fill.OutlineSettings.RoundingType = ESlateBrushRoundingType::HalfHeightRadius;
				St.SetFillImage(Fill);
			}
			P->SetWidgetStyle(St);
		}
		if (IsSlotClass(ClassName))
		{
			StyleSlot(C, ClassName);
		}
		if (ClassName.Contains(TEXT("InventoryWindow")) || ClassName.Contains(TEXT("EquipmentPanel")) || ClassName.Contains(TEXT("CharacterWindow")) || ClassName.Contains(TEXT("InspectWindow")))
		{
			AddHeroPreview(C);
		}
	}
}

// ================================================================================================ subsystem
bool UDLUIModernSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UDLUIModernSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ScanLeft = 0.f;
}

void UDLUIModernSubsystem::Deinitialize()
{
	Styled.Reset();
	ButtonFx.Reset();
	SlotFx.Reset();
	Super::Deinitialize();
}

bool UDLUIModernSubsystem::IsTickable() const
{
	return !HasAnyFlags(RF_ClassDefaultObject | RF_BeginDestroyed) && !IsRunningDedicatedServer();
}

TStatId UDLUIModernSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLUIModernSubsystem, STATGROUP_Tickables);
}

void UDLUIModernSubsystem::ForceRescan()
{
	// Widgets already restyled keep the modern look (their brushes were replaced); new ones follow the CVars.
	ScanLeft = 0.f;
}

void UDLUIModernSubsystem::AddButtonFx(const FButtonFx& Fx) { ButtonFx.Add(Fx); }
void UDLUIModernSubsystem::AddSlotFx(const FSlotFx& Fx) { SlotFx.Add(Fx); }

void UDLUIModernSubsystem::Tick(float DeltaTime)
{
	using namespace DLUIModernPrivate;
	if (!DLUIModern::IsEnabled())
	{
		return;
	}
	const float Dt = FMath::Clamp(DeltaTime, 0.f, 0.05f);
	Age += Dt;
	ScanLeft -= Dt;
	if (ScanLeft <= 0.f)
	{
		ScanLeft = 1.f / FMath::Clamp(CVarScanHz.GetValueOnGameThread(), 1.f, 60.f);
		Scan();
	}
	TickButtons(Dt);
	TickSlots(Dt);

	PruneLeft -= Dt;
	if (PruneLeft <= 0.f)
	{
		PruneLeft = 5.f;
		ButtonFx.RemoveAllSwap([](const FButtonFx& F) { return !F.Button.IsValid(); });
		SlotFx.RemoveAllSwap([](const FSlotFx& F) { return !F.Cell.IsValid(); });
		for (auto It = Styled.CreateIterator(); It; ++It)
		{
			if (!It->ResolveObjectPtr()) It.RemoveCurrent();
		}
	}
}

void UDLUIModernSubsystem::Scan()
{
	using namespace DLUIModernPrivate;
	const UGameInstance* GI = GetGameInstance();
	const UWorld* World = GI ? GI->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	TArray<UUserWidget*> New;
	for (TObjectIterator<UUserWidget> It(RF_ClassDefaultObject | RF_ArchetypeObject, true); It; ++It)
	{
		UUserWidget* W = *It;
		// Only once its tree is built (CreateWidget -> Initialize): before that there is nothing to restyle yet.
		if (!W || !W->WidgetTree || !W->WidgetTree->RootWidget || W->GetWorld() != World || Styled.Contains(FObjectKey(W)))
		{
			continue;
		}
		Styled.Add(FObjectKey(W));
		const FString ClassName = W->GetClass()->GetName();
		if (!ClassName.StartsWith(TEXT("WBP_")) || IsSkipped(ClassName))
		{
			continue;
		}
		// Children of the main menu (its buttons, language picker) belong to main_menu_modern.
		bool bInMenu = false;
		for (UObject* Outer = W->GetOuter(); Outer; Outer = Outer->GetOuter())
		{
			if (Outer->IsA<UUserWidget>() && IsSkipped(Outer->GetClass()->GetName())) { bInMenu = true; break; }
			if (Outer->IsA<UWorld>() || Outer->IsA<UGameInstance>()) break;
		}
		if (!bInMenu)
		{
			New.Add(W);
		}
	}
	for (UUserWidget* W : New)
	{
		DLUIModern::ApplyToWidget(W);
	}
}

void UDLUIModernSubsystem::TickButtons(float Dt)
{
	using namespace DLUIModernPrivate;
	const float K = 1.f - FMath::Exp(-Dt * 14.f);
	for (FButtonFx& F : ButtonFx)
	{
		UButton* Btn = F.Button.Get();
		if (!Btn || !Btn->IsVisible())
		{
			continue;
		}
		const bool bPressed = Btn->IsPressed();
		if (bPressed && !F.bWasPressed && F.Group.IsValid())
		{
			F.Group->Active = Btn;   // last pressed tab / chip of the row is the active one
		}
		F.bWasPressed = bPressed;
		const bool bActive = F.Group.IsValid() && F.Group->Active.Get() == Btn;

		const bool bHot = Btn->GetIsEnabled() && (Btn->IsHovered() || Btn->HasKeyboardFocus());
		F.Hot += ((bHot ? 1.f : 0.f) - F.Hot) * K;
		if (FMath::Abs(F.Hot - (bHot ? 1.f : 0.f)) < 0.002f) F.Hot = bHot ? 1.f : 0.f;
		if (bHot && !F.bWasHot && Age > 0.5f && CVarHoverSound.GetValueOnGameThread() != 0)
		{
			UDLSoundLibrary::PlayUISound(Btn->GetOwningPlayer(), TEXT("UI.Hover"));
		}
		F.bWasHot = bHot;

		const float Scale = 1.f + (F.Kind == 1 ? 0.f : 0.03f) * F.Hot;
		if (FMath::Abs(Scale - F.LastScale) > 0.0005f)
		{
			Btn->SetRenderScale(FVector2D(Scale, Scale));
			F.LastScale = Scale;
		}
		if (UTextBlock* L = F.Label.Get())
		{
			const FLinearColor Base = bActive ? DLRoyalSlate::GoldBright() : F.IdleColor;
			L->SetColorAndOpacity(FSlateColor(FMath::Lerp(Base, F.HotColor, F.Hot)));
		}
		if (UImage* U = F.Underline.Get())
		{
			U->SetRenderOpacity(bActive ? 1.f : 0.35f * F.Hot);
		}
		if (F.Kind == 2 && (bActive != F.bActiveShown || F.bFirstState))
		{
			Btn->SetStyle(ChipStyle(Btn->GetStyle(), bActive));
		}
		F.bActiveShown = bActive;
		F.bFirstState = false;
	}
}

void UDLUIModernSubsystem::RefreshSlotArt(FSlotFx& F)
{
	using namespace DLUIModernPrivate;
	// The slot code swaps brushes when an item goes in or out (rarity frame art, default rim, painted background,
	// icon). Whenever it does, the brush has a texture again: re-shape it. Our own brushes have no texture.
	if (UImage* Rim = F.Rim.Get())
	{
		const UObject* Res = Rim->GetBrush().GetResourceObject();
		if (Res)
		{
			const FVector2D Size = FVector2D(Rim->GetBrush().ImageSize);
			bool bRarity = false;
			const FLinearColor RC = DLUIModern::RarityColorByName(Res->GetName(), &bRarity);
			if (bRarity && Res->GetName().StartsWith(TEXT("T_Frame_Item")))
			{
				Rim->SetBrush(Rounded(FLinearColor::Transparent, 10.f, RC, 1.5f, Size));
				Rim->SetColorAndOpacity(FLinearColor::White);
				if (UImage* Glow = F.Glow.Get())
				{
					FSlateBrush G = Rounded(RC.CopyWithNewOpacity(0.22f), 13.f, RC.CopyWithNewOpacity(0.55f), 1.5f);
					Glow->SetBrush(G);
				}
			}
			else
			{
				// plain rim: white rounded outline, the slot code's tint (rarity colour or the faint empty colour) stays
				Rim->SetBrush(Rounded(FLinearColor::Transparent, 10.f, FLinearColor::White, 1.5f, Size));
				if (UImage* Glow = F.Glow.Get())
				{
					Glow->SetBrush(Rounded(DLUIModern::Violet().CopyWithNewOpacity(0.30f), 13.f, DLUIModern::Lavender().CopyWithNewOpacity(0.70f), 1.5f));
				}
			}
		}
	}
	if (UImage* BG = F.RarityBG.Get())
	{
		const FSlateBrush& B = BG->GetBrush();
		if (B.GetResourceObject() && B.DrawAs != ESlateBrushDrawType::RoundedBox)
		{
			FSlateBrush R = B;
			R.DrawAs = ESlateBrushDrawType::RoundedBox;
			R.OutlineSettings = FSlateBrushOutlineSettings(FVector4(9.f, 9.f, 9.f, 9.f));
			BG->SetBrush(R);
			BG->SetRenderOpacity(0.55f);
		}
	}
	if (UImage* Icon = F.Icon.Get())
	{
		const FSlateBrush& B = Icon->GetBrush();
		if (B.GetResourceObject() && B.DrawAs != ESlateBrushDrawType::RoundedBox)
		{
			FSlateBrush R = B;
			R.DrawAs = ESlateBrushDrawType::RoundedBox;
			R.OutlineSettings = FSlateBrushOutlineSettings(FVector4(7.f, 7.f, 7.f, 7.f));
			Icon->SetBrush(R);
		}
	}
}

void UDLUIModernSubsystem::TickSlots(float Dt)
{
	const float K = 1.f - FMath::Exp(-Dt * 16.f);
	for (FSlotFx& F : SlotFx)
	{
		UUserWidget* Cell = F.Cell.Get();
		if (!Cell || !Cell->IsVisible() || !Cell->GetCachedWidget().IsValid())
		{
			continue;
		}
		RefreshSlotArt(F);
		const bool bHot = Cell->IsHovered();
		F.Hot += ((bHot ? 1.f : 0.f) - F.Hot) * K;
		if (FMath::Abs(F.Hot - (bHot ? 1.f : 0.f)) < 0.002f) F.Hot = bHot ? 1.f : 0.f;
		if (bHot && !F.bWasHot) F.ShineT = 0.f;
		F.bWasHot = bHot;
		if (F.bHover)
		{
			const float S = 1.f + 0.06f * F.Hot;
			Cell->SetRenderScale(FVector2D(S, S));
		}
		if (UImage* Glow = F.Glow.Get()) Glow->SetRenderOpacity(F.Hot);
		if (UImage* Shine = F.Shine.Get())
		{
			if (F.ShineT >= 0.f)
			{
				F.ShineT += Dt / 0.55f;
				const float T = FMath::Clamp(F.ShineT, 0.f, 1.f);
				const float W = FMath::Max(32.f, (float)Cell->GetCachedGeometry().GetLocalSize().X);
				Shine->SetRenderTranslation(FVector2D(FMath::Lerp(-W, W, 1.f - FMath::Square(1.f - T)), 0.f));
				Shine->SetRenderOpacity(FMath::Sin(T * PI));
				if (F.ShineT >= 1.f)
				{
					F.ShineT = -1.f;
					Shine->SetRenderOpacity(0.f);
				}
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
