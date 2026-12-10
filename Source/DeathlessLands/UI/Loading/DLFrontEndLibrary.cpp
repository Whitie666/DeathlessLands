#include "UI/Loading/DLFrontEndLibrary.h"

#include "UI/Loading/DLLoadingTypes.h"
#include "Game/DLPlayerController.h"
#include "DeathlessLands.h"
#include "Blueprint/UserWidget.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "CommonButtonBase.h"
#include "CommonActivatableWidget.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
// royal_ui_wire
#include "UI/SDLMenu.h"
#include "Online/DLEOSSubsystem.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"
#include "Blueprint/WidgetTree.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/OverlaySlot.h"
// localization_sk: main menu language picker
#include "Components/Overlay.h"
#include "Internationalization/Internationalization.h"
#include "Localization/DLLoc.h"
// main_menu_fix (7 Dec): painted backdrop behind the menu, snug frames, readable Tidings
#include "Components/Image.h"
#include "Components/RichTextBlock.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "Brushes/SlateColorBrush.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SBox.h"
#include "Misc/DateTime.h"
#include "UI/DLRoyalSlateStyle.h"
// far_views (8 Dec): world flyover video behind the menu
#include "FarView/DLMenuPanorama.h"
// main_menu_modern (8 Dec): glass panels, hover effects, readable backdrop
#include "UI/Loading/DLMenuModern.h"

namespace DLFrontEndLibraryPrivate
{
	static TMap<TWeakObjectPtr<APlayerController>, TWeakObjectPtr<UUserWidget>> GMenuWidgets;
	static bool GSuppressWidgetOnce = false;
	static bool GClassMissingLogged = false;

	static ADLPlayerController* FindPC(const UObject* WorldContextObject)
	{
		if (const APlayerController* AsPC = Cast<APlayerController>(WorldContextObject))
		{
			return Cast<ADLPlayerController>(const_cast<APlayerController*>(AsPC));
		}
		const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
		return World ? Cast<ADLPlayerController>(World->GetFirstPlayerController()) : nullptr;
	}

	// ui/royal-style/layouts/WBP_MainMenu.json button names (WBP_RoyalButton = CommonButtonBase). A WBP that wires its
	// own OnClicked to the Menu* functions works too; a button that is missing is skipped.
	static void BindButton(UUserWidget* Menu, const TCHAR* Name, void (*Action)(const UObject*))
	{
		UCommonButtonBase* Button = Cast<UCommonButtonBase>(Menu->GetWidgetFromName(FName(Name)));
		if (!Button)
		{
			return;
		}
		TWeakObjectPtr<UUserWidget> WeakMenu = Menu;
		Button->OnClicked().AddWeakLambda(Menu, [WeakMenu, Action]()
		{
			if (UUserWidget* M = WeakMenu.Get())
			{
				Action(M->GetOwningPlayer());
			}
		});
	}

	// ---------------- royal_ui_wire ----------------
	// WBP_MainMenu's buttons are WBP_RoyalButton instances whose Label still reads the template text "BUTTON"
	// (the layout builder cannot set text inside a child WBP), and the layout has no Host / Play Online buttons.
	// Both are fixed here at runtime, so no editor rebuild of the WBP is needed.

	static constexpr float RoyalButtonRow = 56.f;   // WBP_RoyalButton height 50 + slot padding 3 + 3

	static void SetButtonLabel(UUserWidget* Button, const FText& Label)
	{
		if (UTextBlock* Text = Button ? Cast<UTextBlock>(Button->GetWidgetFromName(TEXT("Label"))) : nullptr)
		{
			Text->SetText(Label);
		}
	}

	static void StyleRowSlot(UPanelSlot* Slot)
	{
		if (UVerticalBoxSlot* VSlot = Cast<UVerticalBoxSlot>(Slot))
		{
			VSlot->SetHorizontalAlignment(HAlign_Fill);
			VSlot->SetVerticalAlignment(VAlign_Center);
			VSlot->SetPadding(FMargin(0.f, 3.f, 0.f, 3.f));
		}
	}

	/** Moves Widget (already in Box, or new) to the row right after Anchor. */
	static void PlaceAfter(UVerticalBox* Box, UWidget* Widget, UWidget* Anchor)
	{
		if (!Box || !Widget || !Anchor)
		{
			return;
		}
		if (Widget->GetParent() == Box)
		{
			Box->RemoveChild(Widget);
		}
		const int32 AnchorIndex = Box->GetChildIndex(Anchor);
		StyleRowSlot(Box->InsertChildAt(AnchorIndex == INDEX_NONE ? Box->GetChildrenCount() : AnchorIndex + 1, Widget));
	}

