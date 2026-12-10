// DeathlessLands - the loading screen as a plain Slate widget (no WBP needed). Works on the MoviePlayer thread while the
// game thread is blocked by a map load: everything it needs is copied in at construction, it never touches UObjects
// except through brushes (the subsystem keeps those textures alive), and everything that moves is driven by its own Tick.
//
// loading_screens pack (8 Dec 2026): Royal restyle per ui/loading/LOADING_UMG_SPEC.md §5 (scrim ramp, Cinzel header,
// gem rule, chips, Royal framed tip panel, purple bar with a gold gem head + scroll caps, slow art push-in), a staged
// progress bar that never goes backwards (FDLLoadingProgress, shared between the map-load widget and the hold overlay so
// the bar carries on where it was), fades in and out (never pops), and a 1080p layout scaled to any resolution.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Styling/SlateBrush.h"
#include <atomic>

class UTexture2D;
class SImage;
class SDPIScaler;

/** Bar state shared by every loading widget of one loading flow. Written on the game thread, read on the Slate loading
 *  thread: plain atomics only. Target is where the bar wants to be; Shown never goes backwards. */
struct FDLLoadingProgress
{
	std::atomic<float> Shown{0.f};
	std::atomic<float> Target{0.f};
	// Time-eased mode (map load while the game thread is blocked): Target = From + (To - From) * (1 - e^(-3 t / Expected)).
	std::atomic<bool> bEase{false};
	std::atomic<float> EaseFrom{0.f};
	std::atomic<float> EaseTo{0.f};
	std::atomic<double> EaseStart{0.0};
	std::atomic<float> EaseSeconds{10.f};

	void SetTarget(float T) { bEase = false; Target = FMath::Clamp(T, 0.f, 1.f); }
	void Ease(float From, float To, float ExpectedSeconds);
	float ComputeTarget(double Now) const;
	/** Moves Shown toward the target (never back). Called by whichever widget is on screen. */
	float Advance(double Now, float DeltaSeconds);
	void Reset() { Shown = 0.f; Target = 0.f; bEase = false; }
};

struct FDLLoadingScreenView
{
	FText Entering;              // "ENTERING", "CROSSING INTO"; empty hides the header block
	FText Region;
	FText Epigraph;
	TArray<FText> Chips;         // town, "Levels a-b", tags
	int32 LevelChipIndex = -1;   // the gold chip
	FLinearColor Accent = FLinearColor(0.91f, 0.78f, 0.48f);
	TArray<FText> TipKinds;      // same length as Tips
	TArray<FText> Tips;          // pre-picked (and translated) on the game thread; the widget rotates through them
	float TipSeconds = 8.f;
	FText Status;
	FText NextTipHint;           // "SPACE  next tip" (map load only: the overlay never takes keyboard focus)
	FText Footer;
	FString PercentSuffix = TEXT("%");   // "%" (English) or " %" (Slovak spacing), decided on the game thread
	float StartLife = 0.f;       // carry on from an earlier widget of the same flow (no second intro, same tip, same push-in)
	float StartOpacity = 1.f;    // 0 = fade in (teleport, connecting), 1 = appear at once (map load / carry on after it)
};

/** Purple bar: rounded violet-rimmed track, purple -> lilac fill, a gold gem at the head and a travelling glint. */
class DEATHLESSLANDS_API SDLLoadingBar : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SDLLoadingBar) : _Accent(FLinearColor::White) {}
		SLATE_ARGUMENT(FLinearColor, Accent)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetFraction(float InFraction) { Fraction = FMath::Clamp(InFraction, 0.f, 1.f); }
	void SetTime(double InSeconds) { Seconds = InSeconds; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(800.f, 16.f); }

private:
	FSlateBrush TrackBrush;
	FSlateBrush GemBrush;
	FSlateBrush GemCoreBrush;
	FSlateBrush WhiteBrush;
	FLinearColor Accent = FLinearColor::White;
	float Fraction = 0.f;
	double Seconds = 0.0;
};

class DEATHLESSLANDS_API SDLLoadingScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDLLoadingScreen) : _Art(nullptr), _BarCap(nullptr) {}
		SLATE_ARGUMENT(UTexture2D*, Art)
		SLATE_ARGUMENT(UTexture2D*, BarCap)
		SLATE_ARGUMENT(FDLLoadingScreenView, View)
		SLATE_ARGUMENT(TSharedPtr<FDLLoadingProgress>, Progress)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	/** Space / Enter / gamepad face-bottom: next tip. */
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }

	// Game thread only (the overlay path). The map-load widget is never changed after construction.
	void SetStatus(const FText& InStatus) { View.Status = InStatus; }
	/** Art that finished an async load after the overlay went up (teleport). */
	void SetArt(UTexture2D* InArt);
	/** 1 = fade in, 0 = fade out (spec: out over 0.5 s, never pop). */
	void SetFadeTarget(float InTarget, float InSeconds = 0.5f) { FadeTarget = InTarget; FadeSeconds = FMath::Max(0.05f, InSeconds); }
	bool IsFadedOut() const { return FadeTarget <= 0.f && Opacity <= 0.001f; }
	float GetOpacity() const { return Opacity; }

private:
	FText GetTipText() const;
	FText GetTipKind() const;
	FText GetStatusText() const { return View.Status; }
	FText GetPercentText() const;
	void NextTip();

	FSlateBrush ArtBrush;
	FSlateBrush BlackBrush;
	FSlateBrush ChipBrush;
	FSlateBrush LevelChipBrush;
	FSlateBrush GemBrush;
	FSlateBrush CapBrush;
	FSlateBrush KeyBrush;
	TArray<FSlateBrush> ScrimBands;

	TSharedPtr<SImage> ArtImage;
	TSharedPtr<SDLLoadingBar> Bar;
	TSharedPtr<SWidget> HeaderBox;
	TSharedPtr<SWidget> TipBody;
	TSharedPtr<SWidget> Spinner;
	TSharedPtr<SDPIScaler> Scaler;

	TSharedPtr<FDLLoadingProgress> Progress;
	FDLLoadingScreenView View;
	int32 TipIndex = 0;
	float TipClock = 0.f;
	float TipAlpha = 1.f;         // tip text alpha (0.25 s cross-fade)
	bool bTipSwitching = false;
	float Life = 0.f;             // seconds since construction (header slide-in, art push-in)
	float Opacity = 1.f;
	float FadeTarget = 1.f;
	float FadeSeconds = 0.35f;
	float LayoutScale = 1.f;
};
