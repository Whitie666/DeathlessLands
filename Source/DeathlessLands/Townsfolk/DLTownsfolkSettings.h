// Project Settings > Game > DeathlessLands Townsfolk. Saved to Config/DefaultGame.ini
// ([/Script/DeathlessLands.DLTownsfolkSettings], see townsfolk/Config/DefaultGame_Townsfolk.ini).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPtr.h"
#include "DLTownsfolkSettings.generated.h"

class UDataTable;
class UAnimSequenceBase;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Townsfolk"))
class DEATHLESSLANDS_API UDLTownsfolkSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLTownsfolkSettings* Get() { return GetDefault<UDLTownsfolkSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---- Switches -----------------------------------------------------------------------------

	/** Master switch. Off = every NPC and crowd agent keeps the Body column mesh, as before. */
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bEnabled = true;
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bTownNPCs = true;
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bCrowds = true;
	/**
	 * true = creator looks only once DT_GearLooks has real Common cloth/leather Chest and Legs models for both sexes
	 * (old bodies until then). Whitie 5 Dec: off. Townsfolk use creator bodies right away, in the creator's base
	 * clothing plus whatever gear models already exist; more pieces appear by themselves as the armor import lands.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bRequireClothes = false;
	/**
	 * Townsfolk wear their rolled clothes/armor (DT_GearLooks models). Whitie 6 Dec: off until the armor fitting fixes
	 * land (stand-in clothes were too rough); then set True in DefaultGame.ini. Off = creator look in base clothing only,
	 * no gear component at all (also cheaper). The roll is unchanged, so the same people get the same outfits later.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bWearGear = false;
	/**
	 * base_clothes (8 Dec): share of townsfolk that wear one whole outfit (Meshy dresses, tunics, adventurer clothes:
	 * DT_GearLooks Chest rows whose SetId starts with OutfitSetPrefix, one set per outfit so each person can get a
	 * different one) instead of separate top + trousers. The roll uses its own hash, so everyone else keeps exactly the
	 * look they had. Guards and other mail/plate wearers never get one.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (ClampMin = "0", ClampMax = "1")) float OutfitChance = 0.5f;
	UPROPERTY(Config, EditAnywhere, Category = "General") FString OutfitSetPrefix = TEXT("TownsfolkOutfit_");
	/**
	 * Whitie 6 Dec: no old placeholder citizens with T-poses in town. A crowd agent that gets no townsfolk look and whose
	 * body is under one of these paths is not spawned at all (its area is switched off, logged once). Quest NPCs are
	 * never removed. Rows that are people are made townsfolk in the generator; what is left is children, monkeys,
	 * ore carts, cargo nets and automatons that only borrowed a citizen body.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "General") bool bRetireLegacyCrowdBodies = true;
	UPROPERTY(Config, EditAnywhere, Category = "General") TArray<FString> LegacyCrowdBodyPrefixes = { TEXT("/Game/AssetsvilleTown/Meshes/Characters/") };
	/**
	 * 7 Dec (npc_old_model): a quest/town NPC (never a crowd agent) whose id has no DT_TownsfolkSpawns row borrows this
	 * row's profile, so NPCs added after the tables were made (campaign_place, Act 8, region packs) never fall back to the
	 * old AssetsvilleTown body in T-pose. The seed comes from the NPC id, so each one still looks different. Empty = off.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "General") FName DefaultNPCSpawnRow = TEXT("_DefaultNPC");
	/** NPC ids that must keep their Body mesh and never get a creator look from the default row. */
	UPROPERTY(Config, EditAnywhere, Category = "General") TArray<FName> KeepBodyNPCIds;
	/** Changes every townsfolk look at once (part of the seed). */
	UPROPERTY(Config, EditAnywhere, Category = "General") int32 GlobalSalt = 0;
	/** creator_mesh_hair (8 Dec): chance that a townsperson wears one of the creator's mesh hairs instead of the profile's
	 *  strand style (weighted per sex by DLCreator::FGroomStyle::NpcFemale / NpcMale). 0 = the profile tables only. */
	UPROPERTY(Config, EditAnywhere, Category = "General", meta = (ClampMin = "0", ClampMax = "1")) float MeshHairChance = 0.65f;