	/** A new WBP_RoyalButton (same class as Template) named Name, placed after Anchor. */
	static UCommonButtonBase* AddButtonAfter(UUserWidget* Menu, UCommonButtonBase* Template, UWidget* Anchor, const TCHAR* Name)
	{
		UVerticalBox* Box = Template ? Cast<UVerticalBox>(Template->GetParent()) : nullptr;
		if (!Box || !Menu->WidgetTree)
		{
			return nullptr;
		}
		if (UCommonButtonBase* Existing = Cast<UCommonButtonBase>(Menu->GetWidgetFromName(FName(Name))))
		{
			return Existing;   // a later layout already has it
		}
		UCommonButtonBase* New = Menu->WidgetTree->ConstructWidget<UCommonButtonBase>(Template->GetClass(), FName(Name));
		PlaceAfter(Box, New, Anchor);
		return New;
	}

	/** Online status in the server box, the same text the old menu showed under its buttons. */
	static FText OnlineStatusText(const APlayerController* PC)
	{
		UGameInstance* GI = PC ? PC->GetGameInstance() : nullptr;
		const UDLEOSSubsystem* EOS = GI ? GI->GetSubsystem<UDLEOSSubsystem>() : nullptr;
		if (!EOS)
		{
			return FText::GetEmpty();
		}
		switch (EOS->GetOnlineState())
		{
		case EDLOnlineState::LoggingIn: return NSLOCTEXT("DLFrontEnd", "OnlineLoggingIn", "Signing in to Epic...");
		case EDLOnlineState::Searching: return NSLOCTEXT("DLFrontEnd", "OnlineSearching", "Looking for the server...");
		case EDLOnlineState::Joining:   return NSLOCTEXT("DLFrontEnd", "OnlineJoining", "Joining the server...");
		default: break;
		}
		return FText::FromString(EOS->GetLastJoinMessage());
	}

