#include "UI/SDLMenu.h"
#include "UI/DLRoyalSlateStyle.h"   // royal_ui_wire
#include "UI/Loading/DLMenuModern.h" // main_menu_modern: glass pages + hover scale
#include "Containers/Ticker.h"       // royal_ui_wire: deferred return to the Royal main menu
#include "Game/DLPlayerController.h"
#include "Audio/DLSoundLibrary.h"   // g7 R5: UI click
#include "Gear/DLGearOptions.h"     // g7 R5: Show helmet
#include "Online/DLEOSSubsystem.h"
#include "Localization/DLLoc.h"       // localization_sk: option labels + Language option
#include "Input/DLKeybindSubsystem.h" // hud_menus_help: Help page lists the real keys
#include "HUD/DLHUDSubsystem.h"       // hud_menus_help: EDIT HUD button
#include "Engine/LocalPlayer.h"       // hud_menus_help
#include "Engine/GameInstance.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
#include "GameFramework/GameUserSettings.h"
#include "Settings/DLGameUserSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "DLMenu"

// localization_sk: set by the Language option's Apply, read once by OnApplySettings for the status line.
namespace SDLMenuLocLocal
{
	static bool bLanguageChanged = false;
}

// ===================== Style =====================

namespace DLMenuStyle
{
	// royal_ui_wire: the Slate menus use the Royal UI kit look (UI/DLRoyalSlateStyle.h) instead of the old brown/bronze one.
	// Bronze is now the purple ring colour (dividers), Gold/Parchment/Dim are the Royal kit's.
	const FLinearColor Gold = DLRoyalSlate::GoldBright();
	const FLinearColor Parchment = DLRoyalSlate::Parchment();
	const FLinearColor Dim = DLRoyalSlate::Dim();
	const FLinearColor Bronze = DLRoyalSlate::Purple();

	const FButtonStyle& Button() { return DLRoyalSlate::Button(); }
	const FSlateBrush* Panel() { return DLRoyalSlate::Panel(); }
	const FSlateBrush* White() { return DLRoyalSlate::White(); }
	const FEditableTextBoxStyle& TextBox() { return DLRoyalSlate::TextBox(); }

	FSlateFontInfo Font(int32 Size, bool bBold = true, int32 LetterSpacing = 0)
	{
		return DLRoyalSlate::BodyFont(Size, bBold, LetterSpacing);
	}
	// Titles and big buttons: Cinzel like the WBP menu.
	FSlateFontInfo Title(int32 Size, int32 LetterSpacing = 0)
	{
		return DLRoyalSlate::TitleFont(Size, LetterSpacing);
	}
}

// ===================== Extra user settings =====================

namespace DLUserSettings
{
	static const TCHAR* Section = TEXT("DeathlessLands");

	// One store for field of view, gamma and motion blur: the pack settings (UDLGameUserSettings) when the project uses
	// them, so the prototype keys no longer undo the pack values on every map load. Null = the old [DeathlessLands] keys.
	// Old prototype keys in [DeathlessLands] are moved over once (first use), then removed, so they can't win at the next map load.
	static void MigrateLegacyKeys(UDLGameUserSettings* Pack);
	static UDLGameUserSettings* PackSettings()
	{
		UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings();
		static bool bMigrated = false;
		if (S && !bMigrated)
		{
			bMigrated = true;
			MigrateLegacyKeys(S);
		}
		return S;
	}

	float GetFieldOfView()
	{
		if (const UDLGameUserSettings* Pack = PackSettings())
		{
			return Pack->GetFieldOfView();
		}
		float Value = 90.f;
		GConfig->GetFloat(Section, TEXT("FieldOfView"), Value, GGameUserSettingsIni);
		return FMath::Clamp(Value, 60.f, 120.f);
	}

