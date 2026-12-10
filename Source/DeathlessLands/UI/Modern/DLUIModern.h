// DeathlessLands - fix pack ui_modern (8 Dec 2026): modern "Royal glass" look for the whole in-game UI.
// Whitie 8 Dec: "the ingame ui could look better, doesnt have to be round but could match the nice smooth look with
// modern feel"; he picked the mock-up ui_modern/preview/inventory_before_after.jpg ("Yes, build this look").
//
// Runtime only, no WBP rebuild and no new assets. UDLUIModernSubsystem finds every Royal kit widget (class WBP_*,
// the windows, HUD parts, slots, tooltips) a few times a second and restyles it once:
//   - panel fill 9-slices -> frosted glass: rounded plum fill (see-through) + background blur + top sheen
//   - ring 9-slices       -> thin gold hairline + faint inner purple line; big windows get 4 small gold corner accents
//   - side gems / braces hidden, top crest made smaller, gold dividers -> soft fading lines
//   - buttons -> modern pills (tabs: underline tabs with the active one in gold; filters: chips with the active one
//     purple; close: round; others: gold ghost buttons), hover = soft scale + brighter label + UI.Hover sound
//   - text boxes -> dark glass with a gold hairline (the grey engine box is gone), search boxes get a hint text
//   - item / action / relic slots -> rounded glass cells, rarity shown as a rounded rim in the rarity colour,
//     hover = 6 % bigger + purple glow + gold light sweep
//   - bars (trough / fill) and scroll bars -> rounded, thin
//   - the inventory "HERO" placeholder -> live 3D hero preview (UDLHeroPreviewWidget, drag to turn)
// Widgets keep their names, sizes and slots, so HUD layout editing (DeathlessHUD.ini) and all window logic stay as
// they are. All colours are linear and <= 1 (same look in SDR and HDR); the blur follows post process quality
// (off on Low, where the fill gets denser instead), so lowest-settings test runs pay nothing for it.
//
// CVars (read when a widget is styled; dl.UI.Modern 0 needs the window to be reopened, the HUD a map change):
//   dl.UI.Modern 1            0 = old Royal look everywhere (also the Slate menus and the canvas nameplates)
//   dl.UI.ModernOpacity 0.78  window glass fill opacity (HUD panels use 85 % of it)
//   dl.UI.ModernBlur 6        background blur strength behind windows (HUD panels never blur); Medium = half, Low = 0
//   dl.UI.ModernHoverSound 1  UI.Hover when a button lights up (never for slots)
//   dl.UI.ModernScanHz 30     how often new widgets are looked for (a new window shows the old look for at most one scan)
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "UObject/ObjectKey.h"
#include "DLUIModern.generated.h"

class UUserWidget;
class UWidget;
class UImage;
class UButton;
class UTextBlock;
class SWidget;

namespace DLUIModern
{
	/** dl.UI.Modern != 0. */
	DEATHLESSLANDS_API bool IsEnabled();

	/** Window glass fill opacity after the scalability rule (denser when there is no blur). */
	DEATHLESSLANDS_API float WindowOpacity();
	/** Blur strength behind windows after the scalability rule (0 = none). */
	DEATHLESSLANDS_API float WindowBlur();

	// Palette (linear, <= 1). sRGB hex in the comments.
	inline FLinearColor GlassTop()   { return FLinearColor(0.019f, 0.008f, 0.047f, 1.f); }  // #26163E
	inline FLinearColor GlassBase()  { return FLinearColor(0.008f, 0.003f, 0.017f, 1.f); }  // #10091C
	inline FLinearColor Hairline()   { return FLinearColor(0.807f, 0.571f, 0.195f, 0.45f); } // gold #E8C579, 45 %
	inline FLinearColor InnerLine()  { return FLinearColor(0.402f, 0.195f, 1.000f, 0.16f); } // #AA78FF, 16 %
	inline FLinearColor Mute()       { return FLinearColor(0.397f, 0.352f, 0.509f, 1.f); }  // #A99FBD
	inline FLinearColor Violet()     { return FLinearColor(0.332f, 0.153f, 1.000f, 1.f); }  // #9B6CFF
	inline FLinearColor Lavender()   { return FLinearColor(0.578f, 0.352f, 1.000f, 1.f); }  // #C8A0FF

	/** Rarity colour by name suffix of the rarity art (Common, Magic, Rare, Epic, Heroic, Legendary). */
	DEATHLESSLANDS_API FLinearColor RarityColorByName(const FString& Name, bool* bFound = nullptr);

