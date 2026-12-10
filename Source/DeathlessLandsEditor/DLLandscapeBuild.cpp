#include "DLLandscapeBuild.h"

#include "AssetCompilingManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Landscape.h"
#include "LandscapeConfigHelper.h"
#include "LandscapeEditTypes.h"
#include "LandscapeImportHelper.h"
#include "LandscapeInfo.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeProxy.h"
#include "LevelEditorSubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "UObject/Package.h"
#include "WorldPartition/HLOD/HLODLayer.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/RuntimeHashSet/RuntimePartition.h"
#include "WorldPartition/RuntimeHashSet/WorldPartitionRuntimeHashSet.h"
#include "WorldPartition/WorldPartitionRuntimeHash.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLWorldBuild, Log, All);

namespace
{
	bool ReadHeight(const FString& Path, TArray<uint16>& Out, FLandscapeImportResolution& OutRes)
	{
		FLandscapeImportDescriptor Desc;
		FText Msg;
		if (FLandscapeImportHelper::GetHeightmapImportDescriptor(Path, true, false, Desc, Msg) == ELandscapeImportResult::Error || Desc.ImportResolutions.Num() == 0)
		{
			UE_LOG(LogDLWorldBuild, Error, TEXT("Heightmap %s: %s"), *Path, *Msg.ToString());
			return false;
		}
		OutRes = Desc.ImportResolutions[0];
		if (FLandscapeImportHelper::GetHeightmapImportData(Desc, 0, Out, Msg) == ELandscapeImportResult::Error)
		{
			UE_LOG(LogDLWorldBuild, Error, TEXT("Heightmap data %s: %s"), *Path, *Msg.ToString());
			return false;
		}
		return true;
	}

	bool ReadWeight(const FString& Path, FName Layer, const FLandscapeImportResolution& Target, TArray<uint8>& Out)
	{
		FLandscapeImportDescriptor Desc;
		FText Msg;
		TArray<uint8> Raw;
		if (FLandscapeImportHelper::GetWeightmapImportDescriptor(Path, true, false, Layer, Desc, Msg) == ELandscapeImportResult::Error || Desc.ImportResolutions.Num() == 0)
		{
			UE_LOG(LogDLWorldBuild, Error, TEXT("Mask %s: %s"), *Path, *Msg.ToString());
			return false;
		}
		if (FLandscapeImportHelper::GetWeightmapImportData(Desc, 0, Layer, Raw, Msg) == ELandscapeImportResult::Error)
		{
			UE_LOG(LogDLWorldBuild, Error, TEXT("Mask data %s: %s"), *Path, *Msg.ToString());
			return false;
		}
		const FLandscapeImportResolution Src = Desc.ImportResolutions[0];
		if (Src != Target)
		{
			FLandscapeImportHelper::TransformWeightmapImportData(Raw, Out, Src, Target, ELandscapeImportTransformType::Resample);
		}
		else
		{
			Out = MoveTemp(Raw);
		}
		return Out.Num() == (int32)(Target.Width * Target.Height);
	}

	ULandscapeLayerInfoObject* MakeLayerInfo(const FString& Folder, FName Layer, bool bBlend)
	{
		const FString Name = FString::Printf(TEXT("LI_%s"), *Layer.ToString());
		UPackage* Pkg = CreatePackage(*(Folder / Name));
		Pkg->FullyLoad();
		ULandscapeLayerInfoObject* LI = FindObject<ULandscapeLayerInfoObject>(Pkg, *Name);
		if (!LI)
		{
			LI = NewObject<ULandscapeLayerInfoObject>(Pkg, *Name, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(LI);
		}
		LI->SetLayerName(Layer, false);
		LI->SetBlendMethod(bBlend ? ELandscapeTargetLayerBlendMethod::FinalWeightBlending : ELandscapeTargetLayerBlendMethod::None, false);
		Pkg->MarkPackageDirty();
		return LI;
	}
}

TArray<FDLLayerSpec> UDLLandscapeBuildLibrary::FindLayerMasks(const FString& MaskFolder)
{
	TArray<FDLLayerSpec> Result;
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(MaskFolder / TEXT("RegionMask_*.png")), true, false);
	Files.Sort();
	for (const FString& File : Files)
	{
		FDLLayerSpec Spec;
		Spec.LayerName = FName(*FPaths::GetBaseFilename(File).RightChop(11)); // after "RegionMask_"
		Spec.MaskPngPath = MaskFolder / File;
		Spec.bWeightBlended = true;
		Result.Add(Spec);
	}
	const FString Blight = MaskFolder / TEXT("VoidBlightMask.png");
	if (FPaths::FileExists(Blight))
	{
		FDLLayerSpec Spec;
		Spec.LayerName = TEXT("VoidBlight");
		Spec.MaskPngPath = Blight;
		Spec.bWeightBlended = false;
		Result.Add(Spec);
	}
	// Written by Tools/carve_water.py: where rivers and lakes cut the ground.
	const FString Bed = FPaths::ProjectSavedDir() / TEXT("WorldBake/WaterBedMask.png");
	if (FPaths::FileExists(Bed))
	{
		FDLLayerSpec Spec;
		Spec.LayerName = TEXT("WaterBed");
		Spec.MaskPngPath = Bed;
		Spec.bWeightBlended = false;
		Result.Add(Spec);
	}
	// Written by Tools/paint_bare_ground.py when landscape_layers.json has "town_ground": streets, squares, building
	// footprints and worn ground in the towns (6 Dec 2026). Its own layer so towns no longer use the river bed mud.
	const FString TownGround = FPaths::ProjectSavedDir() / TEXT("WorldBake/TownGroundMask.png");
	if (FPaths::FileExists(TownGround))
	{
		FDLLayerSpec Spec;
		Spec.LayerName = TEXT("TownGround");
		Spec.MaskPngPath = TownGround;
		Spec.bWeightBlended = false;
		Result.Add(Spec);
	}
	return Result;
}

