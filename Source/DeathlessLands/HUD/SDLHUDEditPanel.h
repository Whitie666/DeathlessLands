// DeathlessLands - native HUD edit panel (fix pack hud_menus_help, 8 Dec 2026).
// Royal Slate panel shown while HUD edit mode is on. It replaces WBP_HUDEditPanel, whose buttons were never wired
// (the WBP builder cannot add Blueprint graphs) and which had no scale control. Every value is read live from
// UDLHUDSubsystem, so nothing needs refreshing: select a part (click it, Tab, or the arrows here) and change it.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "HUD/DLHUDTypes.h"

class UDLHUDSubsystem;

class DEATHLESSLANDS_API SDLHUDEditPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDLHUDEditPanel) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UDLHUDSubsystem>, HUD)
		/** Select the next (+1) or previous (-1) HUD part. */
		SLATE_ARGUMENT(TFunction<void(int32)>, OnCycle)
		/** Display name of a part ("Skill bar"). */
		SLATE_ARGUMENT(TFunction<FText(EDLHUDElement)>, NameOf)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FDLHUDElementLayout Current() const;
	void Modify(TFunctionRef<void(FDLHUDElementLayout&)> Fn) const;
	TSharedRef<SWidget> Toggle(const FText& Label, const FText& Tip, bool FDLHUDElementLayout::* Member);
	TSharedRef<SWidget> SmallButton(const FText& Label, TFunction<void()> Action, const FText& Tip = FText::GetEmpty());

	TWeakObjectPtr<UDLHUDSubsystem> HUD;
	TFunction<void(int32)> OnCycle;
	TFunction<FText(EDLHUDElement)> NameOf;
	bool bOnRight = false;   // panel side (button "Move panel")
};
