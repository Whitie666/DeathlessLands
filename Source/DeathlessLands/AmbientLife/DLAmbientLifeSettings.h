// Project Settings > Game > DL Ambient Life. Saved to Config/DefaultGame.ini [/Script/DeathlessLands.DLAmbientLifeSettings].
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AmbientLife/DLAmbientLifeTypes.h"
#include "DLAmbientLifeSettings.generated.h"

class UDataTable;
class USkeletalMesh;
class UAnimSequenceBase;
class UMaterialInterface;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DL Ambient Life"))
class DEATHLESSLANDS_API UDLAmbientLifeSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLAmbientLifeSettings();

	static const UDLAmbientLifeSettings* Get() { return GetDefault<UDLAmbientLifeSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	const FDLBirdSpecies* FindSpecies(FName Name) const;
	const FDLAmbientSwarm* FindSwarm(FName Name) const;
	/** The hand-over rule whose keyword is in Text (lower case), or nullptr. */
	const FDLAmbientSpawnKeyword* MatchSpawnText(const FString& LowerText) const;

	// ---- Switches ------------------------------------------------------------------------------
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bEnabled = true;
	/** World spawn rows about birds and swarms (crows, gulls, butterflies, koi...) are drawn by ambient life instead of
	 *  walking agents. Off = the spawner keeps its old walking crows. */
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bTakeOverSpawnRows = true;
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLAmbientLifeRow"))
	TSoftObjectPtr<UDataTable> AmbientLifeTable;

	// ---- Budgets, by effects quality 0 Low .. 3 Epic (Cinematic uses Epic) -------------------------
	/** Multiplies each row's Active count. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget") TArray<float> QualityScale;
	UPROPERTY(Config, EditAnywhere, Category = "Budget") TArray<int32> MaxFlocks;
	/** Birds in all flocks together. */
	UPROPERTY(Config, EditAnywhere, Category = "Budget") TArray<int32> MaxFlockBirds;
	UPROPERTY(Config, EditAnywhere, Category = "Budget") TArray<int32> MaxPerchedBirds;
	UPROPERTY(Config, EditAnywhere, Category = "Budget") TArray<int32> MaxSwarms;
	UPROPERTY(Config, EditAnywhere, Category = "Budget") TArray<int32> MaxPuddles;
	/** Perched birds cast shadows from this quality up (contact detail; flocks never do). */
	UPROPERTY(Config, EditAnywhere, Category = "Budget") int32 PerchedShadowsFromQuality = 2;
	/** Seconds between placement passes (cheap: a few traces per pass). */
	UPROPERTY(Config, EditAnywhere, Category = "Budget") float ThinkInterval_s = 0.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Budget") int32 MaxTracesPerThink = 12;

	// ---- Distances ----------------------------------------------------------------------------
	UPROPERTY(Config, EditAnywhere, Category = "Distances") float FlockDespawn_m = 450.f;
	UPROPERTY(Config, EditAnywhere, Category = "Distances") float PerchedDespawn_m = 130.f;
	UPROPERTY(Config, EditAnywhere, Category = "Distances") float SwarmDespawn_m = 100.f;
	UPROPERTY(Config, EditAnywhere, Category = "Distances") float PuddleDespawn_m = 60.f;
	/** World spawn rows wake up within this distance of the camera. */
	UPROPERTY(Config, EditAnywhere, Category = "Distances") float SpawnRowWake_m = 220.f;
	UPROPERTY(Config, EditAnywhere, Category = "Distances") float ShoreDistance_m = 25.f;
	/** Town margin added to a town's radius for Town/Wild habitats. */
	UPROPERTY(Config, EditAnywhere, Category = "Distances") float TownMargin_m = 20.f;
	/** Perched groups come back this long after they flew off (s). */
	UPROPERTY(Config, EditAnywhere, Category = "Distances") float PerchedReturn_s = 90.f;

	// ---- Birds --------------------------------------------------------------------------------
	UPROPERTY(Config, EditAnywhere, Category = "Birds") TSoftObjectPtr<USkeletalMesh> BirdMesh;
	/** The pack's birds face +Y in mesh space. */
	UPROPERTY(Config, EditAnywhere, Category = "Birds") float BirdMeshYaw = -90.f;
	UPROPERTY(Config, EditAnywhere, Category = "Birds") TSoftObjectPtr<UAnimSequenceBase> FlyClip;
	UPROPERTY(Config, EditAnywhere, Category = "Birds") TSoftObjectPtr<UAnimSequenceBase> GlideClip;
	UPROPERTY(Config, EditAnywhere, Category = "Birds") TSoftObjectPtr<UAnimSequenceBase> TakeOffClip;
	UPROPERTY(Config, EditAnywhere, Category = "Birds") TSoftObjectPtr<UAnimSequenceBase> LandingClip;
	UPROPERTY(Config, EditAnywhere, Category = "Birds") TSoftObjectPtr<UAnimSequenceBase> HopClip;
	/** Ground idles, picked at random (look around, peck, scratch, stretch). */
	UPROPERTY(Config, EditAnywhere, Category = "Birds") TArray<TSoftObjectPtr<UAnimSequenceBase>> IdleClips;
	UPROPERTY(Config, EditAnywhere, Category = "Birds") TArray<FDLBirdSpecies> Species;

	// ---- Swarms and puddles -------------------------------------------------------------------
	UPROPERTY(Config, EditAnywhere, Category = "Swarms") TArray<FDLAmbientSwarm> Swarms;
	UPROPERTY(Config, EditAnywhere, Category = "Puddles") TArray<TSoftObjectPtr<UMaterialInterface>> PuddleMaterials;
	UPROPERTY(Config, EditAnywhere, Category = "Puddles") float PuddleSizeMin_m = 1.2f;
	UPROPERTY(Config, EditAnywhere, Category = "Puddles") float PuddleSizeMax_m = 3.5f;
	UPROPERTY(Config, EditAnywhere, Category = "Puddles") float PuddleFade_s = 25.f;

	// ---- Hand-over from the world spawner -----------------------------------------------------
	UPROPERTY(Config, EditAnywhere, Category = "Hand-over") TArray<FDLAmbientSpawnKeyword> SpawnKeywords;

	/** Value for an effects quality level from one of the per-quality arrays (last entry for higher levels). */
	template <typename T>
	static T ForQuality(const TArray<T>& Values, int32 Quality, T Fallback)
	{
		if (Values.Num() == 0)
		{
			return Fallback;
		}
		return Values[FMath::Clamp(Quality, 0, Values.Num() - 1)];
	}
};