bool UDLLandscapeBuildLibrary::BuildLandscape(const FString& MapAssetPath, const FString& HeightmapPng, const TArray<FDLLayerSpec>& Layers,
	const FString& LayerInfoFolder, UMaterialInterface* Material, FVector Scale, float CentreZ, int32 GridSizeInComponents)
{
	const double T0 = FPlatformTime::Seconds();
	if (!GEditor)
	{
		UE_LOG(LogDLWorldBuild, Error, TEXT("No editor."));
		return false;
	}

	// 1. Source data first, so a bad file fails before any map is created.
	TArray<uint16> Height;
	FLandscapeImportResolution Res;
	if (!ReadHeight(HeightmapPng, Height, Res))
	{
		return false;
	}
	const int32 SubsectionQuads = 127;
	const int32 NumSubsections = 2;
	const int32 ComponentQuads = SubsectionQuads * NumSubsections;
	if (Res.Width != Res.Height || ((Res.Width - 1) % ComponentQuads) != 0)
	{
		UE_LOG(LogDLWorldBuild, Error, TEXT("Heightmap is %u x %u; need N*%d+1 square."), Res.Width, Res.Height, ComponentQuads);
		return false;
	}
	const int32 Quads = Res.Width - 1;
	UE_LOG(LogDLWorldBuild, Display, TEXT("Heightmap %u px, %d x %d components, %.1f s"), Res.Width, Quads / ComponentQuads, Quads / ComponentQuads, FPlatformTime::Seconds() - T0);

	// 2. New World Partition map (saved and loaded as the editor world).
	ULevelEditorSubsystem* LES = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	if (!LES || !LES->NewLevel(MapAssetPath, true))
	{
		UE_LOG(LogDLWorldBuild, Error, TEXT("Could not create map %s"), *MapAssetPath);
		return false;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World || !World->IsPartitionedWorld())
	{
		UE_LOG(LogDLWorldBuild, Error, TEXT("New map is not a World Partition world."));
		return false;
	}

	// 3. Layers.
	TArray<FLandscapeImportLayerInfo> ImportLayers;
	for (const FDLLayerSpec& L : Layers)
	{
		FLandscapeImportLayerInfo Info(L.LayerName);
		Info.LayerInfo = MakeLayerInfo(LayerInfoFolder, L.LayerName, L.bWeightBlended);
		Info.SourceFilePath = L.MaskPngPath;
		if (!ReadWeight(L.MaskPngPath, L.LayerName, Res, Info.LayerData))
		{
			return false;
		}
		ImportLayers.Add(MoveTemp(Info));
	}
	UE_LOG(LogDLWorldBuild, Display, TEXT("%d layer masks read, %.1f s"), ImportLayers.Num(), FPlatformTime::Seconds() - T0);

	// 4. Landscape actor. Its origin is the north-west corner, so offset by half the size to centre the world on 0,0.
	const double HalfSize = 0.5 * Quads * Scale.X;
	ALandscape* Land = World->SpawnActor<ALandscape>(FVector(-HalfSize, -HalfSize, CentreZ), FRotator::ZeroRotator);
	if (!Land)
	{
		return false;
	}
	Land->SetActorLabel(TEXT("Landscape_DeathlessLands"));
	Land->SetActorRelativeScale3D(Scale);
	Land->LandscapeMaterial = Material;

	// Far terrain: every streaming piece gets a simplified stand-in that is always loaded, so mountains and
	// coasts stay visible beyond the streaming range. The stand-ins are built by a second run:
	//   -run=WorldPartitionBuilderCommandlet <map> -Builder=WorldPartitionHLODsBuilder -AllowCommandletRendering
	{
		const FString HLODPath = TEXT("/Game/World/HLOD/HLOD_Terrain");
		UHLODLayer* HLODLayer = LoadObject<UHLODLayer>(nullptr, *(HLODPath + TEXT(".HLOD_Terrain")), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!HLODLayer)
		{
			UPackage* HLODPackage = CreatePackage(*HLODPath);
			HLODLayer = NewObject<UHLODLayer>(HLODPackage, TEXT("HLOD_Terrain"), RF_Public | RF_Standalone);
			HLODLayer->SetLayerType(EHLODLayerType::MeshSimplify);
			FAssetRegistryModule::AssetCreated(HLODLayer);
			HLODLayer->MarkPackageDirty();
		}
		Land->SetHLODLayer(HLODLayer);
		if (UWorldPartition* Partition = World->GetWorldPartition())
		{
			Partition->SetDefaultHLODLayer(HLODLayer);
			// Co-op server: only keep the parts of the world near players in memory.
			Partition->ServerStreamingMode = EWorldPartitionServerStreamingMode::Enabled;
			Partition->ServerStreamingOutMode = EWorldPartitionServerStreamingOutMode::Enabled;

			// Streaming range 512 m: covers enemy wake-up (200 m) and removal (300 m) plus a settlement's width.
			// The far-terrain stand-ins get their own grid with a range larger than the map, so they are always there.
			// The partition list is private, so it is reached through reflection; its element type is public.
			const int32 WantedRange = 51200;
			UObject* Hash = Partition->RuntimeHash;
			FArrayProperty* PartitionsProp = Hash ? FindFProperty<FArrayProperty>(Hash->GetClass(), TEXT("RuntimePartitions")) : nullptr;
			FStructProperty* DescProp = PartitionsProp ? CastField<FStructProperty>(PartitionsProp->Inner) : nullptr;
			if (DescProp && DescProp->Struct == FRuntimePartitionDesc::StaticStruct())
			{
				TArray<FRuntimePartitionDesc>& Descs = *PartitionsProp->ContainerPtrToValuePtr<TArray<FRuntimePartitionDesc>>(Hash);
				for (FRuntimePartitionDesc& Desc : Descs)
				{
					if (!Desc.MainLayer)
					{
						continue;
					}
					UE_LOG(LogDLWorldBuild, Display, TEXT("Streaming partition %s (%s): loading range %d -> %d cm, %d far setups"), *Desc.Name.ToString(),
						*Desc.MainLayer->GetClass()->GetName(), Desc.MainLayer->LoadingRange, WantedRange, Desc.HLODSetups.Num());
					Desc.MainLayer->LoadingRange = WantedRange;

					FRuntimePartitionHLODSetup* Setup = Desc.HLODSetups.Num() > 0 ? &Desc.HLODSetups[0] : &Desc.HLODSetups.AddDefaulted_GetRef();
					Setup->Name = TEXT("HLOD_Terrain");
					Setup->HLODLayers.Reset();
					Setup->HLODLayers.Add(HLODLayer);
					Setup->bIsSpatiallyLoaded = true;
					if (!Setup->PartitionLayer)
					{
						Setup->PartitionLayer = Desc.MainLayer->CreateHLODRuntimePartition(0);
					}
					if (Setup->PartitionLayer)
					{
						Setup->PartitionLayer->LoadingRange = 2400000; // 24 km: more than the map's diagonal
						UE_LOG(LogDLWorldBuild, Display, TEXT("Far terrain partition: %s"), *Setup->PartitionLayer->GetClass()->GetName());
					}
				}
				Hash->MarkPackageDirty();
			}
			else
			{
				UE_LOG(LogDLWorldBuild, Warning, TEXT("Streaming range not set: runtime hash %s has no partition list."), Hash ? *Hash->GetClass()->GetName() : TEXT("none"));
			}
		}
	}
	Land->CollisionMipLevel = 0;
	Land->SimpleCollisionMipLevel = 1;
	for (const FLandscapeImportLayerInfo& L : ImportLayers)
	{
		Land->AddTargetLayer(L.LayerName, FLandscapeTargetLayerSettings(L.LayerInfo, L.SourceFilePath), false);
	}

	// 5. Import into the default edit layer.
	TMap<FGuid, TArray<uint16>> HeightByLayer;
	HeightByLayer.Add(FGuid(), MoveTemp(Height));
	TMap<FGuid, TArray<FLandscapeImportLayerInfo>> WeightsByLayer;
	WeightsByLayer.Add(FGuid(), MoveTemp(ImportLayers));
	Land->Import(FGuid::NewGuid(), 0, 0, Quads, Quads, NumSubsections, SubsectionQuads, HeightByLayer, *HeightmapPng,
		WeightsByLayer, ELandscapeImportAlphamapType::Additive, TArrayView<const FLandscapeLayer>());
	UE_LOG(LogDLWorldBuild, Display, TEXT("Import done, %.1f s"), FPlatformTime::Seconds() - T0);

	// 6. Split into streaming proxies.
	ULandscapeInfo* Info = Land->CreateLandscapeInfo();
	if (!Info)
	{
		return false;
	}
	Info->UpdateLayerInfoMap();
	if (!FLandscapeConfigHelper::PartitionLandscape(World, Info, (uint32)FMath::Max(1, GridSizeInComponents)))
	{
		UE_LOG(LogDLWorldBuild, Error, TEXT("PartitionLandscape failed."));
		return false;
	}
	UE_LOG(LogDLWorldBuild, Display, TEXT("Partitioned, %.1f s"), FPlatformTime::Seconds() - T0);

	// 7. A commandlet has no editor tick: pump the GPU edit-layer merge by hand.
	Land->ForceLayersFullUpdate();
	int32 Pumps = 0;
	for (; Pumps < 4000 && !Land->IsUpToDate(); ++Pumps)
	{
		Land->TickLayers(1.f / 30.f);
		FAssetCompilingManager::Get().ProcessAsyncTasks();
		FlushRenderingCommands();
	}
	FAssetCompilingManager::Get().FinishAllCompilation();
	UE_LOG(LogDLWorldBuild, Display, TEXT("Layer merge: %d pumps, up to date=%d, %.1f s"), Pumps, Land->IsUpToDate() ? 1 : 0, FPlatformTime::Seconds() - T0);

	// 8. Save the map, the external actors and the layer info assets.
	const bool bMapSaved = UEditorLoadingAndSavingUtils::SaveMap(World, MapAssetPath);
	const bool bRestSaved = UEditorLoadingAndSavingUtils::SaveDirtyPackages(true, true);
	UE_LOG(LogDLWorldBuild, Display, TEXT("Saved map=%d packages=%d, total %.1f s"), bMapSaved ? 1 : 0, bRestSaved ? 1 : 0, FPlatformTime::Seconds() - T0);
	return bMapSaved && bRestSaved;
}

