// DeathlessLands - map_journal pack (7 Dec 2026): shared map data for the world map (M) and the HUD minimap.
//
// Until now the minimap stopped drawing when /Game/UI/Map/DA_MapTiles was missing (never baked), and there was no world
// map at all. This local-player subsystem gives both one source:
//   * GetTileSet(): the baked DA_MapTiles when it exists, else a transient default (16 km, origin -800000,-800000), so
//     coordinates, markers and fog always work.
//   * HasBakedTiles(): false until Tools\map\Run_MapBake.bat has been run (dl.Map.Bake + import_map_tiles.py).
//   * GetBaseTexture(): 512 x 512 painted overview built from the quest pack's fog grid (sea, region colours, coast line)
//     with the fog of war already applied. Drawn when there are no baked tiles.
//   * GetVeilTexture(): 512 x 512 alpha veil (dark where unexplored) drawn over baked tiles.
//   * Dot / ring / arrow / diamond textures for markers (made in code, so no icon assets are needed).
//   * Region names and label anchors (DT_FogRegionLegend), town names (Waystones), zone name under a position.
// Textures are rebuilt at most once per second while the fog changes, and only while a map or minimap asks for them.
// Client only: nothing is created on a dedicated server.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "DLMapData.generated.h"

class UTexture2D;
class UDLMapTileSet;
class UDLExplorationComponent;

/** One region label on the world map. */
struct FDLMapRegionLabel
{
	FName RegionId;
	FText Name;
	FVector2D MapMeters = FVector2D::ZeroVector;   // label anchor (centroid of the region's land cells)
	int32 LandCells = 0;
};

UCLASS()
class DEATHLESSLANDS_API UDLMapDataSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	static UDLMapDataSubsystem* Get(const UObject* WorldContextOrWidget);

	virtual void Deinitialize() override;

	/** Call from a widget tick: binds to the fog, rebuilds dirty textures (rate limited). Cheap when nothing changed. */
	void Update();

	UDLMapTileSet* GetTileSet();
	bool HasBakedTiles();

	UTexture2D* GetBaseTexture();
	UTexture2D* GetVeilTexture();
	UTexture2D* GetDotTexture();
	UTexture2D* GetRingTexture();
	UTexture2D* GetArrowTexture();
	UTexture2D* GetDiamondTexture();

	const TArray<FDLMapRegionLabel>& GetRegionLabels();
	/** 0..1 uncovered for a region (exploration component), 0 if unknown. */
	float GetRegionUncovered(FName RegionId) const;
	float GetWorldUncovered() const;
	/** Region display name at a world position, empty over the sea or outside the regions. */
	FText GetRegionNameAt(const FVector& WorldCm);
	/** Town name when within TownRadiusM of a Waystone, else the region name. */
	FText GetZoneNameAt(const FVector& WorldCm, float TownRadiusM = 220.f);
	/** Fog of war at a position (true = explored). True when the quest pack is missing (no fog then). */
	bool IsRevealedAt(const FVector& WorldCm) const;

	/** World cm <-> map metres (top-left = 0,0; right = +X, down = +Y). */
	FVector2D WorldToMap(const FVector& WorldCm);
	FVector MapToWorld(const FVector2D& MapMeters);
	float GetWorldSizeMeters();

	/** Colour of a minimap/world-map marker kind (used when no icon texture is set). */
	static FLinearColor KindColor(uint8 MinimapMarkerKind);

	/** map_icons_8dec: painted icon for a marker kind, /Game/UI/Map/Icons/T_MapIcon_<Kind> (imported by
	 *  Tools/map_icons/import_map_icons.py, cooked with /Game/UI). Null when not imported: callers fall back to the dot. */
	UTexture2D* GetKindIcon(uint8 MinimapMarkerKind);
	/** True for icons drawn in white that take the marker's colour (Waystone attuned/not, party, alliance);
	 *  all other icons carry their own colours and are drawn untinted. */
	static bool IsTintedIcon(uint8 MinimapMarkerKind);

	UFUNCTION() void HandleFogUpdated();

private:
	UDLExplorationComponent* GetExploration() const;
	void EnsureStatic();
	void BuildRegionCache();
	void RebuildFogTextures();
	static UTexture2D* MakeTexture(int32 W, int32 H, const TArray<FColor>& Pixels, bool bSRGB, const TCHAR* Name);
	static void UploadTexture(UTexture2D* Tex, const TArray<FColor>& Pixels);

	UPROPERTY(Transient) TObjectPtr<UDLMapTileSet> TileSet;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> BaseTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> VeilTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> DotTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> RingTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> ArrowTexture;
	UPROPERTY(Transient) TObjectPtr<UTexture2D> DiamondTexture;
	UPROPERTY(Transient) TMap<uint8, TObjectPtr<UTexture2D>> KindIcons;   // map_icons_8dec
	TSet<uint8> MissingKindIcons;

	TArray<FColor> LandColors;          // per fog cell, before fog
	TArray<FDLMapRegionLabel> Regions;  // index = fog region index
	TMap<FName, FText> RegionNames;
	int32 GridSize = 0;
	bool bTileSetChecked = false;
	bool bBaked = false;
	bool bRegionCacheBuilt = false;
	bool bFogBound = false;
	bool bFogDirty = true;
	double LastFogBuild = -100.0;
	double LastBindTry = -100.0;
};
