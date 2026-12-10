// Main menu and pause menu, written in Slate so they need no editor assets.
// Royal look (royal_ui_wire): plum rounded panels, purple ring, gold braces and text (UI/DLRoyalSlateStyle.h).
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Framework/SlateDelegates.h"
#include "InputCoreTypes.h"

class ADLPlayerController;
class SWidgetSwitcher;
class SEditableTextBox;
class SVerticalBox;
struct FSlateDynamicImageBrush;
class UDLKeybindSubsystem;
class UDLMenuAudioDeviceQuery;

// One row of the settings page: a label and a list of choices to cycle through.
struct FDLMenuOption
{
	FText Label;
	TArray<FString> Choices;
	int32 Index = 0;
	TFunction<void(int32)> Apply;        // called when the player presses Apply
	TFunction<void(int32)> OnChanged;    // called right away when the choice changes (optional)
};

enum class EDLMenuPage : int32
{
	Main = 0,
	Join = 1,
	Settings = 2,
	CharacterCreator = 3,
	Credits = 4,  // g7 R5 (CC-BY weapon model credits, UI/DLCredits.cpp)
	Help = 5      // hud_menus_help: controls + HUD help (pause menu HELP button, F1)
};

// g3: tabs inside the Settings page (UI/SDLMenuSettingsTabs.cpp).
enum class EDLSettingsTab : int32
{
	Video = 0,
	Audio = 1,
	Social = 2,
	Keyboard = 3,
	Controller = 4
};

class SDLMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDLMenu) : _bPauseMenu(false), _bShowIntro(false), _StartPage(EDLMenuPage::Main), _bReturnToRoyal(false) {}
		SLATE_ARGUMENT(bool, bPauseMenu)
		SLATE_ARGUMENT(bool, bShowIntro)
		// royal_ui_wire: page shown first, and whether BACK returns to the Royal WBP_MainMenu (ADLPlayerController::OpenMenuPage).
		SLATE_ARGUMENT(EDLMenuPage, StartPage)
		SLATE_ARGUMENT(bool, bReturnToRoyal)
		SLATE_ARGUMENT(TWeakObjectPtr<ADLPlayerController>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SDLMenu(); // g3: hands the shader warm-up back to Fast mode if the precompile screen was up

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	// g3: key capture for the Keyboard / Controller tabs (tunnels before the focused button sees the key).
	virtual FReply OnPreviewKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	void ShowPage(EDLMenuPage Page);

private:
	TSharedRef<SWidget> BuildMainPage();
	TSharedRef<SWidget> BuildJoinPage();
	TSharedRef<SWidget> BuildSettingsPage();
	TSharedRef<SWidget> BuildCharacterCreatorPage();
	TSharedRef<SWidget> BuildCreditsPage();   // g7 R5: defined in UI/DLCredits.cpp
	TSharedRef<SWidget> BuildHelpPage();      // hud_menus_help
	void FillHelpRows();                      // hud_menus_help: rebuilt each time the page opens (keys can change)
	TSharedPtr<SVerticalBox> HelpRows;        // hud_menus_help
	TSharedRef<SWidget> BuildIntro();

	TSharedRef<SWidget> MenuButton(const FText& Label, FOnClicked OnClicked, float Width = 360.f);
	TSharedRef<SWidget> PageFrame(const FText& Title, const TSharedRef<SWidget>& Content, float Width);
	TSharedRef<SWidget> OptionRow(const TSharedPtr<FDLMenuOption>& Option);
	TSharedRef<SWidget> SectionHeader(const FText& Label);

	void BuildOptions();
	TSharedPtr<FDLMenuOption> AddOption(const FString& Label, const TArray<FString>& Choices, int32 Index, TFunction<void(int32)> Apply);
	void StepOption(const TSharedPtr<FDLMenuOption>& Option, int32 Direction);
	FReply OnApplySettings();

	float GetIntroAlpha() const;
	EVisibility GetIntroVisibility() const;

	bool bPauseMenu = false;
	bool bShowIntro = false;
	bool bReturnToRoyal = false;   // royal_ui_wire
	bool bReturnQueued = false;    // royal_ui_wire
	float IntroTime = 0.f;
	TWeakObjectPtr<ADLPlayerController> Owner;

	TSharedPtr<SWidgetSwitcher> Switcher;
	TSharedPtr<SEditableTextBox> AddressBox;
	TSharedPtr<FSlateDynamicImageBrush> LogoBrush;

	TArray<TSharedPtr<FDLMenuOption>> DisplayOptions;
	TArray<TSharedPtr<FDLMenuOption>> QualityOptions;   // the individual quality groups
	TArray<TSharedPtr<FDLMenuOption>> GameOptions;
	TSharedPtr<FDLMenuOption> OverallOption;
	TArray<FIntPoint> Resolutions;
	FText SettingsStatus;

	// ---------------- g3: settings tabs, keybinds, audio, social, HDR, shader warm-up (UI/SDLMenuSettingsTabs.cpp) ----------------
	void BuildExtraOptions();					// end of BuildOptions
	void ApplyExtraGraphicsOptions();			// OnApplySettings, before UGameUserSettings::ApplySettings
	void ApplyExtraOtherOptions();				// OnApplySettings, after it (audio, social, controller, keybinds)
	TSharedRef<SWidget> BuildSettingsTabs(const TSharedRef<SWidget>& VideoRows);
	TSharedRef<SWidget> BuildVideoExtraRows();
	TSharedRef<SWidget> BuildOptionList(const TArray<TSharedPtr<FDLMenuOption>>& Options);
	TSharedRef<SWidget> BuildAudioTab();
	TSharedRef<SWidget> BuildSocialTab();
	TSharedRef<SWidget> BuildKeybindTab(bool bGamepad);
	TSharedRef<SWidget> BuildKeyCaptureOverlay();
	TSharedRef<SWidget> BuildShaderWarmupOverlay();
	TSharedRef<SWidget> SmallButton(const FText& Label, FOnClicked OnClicked, float MinWidth = 0.f);
	void ShowSettingsTab(EDLSettingsTab Tab);
	void RefreshKeybindRows(bool bGamepad);
	void BeginKeyCapture(FName MappingName, int32 Slot, const FText& DisplayName, bool bGamepad);
	void HandleCapturedKey(const FKey& Key);
	void ResolveConflict(int32 Choice);			// 0 swap, 1 replace, 2 cancel
	void EndKeyCapture();
	void TickShaderWarmup();
	void PlayMenuSound(FName Slot) const;
	UDLKeybindSubsystem* GetKeybinds() const;
	EVisibility GetCaptureVisibility() const;
	EVisibility GetWarmupVisibility() const;

	TSharedPtr<SWidgetSwitcher> SettingsTabSwitcher;
	TArray<TSharedPtr<FDLMenuOption>> AdvancedGraphicsOptions;
	TArray<TSharedPtr<FDLMenuOption>> HDROptions;
	TArray<TSharedPtr<FDLMenuOption>> AudioOptions;
	TArray<TSharedPtr<FDLMenuOption>> SocialOptions;
	TArray<TSharedPtr<FDLMenuOption>> KeyboardOptions;
	TArray<TSharedPtr<FDLMenuOption>> ControllerOptions;
	TSharedPtr<FDLMenuOption> AudioDeviceOption;
	TArray<FString> AudioDeviceIds;
	UDLMenuAudioDeviceQuery* AudioDeviceQuery = nullptr;	// rooted while the menu lives (released in ~SDLMenu)
	TSharedPtr<SVerticalBox> KeyboardRowsBox;
	TSharedPtr<SVerticalBox> GamepadRowsBox;
	bool bCapturingKey = false;
	bool bCaptureGamepad = false;
	bool bConflictPending = false;
	FName CaptureMapping;
	int32 CaptureSlot = 0;
	FText CaptureLabel;
	FKey PendingKey;
	FText PendingConflictName;
	double CaptureStartTime = 0.0;
	FText KeybindStatus;
	bool bWarmupScreenUp = false;
	bool bWarmupDismissed = false;
	TWeakObjectPtr<class UDLShaderWarmupSubsystem> WarmupSubsystem;
	TSharedPtr<FDLMenuOption> HDRPeakOption;
	TSharedPtr<FDLMenuOption> HDRPaperWhiteOption;
	TSharedPtr<FDLMenuOption> HDRBlackOption;
	TSharedPtr<FDLMenuOption> HDRUIOption;
};

// User settings for the prototype menu. FOV, motion blur and gamma forward to UDLGameUserSettings; the rest is saved in
// GameUserSettings.ini [DeathlessLands].
namespace DLUserSettings
{
	float GetFieldOfView();
	void SetFieldOfView(float FOV);
	bool GetMotionBlur();
	void SetMotionBlur(bool bEnabled);
	float GetGamma();
	void SetGamma(float Gamma);
	FString GetLastAddress();
	void SetLastAddress(const FString& Address);
	// Applies the engine-wide ones (motion blur, gamma). Call once at start-up and after changes.
	void ApplyGlobal();
}
