// The character creator screen: tabs on the left (body, face, hair, skin and eyes, weapon, presets, makeup), the hero
// in the middle (drag to turn, wheel to zoom), view buttons on the right, name, UNDO / REDO and CREATE at the bottom.
// Keys: Ctrl+Z undo, Ctrl+Y / Ctrl+Shift+Z redo, H hides the panels (any key shows them again), Esc leaves.
#pragma once
#include "Containers/Ticker.h"   // creator_mesh_hair v7: hair shots

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Input/Reply.h"
#include "UObject/StrongObjectPtr.h"   // creator_mesh_hair
#include "CharacterCreator/DLAppearanceTypes.h"
#include "CharacterCreator/DLCreatorStage.h"

class UTexture2D;
struct FSlateBrush;

class ADLPlayerController;
class SEditableTextBox;
class SScrollBox;
class SVerticalBox;
class SWidgetSwitcher;

// What the creator screen is opened for.
enum class EDLCreatorMode : uint8
{
	// Main menu: the whole hero. CREATE HERO continues Play / Host / Connect.
	Menu,
	// In game after a permanent death: the whole hero. CREATE HERO sends it for the respawn, RANDOM HERO lets the
	// server roll one. A random hero also rises when the server stops waiting (StartWaitSeconds).
	NewHero,
	// In game at a town mirror: only hair, beard, brows, accessories and eyes of the living hero. DONE sends it.
	Mirror,
};

class SDLCreator : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDLCreator) : _Mode(EDLCreatorMode::Menu), _WaitSeconds(0.f) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ADLPlayerController>, Owner)
		SLATE_ARGUMENT(TWeakObjectPtr<ADLCreatorStage>, Stage)
		SLATE_ARGUMENT(EDLCreatorMode, Mode)
		// Mirror: the living hero's look (what the screen opens with, and what UNDO goes back to).
		SLATE_ARGUMENT(TOptional<FDLAppearance>, StartLook)
		// NewHero: seconds until the server gives up waiting and a random hero rises (0 = no countdown shown).
		SLATE_ARGUMENT(float, WaitSeconds)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;

	// Test hooks (-DLCreatorShots).
	void ShowTab(int32 Index);
	void RandomizeAll();
	FDLAppearance& GetWorking() { return Working; }
	void Refresh(EDLCreatorChange Change);
	void ScrollHairTab(float Offset);
	// -1 the whole hair, 0..7 a part of the style, 8 the eyebrows, 9 the beard.
	void PickHairColorTarget(int32 Target) { HairColorTarget = Target; }
	EDLCreatorMode GetMode() const { return Mode; }
	// Test hook: the CREATE HERO / DONE button.
	void Finish() { CreateHero(); }
	// Undo / redo of the look (snapshots of Working, the name aside). False when there is nothing to go back or forward to.
	bool Undo();
	bool Redo();
	// HIDE UI / SHOW UI: the panels go away so the hero can be seen whole.
	void SetUIHidden(bool bHidden) { bUIHidden = bHidden; }
	bool IsUIHidden() const { return bUIHidden; }

	// Tab indices (the switcher's order; MAKEUP was added last so the older indices stay).
	static constexpr int32 TabBody = 0;
	static constexpr int32 TabFace = 1;
	static constexpr int32 TabHair = 2;
	static constexpr int32 TabSkin = 3;
	static constexpr int32 TabWeapon = 4;
	static constexpr int32 TabPresets = 5;
	static constexpr int32 TabMakeup = 6;

