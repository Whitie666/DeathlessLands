// DeathlessLands - ui_panels pack (7 Dec 2026): shared pieces of the Royal panel windows that the Interface keybind rows open
// (Character C, Party and alliance O, Titles Y, Leaderboards L) and of the chat box (Enter, /).
// No WBP needed: every window builds its own Royal frame (rounded plum panel, purple ring, gold title) in C++, like the
// world map. Windows open on the Royal window stack, so Escape closes them and the cursor shows while one is open.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Widget.h"
#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "Types/SlateEnums.h"
#include "DLPanelBase.generated.h"

class UButton;
class UHorizontalBox;
class UScrollBox;
class UTextBlock;
class UVerticalBox;
class SEditableTextBox;

/** Which window / key action. Order = DLPanels::Bindings. */
UENUM()
enum class EDLPanel : uint8
{
	Character,
	Party,
	Titles,
	Leaderboards,
	Skills,        // skills_ui (8 Dec): K "Skills and cards" when no card draft waits
	MAX UMETA(Hidden)
};

/** [/Script/DeathlessLands.DLPanelSettings] in DefaultGame.ini. The keys themselves come from Settings > Keybinds. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Deathless Panels"))
class DEATHLESSLANDS_API UDLPanelSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	static const UDLPanelSettings* Get() { return GetDefault<UDLPanelSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	UPROPERTY(Config, EditAnywhere, Category = "Panels") int32 ZOrder = 38;
	/** Seconds between data checks while a window is open (it only rebuilds when something changed). */
	UPROPERTY(Config, EditAnywhere, Category = "Panels") float RefreshSeconds = 0.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Chat") int32 ChatHistory = 120;
	UPROPERTY(Config, EditAnywhere, Category = "Chat") int32 ChatMaxLength = 240;
	/** Server: at most this many lines per player in ChatRateWindow seconds. */
	UPROPERTY(Config, EditAnywhere, Category = "Chat") int32 ChatRateLines = 5;
	UPROPERTY(Config, EditAnywhere, Category = "Chat") float ChatRateWindow = 5.f;
	UPROPERTY(Config, EditAnywhere, Category = "Chat") FVector2D ChatSize = FVector2D(440.f, 210.f);
};

/** One clickable thing in a panel: a UObject so UButton::OnClicked (dynamic) can call a lambda. */
UCLASS()
class DEATHLESSLANDS_API UDLPanelAction : public UObject
{
	GENERATED_BODY()
public:
	TFunction<void()> Fn;
	UFUNCTION() void Fire();
};

/** Rounded Royal text box (Slate SEditableTextBox with DLRoyalSlate::TextBox), used by chat and party invite. */
UCLASS()
class DEATHLESSLANDS_API UDLRoyalTextInput : public UWidget
{
	GENERATED_BODY()
public:
	FText Hint;
	int32 FontSize = 13;
	/** bEnter false = Escape / focus lost. */
	TFunction<void(const FString& Text, bool bEnter)> OnCommit;

	void SetText(const FString& InText);
	FString GetText() const;
	TSharedPtr<SEditableTextBox> GetBox() const { return Box; }
	/** Keyboard focus into the box (UI-only input while typing); caret at the end. */
	void BeginTyping(APlayerController* PC);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	void HandleCommitted(const FText& Text, ETextCommit::Type Type);

	TSharedPtr<SEditableTextBox> Box;
	FString Pending;
};

/** Base window: frame, tabs, scrolling list, footer, deferred rebuild when the data signature changes. */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLPanelWindow : public UUserWidget
{
	GENERATED_BODY()
public:
	EDLPanel Kind = EDLPanel::MAX;
	/** Called by UDLPanelsSubsystem when the window opens or closes (also after Escape). */
	virtual void OnShown(bool bShown);
	/** Rebuild on the next tick (never inside a click handler: the clicked button would be destroyed). */
	void MarkDirty();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;

	virtual FText GetWindowTitle() const { return FText::GetEmpty(); }
	virtual FVector2D GetPanelSize() const { return FVector2D(940.f, 660.f); }
	/** AddTab(...) calls; once. */
	virtual void BuildTabs() {}
	/** Fill List and Footer (both are empty when this runs). */
	virtual void Rebuild() {}
	/** Cheap text that changes whenever Rebuild would show something different. */
	virtual FString GetSignature() const { return FString(); }

	void Tick();
	void DoRebuild();

	// ---- helpers for subclasses
	UTextBlock* Text(const FText& T, int32 Size, const FLinearColor& Color, bool bBold = false, bool bWrap = false);
	UTextBlock* Heading(const FText& T);
	UButton* Button(const FText& Label, TFunction<void()> OnClick, int32 Size = 12, bool bEnabled = true);
	UHorizontalBox* AddRow(float PadBottom = 4.f);
	void AddToRow(UHorizontalBox* Row, UWidget* W, bool bFill = false, float PadRight = 12.f);
	void AddLine(UWidget* W, float PadBottom = 4.f);
	void AddLabelValue(const FText& Label, const FText& Value, const FLinearColor& ValueColor);
	void AddGap(float Height = 10.f);
	void AddFooter(UWidget* W);
	void AddTab(const FText& Label, int32 Index);
	void SetTab(int32 Index);
	APlayerController* GetPC() const { return GetOwningPlayer(); }

	int32 ActiveTab = 0;

	UPROPERTY(Transient) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(Transient) TObjectPtr<UButton> CloseButton;
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> Tabs;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> Scroll;
	UPROPERTY(Transient) TObjectPtr<UVerticalBox> List;
	UPROPERTY(Transient) TObjectPtr<UHorizontalBox> Footer;
	UPROPERTY(Transient) TArray<TObjectPtr<UDLPanelAction>> Actions;
	UPROPERTY(Transient) TArray<TObjectPtr<UDLPanelAction>> TabActions;
	UPROPERTY(Transient) TArray<TObjectPtr<UTextBlock>> TabLabels;

	UFUNCTION() void OnCloseClicked();

private:
	void BuildFrame();
	FString LastSignature;
	bool bShown = false;
	bool bForce = true;
	FTimerHandle TickTimer;
};
