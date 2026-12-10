#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLWorldSubsystem.generated.h"

class ADLHeroCharacter;
class UDataTable;

/**
 * Low-resolution grid of region indices for the whole 16 km world, baked from the region masks
 * (Tools/setup_world_env.py). Lets the server and clients ask "which region is this point in" without
 * touching landscape data, which may not be streamed in.
 */
UCLASS(BlueprintType)
class DEATHLESSLANDS_API UDLRegionMap : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Cells per side. Row 0 is north (UE min Y), column 0 is west (UE min X). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World") int32 Size = 0;

	/** Half of the world's side in cm (800000 for 16 km). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World") float HalfSizeCm = 800000.f;

	/** Row names of DT_WorldRegions, indexed by the values in Cells. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World") TArray<FName> RegionIds;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World") TArray<uint8> Cells;
};

/** One discoverable place, flattened from DT_WorldLocations for fast distance checks. */
struct FDLWorldPlace
{
	FName Id;
	FString DisplayName;
	FName Kind;
	FVector Location = FVector::ZeroVector;
	float RadiusCm = 0.f;
	float XPFrac = 0.f;
};

/**
 * Open-world rules that need the world data tables: region lookup, location discovery and zone reporting.
 * Does nothing on maps without the region map (menu backdrop, test arena).
 */
UCLASS()
class DEATHLESSLANDS_API UDLWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLWorldSubsystem* Get(const UObject* WorldContext);

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	/** True on the big world map (World Partition map with a baked region map). */
	bool IsOpenWorld() const { return bOpenWorld; }

	/** Row name in DT_WorldRegions (R_Hearthmere ...), or NAME_None outside the map. */
	FName GetRegionAt(const FVector& Location) const;
	FString GetRegionDisplayName(FName RegionId) const;
	int32 GetRegionMinLevel(FName RegionId) const;

	/** Traces down onto the terrain. False while that part of the world is not streamed in yet. */
	bool FindGround(const FVector2D& XY, float& OutZ) const;

	/**
	 * True when the World Partition cells around Location are loaded and active (always true without World Partition).
	 * FindGround alone can hit something lower (a bridge deck, a sea-floor mesh, another cell's prop) while the terrain
	 * of a town is still streaming, which put heroes under Hearthmere.
	 */
	bool IsAreaStreamedIn(const FVector& Location, float RadiusCm = 3000.f) const;

	/** FindGround, but only once the area is streamed in. Use this to place heroes and spawns. */
	bool FindLoadedGround(const FVector2D& XY, float& OutZ) const;

	/**
	 * The safe town (DT_WorldLocations Kind = Town) whose radius (+ MarginCm) contains Location in 2D, or null.
	 * Hostile spawns are refused inside these; town raids (Breach) do not use this.
	 */
	const FDLWorldPlace* FindSafeTownAt(const FVector& Location, float MarginCm = 0.f) const;

	/** Sub-levels under the world (Kind Dungeon / RedDungeon / Secret) whose radius contains Location in 2D, or null. */
	const FDLWorldPlace* FindUndergroundPlaceAt(const FVector& Location) const;

	/** Where new heroes appear: the Cathedral steps in Hearthmere, the start town. Z is the table value, use FindGround to refine it. */
	FVector GetStartLocation() const { return StartLocation; }
	/** Which way new heroes face at the start (towards Ember Square). */
	float GetStartYaw() const { return StartYaw; }

	const TArray<FDLWorldPlace>& GetPlaces() const { return Places; }

private:
	void TickWorldRules();

	UPROPERTY() TObjectPtr<UDLRegionMap> RegionMap;
	UPROPERTY() TObjectPtr<UDataTable> RegionTable;

	TArray<FDLWorldPlace> Places;
	TMap<TWeakObjectPtr<ADLHeroCharacter>, TSet<FName>> Discovered;
	FVector StartLocation = FVector(0.f, 0.f, 4500.f);
	float StartYaw = 0.f;
	FName LocalRegion;
	FTimerHandle RulesTimer;
	bool bOpenWorld = false;
};
