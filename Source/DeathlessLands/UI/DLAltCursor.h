// DeathlessLands - fix pack playtest_8dec_b (8 Dec 2026): hold Left Alt for a free mouse cursor.
//
// Whitie 8 Dec: "left alt hold doesnt active mouse move". While Left Alt is held (game window focused, no menu or
// window already showing the cursor) the cursor shows, the camera stops following the mouse and UI can be clicked
// (HUD, skill tooltips, map pins). Releasing Alt gives the mouse back to the camera. Anything that opened a window in
// the meantime keeps its cursor: the subsystem only undoes what it changed itself.
// Console: dl.UI.AltCursor 0 = off; dl.UI.AltCursorToggle 1 = Alt tap toggles instead of hold.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Tickable.h"
#include "DLAltCursor.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLAltCursorSubsystem : public ULocalPlayerSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLAltCursorSubsystem, STATGROUP_Tickables); }
	virtual ETickableTickType GetTickableTickType() const override { return IsTemplate() ? ETickableTickType::Never : ETickableTickType::Always; }
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	/** True while the Alt cursor is showing. */
	UFUNCTION(BlueprintPure, Category = "UI") bool IsAltCursorActive() const { return bActive; }

private:
	void Begin(class APlayerController* PC);
	void End(class APlayerController* PC);

	bool bActive = false;
	bool bWasDown = false;
	bool bTookLook = false;
};