int32 UDLLandscapeBuildCommandlet::Main(const FString& Params)
{
	FString Map = TEXT("/Game/World/L_DeathlessLands");
	FString Heightmap, Masks, MaterialPath;
	FString LayerInfoFolder = TEXT("/Game/World/Landscape/LayerInfo");
	int32 Grid = 2;
	float ScaleXY = 196.85f, ScaleZ = 300.f, CentreZ = 50000.f;
	FParse::Value(*Params, TEXT("Map="), Map);
	FParse::Value(*Params, TEXT("Heightmap="), Heightmap);
	FParse::Value(*Params, TEXT("Masks="), Masks);
	FParse::Value(*Params, TEXT("Material="), MaterialPath);
	FParse::Value(*Params, TEXT("LayerInfo="), LayerInfoFolder);
	FParse::Value(*Params, TEXT("Grid="), Grid);
	FParse::Value(*Params, TEXT("ScaleXY="), ScaleXY);
	FParse::Value(*Params, TEXT("ScaleZ="), ScaleZ);
	FParse::Value(*Params, TEXT("CentreZ="), CentreZ);

	if (!FApp::CanEverRender())
	{
		UE_LOG(LogDLWorldBuild, Error, TEXT("Needs a GPU: run with -AllowCommandletRendering and without -nullrhi."));
		return 2;
	}
	if (Heightmap.IsEmpty())
	{
		UE_LOG(LogDLWorldBuild, Error, TEXT("-Heightmap=<png> is required."));
		return 2;
	}
	UMaterialInterface* Material = MaterialPath.IsEmpty() ? nullptr : LoadObject<UMaterialInterface>(nullptr, *MaterialPath);
	const TArray<FDLLayerSpec> Layers = Masks.IsEmpty() ? TArray<FDLLayerSpec>() : UDLLandscapeBuildLibrary::FindLayerMasks(Masks);
	UE_LOG(LogDLWorldBuild, Display, TEXT("Building %s from %s with %d layers, grid %d"), *Map, *Heightmap, Layers.Num(), Grid);

	const bool bOk = UDLLandscapeBuildLibrary::BuildLandscape(Map, Heightmap, Layers, LayerInfoFolder, Material,
		FVector(ScaleXY, ScaleXY, ScaleZ), CentreZ, Grid);
	UE_LOG(LogDLWorldBuild, Display, TEXT("DLLandscapeBuild result: %s"), bOk ? TEXT("OK") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}