	// Brushes / styles shared with the Slate menus (DLRoyalSlateStyle uses these when dl.UI.Modern is on).
	DEATHLESSLANDS_API const FButtonStyle& PillButton();       // gold ghost pill
	DEATHLESSLANDS_API const FButtonStyle& SmallButton();      // radius 8 ghost button
	DEATHLESSLANDS_API const FEditableTextBoxStyle& TextBox(); // dark glass, gold hairline
	DEATHLESSLANDS_API const FSlateBrush* GlassPanel();        // rounded 14 plum glass with gold hairline
	DEATHLESSLANDS_API const FSlateBrush* SoftHalo();          // very faint purple glow just outside a panel

	/** Slate window frame in the modern look: soft halo, blur, glass, sheen, hairline, corner accents. */
	DEATHLESSLANDS_API TSharedRef<SWidget> Frame(const TSharedRef<SWidget>& Content, const FMargin& Padding);

	/** Restyles one widget tree now (idempotent). Normally the subsystem does this by itself. */
	DEATHLESSLANDS_API void ApplyToWidget(UUserWidget* Widget);

	// Canvas HUD helpers (nameplates, log, old canvas parts): rounded rectangles drawn from a small AA disc texture.
	DEATHLESSLANDS_API class UTexture2D* DiscTexture();
}

/** Finds new Royal widgets and restyles them; runs the hover effects. Client only; nothing on a dedicated server. */
UCLASS()
class DEATHLESSLANDS_API UDLUIModernSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override;
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual bool IsTickableInEditor() const override { return false; }
	virtual TStatId GetStatId() const override;

	/** Restyle every live widget again (after a CVar change). Console: DL.UI.ModernRefresh */
	void ForceRescan();

	// --- registration from DLUIModern::ApplyToWidget (hover/state effects that need a tick) ---
	/** Tabs or filter chips of one row: exactly one is "active" (the last one pressed, the first at start). */
	struct FGroup
	{
		TArray<TWeakObjectPtr<UButton>> Members;
		TWeakObjectPtr<UButton> Active;
		int32 Kind = 1;      // 1 tabs, 2 chips
	};
	struct FButtonFx
	{
		TWeakObjectPtr<UButton> Button;
		TWeakObjectPtr<UTextBlock> Label;
		TWeakObjectPtr<UImage> Underline;  // tabs
		TSharedPtr<FGroup> Group;          // tabs / chips
		FLinearColor IdleColor = FLinearColor::White;
		FLinearColor HotColor = FLinearColor::White;
		int32 Kind = 0;      // 0 ghost, 1 tab, 2 chip, 3 close
		float Hot = 0.f;
		float LastScale = -1.f;
		bool bWasHot = false;
		bool bWasPressed = false;
		bool bActiveShown = false;
		bool bFirstState = true;
	};
	struct FSlotFx
	{
		TWeakObjectPtr<UUserWidget> Cell;
		TWeakObjectPtr<UImage> Rim;        // rarity rim (re-styled whenever the slot code swaps its brush)
		TWeakObjectPtr<UImage> RarityBG;   // painted rarity background (made rounded + softer)
		TWeakObjectPtr<UImage> Icon;       // icon (rounded corners)
		TWeakObjectPtr<UImage> Glow;       // purple hover glow (added)
		TWeakObjectPtr<UImage> Shine;      // gold sweep (added)
		const UObject* LastRimResource = nullptr;
		const UObject* LastBGResource = nullptr;
		const UObject* LastIconResource = nullptr;
		FLinearColor LastRimTint = FLinearColor::Transparent;
		float Hot = 0.f;
		float ShineT = -1.f;
		bool bWasHot = false;
		bool bHover = true;   // HUD action/relic slots: hover glow only, no scale
	};

	void AddButtonFx(const FButtonFx& Fx);
	void AddSlotFx(const FSlotFx& Fx);
	float GetAge() const { return Age; }

private:
	void Scan();
	void TickButtons(float Dt);
	void TickSlots(float Dt);
	void RefreshSlotArt(FSlotFx& F);

	TSet<FObjectKey> Styled;
	TArray<FButtonFx> ButtonFx;
	TArray<FSlotFx> SlotFx;
	float ScanLeft = 0.f;
	float PruneLeft = 5.f;
	float Age = 0.f;
	bool bLastEnabled = true;
};