	// ---- Tables -------------------------------------------------------------------------------

	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLTownsfolkSpawnRow"))
	TSoftObjectPtr<UDataTable> SpawnsTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Townsfolk/DT_TownsfolkSpawns.DT_TownsfolkSpawns")));
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLTownsfolkProfileRow"))
	TSoftObjectPtr<UDataTable> ProfilesTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Townsfolk/DT_TownsfolkProfiles.DT_TownsfolkProfiles")));
	UPROPERTY(Config, EditAnywhere, Category = "Tables", meta = (RequiredAssetDataTags = "RowStructure=/Script/DeathlessLands.DLTownsfolkRegionRow"))
	TSoftObjectPtr<UDataTable> RegionsTable = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/Game/Data/Townsfolk/DT_TownsfolkRegions.DT_TownsfolkRegions")));

	// ---- Animation ----------------------------------------------------------------------------

	UPROPERTY(Config, EditAnywhere, Category = "Animation") TSoftObjectPtr<UAnimSequenceBase> IdleFemale =
		TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Quinn/MF_Idle.MF_Idle")));
	UPROPERTY(Config, EditAnywhere, Category = "Animation") TSoftObjectPtr<UAnimSequenceBase> WalkFemale =
		TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Quinn/MF_Walk_Fwd.MF_Walk_Fwd")));
	UPROPERTY(Config, EditAnywhere, Category = "Animation") TSoftObjectPtr<UAnimSequenceBase> IdleMale =
		TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Idle.MM_Idle")));
	UPROPERTY(Config, EditAnywhere, Category = "Animation") TSoftObjectPtr<UAnimSequenceBase> WalkMale =
		TSoftObjectPtr<UAnimSequenceBase>(FSoftObjectPath(TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Animations/Manny/MM_Walk_Fwd.MM_Walk_Fwd")));
	/** Speed the walk clips were authored at (cm/s), so feet do not slide. */
	UPROPERTY(Config, EditAnywhere, Category = "Animation") float WalkClipSpeed_cms = 230.f;

	// ---- Performance --------------------------------------------------------------------------

	/** Townsfolk dressed per frame (each one makes ~10 components and a few material instances). */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (ClampMin = "1")) int32 DressPerFrame = 2;
	/** How often the detail budget below is re-sorted by distance to the camera. */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "s")) float DetailInterval_s = 0.25f;
	/** Strand hair at full detail: the nearest N within this distance. */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0")) int32 MaxFullGrooms = 10;
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "m")) float FullGroomDistance_m = 15.f;
	/** Further out, up to MaxGrooms in total keep strand hair at a forced lower groom LOD (when the groom has LODs). */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (ClampMin = "0")) int32 MaxGrooms = 28;
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "m")) float GroomDistance_m = 45.f;
	UPROPERTY(Config, EditAnywhere, Category = "Performance") int32 FarGroomLOD = 2;
	/** Eyebrow grooms only this close. */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "m")) float BrowsDistance_m = 8.f;
	/** Body, head and gear stop casting dynamic shadows beyond this (0 = always cast). */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "m")) float ShadowDistance_m = 40.f;
	/** Body/head morph targets (body sliders, face sculpt) switch off beyond this; height stays (0 = never). */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "m")) float MorphDistance_m = 0.f;
	/** Lowest skeletal mesh LOD for town NPCs and crowd agents (0 = full detail allowed). */
	UPROPERTY(Config, EditAnywhere, Category = "Performance") int32 NPCMinLOD = 0;
	UPROPERTY(Config, EditAnywhere, Category = "Performance") int32 CrowdMinLOD = 1;
	/** Worn gear only re-checks body morphs this often (townsfolk never change shape). */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "s")) float GearTickInterval_s = 1.f;
	/**
	 * perf_p3 (6 Dec 2026): townsfolk farther than this from the camera sleep: every body/head/gear/hair part gets this as
	 * its max draw distance (culled before any other visibility work, no shadow) and their skeletal mesh, groom and gear
	 * ticks stop. They wake 10% closer. Baseline: all ~214 dressed townsfolk ticked everywhere on the map
	 * (461 skeletal mesh + 370 groom ticks per frame at every bench spot). 0 = never sleep. Console override:
	 * dl.Townsfolk.Sleep_m (-1 = use this).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "Performance", meta = (Units = "m")) float SleepDistance_m = 150.f;

	// ---- QA ----------------------------------------------------------------------------------

	/** DL.Townsfolk.Gallery: spacing (cm) and how many per row. */
	UPROPERTY(Config, EditAnywhere, Category = "QA") float GallerySpacing_cm = 110.f;
	UPROPERTY(Config, EditAnywhere, Category = "QA") int32 GalleryPerRow = 8;
};