	void SetFieldOfView(float FOV)
	{
		if (UDLGameUserSettings* Pack = PackSettings())
		{
			Pack->SetFieldOfView(FOV); // saved by the ApplySettings call after the menu's Apply
			return;
		}
		GConfig->SetFloat(Section, TEXT("FieldOfView"), FOV, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	bool GetMotionBlur()
	{
		if (const UDLGameUserSettings* Pack = PackSettings())
		{
			return Pack->GetMotionBlur();
		}
		bool bValue = false;
		GConfig->GetBool(Section, TEXT("MotionBlur"), bValue, GGameUserSettingsIni);
		return bValue;
	}

	void SetMotionBlur(bool bEnabled)
	{
		if (UDLGameUserSettings* Pack = PackSettings())
		{
			Pack->SetMotionBlur(bEnabled);
			return;
		}
		GConfig->SetBool(Section, TEXT("MotionBlur"), bEnabled, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	float GetGamma()
	{
		if (const UDLGameUserSettings* Pack = PackSettings())
		{
			return Pack->GetSDRGamma();
		}
		float Value = 2.2f;
		GConfig->GetFloat(Section, TEXT("Gamma"), Value, GGameUserSettingsIni);
		return FMath::Clamp(Value, 1.6f, 2.8f);
	}

	void SetGamma(float Gamma)
	{
		if (UDLGameUserSettings* Pack = PackSettings())
		{
			Pack->SetSDRGamma(Gamma);
			return;
		}
		GConfig->SetFloat(Section, TEXT("Gamma"), Gamma, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	// Once: move the old [DeathlessLands] FieldOfView / Gamma / MotionBlur keys into the pack settings.
	static void MigrateLegacyKeys(UDLGameUserSettings* Pack)
	{
		bool bMoved = false;
		float FloatValue = 0.f;
		bool bBoolValue = false;
		if (GConfig->GetFloat(Section, TEXT("FieldOfView"), FloatValue, GGameUserSettingsIni))
		{
			Pack->SetFieldOfView(FloatValue);
			GConfig->RemoveKey(Section, TEXT("FieldOfView"), GGameUserSettingsIni);
			bMoved = true;
		}
		if (GConfig->GetFloat(Section, TEXT("Gamma"), FloatValue, GGameUserSettingsIni))
		{
			Pack->SetSDRGamma(FloatValue);
			GConfig->RemoveKey(Section, TEXT("Gamma"), GGameUserSettingsIni);
			bMoved = true;
		}
		if (GConfig->GetBool(Section, TEXT("MotionBlur"), bBoolValue, GGameUserSettingsIni))
		{
			Pack->SetMotionBlur(bBoolValue);
			GConfig->RemoveKey(Section, TEXT("MotionBlur"), GGameUserSettingsIni);
			bMoved = true;
		}
		if (bMoved)
		{
			Pack->ApplyNonResolutionSettings(); // motion blur CVar + gamma, once
			Pack->SaveSettings();
		}
	}

	FString GetLastAddress()
	{
		FString Value = TEXT("127.0.0.1");
		GConfig->GetString(Section, TEXT("LastAddress"), Value, GGameUserSettingsIni);
		return Value;
	}

	void SetLastAddress(const FString& Address)
	{
		GConfig->SetString(Section, TEXT("LastAddress"), *Address, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}

	void ApplyGlobal()
	{
		if (UDLGameUserSettings* Pack = PackSettings())
		{
			// Cheap parts only: the pack applied (and owns) motion blur and the rest in ApplySettings.
			// (PackSettings() already moved the old [DeathlessLands] keys over.)
			if (GEngine)
			{
				GEngine->DisplayGamma = Pack->GetSDRGamma();
			}
			return;
		}
		if (GEngine)
		{
			GEngine->DisplayGamma = GetGamma();
		}
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlurQuality")))
		{
			// Same value UDLGameUserSettings::ApplyGraphicsExtras uses: off = 0, on = the post-process tier's quality.
			static const int32 MotionBlurByTier[] = { 0, 2, 3, 4 };
			const UGameUserSettings* EngineSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
			const int32 PPTier = FMath::Clamp(EngineSettings ? EngineSettings->GetPostProcessingQuality() : 3, 0, 3);
			CVar->Set(GetMotionBlur() ? MotionBlurByTier[PPTier] : 0, ECVF_SetByGameSetting);
		}
	}
}

// ===================== Widget =====================

void SDLMenu::Construct(const FArguments& InArgs)
{
	bPauseMenu = InArgs._bPauseMenu;
	bShowIntro = InArgs._bShowIntro && !bPauseMenu && InArgs._StartPage == EDLMenuPage::Main;
	Owner = InArgs._Owner;
	bReturnToRoyal = InArgs._bReturnToRoyal && !bPauseMenu;   // royal_ui_wire

	const FString LogoPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("UI/WhitieGames_Logo.png"));
	if (FPaths::FileExists(LogoPath))
	{
		LogoBrush = MakeShared<FSlateDynamicImageBrush>(FName(*LogoPath), FVector2D(1200.f, 640.f));
	}

	BuildOptions();

	TSharedRef<SOverlay> Root = SNew(SOverlay)
		// Darken the world behind the menu.
		+ SOverlay::Slot()
		[
			SNew(SImage)
			.Image(DLMenuStyle::White())
			// main_menu_modern: in the main menu the panorama shows through (glass pages); the pause menu keeps its dim.
			.ColorAndOpacity(DLRoyalSlate::Scrim().CopyWithNewOpacity(bPauseMenu ? 0.62f : (DLMenuModern::IsEnabled() ? 0.32f : 0.70f)))   // royal_ui_wire: plum dim
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SAssignNew(Switcher, SWidgetSwitcher)
			+ SWidgetSwitcher::Slot()[ BuildMainPage() ]
			+ SWidgetSwitcher::Slot()[ BuildJoinPage() ]
			+ SWidgetSwitcher::Slot()[ BuildSettingsPage() ]
			+ SWidgetSwitcher::Slot()[ BuildCharacterCreatorPage() ]
			+ SWidgetSwitcher::Slot()[ BuildCreditsPage() ]   // g7 R5
			+ SWidgetSwitcher::Slot()[ BuildHelpPage() ]      // hud_menus_help
		]
		// Studio credit in the corner of the main menu.
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Bottom)
		.Padding(24.f)
		[
			SNew(SVerticalBox)
			// localization_sk: language picker on the main page (the Royal WBP menu has its own, see DLFrontEndLibrary).
			// Same setting as Settings > Game > Language; one click = next language.
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			.Padding(0.f, 0.f, 0.f, 10.f)
			[
				SNew(SButton)
				.ButtonStyle(&DLMenuStyle::Button())
				.ContentPadding(FMargin(18.f, 8.f))
				.Visibility_Lambda([this]()
				{
					return (!bPauseMenu && Switcher.IsValid() && Switcher->GetActiveWidgetIndex() == 0) ? EVisibility::Visible : EVisibility::Collapsed;
				})
				.ToolTipText(LOCTEXT("LanguageTip", "Switch the game language. Menus change at once; restart the game to switch every text."))
				.OnClicked_Lambda([]() { DLLoc::CycleLanguage(1); return FReply::Handled(); })
				[
					SNew(STextBlock)
					.Text_Lambda([]() { return DLLoc::LanguagePickerLabel(); })
					.Font(DLMenuStyle::Title(12, 160))
					.ColorAndOpacity(DLRoyalSlate::Gold())
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Right)
			[
				SNew(STextBlock)
				.Visibility(bPauseMenu ? EVisibility::Collapsed : EVisibility::HitTestInvisible)
				.Text(LOCTEXT("Credit", "A WHITIE GAMES production  -  early prototype"))
				.Font(DLMenuStyle::Font(10, false, 120))
				.ColorAndOpacity(DLMenuStyle::Dim)
			]
		];

	// g3: keybind capture prompt and the first-launch shader precompile screen (UI/SDLMenuSettingsTabs.cpp).
	Root->AddSlot()[ BuildKeyCaptureOverlay() ];
	Root->AddSlot()[ BuildShaderWarmupOverlay() ];

	if (bShowIntro)
	{
		Root->AddSlot()[ BuildIntro() ];
	}

	ChildSlot[ Root ];

	// royal_ui_wire: opened from the Royal WBP_MainMenu straight on a sub page (Connect / Settings / Credits).
	if (InArgs._StartPage != EDLMenuPage::Main && Switcher.IsValid())
	{
		if (InArgs._StartPage == EDLMenuPage::Help) { FillHelpRows(); }   // hud_menus_help (F1)
		Switcher->SetActiveWidgetIndex((int32)InArgs._StartPage);
	}
}

void SDLMenu::ShowPage(EDLMenuPage Page)
{
	// royal_ui_wire: BACK / Esc on a page opened from the Royal main menu goes back to that menu, not to the old
	// Slate main page. Deferred one frame: this runs inside a button click of this widget, which the switch destroys.
	if (Page == EDLMenuPage::Main && bReturnToRoyal)
	{
		if (!bReturnQueued)
		{
			bReturnQueued = true;
			TWeakObjectPtr<ADLPlayerController> WeakOwner = Owner;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakOwner](float)
			{
				if (WeakOwner.IsValid())
				{
					WeakOwner->ReturnToRoyalMainMenu();
				}
				return false;
			}));
		}
		return;
	}
	if (Page == EDLMenuPage::Help)
	{
		FillHelpRows();   // hud_menus_help: current keys
	}
	if (Switcher.IsValid())
	{
		Switcher->SetActiveWidgetIndex((int32)Page);
	}
	SettingsStatus = FText::GetEmpty();
}

FReply SDLMenu::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::F10)
	{
		if (Switcher.IsValid() && Switcher->GetActiveWidgetIndex() != (int32)EDLMenuPage::Main)
		{
			ShowPage(EDLMenuPage::Main);
		}
		else if (bPauseMenu && Owner.IsValid())
		{
			Owner->ClosePauseMenu();
		}
		return FReply::Handled();
	}
	return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
}

void SDLMenu::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	// Clamped so a loading hitch cannot skip the logo.
	IntroTime += FMath::Min(InDeltaTime, 0.05f);
	TickShaderWarmup(); // g3
}

