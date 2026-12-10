// Ambient life (birds, critters, puddles): data types. Pack ambient_life (8 Dec 2026).
// Everything here is cosmetic and local to each player's machine: nothing replicates, nothing collides, nothing can be
// attacked, and a dedicated server never creates any of it.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "DLAmbientLifeTypes.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogDLAmbientLife, Log, All);

/** What a DT_AmbientLife row (or a world spawn row handed over by the spawner) makes. */
UENUM(BlueprintType)
enum class EDLAmbientKind : uint8
{
	/** Birds in the sky: circling or crossing flocks. */
	Flock,
	/** Birds on the ground (or floating on water) that peck and hop and fly off when a hero comes close. */
	Perched,
	/** A particle effect at points near the player: butterflies, insects, fish jumping, pollen, embers, leaves. */
	Swarm,
	/** Rain puddle decals on open ground while the region's weather is wet. */
	Puddles
};

/** Where around the player a row may place things (checked with one ground trace per try). */
UENUM(BlueprintType)
enum class EDLAmbientHabitat : uint8
{
	Any,
	/** Ground near collidable scatter (trees, rocks, logs). */
	Forest,
	/** Ground with no tree nearby. */
	Open,
	/** On a water body (lakes, rivers, sea). */
	Water,
	/** Ground within ShoreDistance_m of water. */
	Shore,
	/** Inside a town (the world's place list, safe towns). */
	Town,
	/** Outside every town. */
	Wild
};

/** When a row is active. Dusk = the 2 h around sunset and sunrise. */
UENUM(BlueprintType)
enum class EDLAmbientTime : uint8
{
	Always,
	Day,
	Night,
	Dusk,
	DayAndDusk,
	NightAndDusk
};

/**
 * One line of DT_AmbientLife (/Game/Data/World/DT_AmbientLife, CSV in the pack's data folder).
 * Rows are matched by region (the environment's region row, R_Greenvale ...) or "*" for every region.
 */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLAmbientLifeRow : public FTableRowBase
{
	GENERATED_BODY()

	/** R_<Region> row of DT_WorldRegions, or * for all. Several regions: R_Scar;R_BrassWastes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") FString Regions = TEXT("*");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") EDLAmbientKind Kind = EDLAmbientKind::Flock;
	/** Bird species (Species list in Project Settings > DL Ambient Life) or swarm effect name (Swarms list). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") FName Species;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") EDLAmbientHabitat Habitat = EDLAmbientHabitat::Any;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") EDLAmbientTime Time = EDLAmbientTime::Day;
	/** Spring;Summer;Fall;Winter or * (default). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") FString Seasons = TEXT("*");
	/** Only while the region's weather is one of these (DT_WeatherTypes rows, ; separated). Empty = any weather. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") FString OnlyWeathers;
	/** Never while the region's weather is one of these. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") FString NotWeathers;
	/** How many of this row exist around the player at Epic quality (flocks, perched groups, swarm emitters, puddles).
	 *  Lower qualities scale it down (QualityScale in the settings). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") int32 Active = 1;
	/** Birds per flock or perched group (min-max). Ignored by swarms and puddles. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") int32 GroupMin = 3;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") int32 GroupMax = 8;
	/** Flocks: height above the ground under the flock (m, min-max). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") float HeightMin_m = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") float HeightMax_m = 60.f;
	/** Placed this far from the player (m, min-max). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") float RingMin_m = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") float RingMax_m = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ambient Life") FString Note;
};

/** Looks and motion of one bird species. All species default to the AnimalVarietyPack crow skeleton and clips. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLBirdSpecies
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") FName Name;
	/** Empty = the crow (BirdMesh). A free rigged model can be dropped in here later; it must use the crow skeleton
	 *  or set its own clips below. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") TSoftObjectPtr<class USkeletalMesh> Mesh;
	/** Tinted crow material (made by Tools/ambient_life/make_bird_materials.py). Empty = the mesh's own material. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") TSoftObjectPtr<class UMaterialInterface> Material;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float ScaleMin = 0.9f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float ScaleMax = 1.1f;
	/** Fly clip play rate (small birds flap fast). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float FlapRate = 1.f;
	/** Share of the time a flock glides instead of flapping (gulls, vultures, owls glide a lot). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float GlideShare = 0.3f;
	/** Flight speed (cm/s). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float Speed_cms = 900.f;
	/** Flocks: circle radius (m, min-max). 0 = they cross the sky in a line instead of circling. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float CircleMin_m = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float CircleMax_m = 60.f;
	/** Chance a flock circles (the rest cross). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float CircleChance = 0.6f;
	/** Flocks: spacing between birds (m). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float Spacing_m = 2.5f;
	/** Flocks: erratic wobble (bats, songbirds). 0 = smooth. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float Flutter = 0.f;
	/** Perched: flies off when a hero comes this close (m); running heroes scare from 1.6x as far. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") float FleeDistance_m = 9.f;
	/** Perched birds float (ducks, gulls on water): no hop/peck walk, gentle bob. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Bird") bool bFloats = false;
};

/** A particle effect used by swarm rows. Cascade or Niagara. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLAmbientSwarm
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Swarm") FName Name;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Swarm") TSoftObjectPtr<class UFXSystemAsset> Effect;
	/** Raised this far above the ground or water (m). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Swarm") float Lift_m = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Swarm") float Scale = 1.f;
	/** Re-placed somewhere else after this long (s), so the scene keeps changing (fish jump in new places). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Swarm") float Lifetime_s = 45.f;
};

/** World spawn rows (DT_WorldSpawns: Wildlife/Crowd) that ambient life takes over from the walking agents. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLAmbientSpawnKeyword
{
	GENERATED_BODY()

	/** Lower-case word looked for in the row's Label, Model and Name ("crow", "gull", "butterfl"). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hand-over") FString Keyword;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hand-over") EDLAmbientKind Kind = EDLAmbientKind::Perched;
	/** Species (birds) or swarm name. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hand-over") FName Species;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hand-over") EDLAmbientTime Time = EDLAmbientTime::Always;
};
