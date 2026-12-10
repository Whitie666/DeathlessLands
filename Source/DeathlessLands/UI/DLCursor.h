// DeathlessLands - site_cursor pack (8 Dec 2026). Whitie: "add website mouse cursor to the game forced too".
// The website's gold arrow with the amethyst inlay (deathlesslands.eu, site.css) is the only mouse cursor in the game:
// main menu, creator, HUD edit, inventory and every window, and during play whenever the cursor is shown. Over buttons
// (Hand cursor) the inlay turns rose, like on the site. A light purple / gold spark trail follows the mouse (max 120
// sparks, drawn only while the cursor is visible and moving), the same rule as the site's canvas trail.
//   - Software cursor widgets of the game viewport for every EMouseCursor type (forced: no option for the OS cursor).
//   - Size = 32 units x the game's UI DPI scale (so it follows Settings > Interface size) x dl.UI.CursorScale (1.15).
//   - Textures /Game/UI/Cursor/T_DL_Cursor, T_DL_CursorHover, T_DL_CursorSpark (Tools/cursor/import_cursor.py), cooked
//     with /Game/UI. If they are missing the OS cursor stays (log line [DLCursor] textures missing).
//   - Not in the editor / PIE, nothing on a dedicated server.
// CVars: dl.UI.SiteCursor (1), dl.UI.CursorScale (1.15), dl.UI.CursorTrail (1), dl.UI.CursorHotspotCentered (1 = the engine
// centres software cursors on the mouse, so the arrow tip is put at the widget centre; 0 = top-left).
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "DLCursor.generated.h"

class UTexture2D;
class UImage;
class USizeBox;
class SDLCursorTrail;

/** The cursor picture (native widget, no WBP). */
UCLASS()
class DEATHLESSLANDS_API UDLCursorWidget : public UUserWidget
{
	GENERATED_BODY()
public:
	void Setup(UTexture2D* Texture, float SizeUnits);
	void SetSize(float SizeUnits);
protected:
	virtual void NativeOnInitialized() override;
private:
	UPROPERTY(Transient) TObjectPtr<USizeBox> Box;
	UPROPERTY(Transient) TObjectPtr<UImage> Image;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> Tex;
	float Size = 32.f;
};

UCLASS()
class DEATHLESSLANDS_API UDLCursorSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

private:
	bool TickInstall(float DeltaTime);
	bool Install();
	void AddTrail();
	void HandlePostLoadMap(UWorld* World);
	float CurrentSize() const;

	UPROPERTY(Transient) TObjectPtr<UTexture2D> CursorTex;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> HoverTex;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> SparkTex;
	UPROPERTY(Transient) TObjectPtr<UDLCursorWidget> CursorWidget;
	UPROPERTY(Transient) TObjectPtr<UDLCursorWidget> HoverWidget;

	TSharedPtr<SDLCursorTrail> Trail;
	FTSTicker::FDelegateHandle TickerHandle;
	FDelegateHandle PostLoadMapHandle;
	bool bInstalled = false;
	float LastSize = 0.f;
};