// ---------- building blocks ----------

TSharedRef<SWidget> SDLMenu::MenuButton(const FText& Label, FOnClicked OnClicked, float Width)
{
	// main_menu_modern: the pill grows a little on hover / focus (smooth) and plays UI.Hover.
	TSharedPtr<SButton> Btn;
	TSharedRef<TWeakPtr<SWidget>> WeakBtn = MakeShared<TWeakPtr<SWidget>>();
	TSharedRef<float> HoverState = MakeShared<float>(0.f);
	TSharedRef<SWidget> Row = SNew(SBox)
		.WidthOverride(Width)
		.Padding(FMargin(0.f, 5.f))
		[
			SAssignNew(Btn, SButton)
			.ButtonStyle(&DLMenuStyle::Button())
			.RenderTransformPivot(FVector2D(0.5f, 0.5f))
			.RenderTransform_Lambda([WeakBtn, HoverState]() { return DLMenuModern::HoverTransform(*WeakBtn, HoverState, 1.03f); })
			.OnHovered_Lambda([this]() { if (DLMenuModern::IsEnabled()) { PlayMenuSound(TEXT("UI.Hover")); } })
			.ContentPadding(FMargin(18.f, 11.f))
			.HAlign(HAlign_Center)
			.OnClicked_Lambda([this, OnClicked]() { PlayMenuSound(TEXT("UI.Click")); return OnClicked.IsBound() ? OnClicked.Execute() : FReply::Handled(); }) // g3: UI sound
			[
				SNew(STextBlock)
				.Text(Label)
				.Font(DLMenuStyle::Title(16, 160))   // royal_ui_wire: Cinzel like WBP_RoyalButton
				.ColorAndOpacity(DLRoyalSlate::Gold())
			]
		];
	*WeakBtn = Btn;
	return Row;
}