	// ---------------- localization_sk ----------------
	// Language picker in the bottom-right corner of WBP_MainMenu: a WBP_RoyalButton (same class as the menu's own
	// buttons, so the Royal look) under the server box. One click = next language (English <-> Slovenčina). It is the
	// same setting as Settings > Game > Language (both go through DLLoc::SetLanguage / CurrentLanguage), and the label
	// follows any change, also one made on the Settings page that returns to this menu.
	static void AddLanguagePicker(UUserWidget* W, UCommonButtonBase* Template)
	{
		UOverlay* Root = Cast<UOverlay>(W->GetRootWidget());
		if (!Root || !Template || !W->WidgetTree || W->GetWidgetFromName(TEXT("LanguageButton")))
		{
			return;   // no Royal root, or already added
		}
		UCommonButtonBase* Picker = W->WidgetTree->ConstructWidget<UCommonButtonBase>(Template->GetClass(), TEXT("LanguageButton"));
		USizeBox* Size = W->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("LanguageBox"));
		if (!Picker || !Size)
		{
			return;
		}
		Size->SetWidthOverride(340.f);
		Size->AddChild(Picker);
		if (UOverlaySlot* PickerSlot = Root->AddChildToOverlay(Size))
		{
			// 1080p layout: server box is x 1340-1810, y 545-695; footer line sits 22 px above the bottom, centred.
			PickerSlot->SetHorizontalAlignment(HAlign_Right);
			PickerSlot->SetVerticalAlignment(VAlign_Bottom);
			PickerSlot->SetPadding(FMargin(0.f, 0.f, 110.f, 64.f));
		}
		Picker->SetToolTipText(NSLOCTEXT("DLFrontEnd", "LanguageTip", "Switch the game language. Menus change at once; restart the game to switch every text."));
		SetButtonLabel(Picker, DLLoc::LanguagePickerLabel());
		Picker->OnClicked().AddWeakLambda(Picker, []() { DLLoc::CycleLanguage(1); });
		TWeakObjectPtr<UCommonButtonBase> WeakPicker = Picker;
		FInternationalization::Get().OnCultureChanged().AddWeakLambda(Picker, [WeakPicker]()
		{
			if (UCommonButtonBase* P = WeakPicker.Get())
			{
				SetButtonLabel(P, DLLoc::LanguagePickerLabel());
			}
		});
	}

	// ---------------- main_menu_fix (7 Dec 2026) ----------------
	// 1) Backdrop: the menu runs on the engine template map, so behind the UI the player saw the grey-box arena.
	//    A full-screen painted backdrop (T_MainMenu_Backdrop: Hearthmere at night under the moon, the Breach beam,
	//    graded dark under the panels) now sits under every menu page, with a very slow zoom. It hides itself while
	//    the character creator is open (the creator's 3D stage lives in this world) and goes away with the map.
	// 2) Frames fit their content: the frame brushes had ImageSize 256 and the panels fixed SizeBox heights, so the
	//    buttons ran out of the frame; the rows were also added after Slate was built, so they landed at the end
	//    (wrong order). Now every row is 50 tall, the order is set before the widget is built, and each frame wraps
	//    its content with even padding (same rule as royal_borders_v4 for the HUD).
	// 3) Tidings: a RichTextBlock with no text style set has no font, which draws every glyph as a magenta box. It is
	//    replaced by a plain wrapped TextBlock in Roboto Condensed (has all Slovak letters) with real season news.

	static const TCHAR* BackdropPath = TEXT("/Game/UI/MainMenu/T_MainMenu_Backdrop.T_MainMenu_Backdrop");

	class SDLMenuBackdrop : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SDLMenuBackdrop) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, APlayerController* InPC)
		{
			WeakPC = InPC;
			// Plum night colour under everything: even without the texture the arena never shows through.
			static const FSlateColorBrush Night(FLinearColor(0.006f, 0.003f, 0.012f, 1.f));
			UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, BackdropPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (Tex)
			{
				if (!Tex->IsRooted())
				{
					Tex->AddToRoot();   // Slate brushes hold raw pointers that GC does not see
				}
				Brush = MakeShared<FSlateBrush>();
				Brush->SetResourceObject(Tex);
				Brush->ImageSize = FVector2D(Tex->GetSizeX() > 0 ? Tex->GetSizeX() : 2560, Tex->GetSizeY() > 0 ? Tex->GetSizeY() : 1440);
				Brush->DrawAs = ESlateBrushDrawType::Image;
			}
			else
			{
				UE_LOG(LogDeathless, Warning, TEXT("[DLFrontEnd] %s missing: plain night backdrop (run Tools/main_menu/import_backdrop.py)"), BackdropPath);
			}
			StartTime = FPlatformTime::Seconds();
			ChildSlot
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SAssignNew(NightImg, SImage).Image(&Night)
				]
				+ SOverlay::Slot()
				[
					SNew(SBox)
					.Clipping(EWidgetClipping::ClipToBounds)
					[
						SNew(SScaleBox)
						.Stretch(EStretch::ScaleToFill)
						[
							SAssignNew(Art, SImage)
							.Image(Brush.IsValid() ? Brush.Get() : &Night)
							.RenderTransformPivot(FVector2D(0.5f, 0.42f))
						]
					]
				]
				// main_menu_modern: the panels are see-through now, so the panorama gets a vignette and a soft shade
				// on the left (title + buttons) to keep the gold text readable. Black with alpha only: SDR/HDR-safe.
				+ SOverlay::Slot()
				[
					SAssignNew(LeftShade, SImage)
					.Image(DLMenuModern::LeftShadeBrush())
					.Visibility(EVisibility::Collapsed)
				]
				+ SOverlay::Slot()
				[
					SAssignNew(Vignette, SImage)
					.Image(DLMenuModern::VignetteBrush())
					.Visibility(EVisibility::Collapsed)
				]
			];
			bShades = DLMenuModern::IsEnabled() && DLMenuModern::VignetteBrush() && DLMenuModern::LeftShadeBrush();   // main_menu_modern
			SetVisibility(EVisibility::HitTestInvisible);
		}

		virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override
		{
			SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
			// Hidden while the creator is open (its 3D stage must be seen) or when no menu is up any more.
			const ADLPlayerController* PC = Cast<ADLPlayerController>(WeakPC.Get());
			const bool bShow = PC && !PC->IsCreatorOpen() && (PC->IsMenuOpen() || IsRoyalMenuShown());
			const EVisibility Want = bShow ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			if (Art.IsValid())
			{
				// Slow breathing zoom: 1.00 -> 1.07 and back every 70 s, with a tiny drift toward the moon.
				const float T = (float)(FPlatformTime::Seconds() - StartTime);
				const float Phase = 0.5f - 0.5f * FMath::Cos(T * UE_TWO_PI / 70.f);
				const float Scale = 1.f + 0.07f * Phase;
				// far_views (8 Dec): the world flyover video replaces the painted art when a MenuPanorama clip is installed
				// (Content/Movies/MenuPanorama*.mp4); paused while hidden (creator), closed when the menu world goes away.
				if (const FSlateBrush* Pano = FDLMenuPanorama::Tick(bShow))
				{
					Art->SetImage(Pano);
					Art->SetRenderTransform(FSlateRenderTransform());
				}
				else
				{
					Art->SetImage(Brush.IsValid() ? Brush.Get() : nullptr);
					Art->SetRenderTransform(FSlateRenderTransform(FScale2f(Scale), FVector2f(-14.f * Phase, 6.f * Phase)));
				}
				Art->SetVisibility(Want);
			}
			// The plain night layer must hide too, or it covers the creator's 3D stage (flat purple, no hero).
			if (NightImg.IsValid())
			{
				NightImg->SetVisibility(Want);
			}
			// main_menu_modern: the shades follow the art (hidden with it while the creator is open).
			for (const TSharedPtr<SImage>& Shade : { LeftShade, Vignette })
			{
				if (Shade.IsValid())
				{
					Shade->SetVisibility(bShades ? Want : EVisibility::Collapsed);
				}
			}
		}

		bool IsRoyalMenuShown() const;

	private:
		TWeakObjectPtr<APlayerController> WeakPC;
		TSharedPtr<FSlateBrush> Brush;
		TSharedPtr<SImage> Art;
		TSharedPtr<SImage> NightImg;
		TSharedPtr<SImage> LeftShade;   // main_menu_modern
		TSharedPtr<SImage> Vignette;    // main_menu_modern
		bool bShades = false;           // main_menu_modern
		double StartTime = 0.0;
	};

	static TMap<TWeakObjectPtr<APlayerController>, TWeakPtr<SWidget>> GBackdrops;

	bool SDLMenuBackdrop::IsRoyalMenuShown() const
	{
		const TWeakObjectPtr<UUserWidget>* W = GMenuWidgets.Find(WeakPC);
		return W && W->IsValid() && (*W)->IsInViewport();
	}

	static void ShowBackdrop(APlayerController* PC)
	{
		if (!PC || !PC->IsLocalController())
		{
			return;
		}
		if (const TWeakPtr<SWidget>* Existing = GBackdrops.Find(PC))
		{
			if (Existing->IsValid())
			{
				return;   // still in the viewport (map travel removes it together with the old world's widgets)
			}
		}
		const ULocalPlayer* LP = PC->GetLocalPlayer();
		UGameViewportClient* VC = LP && LP->ViewportClient ? LP->ViewportClient.Get() : (GEngine ? GEngine->GameViewport.Get() : nullptr);
		if (!VC)
		{
			return;
		}
		TSharedRef<SDLMenuBackdrop> Backdrop = SNew(SDLMenuBackdrop, PC);
		VC->AddViewportWidgetContent(Backdrop, -100);   // under the Royal WBP (100) and the Slate menus (100)
		GBackdrops.Add(PC, Backdrop);
	}

	/** Frame images (9-slice Box brushes) of an Overlay get a tiny desired size, so the frame wraps its content. */
	static void SnugFrames(UOverlay* Frame)
	{
		if (!Frame)
		{
			return;
		}
		for (int32 i = 0; i < Frame->GetChildrenCount(); ++i)
		{
			if (UImage* Img = Cast<UImage>(Frame->GetChildAt(i)))
			{
				FSlateBrush B = Img->GetBrush();
				if (B.DrawAs == ESlateBrushDrawType::Box || B.DrawAs == ESlateBrushDrawType::Border)
				{
					B.ImageSize = FVector2D(16.f, 16.f);
					Img->SetBrush(B);
				}
			}
		}
	}

	/** SizeBox -> Overlay (frame) -> content: drops the fixed height and makes the frame hug the content. */
	static USizeBox* SnugPanel(UWidget* Content)
	{
		UOverlay* Frame = Content ? Cast<UOverlay>(Content->GetParent()) : nullptr;
		USizeBox* Size = Frame ? Cast<USizeBox>(Frame->GetParent()) : nullptr;
		SnugFrames(Frame);
		if (Size)
		{
			Size->ClearHeightOverride();
		}
		return Size;
	}

	/** Spring = week of 30 Nov 2026, one real week per season, in calendar order (project rule). */
	static FText SeasonNews()
	{
		const FDateTime SpringStart(2026, 11, 30);
		const FDateTime Now = FDateTime::Now();
		const int64 Days = FMath::Max<int64>(0, (Now - SpringStart).GetDays());
		const int32 Week = (int32)(Days / 7);
		const int32 Season = Week % 4;
		const FDateTime Next = SpringStart + FTimespan::FromDays((Week + 1) * 7.0);
		static const FText Names[4] = {
			NSLOCTEXT("DLFrontEnd", "SeasonSpring", "Spring"), NSLOCTEXT("DLFrontEnd", "SeasonSummer", "Summer"),
			NSLOCTEXT("DLFrontEnd", "SeasonFall", "Fall"), NSLOCTEXT("DLFrontEnd", "SeasonWinter", "Winter") };
		const FText When = FText::AsDate(Next, EDateTimeStyle::Long);
		return FText::Format(NSLOCTEXT("DLFrontEnd", "TidingsSeason", "{0} holds the land. {1} comes on {2}."),
			Names[Season], Names[(Season + 1) % 4], When);
	}

	static void FixTidings(UUserWidget* W)
	{
		URichTextBlock* Rich = Cast<URichTextBlock>(W->GetWidgetFromName(TEXT("TidingsText")));
		UVerticalBox* Box = Rich ? Cast<UVerticalBox>(Rich->GetParent()) : nullptr;
		if (!Box || !W->WidgetTree)
		{
			return;
		}
		UTextBlock* Text = W->WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TidingsPlainText"));
		static UObject* Roboto = []()
		{
			UObject* F = LoadObject<UObject>(nullptr, TEXT("/Game/UI/Fonts/F_RobotoCondensed.F_RobotoCondensed"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (F && !F->IsRooted()) { F->AddToRoot(); }
			return F;
		}();
		FSlateFontInfo Font = Roboto ? FSlateFontInfo(Roboto, 17, FName(TEXT("Regular"))) : DLRoyalSlate::BodyFont(17, false);
		Font.OutlineSettings.OutlineSize = 1;
		Font.OutlineSettings.OutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.85f);
		Text->SetFont(Font);
		Text->SetColorAndOpacity(FSlateColor(DLRoyalSlate::Parchment()));
		Text->SetAutoWrapText(true);
		Text->SetJustification(ETextJustify::Left);
		Text->SetText(FText::Format(FText::FromString(TEXT("{0}\n\n{1}\n\n{2}")),
			SeasonNews(),
			NSLOCTEXT("DLFrontEnd", "TidingsBreach", "Breaches open every hour. If no one clears them, their hordes march on the nearest town."),
			NSLOCTEXT("DLFrontEnd", "TidingsDeath", "One life, one free revive. After that, the grave keeps everything.")));
		const int32 Index = Box->GetChildIndex(Rich);
		Rich->SetVisibility(ESlateVisibility::Collapsed);
		if (UVerticalBoxSlot* VSlot = Cast<UVerticalBoxSlot>(Box->InsertChildAt(Index + 1, Text)))
		{
			VSlot->SetHorizontalAlignment(HAlign_Fill);
			VSlot->SetVerticalAlignment(VAlign_Top);
			VSlot->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
		}
	}

	/** Left button panel, Tidings and server box: rows of one height, frames that fit, right column stacked. */
	static void FitRoyalPanels(UUserWidget* W, UVerticalBox* ButtonBox)
	{
		// Every button row exactly 50 tall (+3 / +3 slot padding = RoyalButtonRow): the button's own frame brush
		// made it ~67, so 8 rows ran out of the 520 panel.
		if (ButtonBox && W->WidgetTree)
		{
			TArray<UWidget*> Rows = ButtonBox->GetAllChildren();
			for (UWidget* Row : Rows)
			{
				if (!Cast<UCommonButtonBase>(Row))
				{
					continue;
				}
				const int32 Index = ButtonBox->GetChildIndex(Row);
				const ESlateVisibility Vis = Row->GetVisibility();
				ButtonBox->RemoveChild(Row);
				USizeBox* RowBox = W->WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),
					FName(*FString::Printf(TEXT("%s_Row"), *Row->GetName())));
				RowBox->SetHeightOverride(RoyalButtonRow - 6.f);
				RowBox->AddChild(Row);
				RowBox->SetVisibility(Vis == ESlateVisibility::Collapsed ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
				StyleRowSlot(ButtonBox->InsertChildAt(Index, RowBox));
			}
			if (USizeBox* Panel = SnugPanel(ButtonBox))
			{
				if (UOverlaySlot* PanelSlot = Cast<UOverlaySlot>(Panel->Slot))
				{
					// Title art ends at y 336; 8 rows + divider + padding = ~560, so the panel ends near y 920,
					// well above the footer (y ~1050). Even padding inside: 34 left/right, 40 top/bottom.
					PanelSlot->SetPadding(FMargin(120.f, 372.f, 0.f, 0.f));
					PanelSlot->SetVerticalAlignment(VAlign_Top);
				}
			}
			if (UVerticalBoxSlot* InnerSlot = Cast<UVerticalBoxSlot>(ButtonBox->Slot))
			{
				InnerSlot->SetPadding(FMargin(34.f, 44.f, 34.f, 40.f));
			}
			if (UOverlaySlot* InnerOSlot = Cast<UOverlaySlot>(ButtonBox->Slot))
			{
				InnerOSlot->SetPadding(FMargin(34.f, 44.f, 34.f, 40.f));
			}
		}

		// Right column: Tidings and the server box hug their text and stack with a fixed 24 gap.
		UWidget* TidingsContent = nullptr;
		if (UWidget* Tid = W->GetWidgetFromName(TEXT("TidingsText")))
		{
			TidingsContent = Tid->GetParent();
		}
		UWidget* ServerContent = nullptr;
		if (UWidget* Srv = W->GetWidgetFromName(TEXT("ServerText")))
		{
			ServerContent = Srv->GetParent() ? Srv->GetParent()->GetParent() : nullptr;   // HBox -> VBox
		}
		USizeBox* TidPanel = SnugPanel(TidingsContent);
		USizeBox* SrvPanel = SnugPanel(ServerContent);
		if (ServerContent)
		{
			if (UOverlaySlot* S = Cast<UOverlaySlot>(ServerContent->Slot))
			{
				S->SetPadding(FMargin(38.f, 26.f, 38.f, 26.f));
			}
		}
		if (TidingsContent)
		{
			if (UOverlaySlot* S = Cast<UOverlaySlot>(TidingsContent->Slot))
			{
				S->SetPadding(FMargin(38.f, 40.f, 38.f, 36.f));
			}
		}
		UOverlay* Root = Cast<UOverlay>(W->GetRootWidget());
		if (Root && TidPanel && SrvPanel && W->WidgetTree && TidPanel->GetParent() == Root && SrvPanel->GetParent() == Root)
		{
			const int32 At = Root->GetChildIndex(TidPanel);
			UVerticalBox* Column = W->WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RightColumn"));
			Root->RemoveChild(TidPanel);
			Root->RemoveChild(SrvPanel);
			if (UVerticalBoxSlot* A = Column->AddChildToVerticalBox(TidPanel))
			{
				A->SetPadding(FMargin(0.f));
			}
			if (UVerticalBoxSlot* B = Column->AddChildToVerticalBox(SrvPanel))
			{
				B->SetPadding(FMargin(0.f, 24.f, 0.f, 0.f));
			}
			if (UOverlaySlot* ColSlot = Cast<UOverlaySlot>(Root->InsertChildAt(FMath::Max(0, At), Column)))
			{
				ColSlot->SetHorizontalAlignment(HAlign_Right);
				ColSlot->SetVerticalAlignment(VAlign_Top);
				ColSlot->SetPadding(FMargin(0.f, 110.f, 110.f, 0.f));
			}
		}
	}

	static void WireRoyalMenu(APlayerController* PC, UUserWidget* W)
	{
		UCommonButtonBase* Enter = Cast<UCommonButtonBase>(W->GetWidgetFromName(TEXT("EnterButton")));
		UCommonButtonBase* Create = Cast<UCommonButtonBase>(W->GetWidgetFromName(TEXT("CreateHeroButton")));
		UCommonButtonBase* Join = Cast<UCommonButtonBase>(W->GetWidgetFromName(TEXT("JoinServerButton")));
		UWidget* Hall = W->GetWidgetFromName(TEXT("HallButton"));
		UVerticalBox* Box = Enter ? Cast<UVerticalBox>(Enter->GetParent()) : nullptr;

		// Same order and names as the old menu: PLAY SOLO, HOST GAME, PLAY ONLINE, CONNECT, CHARACTER CREATOR | SETTINGS, CREDITS, QUIT GAME.
		int32 RowsAdded = 0;
		UCommonButtonBase* Host = nullptr;
		UCommonButtonBase* Online = nullptr;
		if (Enter && Box)
		{
			const bool bHadHost = W->GetWidgetFromName(TEXT("HostButton")) != nullptr;
			const bool bHadOnline = W->GetWidgetFromName(TEXT("OnlineButton")) != nullptr;
			Host = AddButtonAfter(W, Enter, Enter, TEXT("HostButton"));
			Online = AddButtonAfter(W, Enter, Host ? (UWidget*)Host : (UWidget*)Enter, TEXT("OnlineButton"));
			RowsAdded += (Host && !bHadHost ? 1 : 0) + (Online && !bHadOnline ? 1 : 0);
			if (Join && Online)
			{
				PlaceAfter(Box, Join, Online);
			}
			if (Create && Join)
			{
				PlaceAfter(Box, Create, Join);
			}
		}
		// Hall of the Fallen has no window yet (WBP_HallOfTheFallen is a styled shell): hidden until it has one.
		if (Hall && Hall->GetVisibility() != ESlateVisibility::Collapsed)
		{
			Hall->SetVisibility(ESlateVisibility::Collapsed);
			RowsAdded -= 1;
		}

		SetButtonLabel(Enter, NSLOCTEXT("DLFrontEnd", "Solo", "PLAY SOLO"));
		SetButtonLabel(Host, NSLOCTEXT("DLFrontEnd", "Host", "HOST GAME"));
		SetButtonLabel(Online, NSLOCTEXT("DLFrontEnd", "Online", "PLAY ONLINE"));
		SetButtonLabel(Join, NSLOCTEXT("DLFrontEnd", "Connect", "CONNECT"));
		SetButtonLabel(Create, NSLOCTEXT("DLFrontEnd", "Creator", "CHARACTER CREATOR"));
		SetButtonLabel(Cast<UUserWidget>(W->GetWidgetFromName(TEXT("SettingsButton"))), NSLOCTEXT("DLFrontEnd", "Settings", "SETTINGS"));
		SetButtonLabel(Cast<UUserWidget>(W->GetWidgetFromName(TEXT("CreditsButton"))), NSLOCTEXT("DLFrontEnd", "Credits", "CREDITS"));
		SetButtonLabel(Cast<UUserWidget>(W->GetWidgetFromName(TEXT("QuitButton"))), NSLOCTEXT("DLFrontEnd", "Quit", "QUIT GAME"));

		// main_menu_fix: the panel now sizes to its rows (the old "grow by RowsAdded" maths is replaced).
		(void)RowsAdded;
		FitRoyalPanels(W, Box);
		FixTidings(W);

		// Server box: realm name + live online status; the "last hero" row has no data source yet, so it is hidden.
		if (UTextBlock* Server = Cast<UTextBlock>(W->GetWidgetFromName(TEXT("ServerText"))))
		{
			Server->SetText(NSLOCTEXT("DLFrontEnd", "Realm", "Deathless Realm"));
		}
		if (UTextBlock* Players = Cast<UTextBlock>(W->GetWidgetFromName(TEXT("PlayersText"))))
		{
			Players->SetText(OnlineStatusText(PC));
			if (UWorld* World = PC->GetWorld())
			{
				TWeakObjectPtr<UTextBlock> WeakText = Players;
				TWeakObjectPtr<APlayerController> WeakPC = PC;
				TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
				TWeakObjectPtr<UWorld> WeakWorld = World;
				World->GetTimerManager().SetTimer(*Handle, FTimerDelegate::CreateLambda([WeakText, WeakPC, WeakWorld, Handle]()
				{
					if (!WeakText.IsValid() || !WeakPC.IsValid() || !WeakText->IsVisible())
					{
						if (WeakWorld.IsValid())
						{
							WeakWorld->GetTimerManager().ClearTimer(*Handle);
						}
						return;
					}
					WeakText->SetText(OnlineStatusText(WeakPC.Get()));
				}), 0.5f, true);
			}
		}
		if (UWidget* LastHero = W->GetWidgetFromName(TEXT("LastHeroText")))
		{
			if (UWidget* Row = LastHero->GetParent())
			{
				Row->SetVisibility(ESlateVisibility::Collapsed);
			}
		}

		BindButton(W, TEXT("HostButton"), &UDLFrontEndLibrary::MenuHostGame);
		BindButton(W, TEXT("OnlineButton"), &UDLFrontEndLibrary::MenuPlayOnline);
		AddLanguagePicker(W, Enter);   // localization_sk
		// main_menu_modern (8 Dec): glass panels, row spacing, entrance and hover effects (dl.UI.MenuModern 0 = old look).
		DLMenuModern::ApplyToRoyalMenu(W);
	}
}

