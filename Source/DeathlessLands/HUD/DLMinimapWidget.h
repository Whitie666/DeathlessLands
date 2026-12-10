// DeathlessLands - round minimap (top right), 1:1 with the real world, zoomable, north-up or rotating.
//
// Map source: the baked orthographic tile pyramid shared with the world map (UMG_spec §8: 0.5 m per texel at level 0).
// Only the tiles around you are loaded (async), the rest are released, so memory stays flat on a 16 km world.
// Markers: any actor with UDLMinimapMarkerComponent (quest givers, Waystones, party members, elites, graves, Breaches).
//
// WBP_Minimap (220 px map, gold ring with 4 small braces at N/E/S/W, N = amethyst):
//   Overlay
//    ├─ MapRetainer (RetainerBox, Effect Material M_HUD_CircleMask, Phase from settings) <- the circle cut
//    │    └─ MapCanvas (CanvasPanel 220x220, render pivot 0.5/0.5; tiles and markers are added here from code)
//    ├─ PlayerArrow (Image, centre; turns with your facing when the map is north-up)
//    ├─ Ring (Image, T_HUD_MinimapRing)          ├─ NorthGem (Image, moved around the ring when rotating)
//    ├─ ZoneText (TextBlock under the ring)      ├─ CoordText (TextBlock, optional)
//    └─ ZoomInButton / ZoomOutButton (Buttons, round, on the ring at 4 and 5 o'clock)
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/DataAsset.h"
#include "Subsystems/WorldSubsystem.h"
#include "HUD/DLHUDElementWidget.h"
#include "Engine/StreamableManager.h"
#include "DLMinimapWidget.generated.h"

class UImage;
class UTextBlock;
class UButton;
class UCanvasPanel;
class URetainerBox;
class UTexture2D;
class UMaterialInterface;
class UMaterialInstanceDynamic;

/** The baked map tiles. Level 0 = full detail; each level up halves the resolution (doubles the tile's metres). */
UCLASS(BlueprintType)
class DEATHLESSLANDS_API UDLMapTileSet : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** World position (cm) of the map's top-left corner. Same convention as the quest pack's fog mask and the UE top
	 *  view: map right = world +X, map down = world +Y. 16 km world centred on 0: (-800000, -800000). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map") FVector2D WorldOriginCm = FVector2D(-800000.0, -800000.0);
	/** Whole map size in metres (16 km world = 16000). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map") float WorldSizeMeters = 16000.f;
	/** Texels per tile side (all levels). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map") int32 TileTexels = 2048;
	/** Metres per texel at level 0. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map") float MetersPerTexelL0 = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map") int32 MaxLevel = 4;
	/** {0} level, {1} tile x, {2} tile y. Example: /Game/UI/Map/Tiles/L{0}/T_Map_L{0}_X{1}_Y{2}.T_Map_L{0}_X{1}_Y{2} */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Map") FString TilePathFormat = TEXT("/Game/UI/Map/Tiles/L{0}/T_Map_L{0}_X{1}_Y{2}.T_Map_L{0}_X{1}_Y{2}");

	float TileMeters(int32 Level) const { return TileTexels * MetersPerTexelL0 * float(1 << Level); }
	int32 TilesPerSide(int32 Level) const { return FMath::Max(1, FMath::CeilToInt(WorldSizeMeters / TileMeters(Level))); }
	/** World cm -> map metres from the top-left corner (x = world +X, y = world +Y). */
	FVector2D WorldToMap(const FVector& World) const
	{
		return FVector2D((World.X - WorldOriginCm.X) / 100.0, (World.Y - WorldOriginCm.Y) / 100.0);
	}
	FSoftObjectPath TilePath(int32 Level, int32 X, int32 Y) const;
};

/** Put on any actor that should show on the minimap (and later the world map). */
UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLMinimapMarkerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLMinimapMarkerComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker") EDLMinimapMarkerKind Kind = EDLMinimapMarkerKind::Custom;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker") TSoftObjectPtr<UTexture2D> Icon;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker") FLinearColor Color = FLinearColor::White;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker") float IconSize = 18.f;
	/** Hidden beyond this distance (0 = always shown). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker") float MaxDistanceMeters = 0.f;
	/** Out of the map radius: stick to the edge (quest objectives, party) instead of hiding. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker") bool bClampToEdge = false;
	/** Draw order, higher on top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker") int32 Priority = 0;
	/** Turn the icon with the actor (party arrows). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Marker") bool bRotateWithActor = false;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
};

/** Keeps the list of markers per world so the minimap never searches actors. */
UCLASS()
class DEATHLESSLANDS_API UDLMinimapMarkerSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Register(UDLMinimapMarkerComponent* Marker) { Markers.AddUnique(Marker); }
	void Unregister(UDLMinimapMarkerComponent* Marker) { Markers.Remove(Marker); }
	const TArray<TWeakObjectPtr<UDLMinimapMarkerComponent>>& GetMarkers() const { return Markers; }