TSharedRef<SWidget> SDLMenu::PageFrame(const FText& Title, const TSharedRef<SWidget>& Content, float Width)
{
	// royal_ui_wire: rounded plum panel, purple ring, fading halo and gold corner braces (DLRoyalSlate::Frame).
	// main_menu_modern: in the main menu the same frame is frosted glass (blur + see-through fill + sheen).
	const bool bGlass = !bPauseMenu && DLMenuModern::IsEnabled();
	return SNew(SBox)
		.WidthOverride(Width)
		[
			(bGlass ? &DLMenuModern::GlassFrame : &DLRoyalSlate::Frame)(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
				[
					SNew(STextBlock)
					.Text(Title)
					.Font(DLMenuStyle::Title(24, 260))
					.ColorAndOpacity(DLMenuStyle::Gold)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(40.f, 12.f, 40.f, 16.f)
				[
					SNew(SBox).HeightOverride(1.5f)
					[
						SNew(SImage).Image(DLMenuStyle::White()).ColorAndOpacity(DLMenuStyle::Bronze)
					]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Content
				],
				FMargin(34.f, 26.f))
		];
}

TSharedRef<SWidget> SDLMenu::SectionHeader(const FText& Label)
{
	return SNew(SBox).Padding(FMargin(0.f, 14.f, 0.f, 6.f))
		[
			SNew(STextBlock)
			.Text(Label)
			.Font(DLMenuStyle::Font(11, true, 220))
			.ColorAndOpacity(DLMenuStyle::Gold * FLinearColor(1.f, 1.f, 1.f, 0.85f))
		];
}

TSharedRef<SWidget> SDLMenu::OptionRow(const TSharedPtr<FDLMenuOption>& Option)
{
	auto Arrow = [this, Option](const TCHAR* Glyph, int32 Direction)
	{
		return SNew(SButton)
			.ButtonStyle(&DLMenuStyle::Button())
			.ContentPadding(FMargin(13.f, 3.f))
			.OnClicked_Lambda([this, Option, Direction]()
			{
				StepOption(Option, Direction);
				return FReply::Handled();
			})
			[
				SNew(STextBlock)
				.Text(FText::FromString(Glyph))
				.Font(DLMenuStyle::Font(13))
				.ColorAndOpacity(DLMenuStyle::Gold)
			];
	};

	return SNew(SBox).Padding(FMargin(0.f, 3.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(Option->Label)
				.Font(DLMenuStyle::Font(12, false))
				.ColorAndOpacity(DLMenuStyle::Parchment)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Arrow(TEXT("<"), -1)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(230.f).HAlign(HAlign_Center)
				[
					SNew(STextBlock)
					.Text_Lambda([Option]()
					{
						return DLLoc::T(Option->Choices.IsValidIndex(Option->Index) ? Option->Choices[Option->Index] : FString(TEXT("Custom")));   // localization_sk
					})
					.Font(DLMenuStyle::Font(12))
					.ColorAndOpacity(FLinearColor::White)
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				Arrow(TEXT(">"), 1)
			]
		];
}

// ---------- pages ----------

TSharedRef<SWidget> SDLMenu::BuildMainPage()
{
	TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);

	if (!bPauseMenu && LogoBrush.IsValid())
	{
		Column->AddSlot().AutoHeight().HAlign(HAlign_Center)
		[
			SNew(SBox).WidthOverride(330.f).HeightOverride(176.f)
			[
				SNew(SImage).Image(LogoBrush.Get())
			]
		];
	}

	Column->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 10.f, 0.f, 4.f)
	[
		SNew(STextBlock)
		.Text(bPauseMenu ? LOCTEXT("Paused", "PAUSED") : LOCTEXT("Title", "DEATHLESS LANDS"))
		.Font(DLMenuStyle::Title(bPauseMenu ? 32 : 46, 320))   // royal_ui_wire
		.ColorAndOpacity(DLMenuStyle::Gold)
		.ShadowOffset(FVector2D(2.f, 2.f))
		.ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.9f))
	];
	Column->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 22.f)
	[
		SNew(STextBlock)
		.Text(bPauseMenu ? LOCTEXT("PauseSub", "The world keeps moving while you rest") : LOCTEXT("Sub", "Death is permanent"))
		.Font(DLMenuStyle::Font(12, false, 300))
		.ColorAndOpacity(DLMenuStyle::Dim)
	];

	auto Add = [&Column, this](const FText& Label, TFunction<void()> Action)
	{
		Column->AddSlot().AutoHeight().HAlign(HAlign_Center)
		[
			MenuButton(Label, FOnClicked::CreateLambda([Action]() { Action(); return FReply::Handled(); }))
		];
	};

	TWeakObjectPtr<ADLPlayerController> WeakOwner = Owner;
	if (bPauseMenu)
	{
		Add(LOCTEXT("Resume", "RESUME"), [WeakOwner]() { if (WeakOwner.IsValid()) { WeakOwner->ClosePauseMenu(); } });
		Add(LOCTEXT("Settings", "SETTINGS"), [this]() { ShowPage(EDLMenuPage::Settings); });
		// hud_menus_help: the HUD layout editor (was only reachable with the /hud chat command) and the help page.
		if (Owner.IsValid() && Owner->IsPackHUDShown())
		{
			Add(LOCTEXT("EditHUD", "EDIT HUD"), [WeakOwner]() { if (WeakOwner.IsValid()) { WeakOwner->BeginHUDEdit(); } });
		}
		Add(LOCTEXT("Help", "HELP"), [this]() { ShowPage(EDLMenuPage::Help); });
		Add(LOCTEXT("ToMenu", "MAIN MENU"), [WeakOwner]() { if (WeakOwner.IsValid()) { WeakOwner->ReturnToMainMenu(); } });
		Add(LOCTEXT("Quit", "QUIT GAME"), [WeakOwner]() { if (WeakOwner.IsValid()) { WeakOwner->QuitGame(); } });
	}
	else
	{
		Add(LOCTEXT("Solo", "PLAY SOLO"), [WeakOwner]() { if (WeakOwner.IsValid()) { WeakOwner->PlaySolo(); } });
		Add(LOCTEXT("Host", "HOST GAME"), [WeakOwner]() { if (WeakOwner.IsValid()) { WeakOwner->HostGame(); } });
		// Epic Online Services: logs in if needed, finds the owner's dedicated server and joins it (with the hero).
		Add(LOCTEXT("Online", "PLAY ONLINE"), [WeakOwner]()
		{
			if (!WeakOwner.IsValid()) return;
			if (UGameInstance* GI = WeakOwner->GetGameInstance())
			{
				if (UDLEOSSubsystem* EOS = GI->GetSubsystem<UDLEOSSubsystem>())
				{
					EOS->FindAndJoinOwnerServer();
				}
			}
		});
		Add(LOCTEXT("Join", "CONNECT"), [this]() { ShowPage(EDLMenuPage::Join); });
		Add(LOCTEXT("Creator", "CHARACTER CREATOR"), [WeakOwner]() { if (WeakOwner.IsValid()) { WeakOwner->OpenCharacterCreator(); } });
		Add(LOCTEXT("Settings", "SETTINGS"), [this]() { ShowPage(EDLMenuPage::Settings); });
		Add(LOCTEXT("Credits", "CREDITS"), [this]() { ShowPage(EDLMenuPage::Credits); });   // g7 R5
		Add(LOCTEXT("Quit", "QUIT GAME"), [WeakOwner]() { if (WeakOwner.IsValid()) { WeakOwner->QuitGame(); } });

		// Play Online status / error line (the online subsystem reports through OnJoinFinished).
		Column->AddSlot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Font(DLMenuStyle::Font(12, false, 300))
			.ColorAndOpacity(DLMenuStyle::Dim)
			.Text_Lambda([WeakOwner]() -> FText
			{
				UGameInstance* GI = WeakOwner.IsValid() ? WeakOwner->GetGameInstance() : nullptr;
				const UDLEOSSubsystem* EOS = GI ? GI->GetSubsystem<UDLEOSSubsystem>() : nullptr;
				if (!EOS) return FText::GetEmpty();
				switch (EOS->GetOnlineState())
				{
				case EDLOnlineState::LoggingIn: return LOCTEXT("OnlineLoggingIn", "Signing in to Epic...");
				case EDLOnlineState::Searching: return LOCTEXT("OnlineSearching", "Looking for the server...");
				case EDLOnlineState::Joining: return LOCTEXT("OnlineJoining", "Joining the server...");
				default: break;
				}
				return DLLoc::T(EOS->GetLastJoinMessage());   // localization_sk
			})
		];
	}
	return Column;
}

TSharedRef<SWidget> SDLMenu::BuildJoinPage()
{
	TWeakObjectPtr<ADLPlayerController> WeakOwner = Owner;

	TSharedRef<SWidget> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("AddressLabel", "Server address (the host's IP, for example 192.168.1.20). Port 7777 is used unless you add :port."))
			.Font(DLMenuStyle::Font(11, false))
			.ColorAndOpacity(DLMenuStyle::Parchment)
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 12.f, 0.f, 16.f)
		[
			SAssignNew(AddressBox, SEditableTextBox)
			.Style(&DLMenuStyle::TextBox())
			.Font(DLMenuStyle::Font(14))
			.Text(FText::FromString(DLUserSettings::GetLastAddress()))
			.OnTextCommitted_Lambda([this, WeakOwner](const FText& Text, ETextCommit::Type CommitType)
			{
				if (CommitType == ETextCommit::OnEnter && WeakOwner.IsValid() && !Text.IsEmptyOrWhitespace())
				{
					DLUserSettings::SetLastAddress(Text.ToString().TrimStartAndEnd());
					WeakOwner->JoinServer(Text.ToString().TrimStartAndEnd());
				}
			})
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f)
			[
				MenuButton(LOCTEXT("Back", "BACK"), FOnClicked::CreateLambda([this]() { ShowPage(EDLMenuPage::Main); return FReply::Handled(); }), 200.f)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f)
			[
				MenuButton(LOCTEXT("ConnectBtn", "CONNECT"), FOnClicked::CreateLambda([this, WeakOwner]()
				{
					if (WeakOwner.IsValid() && AddressBox.IsValid())
					{
						const FString Address = AddressBox->GetText().ToString().TrimStartAndEnd();
						if (!Address.IsEmpty())
						{
							DLUserSettings::SetLastAddress(Address);
							WeakOwner->JoinServer(Address);
						}
					}
					return FReply::Handled();
				}), 200.f)
			]
		];

	return PageFrame(LOCTEXT("JoinTitle", "CONNECT"), Content, 620.f);
}

