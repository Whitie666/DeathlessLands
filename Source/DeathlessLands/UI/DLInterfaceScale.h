// DeathlessLands - hud_round2 (8 Dec 2026): one "Interface size" for the whole game UI (HUD, windows, menus, creator).
// Whitie 8 Dec: "in general make the UI smaller by 30%, keep minimap size default as is right now".
//   - Default 70 %. Saved per PC in GameUserSettings.ini ([/Script/DeathlessLands.DLInterfaceScale] InterfaceScale=0.7).
//   - Applied as UUserInterfaceSettings::ApplicationScale (multiplies the project DPI curve), so every UMG and Slate
//     widget in the game viewport shrinks together and mouse / drag maths stay right (GetViewportScale includes it).
//   - The minimap cancels it (UDLHUDElementWidget::ApplyLayout multiplies its render scale by 1 / GetApplied()),
//     so it keeps today's size whatever the interface size is.
//   - Not applied inside the editor (PIE keeps 100 %, the editor's own UI is not touched). -DLUIScale=0.8 on the
//     command line overrides the saved value for that run; console: DL.UIScale 0.8.
// Settings: Video page, "Interface size" (50 % .. 130 %), applied with APPLY.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "DLInterfaceScale.generated.h"

UCLASS(Config = GameUserSettings, ConfigDoNotCheckDefaults)
class DEATHLESSLANDS_API UDLInterfaceScale : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** Saved interface size (0.5 .. 1.3, default 0.7). */
	static float GetSaved();
	/** Store, save to GameUserSettings.ini and apply now. */
	static void SetAndSave(float Scale);
	/** The scale in effect right now (1 in the editor / before the game instance started). */
	static float GetApplied();
	/** Apply a scale without saving (menu preview, console). */
	static void Apply(float Scale);

	static constexpr float MinScale = 0.5f;
	static constexpr float MaxScale = 1.3f;
	static constexpr float DefaultScale = 0.7f;

	UPROPERTY(Config) float InterfaceScale = DefaultScale;
};