private:
	TArray<TWeakObjectPtr<UDLMinimapMarkerComponent>> Markers;
};

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLMinimapWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	virtual void ApplyLayout(const FDLHUDElementLayout& Layout) override;

	UFUNCTION(BlueprintCallable, Category = "Minimap") void ZoomIn();
	UFUNCTION(BlueprintCallable, Category = "Minimap") void ZoomOut();
	/** Zone name from the region system (Waystone towns, regions). */
	UFUNCTION(BlueprintCallable, Category = "Minimap") void SetZoneName(const FText& Name);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* ASC) override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UCanvasPanel> MapCanvas;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<URetainerBox> MapRetainer;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> PlayerArrow;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> NorthGem;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ZoneText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> CoordText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ZoomInButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> ZoomOutButton;

	/** Map diameter in widget px (MapCanvas size). */
	UPROPERTY(EditDefaultsOnly, Category = "Minimap") float MapDiameter = 220.f;
	/** Radius of the ring the north gem and clamped markers sit on. */
	UPROPERTY(EditDefaultsOnly, Category = "Minimap") float EdgeRadius = 102.f;
	UPROPERTY(EditDefaultsOnly, Category = "Minimap") TMap<EDLMinimapMarkerKind, TSoftObjectPtr<UTexture2D>> DefaultIcons;
	/** M_HUD_FogOverlay: darkens what you have not explored (quest pack fog mask, texture param "FogMask"). */
	UPROPERTY(EditDefaultsOnly, Category = "Minimap") TObjectPtr<UMaterialInterface> FogMaterial;
	/** Quest markers (givers, turn-ins, tracked objectives, Waystones) from the quest pack, refreshed at 2 Hz. */
	UPROPERTY(EditDefaultsOnly, Category = "Minimap") bool bShowQuestMarkers = true;

private:
	struct FTileKey
	{
		int32 Level, X, Y;
		bool operator==(const FTileKey& O) const { return Level == O.Level && X == O.X && Y == O.Y; }
		friend uint32 GetTypeHash(const FTileKey& K) { return HashCombine(HashCombine(::GetTypeHash(K.Level), ::GetTypeHash(K.X)), ::GetTypeHash(K.Y)); }
	};

	void TickMap();
	void UpdateFog(const FVector2D& PlayerMap, float PxPerMeter);
	UFUNCTION() void HandleFogUpdated();
	void UpdateTiles(const FVector2D& PlayerMap, float PxPerMeter, int32 Level);
	void UpdateMarkers(const FVector& PlayerWorld, const FVector2D& PlayerMap, float PxPerMeter, float MapYawDeg);
	float GetViewYaw() const;
	UFUNCTION() void HandleZoomIn();
	UFUNCTION() void HandleZoomOut();

	UPROPERTY() TObjectPtr<UDLMapTileSet> TileSet;
	UPROPERTY() TArray<TObjectPtr<UImage>> TileImages;
	UPROPERTY() TArray<TObjectPtr<UImage>> MarkerImages;
	UPROPERTY() TObjectPtr<UImage> FogImage;
	// map_journal: region overview under the tiles (the only ground before the bake) and the fog veil over baked tiles
	// when no FogMaterial is set on the WBP. Both come from UDLMapDataSubsystem.
	UPROPERTY() TObjectPtr<UImage> BaseImage;
	UPROPERTY() TObjectPtr<UImage> VeilImage;
	bool bBakedTiles = false;
	void UpdateOverview(const FVector2D& PlayerMap, float PxPerMeter);
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FogMID;
	TArray<FDLHUDMapMarker> QuestMarkers;
	TMap<FTileKey, TSharedPtr<FStreamableHandle>> LoadedTiles;
	FTimerHandle MapTimer;
	int32 TickCount = 0;
};