TSharedRef<SWidget> SDLMenu::BuildCharacterCreatorPage()
{
	TSharedRef<SWidget> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(STextBlock)
			.Text(LOCTEXT("CreatorBody",
				"The character creator is the next milestone.\n\n"
				"Planned: female or male body, skin in any colour, muscle and body sliders, "
				"hair pieces you can lengthen, turn and colour one by one, an archetype with its starting spell "
				"(or Random), and presets you can save for your next hero.\n\n"
				"For now every new hero is rolled at random."))
			.Font(DLMenuStyle::Font(12, false))
			.ColorAndOpacity(DLMenuStyle::Parchment)
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 18.f, 0.f, 0.f)
		[
			MenuButton(LOCTEXT("Back", "BACK"), FOnClicked::CreateLambda([this]() { ShowPage(EDLMenuPage::Main); return FReply::Handled(); }), 220.f)
		];

	return PageFrame(LOCTEXT("CreatorTitle", "CHARACTER CREATOR"), Content, 640.f);
}

TSharedRef<SWidget> SDLMenu::BuildSettingsPage()
{
	TSharedRef<SVerticalBox> Rows = SNew(SVerticalBox);

	Rows->AddSlot().AutoHeight()[ SectionHeader(LOCTEXT("Display", "DISPLAY")) ];
	for (const TSharedPtr<FDLMenuOption>& Option : DisplayOptions)
	{
		Rows->AddSlot().AutoHeight()[ OptionRow(Option) ];
	}
	Rows->AddSlot().AutoHeight()[ SectionHeader(LOCTEXT("Quality", "GRAPHICS QUALITY")) ];
	if (OverallOption.IsValid())
	{
		Rows->AddSlot().AutoHeight()[ OptionRow(OverallOption) ];
	}
	for (const TSharedPtr<FDLMenuOption>& Option : QualityOptions)
	{
		Rows->AddSlot().AutoHeight()[ OptionRow(Option) ];
	}
	Rows->AddSlot().AutoHeight()[ SectionHeader(LOCTEXT("Camera", "CAMERA AND IMAGE")) ];
	for (const TSharedPtr<FDLMenuOption>& Option : GameOptions)
	{
		Rows->AddSlot().AutoHeight()[ OptionRow(Option) ];
	}
	// g3: anti-aliasing method, sharpening, frame generation, low latency, HDR and calibration.
	Rows->AddSlot().AutoHeight()[ BuildVideoExtraRows() ];

	TSharedRef<SWidget> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			BuildSettingsTabs(Rows) // g3: Video / Audio / Social / Keyboard / Controller tabs
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 10.f, 0.f, 0.f)
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { return SettingsStatus; })
			.Font(DLMenuStyle::Font(11, false))
			.ColorAndOpacity(FLinearColor(0.5f, 0.9f, 0.55f))
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f)
			[
				MenuButton(LOCTEXT("Back", "BACK"), FOnClicked::CreateLambda([this]() { ShowPage(EDLMenuPage::Main); return FReply::Handled(); }), 220.f)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f)
			[
				MenuButton(LOCTEXT("Apply", "APPLY"), FOnClicked::CreateSP(this, &SDLMenu::OnApplySettings), 220.f)
			]
		];

	return PageFrame(LOCTEXT("SettingsTitle", "SETTINGS"), Content, 760.f);
}

TSharedRef<SWidget> SDLMenu::BuildIntro()
{
	TSharedRef<SOverlay> Intro = SNew(SOverlay)
		.Visibility(this, &SDLMenu::GetIntroVisibility)
		+ SOverlay::Slot()
		[
			SNew(SImage)
			.Image(DLMenuStyle::White())
			.ColorAndOpacity_Lambda([this]()
			{
				const float T = IntroTime;
				const float Alpha = T < 2.6f ? 1.f : FMath::Clamp(1.f - (T - 2.6f) / 0.9f, 0.f, 1.f);
				return FSlateColor(FLinearColor(0.f, 0.f, 0.f, Alpha));
			})
		];

	if (LogoBrush.IsValid())
	{
		Intro->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(840.f).HeightOverride(448.f)
			[
				SNew(SImage)
				.Image(LogoBrush.Get())
				.ColorAndOpacity_Lambda([this]() { return FSlateColor(FLinearColor(1.f, 1.f, 1.f, GetIntroAlpha())); })
			]
		];
	}
	return Intro;
}

float SDLMenu::GetIntroAlpha() const
{
	const float T = IntroTime;
	if (T < 0.8f)  { return T / 0.8f; }
	if (T < 2.4f)  { return 1.f; }
	return FMath::Clamp(1.f - (T - 2.4f) / 0.6f, 0.f, 1.f);
}

EVisibility SDLMenu::GetIntroVisibility() const
{
	return IntroTime < 3.5f ? EVisibility::Visible : EVisibility::Collapsed;
}

// ---------- settings ----------

TSharedPtr<FDLMenuOption> SDLMenu::AddOption(const FString& Label, const TArray<FString>& Choices, int32 Index, TFunction<void(int32)> Apply)
{
	TSharedPtr<FDLMenuOption> Option = MakeShared<FDLMenuOption>();
	Option->Label = DLLoc::T(Label);   // localization_sk
	Option->Choices = Choices;
	Option->Index = Choices.Num() > 0 ? FMath::Clamp(Index, 0, Choices.Num() - 1) : 0;
	Option->Apply = MoveTemp(Apply);
	return Option;
}

void SDLMenu::StepOption(const TSharedPtr<FDLMenuOption>& Option, int32 Direction)
{
	if (!Option.IsValid() || Option->Choices.Num() == 0)
	{
		return;
	}
	const int32 Num = Option->Choices.Num();
	Option->Index = ((FMath::Clamp(Option->Index, 0, Num - 1) + Direction) % Num + Num) % Num;
	PlayMenuSound(TEXT("UI.Tick")); // g3
	if (Option->OnChanged)
	{
		Option->OnChanged(Option->Index);
	}
	SettingsStatus = FText::GetEmpty();
}

