// DeathlessLands - map_journal pack (7 Dec 2026): the zoomable, draggable world map surface used by UDLWorldMapWindow.
//
// Draws (bottom to top): baked map tiles (DA_MapTiles) or the region overview, the fog-of-war veil, region names,
// town names, quest areas, quest / Waystone / world event / party markers, the hero arrow and a hover label.
// Mouse: wheel = zoom at the cursor, left drag = pan, right click = back to the hero,
// double click on an attuned Waystone = Return Spell to it (single click selects it in the side list).
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"
#include "Engine/StreamableManager.h"
#include "Styling/SlateBrush.h"

class UDLMapDataSubsystem;
class UDLMapTileSet;
class UTexture2D;
class ULocalPlayer;

DECLARE_DELEGATE_TwoParams(FDLOnMapWaystone, FName /*WaystoneId*/, bool /*bDoubleClick*/);

class DEATHLESSLANDS_API SDLMapView : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SDLMapView) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ULocalPlayer>, LocalPlayer)
		SLATE_EVENT(FDLOnMapWaystone, OnWaystone)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SDLMapView() override;

	/** Centre on the hero and pick a zoom that shows about the given metres across. */
	void CenterOnHero(float ViewMeters = 0.f);
	void ZoomBy(float Factor);
	void ShowWholeWorld();
	void FocusOn(const FVector& WorldCm, float ViewMeters);
	/** Forget streamed tiles (window closed). */
	void ReleaseTiles();
	FName GetSelectedWaystone() const { return SelectedWaystone; }
	void SetSelectedWaystone(FName Id) { SelectedWaystone = Id; }

	// SWidget
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(900.0, 640.0); }
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& MyGeometry, const FPointerEvent& CursorEvent) const override;

private:
	struct FPin
	{
		FVector2D MapM = FVector2D::ZeroVector;
		FLinearColor Color = FLinearColor::White;
		int32 Shape = 0;            // 0 dot, 1 diamond, 2 ring
		float SizePx = 12.f;
		float RadiusM = 0.f;        // > 0: area circle
		int32 Priority = 0;
		FText Label;
		FName WaystoneId;
		bool bAttuned = false;
		bool bTracked = false;
		uint8 Kind = 255;           // map_icons_8dec: EDLMinimapMarkerKind for a painted icon, 255 = shape only
		bool bService = false;      // town service: only drawn when zoomed in to town scale
	};
	struct FTileDraw
	{
		FVector2D TopLeftM;
		float SizeM = 0.f;
		TWeakObjectPtr<UTexture2D> Tex;
	};

	UDLMapDataSubsystem* GetData() const;
	UWorld* GetWorld() const;
	void GatherPins();
	void UpdateTiles(const FVector2D& ViewSizePx);
	FVector2D MapToLocal(const FVector2D& MapM, const FVector2D& SizePx) const { return (MapM - Center) / MetersPerPx + SizePx * 0.5; }
	FVector2D LocalToMap(const FVector2D& Local, const FVector2D& SizePx) const { return Center + (Local - SizePx * 0.5) * MetersPerPx; }
	void ClampView(const FVector2D& SizePx);
	int32 FindPinAt(const FVector2D& Local, const FVector2D& SizePx) const;
	const FSlateBrush* BrushFor(UTexture2D* Tex) const;

	TWeakObjectPtr<ULocalPlayer> LocalPlayer;
	FDLOnMapWaystone OnWaystone;

	FVector2D Center = FVector2D(8000.0, 8000.0);   // map metres
	double MetersPerPx = 8.0;
	FVector2D LastSizePx = FVector2D(900.0, 640.0);
	bool bCentredOnce = false;

	bool bMouseDown = false;
	bool bDragging = false;
	FVector2D MouseDownLocal = FVector2D::ZeroVector;
	FVector2D LastMouseLocal = FVector2D::ZeroVector;
	FVector2D HoverLocal = FVector2D(-1.0, -1.0);
	int32 HoverPin = INDEX_NONE;
	FName SelectedWaystone;

	TArray<FPin> Pins;
	TArray<FPin> PartyPins;
	FVector2D HeroMapM = FVector2D::ZeroVector;
	float HeroYawDeg = 0.f;
	bool bHasHero = false;
	double NextGather = 0.0;

	// Baked tiles (only when DA_MapTiles exists)
	TMap<FIntVector, TSharedPtr<FStreamableHandle>> TileHandles;
	TArray<FTileDraw> TilesToDraw;
	mutable TMap<TWeakObjectPtr<UTexture2D>, TSharedPtr<FSlateBrush>> Brushes;   // shared: stable pointers
};