bool UDLFrontEndLibrary::TryShowMainMenuWidget(APlayerController* PC)
{
	using namespace DLFrontEndLibraryPrivate;
	if (FParse::Param(FCommandLine::Get(), TEXT("DLMenuShots")))
	{
		return false;   // the menu screenshot automation drives the Slate SDLMenu pages (ADLPlayerController::TickMenuShots)
	}
	if (GSuppressWidgetOnce)
	{
		GSuppressWidgetOnce = false;
		return false;
	}
	if (!PC || !PC->IsLocalController())
	{
		return false;
	}
	const TSoftClassPtr<UUserWidget>& Soft = UDLFrontEndSettings::Get()->MainMenuWidgetClass;
	if (Soft.IsNull())
	{
		return false;
	}
	if (const TWeakObjectPtr<UUserWidget>* Existing = GMenuWidgets.Find(PC))
	{
		if (Existing->IsValid() && (*Existing)->IsInViewport())
		{
			return true;
		}
	}
	UClass* Cls = Soft.LoadSynchronous();
	if (!Cls)
	{
		if (!GClassMissingLogged)
		{
			GClassMissingLogged = true;
			UE_LOG(LogDeathless, Warning, TEXT("[DLFrontEnd] MainMenuWidgetClass %s does not load: using the Slate menu"), *Soft.ToString());
		}
		return false;
	}
	UUserWidget* W = CreateWidget<UUserWidget>(PC, Cls);
	if (!W)
	{
		return false;
	}
	// main_menu_fix: rows are moved / added BEFORE the widget's Slate tree exists. UPanelWidget::InsertChildAt on a
	// live VerticalBox appends the Slate slot at the end, which is why HOST / ONLINE / CONNECT / CREATOR showed under
	// QUIT and ran out of the frame.
	GMenuWidgets.Add(PC, W);
	BindButton(W, TEXT("EnterButton"), &UDLFrontEndLibrary::MenuPlaySolo);
	BindButton(W, TEXT("CreateHeroButton"), &UDLFrontEndLibrary::MenuCreateHero);
	// royal_ui_wire: Connect / Settings / Credits open their own page (Royal-styled Slate), BACK returns here.
	BindButton(W, TEXT("JoinServerButton"), &UDLFrontEndLibrary::MenuOpenConnect);
	BindButton(W, TEXT("SettingsButton"), &UDLFrontEndLibrary::MenuOpenSettings);
	BindButton(W, TEXT("CreditsButton"), &UDLFrontEndLibrary::MenuOpenCredits);
	BindButton(W, TEXT("QuitButton"), &UDLFrontEndLibrary::MenuQuit);
	WireRoyalMenu(PC, W);   // royal_ui_wire: labels, Host / Play Online buttons, order, server box
	ShowBackdrop(PC);       // main_menu_fix: painted backdrop under every menu page of the menu world
	W->AddToViewport(100);
	if (UCommonActivatableWidget* Activatable = Cast<UCommonActivatableWidget>(W))
	{
		Activatable->ActivateWidget();
	}

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(W->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	PC->bShowMouseCursor = true;
	return true;
}

void UDLFrontEndLibrary::RemoveMainMenuWidget(const UObject* WorldContextObject)
{
	using namespace DLFrontEndLibraryPrivate;
	APlayerController* PC = FindPC(WorldContextObject);
	if (!PC)
	{
		return;
	}
	TWeakObjectPtr<UUserWidget> W;
	if (GMenuWidgets.RemoveAndCopyValue(PC, W) && W.IsValid())
	{
		W->RemoveFromParent();
	}
	// Drop entries of controllers that are gone (map travel).
	for (auto It = GMenuWidgets.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !It.Value().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UDLFrontEndLibrary::MenuPlaySolo(const UObject* WorldContextObject)
{
	if (ADLPlayerController* PC = DLFrontEndLibraryPrivate::FindPC(WorldContextObject))
	{
		RemoveMainMenuWidget(PC);
		PC->PlaySolo();
	}
}

void UDLFrontEndLibrary::MenuHostGame(const UObject* WorldContextObject)
{
	if (ADLPlayerController* PC = DLFrontEndLibraryPrivate::FindPC(WorldContextObject))
	{
		RemoveMainMenuWidget(PC);
		PC->HostGame();
	}
}

void UDLFrontEndLibrary::MenuJoinServer(const UObject* WorldContextObject, const FString& Address)
{
	if (ADLPlayerController* PC = DLFrontEndLibraryPrivate::FindPC(WorldContextObject))
	{
		RemoveMainMenuWidget(PC);
		PC->JoinServer(Address.TrimStartAndEnd().IsEmpty() ? FString(TEXT("127.0.0.1")) : Address.TrimStartAndEnd());
	}
}

void UDLFrontEndLibrary::MenuCreateHero(const UObject* WorldContextObject)
{
	if (ADLPlayerController* PC = DLFrontEndLibraryPrivate::FindPC(WorldContextObject))
	{
		RemoveMainMenuWidget(PC);
		PC->OpenCharacterCreator();
	}
}

void UDLFrontEndLibrary::MenuOpenClassicMenu(const UObject* WorldContextObject)
{
	if (ADLPlayerController* PC = DLFrontEndLibraryPrivate::FindPC(WorldContextObject))
	{
		RemoveMainMenuWidget(PC);
		DLFrontEndLibraryPrivate::GSuppressWidgetOnce = true;
		PC->ShowMainMenu();
		DLFrontEndLibraryPrivate::GSuppressWidgetOnce = false;
	}
}

void UDLFrontEndLibrary::MenuQuit(const UObject* WorldContextObject)
{
	if (ADLPlayerController* PC = DLFrontEndLibraryPrivate::FindPC(WorldContextObject))
	{
		RemoveMainMenuWidget(PC);
		PC->QuitGame();
	}
}

// ---------------- royal_ui_wire ----------------

void UDLFrontEndLibrary::MenuPlayOnline(const UObject* WorldContextObject)
{
	// Same as the old menu's PLAY ONLINE: EOS login if needed, find the owner's dedicated server, join it.
	// The Royal menu stays up; its server box shows the progress / error text.
	ADLPlayerController* PC = DLFrontEndLibraryPrivate::FindPC(WorldContextObject);
	UGameInstance* GI = PC ? PC->GetGameInstance() : nullptr;
	if (UDLEOSSubsystem* EOS = GI ? GI->GetSubsystem<UDLEOSSubsystem>() : nullptr)
	{
		EOS->FindAndJoinOwnerServer();
	}
}

static void DLFrontEnd_OpenPage(const UObject* WorldContextObject, EDLMenuPage Page)
{
	if (ADLPlayerController* PC = DLFrontEndLibraryPrivate::FindPC(WorldContextObject))
	{
		UDLFrontEndLibrary::RemoveMainMenuWidget(PC);
		PC->OpenMenuPage((int32)Page, true);
	}
}

void UDLFrontEndLibrary::MenuOpenConnect(const UObject* WorldContextObject)  { DLFrontEnd_OpenPage(WorldContextObject, EDLMenuPage::Join); }
void UDLFrontEndLibrary::MenuOpenSettings(const UObject* WorldContextObject) { DLFrontEnd_OpenPage(WorldContextObject, EDLMenuPage::Settings); }
void UDLFrontEndLibrary::MenuOpenCredits(const UObject* WorldContextObject)  { DLFrontEnd_OpenPage(WorldContextObject, EDLMenuPage::Credits); }