void SDLMenu::BuildOptions()
{
	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Settings)
	{
		return;
	}

	// ----- Display -----
	DisplayOptions.Add(AddOption(TEXT("Window mode"), { TEXT("Fullscreen"), TEXT("Borderless window"), TEXT("Windowed") },
		(int32)Settings->GetFullscreenMode(),
		[](int32 Index) { GEngine->GetGameUserSettings()->SetFullscreenMode(EWindowMode::ConvertIntToWindowMode(Index)); }));

	Resolutions.Reset();
	UKismetSystemLibrary::GetSupportedFullscreenResolutions(Resolutions);
	const FIntPoint Current = Settings->GetScreenResolution();
	if (!Resolutions.Contains(Current))
	{
		Resolutions.Add(Current);
	}
	TArray<FString> ResolutionNames;
	for (const FIntPoint& R : Resolutions)
	{
		ResolutionNames.Add(FString::Printf(TEXT("%d x %d"), R.X, R.Y));
	}
	DisplayOptions.Add(AddOption(TEXT("Resolution"), ResolutionNames, Resolutions.IndexOfByKey(Current),
		[this](int32 Index) { if (Resolutions.IsValidIndex(Index)) { GEngine->GetGameUserSettings()->SetScreenResolution(Resolutions[Index]); } }));

	DisplayOptions.Add(AddOption(TEXT("Vertical sync"), { TEXT("Off"), TEXT("On") }, Settings->IsVSyncEnabled() ? 1 : 0,
		[](int32 Index) { GEngine->GetGameUserSettings()->SetVSyncEnabled(Index == 1); }));

	static const int32 FrameLimits[] = { 30, 60, 90, 120, 144, 165, 240, 0 };
	TArray<FString> FrameNames;
	int32 FrameIndex = UE_ARRAY_COUNT(FrameLimits) - 1;
	const int32 CurrentLimit = FMath::RoundToInt(Settings->GetFrameRateLimit());
	for (int32 i = 0; i < UE_ARRAY_COUNT(FrameLimits); ++i)
	{
		FrameNames.Add(FrameLimits[i] > 0 ? FString::Printf(TEXT("%d FPS"), FrameLimits[i]) : FString(TEXT("Unlimited")));
		if (CurrentLimit > 0 && FrameLimits[i] == CurrentLimit)
		{
			FrameIndex = i;
		}
	}
	DisplayOptions.Add(AddOption(TEXT("Frame rate limit"), FrameNames, FrameIndex,
		[](int32 Index) { GEngine->GetGameUserSettings()->SetFrameRateLimit((float)FrameLimits[FMath::Clamp(Index, 0, (int32)UE_ARRAY_COUNT(FrameLimits) - 1)]); }));

	float ScaleNormalized = 1.f, ScaleValue = 100.f, ScaleMin = 0.f, ScaleMax = 100.f;
	Settings->GetResolutionScaleInformationEx(ScaleNormalized, ScaleValue, ScaleMin, ScaleMax);
	if (ScaleValue < 1.f)
	{
		ScaleValue = 100.f;
	}
	TArray<FString> ScaleNames;
	for (int32 Percent = 50; Percent <= 100; Percent += 10)
	{
		ScaleNames.Add(FString::Printf(TEXT("%d%%"), Percent));
	}
	DisplayOptions.Add(AddOption(TEXT("3D resolution scale"), ScaleNames, FMath::Clamp(FMath::RoundToInt((ScaleValue - 50.f) / 10.f), 0, 5),
		[](int32 Index) { GEngine->GetGameUserSettings()->SetResolutionScaleValueEx(50.f + 10.f * Index); }));
	// Upscaler step (TSR / DLSS / FSR). "Native" leaves the percentage to the 3D resolution scale above; the other steps
	// set their own percentage (first-launch auto-detect picks Performance on Low PCs).
	if (UDLGameUserSettings* DLSettings = UDLGameUserSettings::GetDLGameUserSettings())
	{
		DisplayOptions.Add(AddOption(TEXT("Upscaling"), { TEXT("Native"), TEXT("Quality"), TEXT("Balanced"), TEXT("Performance"), TEXT("Ultra performance") },
			FMath::Clamp((int32)DLSettings->GetUpscaleQuality(), 0, 4),
			[](int32 Index) { if (UDLGameUserSettings* S = UDLGameUserSettings::GetDLGameUserSettings()) { S->SetUpscaleQuality((EDLUpscaleQuality)FMath::Clamp(Index, 0, 4)); } }));
	}

	// ----- Quality -----
	const TArray<FString> Levels = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic"), TEXT("Cinematic") };

	TArray<FString> OverallLevels = Levels;
	OverallLevels.Add(TEXT("Custom"));
	const int32 Overall = Settings->GetOverallScalabilityLevel();
	OverallOption = AddOption(TEXT("Overall quality"), OverallLevels, Overall < 0 ? 5 : Overall, [](int32) {});
	OverallOption->OnChanged = [this](int32 Index)
	{
		if (Index < 5)
		{
			for (const TSharedPtr<FDLMenuOption>& Option : QualityOptions)
			{
				Option->Index = Index;
			}
		}
	};

	auto AddQuality = [this, &Levels](const TCHAR* Label, int32 CurrentLevel, TFunction<void(UGameUserSettings*, int32)> Setter)
	{
		TSharedPtr<FDLMenuOption> Option = AddOption(Label, Levels, CurrentLevel,
			[Setter](int32 Index) { Setter(GEngine->GetGameUserSettings(), Index); });
		Option->OnChanged = [this](int32)
		{
			// Mixed levels show as "Custom"; matching levels show the preset name.
			int32 Common = QualityOptions.Num() > 0 ? QualityOptions[0]->Index : 5;
			for (const TSharedPtr<FDLMenuOption>& Other : QualityOptions)
			{
				if (Other->Index != Common)
				{
					Common = 5;
					break;
				}
			}
			if (OverallOption.IsValid())
			{
				OverallOption->Index = Common;
			}
		};
		QualityOptions.Add(Option);
	};

	AddQuality(TEXT("View distance"),       Settings->GetViewDistanceQuality(),       [](UGameUserSettings* S, int32 V) { S->SetViewDistanceQuality(V); });
	AddQuality(TEXT("Anti-aliasing"),       Settings->GetAntiAliasingQuality(),       [](UGameUserSettings* S, int32 V) { S->SetAntiAliasingQuality(V); });
	AddQuality(TEXT("Shadows"),             Settings->GetShadowQuality(),             [](UGameUserSettings* S, int32 V) { S->SetShadowQuality(V); });
	AddQuality(TEXT("Global illumination"), Settings->GetGlobalIlluminationQuality(), [](UGameUserSettings* S, int32 V) { S->SetGlobalIlluminationQuality(V); });
	AddQuality(TEXT("Reflections"),         Settings->GetReflectionQuality(),         [](UGameUserSettings* S, int32 V) { S->SetReflectionQuality(V); });
	AddQuality(TEXT("Post processing"),     Settings->GetPostProcessingQuality(),     [](UGameUserSettings* S, int32 V) { S->SetPostProcessingQuality(V); });
	AddQuality(TEXT("Textures"),            Settings->GetTextureQuality(),            [](UGameUserSettings* S, int32 V) { S->SetTextureQuality(V); });
	AddQuality(TEXT("Effects"),             Settings->GetVisualEffectQuality(),       [](UGameUserSettings* S, int32 V) { S->SetVisualEffectQuality(V); });
	AddQuality(TEXT("Foliage"),             Settings->GetFoliageQuality(),            [](UGameUserSettings* S, int32 V) { S->SetFoliageQuality(V); });
	AddQuality(TEXT("Shading"),             Settings->GetShadingQuality(),            [](UGameUserSettings* S, int32 V) { S->SetShadingQuality(V); });

	if (QualityOptions.Num() > 0 && QualityOptions[0]->OnChanged)
	{
		QualityOptions[0]->OnChanged(QualityOptions[0]->Index);
	}

	// ----- Camera and image -----
	TArray<FString> FovNames;
	for (int32 Fov = 70; Fov <= 110; Fov += 5)
	{
		FovNames.Add(FString::Printf(TEXT("%d"), Fov));
	}
	GameOptions.Add(AddOption(TEXT("Field of view"), FovNames, FMath::RoundToInt((DLUserSettings::GetFieldOfView() - 70.f) / 5.f),
		[](int32 Index) { DLUserSettings::SetFieldOfView(70.f + 5.f * Index); }));

	GameOptions.Add(AddOption(TEXT("Motion blur"), { TEXT("Off"), TEXT("On") }, DLUserSettings::GetMotionBlur() ? 1 : 0,
		[](int32 Index) { DLUserSettings::SetMotionBlur(Index == 1); }));

	GameOptions.Add(AddOption(TEXT("Brightness"), { TEXT("Darkest"), TEXT("Dark"), TEXT("Normal"), TEXT("Bright"), TEXT("Brightest") },
		FMath::RoundToInt((DLUserSettings::GetGamma() - 1.8f) / 0.2f),
		[](int32 Index) { DLUserSettings::SetGamma(1.8f + 0.2f * Index); }));

	// localization_sk: Language (saved to GameUserSettings.ini [Internationalization], applied right away).
	{
		const TArray<TPair<FString, FString>>& Langs = DLLoc::AvailableLanguages();
		TArray<FString> LangNames;
		int32 LangIndex = 0;
		const FString Cur = DLLoc::CurrentLanguage();
		for (int32 i = 0; i < Langs.Num(); ++i)
		{
			LangNames.Add(Langs[i].Value);
			if (Langs[i].Key == Cur) { LangIndex = i; }
		}
		GameOptions.Add(AddOption(TEXT("Language"), LangNames, LangIndex, [](int32 Index)
		{
			const TArray<TPair<FString, FString>>& L = DLLoc::AvailableLanguages();
			if (L.IsValidIndex(Index) && L[Index].Key != DLLoc::CurrentLanguage())
			{
				DLLoc::SetLanguage(L[Index].Key);
				SDLMenuLocLocal::bLanguageChanged = true;
			}
		}));
	}

	BuildExtraOptions(); // g3
	// g7 R5: gear-visuals "Show helmet" (saved with the hero; only in game, the main menu has no hero yet).
	if (bPauseMenu)
	{
		TWeakObjectPtr<ADLPlayerController> HelmetOwner = Owner;
		GameOptions.Add(AddOption(TEXT("Show helmet"), { TEXT("Off"), TEXT("On") }, DLGearOptions::IsHelmetShown(Owner.Get()) ? 1 : 0,
			[HelmetOwner](int32 Index) { if (HelmetOwner.IsValid()) { DLGearOptions::SetHelmetShown(HelmetOwner.Get(), Index == 1); } }));
	}
}

