// DeathlessLands - map_journal pack (7 Dec 2026): the world map window (key M, keybind row "UI.Map" = the existing "World map" row).
//
//   UDLMapSettings        DefaultGame.ini [/Script/DeathlessLands.DLMapSettings]: window class, fallback key, CVar dl.Map.
//   UDLMapViewWidget      UMG wrapper around SDLMapView (zoom/pan map surface).
//   UDLWorldMapWindow     WBP_WorldMap's C++ parent. Fills the Royal shell's Body (TitleText, CloseButton, Body) with the map
//                         and a side panel (explored %, Waystones with Return buttons, zoom buttons, help line). Works
//                         without the WBP too: then it builds its own plum frame.
//   UDLWorldMapSubsystem  Polls the key, opens / closes the window on the Royal window stack (Escape, cursor, sounds).
// Console: dl.Map 0 turns the key off, DL.Map.Open toggles the window.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/Widget.h"
#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Tickable.h"
#include "Map/SDLMapView.h"
#include "DLWorldMap.generated.h"

class UVerticalBox;
class UScrollBox;
class UTextBlock;
class UButton;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Map"))
class DEATHLESSLANDS_API UDLMapSettings : public UDeveloperSettings
{
	GENERATED_BODY()
public:
	static const UDLMapSettings* Get() { return GetDefault<UDLMapSettings>(); }

	/** WBP_WorldMap. Used only when its parent is UDLWorldMapWindow; else the bare C++ window (own frame) opens. */
	UPROPERTY(Config, EditAnywhere, Category = "Map") TSoftClassPtr<UUserWidget> WorldMapClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(TEXT("/Game/UI/Windows/WBP_WorldMap.WBP_WorldMap_C")));
	/** Keybind row (Settings > Keybinds > Interface > "World map", DT_InputActions UI.Map + its controller row UI.Map.Pad).
	 *  Its current keys win over WorldMapKey / WorldMapGamepadKey. */
	UPROPERTY(Config, EditAnywhere, Category = "Map") FName WorldMapMappingName = TEXT("UI.Map");
	UPROPERTY(Config, EditAnywhere, Category = "Map") FKey WorldMapKey = EKeys::M;
	/** Gamepad fallback when UI.Map.Pad has no key (View / Touchpad button). */
	UPROPERTY(Config, EditAnywhere, Category = "Map") FKey WorldMapGamepadKey = EKeys::Gamepad_Special_Left;
	/** Metres across the view when the map opens (centred on the hero). */
	UPROPERTY(Config, EditAnywhere, Category = "Map") float OpenViewMeters = 1200.f;
	UPROPERTY(Config, EditAnywhere, Category = "Map") int32 ZOrder = 40;
};

/** UMG wrapper so the map surface can sit in a WBP / native widget tree. */
UCLASS()
class DEATHLESSLANDS_API UDLMapViewWidget : public UWidget
{
	GENERATED_BODY()
public:
	TSharedPtr<SDLMapView> GetView() const { return View; }
	FDLOnMapWaystone OnWaystone;

	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	TSharedPtr<SDLMapView> View;
};

UCLASS()
class DEATHLESSLANDS_API UDLWorldMapWindow : public UUserWidget
{
	GENERATED_BODY()
public:
	/** Called by the subsystem each time the window is shown / hidden. */
	void OnShown(bool bShown);
	void RequestReturn(FName WaystoneId);

	// Royal shell parts (optional)
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UVerticalBox> Body;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> CloseButton;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;

private:
	void BuildOwnFrame();
	void BuildContent();
	void RefreshSide();
	void HandleWaystone(FName Id, bool bDoubleClick);
	UButton* MakeButton(const FText& Label, int32 FontSize);

	UFUNCTION() void OnCloseClicked();
	UFUNCTION() void OnZoomIn();
	UFUNCTION() void OnZoomOut();
	UFUNCTION() void OnCentre();
	UFUNCTION() void OnWorld();
	UFUNCTION() void OnReturnClicked();
	UFUNCTION() void OnWaystoneRowClicked();

	UPROPERTY(Transient) TObjectPtr<UDLMapViewWidget> MapView;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ExploredText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ZoneText;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> WaystoneList;
	UPROPERTY(Transient) TObjectPtr<UButton> ReturnButton;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ReturnText;
	UPROPERTY(Transient) TMap<TObjectPtr<UButton>, FName> RowWaystone;
	FTimerHandle SideTimer;
	FName Selected;
	bool bBuilt = false;
};

UCLASS()
class DEATHLESSLANDS_API UDLWorldMapSubsystem : public ULocalPlayerSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	UFUNCTION(BlueprintCallable, Category = "Map") void ToggleWorldMap();
	UFUNCTION(BlueprintCallable, Category = "Map") void SetWorldMapOpen(bool bOpen);
	UFUNCTION(BlueprintPure, Category = "Map") bool IsWorldMapOpen() const;

private:
	APlayerController* GetPC() const;
	UUserWidget* EnsureWindow();

	UPROPERTY(Transient) TObjectPtr<UUserWidget> Window;
	TWeakObjectPtr<APlayerController> BoundPC;
	bool bWasOpen = false;
};