private:
	TSharedRef<SWidget> BuildLeftPanel();
	TSharedRef<SWidget> BuildRightPanel();
	// creator_mesh_hair: the hair tab's style pictures on the right side (and the picture of a style, null = none yet).
	TSharedRef<SWidget> BuildHairPreviewPane();
	const FSlateBrush* GetHairThumb(int32 StyleIndex);
	TSharedRef<SWidget> BuildBottomBar();
	TSharedRef<SWidget> BuildBodyTab();
	TSharedRef<SWidget> BuildFaceTab();
	TSharedRef<SWidget> BuildHairTab();
	TSharedRef<SWidget> BuildSkinTab();
	TSharedRef<SWidget> BuildArchetypeTab();
	TSharedRef<SWidget> BuildPresetsTab();
	TSharedRef<SWidget> BuildMakeupTab();
	// The eye controls of the skin tab (iris, pupil, sclera, glow, the other eye).
	TSharedRef<SWidget> BuildEyeSection();
	// Top of the left panel: the sex buttons (not at the mirror), the LIGHT presets and the LIGHT pad.
	TSharedRef<SWidget> BuildTopControls();

	TSharedRef<SWidget> Button(const FText& Label, TFunction<void()> OnClick, TFunction<bool()> IsActive = nullptr, int32 FontSize = 11, FMargin Padding = FMargin(12.f, 7.f));
	TSharedRef<SWidget> Header(const FString& Label);
	TSharedRef<SWidget> SliderRow(const FString& Label, TFunction<float()> Get, TFunction<void(float)> Set, float Min = -1.f, float Max = 1.f);
	TSharedRef<SWidget> ColorEditor(TFunction<FColor()> Get, TFunction<void(FColor)> Set, const TArray<FColor>& Swatches);
	// A 0..255 byte as a slider (shown 0..100).
	TSharedRef<SWidget> ByteSliderRow(const FString& Label, TFunction<uint8()> Get, TFunction<void(uint8)> Set);
	// Two face sliders on one XY pad (dot right/up = slider value up), with both names, values and what each axis does
	// (XCaption / YCaption, e.g. "NARROWER - WIDER": low end first) beside it.
	TSharedRef<SWidget> FacePad(EDLFaceSlider X, EDLFaceSlider Y, const FText& XCaption, const FText& YCaption);
	// After any eye change: refresh the colours and look at the face (eyes are too small to judge from the body view).
	void OnEyesChanged();
	// One part of the hairstyle: a button that takes it off or puts it back, its own length, and its colour chip
	// (click it to colour that part).
	TSharedRef<SWidget> HairPartRow(int32 Part);

	// What the colour editor on the hair tab colours: the whole hair, one part of the style, the eyebrows or the beard.
	static constexpr int32 ColorTargetAll = -1;
	static constexpr int32 ColorTargetBrows = FDLAppearance::MaxHairParts;
	static constexpr int32 ColorTargetBeard = FDLAppearance::MaxHairParts + 1;
	TSharedRef<SWidget> ColorTargetButton(int32 Target);
	// False when the look has no such thing to colour (the style has fewer parts, no brows, no beard).
	bool HasColorTarget(int32 Target) const;
	// The picked target, or the whole hair when the look no longer has it.
	int32 GetColorTarget() const { return HasColorTarget(HairColorTarget) ? HairColorTarget : ColorTargetAll; }
	FColor GetTargetColor(int32 Target) const;
	bool TargetHasOwnColor(int32 Target) const;
	void SetTargetColor(int32 Target, FColor Color);
	void ClearTargetColor(int32 Target);

	void RebuildPresetList();

	// Undo history: Working.Encode() with the name left out, oldest first; HistoryIndex is the entry Working matches.
	FString MakeSnapshot() const;
	void ResetHistory();
	void CommitHistory(const FString& Snapshot);
	void RestoreHistory();
	// Every 0.1 s: a change that has settled (0.35 s without a new one, no mouse button held) becomes an undo step.
	EActiveTimerReturnType TickHistory(double InCurrentTime, float InDeltaTime);
	bool CanUndo() const { return HistoryIndex > 0 || bHistoryPending; }
	bool CanRedo() const { return !bHistoryPending && HistoryIndex < History.Num() - 1; }
	void ApplyHairStyle(int32 StyleIndex);
	void CreateHero();
	void Close(bool bCreated);
	// NewHero: MAIN MENU.
	void LeaveToMainMenu();

	bool IsMirror() const { return Mode == EDLCreatorMode::Mirror; }
	FText GetSubtitle() const;

	FDLAppearance Working;
	// Mirror: the look the hero walked up with (UNDO CHANGES).
	FDLAppearance Original;
	EDLCreatorMode Mode = EDLCreatorMode::Menu;
	float WaitSeconds = 0.f;
	double OpenedAt = 0.0;
	TWeakObjectPtr<ADLPlayerController> Owner;
	TWeakObjectPtr<ADLCreatorStage> Stage;

	TSharedPtr<SWidgetSwitcher> Tabs;
	TSharedPtr<SEditableTextBox> NameBox;
	TSharedPtr<SVerticalBox> PresetList;
	TSharedPtr<SScrollBox> HairScroll;

	int32 ActiveTab = 0;
	int32 HairStyleIndex = -1;
	int32 FaceRegion = 0;
	int32 HairColorTarget = ColorTargetAll;
	EDLHairPart SelectedHair = EDLHairPart::Top;
	bool bDragging = false;
	bool bHumanBodies = false;
	FText Status;

	static constexpr int32 MaxHistory = 60;
	TArray<FString> History;
	int32 HistoryIndex = 0;
	// The last snapshot seen by TickHistory and when it changed.
	FString LastSeenSnapshot;
	double LastChangeTime = 0.0;
	// Working differs from History[HistoryIndex] (a change not yet made an undo step).
	bool bHistoryPending = false;

	bool bUIHidden = false;
	// creator_mesh_hair: hair preview pictures, loaded once (kept alive while the creator is open).
	TMap<int32, TSharedPtr<FSlateBrush>> HairThumbBrushes;
	TArray<TStrongObjectPtr<UTexture2D>> HairThumbTextures;
	// PRESETS tab: what SAVE keeps (FDLCreatorPreset::Kind: 0 full, 1 face, 2 eyes, 3 makeup).
	uint8 PresetSaveKind = 0;

public:
	// creator_mesh_hair v7: console dl.Creator.HairShots [F|M|FM] - screenshot every offered mesh hair in the open
	// creator (face view), once as made and once with the options set (lengths 40%, thickness max, first part hidden,
	// second part red), to Saved/HairShots/<Name>_<F|M>[_opt].png; logs "MeshHairShot" lines (morphs, slots).
	void StartHairShots(const FString& Sexes);
private:
	bool TickHairShots(float DeltaTime);
	struct FHairShot { int32 Style = 0; bool bFemale = true; bool bOptions = false; };
	TArray<FHairShot> HairShotQueue;
	int32 HairShotIndex = 0;
	bool bHairShotArmed = false;
	float HairShotWait = 0.f;
	FDLAppearance HairShotSaved;
	FTSTicker::FDelegateHandle HairShotTicker;
};