FReply SDLMenu::OnApplySettings()
{
	UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr;
	if (!Settings)
	{
		return FReply::Handled();
	}

	for (const TSharedPtr<FDLMenuOption>& Option : DisplayOptions) { Option->Apply(Option->Index); }
	for (const TSharedPtr<FDLMenuOption>& Option : QualityOptions) { Option->Apply(Option->Index); }
	for (const TSharedPtr<FDLMenuOption>& Option : GameOptions)    { Option->Apply(Option->Index); }
	ApplyExtraGraphicsOptions(); // g3: AA method, frame gen, low latency, HDR (read by ApplySettings below)

	Settings->ApplySettings(false); // applies resolution and quality, and saves them
	DLUserSettings::ApplyGlobal();
	ApplyExtraOtherOptions(); // g3: audio, social, controller (may set SettingsStatus)
	if (Owner.IsValid())
	{
		Owner->OnUserSettingsApplied();
	}
	if (SDLMenuLocLocal::bLanguageChanged)   // localization_sk
	{
		SDLMenuLocLocal::bLanguageChanged = false;
		SettingsStatus = LOCTEXT("LanguageChanged", "Language changed. Menus update when you open them again; restart the game to switch all text.");
	}
	if (SettingsStatus.IsEmpty())
	{
		SettingsStatus = LOCTEXT("Applied", "Settings applied and saved.");
	}
	PlayMenuSound(TEXT("UI.Settings.Apply")); // g3
	return FReply::Handled();
}


// ===================== Help page (hud_menus_help) =====================
// Replaces the F1 canvas panel: the pause menu HELP button (and F1) opens it. The key list is read from the keybind
// subsystem each time, so it always shows the player's own bindings and the device they used last.

namespace SDLMenuHelpLocal
{
	static TSharedRef<SWidget> HelpLine(const FText& Left, const FText& Right, bool bKeyColumn)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Top).Padding(0.f, 2.f, 12.f, 2.f)
			[
				SNew(STextBlock).Text(Left).AutoWrapText(true)
				.Font(DLMenuStyle::Font(12, false))
				.ColorAndOpacity(DLMenuStyle::Parchment)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(0.f, 2.f)
			[
				SNew(SBox).MinDesiredWidth(bKeyColumn ? 190.f : 0.f)
				[
					SNew(STextBlock).Text(Right)
					.Font(DLMenuStyle::Font(12, true, 40))
					.ColorAndOpacity(DLMenuStyle::Gold)
				]
			];
	}
}

TSharedRef<SWidget> SDLMenu::BuildHelpPage()
{
	TSharedRef<SWidget> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox)
			.MaxDesiredHeight(560.f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SAssignNew(HelpRows, SVerticalBox)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 16.f, 0.f, 0.f)
		[
			MenuButton(LOCTEXT("HelpBack", "BACK"), FOnClicked::CreateLambda([this]() { ShowPage(EDLMenuPage::Main); return FReply::Handled(); }), 200.f)
		];
	return PageFrame(LOCTEXT("HelpTitle", "HELP"), Content, 820.f);
}

void SDLMenu::FillHelpRows()
{
	using namespace SDLMenuHelpLocal;
	if (!HelpRows.IsValid())
	{
		return;
	}
	HelpRows->ClearChildren();
	auto Section = [this](const FText& T) { HelpRows->AddSlot().AutoHeight()[ SectionHeader(T) ]; };
	auto Tip = [this](const FText& What, const FText& How) { HelpRows->AddSlot().AutoHeight()[ HelpLine(What, How, false) ]; };

	Section(LOCTEXT("HelpHUD", "YOUR SCREEN"));
	Tip(LOCTEXT("HelpHUD1", "Move, resize, hide or lock any HUD part: Esc, then EDIT HUD. Drag a part, drag its corner gem or use the mouse wheel to resize, then SAVE."), FText::GetEmpty());
	Tip(LOCTEXT("HelpHUD2", "Your layout is saved in DeathlessHUD.ini in the game settings folder and is the same for every hero on this PC."), FText::GetEmpty());

	Section(LOCTEXT("HelpMove", "MOVING AROUND"));
	Tip(LOCTEXT("HelpClimb", "Climb: hold Jump into a wall. Hold Jump at a ledge to pull up. Sprint + Jump vaults low walls."), FText::GetEmpty());
	Tip(LOCTEXT("HelpSlide", "Crouch while sprinting to slide. Dodge gives a short moment of invulnerability and uses a charge."), FText::GetEmpty());
	Tip(LOCTEXT("HelpSwim", "In water you swim: look down or hold Crouch to dive, look up or Jump to rise."), FText::GetEmpty());
	Tip(LOCTEXT("HelpGlide", "Glider (once owned): Jump in the air at least 6 m up. Crouch dives, a click while gliding is a Dive Strike. Falls from high up hurt a lot."), FText::GetEmpty());

	Section(LOCTEXT("HelpLife", "ONE LIFE"));
	Tip(LOCTEXT("HelpDeath1", "When you go down you get one free revive per hero (press Interact). After that only an ally's Revive can save you before the timer runs out."), FText::GetEmpty());
	Tip(LOCTEXT("HelpDeath2", "Death is permanent: your gear drops in your grave, and the first player there can loot it."), FText::GetEmpty());
	Tip(LOCTEXT("HelpCards", "Level ups give a card draft: pick one upgrade card. You can keep fighting and pick later."), FText::GetEmpty());

	// The player's own keys, grouped like the Settings > Keyboard / Controller page.
	const ADLPlayerController* PC = Owner.Get();
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
	const bool bPad = Keys && Keys->IsUsingGamepad();
	const TArray<FDLKeybindRowView> Rows = Keys ? Keys->GetRows(bPad) : TArray<FDLKeybindRowView>();
	if (Rows.Num() > 0)
	{
		FString LastCategory;
		for (const FDLKeybindRowView& Row : Rows)
		{
			if (!Row.PrimaryKey.IsValid() && !Row.SecondaryKey.IsValid())
			{
				continue;   // unbound: nothing to press
			}
			const FString Category = Row.Category.ToString();
			if (Category != LastCategory)
			{
				LastCategory = Category;
				Section(FText::FromString(Category.ToUpper()));
			}
			FString KeyText;
			const FString Prefix = Row.LayerPrefix.ToString();
			for (const FKey& K : { Row.PrimaryKey, Row.SecondaryKey })
			{
				if (!K.IsValid()) continue;
				if (!KeyText.IsEmpty()) KeyText += TEXT("  /  ");
				KeyText += Prefix.IsEmpty() ? K.GetDisplayName().ToString() : FString::Printf(TEXT("%s %s"), *Prefix, *K.GetDisplayName().ToString());
			}
			HelpRows->AddSlot().AutoHeight()[ HelpLine(Row.DisplayName, FText::FromString(KeyText), true) ];
		}
		HelpRows->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
		[
			SNew(STextBlock).AutoWrapText(true)
			.Text(LOCTEXT("HelpRebind", "Change any key in SETTINGS > Keyboard or Controller."))
			.Font(DLMenuStyle::Font(11, false))
			.ColorAndOpacity(DLMenuStyle::Dim)
		];
	}
	else
	{
		// No keybind table loaded: the default keys.
		Section(LOCTEXT("HelpKeys", "KEYS"));
		const TPair<FText, const TCHAR*> Defaults[] =
		{
			{ LOCTEXT("KMove", "Move / look / zoom"), TEXT("W A S D  /  Mouse  /  Wheel") },
			{ LOCTEXT("KAttack", "Light / heavy attack"), TEXT("Left / Right click") },
			{ LOCTEXT("KTarget", "Target next enemy"), TEXT("Tab") },
			{ LOCTEXT("KSkills", "Skills 1-8, weapon spells, ultimate"), TEXT("1-8,  Q  E,  R") },
			{ LOCTEXT("KRelics", "Relic bar"), TEXT("Shift + 1-8") },
			{ LOCTEXT("KDodge", "Dodge / sprint / jump / crouch"), TEXT("Ctrl / Caps Lock / Space / C") },
			{ LOCTEXT("KInteract", "Pick up / interact"), TEXT("F  /  G") },
			{ LOCTEXT("KWindows", "Inventory / quests / map / profile"), TEXT("I  /  J  /  M  /  P") },
			{ LOCTEXT("KCards", "Card draft"), TEXT("K") },
			{ LOCTEXT("KMount", "Mount / Return Spell"), TEXT("H  /  B") },
			{ LOCTEXT("KMenu", "Menu, close window"), TEXT("Esc") },
		};
		for (const TPair<FText, const TCHAR*>& D : Defaults)
		{
			HelpRows->AddSlot().AutoHeight()[ HelpLine(D.Key, FText::FromString(D.Value), true) ];
		}
	}
}

#undef LOCTEXT_NAMESPACE
