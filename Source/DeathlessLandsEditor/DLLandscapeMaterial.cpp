#include "DLLandscapeMaterial.h"

#include "AssetCompilingManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture.h"
#include "Engine/StaticMesh.h"
#include "FileHelpers.h"
#include "LandscapeGrassType.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionDistance.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Engine/DataTable.h"
#include "World/WorldTypes.h"
#include "Materials/MaterialExpressionLandscapeGrassOutput.h"
#include "Materials/MaterialExpressionLandscapeLayerBlend.h"
#include "Materials/MaterialExpressionLandscapeLayerCoords.h"
#include "Materials/MaterialExpressionLandscapeLayerSample.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "RHIShaderPlatform.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLWorldMat, Log, All);

namespace
{
	/** Landscape quad size in metres (196.85 cm). Layer coordinates count quads, so tile metres are divided by this. */
	constexpr float QuadMetres = 1.9685f;

	/** Small helper that owns the graph being built: creates nodes, lays them out and caches shared ones. */
	struct FGraph
	{
		UMaterial* Mat = nullptr;
		int32 Row = 0;
		int32 MissingTextures = 0;
		TMap<int32, UMaterialExpression*> CoordsByTile; // key = tile size in cm
		/** Distance blend (json "distance_blend"): 0 near the camera, 1 far away. Null when off. */
		UMaterialExpression* FarAlpha = nullptr;
		UMaterialExpression* FarNormalAlpha = nullptr;
		float FarMul = 0.f;
		/** Folder searched for bare asset names (json "asset_search_root"), e.g. textures of a Fab pack. */
		FString SearchRoot;
		TArray<FAssetData> SearchAssets;
		bool bSearched = false;

		/**
		 * A full object path is returned as it is. A bare asset name (no '/'), wildcards allowed, is looked up under
		 * SearchRoot so the json does not need the pack's folder layout. Empty when nothing matches.
		 */
		FString Resolve(const FString& Name)
		{
			if (Name.Contains(TEXT("/")) || Name.IsEmpty())
			{
				return Name;
			}
			if (!bSearched)
			{
				bSearched = true;
				if (!SearchRoot.IsEmpty())
				{
					IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
					Registry.ScanPathsSynchronous({ SearchRoot }, false);
					Registry.GetAssetsByPath(FName(*SearchRoot), SearchAssets, true);
					SearchAssets.Sort([](const FAssetData& A, const FAssetData& B) { return A.AssetName.LexicalLess(B.AssetName); });
					UE_LOG(LogDLWorldMat, Display, TEXT("Asset search root %s: %d assets"), *SearchRoot, SearchAssets.Num());
				}
			}
			for (const FAssetData& Asset : SearchAssets)
			{
				if (Asset.AssetName.ToString().MatchesWildcard(Name))
				{
					return Asset.GetObjectPathString();
				}
			}
			return FString();
		}

		template <typename T>
		T* Add(int32 Column)
		{
			T* Node = NewObject<T>(Mat, NAME_None, RF_Transactional);
			Node->MaterialExpressionEditorX = Column * 260 - 2600;
			Node->MaterialExpressionEditorY = Row * 130;
			Mat->GetExpressionCollection().AddExpression(Node);
			return Node;
		}

		UMaterialExpression* Coords(float TileMetres)
		{
			const int32 Key = FMath::RoundToInt(TileMetres * 100.f);
			if (UMaterialExpression** Found = CoordsByTile.Find(Key))
			{
				return *Found;
			}
			UMaterialExpressionLandscapeLayerCoords* Node = Add<UMaterialExpressionLandscapeLayerCoords>(0);
			Node->MappingScale = FMath::Max(TileMetres, 0.25f) / QuadMetres;
			CoordsByTile.Add(Key, Node);
			return Node;
		}

		UMaterialExpressionTextureSample* Sample(const FString& TexturePath, float TileMetres, int32 Column)
		{
			const FString Resolved = Resolve(TexturePath);
			UTexture* Texture = Resolved.IsEmpty() ? nullptr : LoadObject<UTexture>(nullptr, *Resolved);
			if (!Texture)
			{
				if (!TexturePath.IsEmpty())
				{
					UE_LOG(LogDLWorldMat, Warning, TEXT("Texture not found: %s"), *TexturePath);
					++MissingTextures;
				}
				return nullptr;
			}
			UMaterialExpressionTextureSample* Node = Add<UMaterialExpressionTextureSample>(Column);
			Node->Texture = Texture;
			Node->AutoSetSampleType();
			Node->SamplerSource = SSM_Wrap_WorldGroupSettings; // shared sampler: the landscape uses many textures
			Node->Coordinates.Connect(0, Coords(TileMetres));
			return Node;
		}

		UMaterialExpression* Scalar(float Value, int32 Column)
		{
			UMaterialExpressionConstant* Node = Add<UMaterialExpressionConstant>(Column);
			Node->R = Value;
			return Node;
		}

		UMaterialExpression* Colour(const FLinearColor& Value, int32 Column)
		{
			UMaterialExpressionConstant3Vector* Node = Add<UMaterialExpressionConstant3Vector>(Column);
			Node->Constant = Value;
			return Node;
		}

		UMaterialExpression* Mul(UMaterialExpression* A, int32 AOut, UMaterialExpression* B, int32 BOut, int32 Column)
		{
			UMaterialExpressionMultiply* Node = Add<UMaterialExpressionMultiply>(Column);
			Node->A.Connect(AOut, A);
			Node->B.Connect(BOut, B);
			return Node;
		}

		UMaterialExpression* Lerp(UMaterialExpression* A, int32 AOut, UMaterialExpression* B, int32 BOut, UMaterialExpression* Alpha, int32 AlphaOut, int32 Column)
		{
			UMaterialExpressionLinearInterpolate* Node = Add<UMaterialExpressionLinearInterpolate>(Column);
			Node->A.Connect(AOut, A);
			Node->B.Connect(BOut, B);
			Node->Alpha.Connect(AlphaOut, Alpha);
			return Node;
		}
	};

	/** One texture set after sampling. Output index 0 is RGB, 1 is the red channel. */
	struct FSurface
	{
		UMaterialExpression* Colour = nullptr;
		UMaterialExpression* Normal = nullptr;
		UMaterialExpression* Rough = nullptr;
		int32 RoughOut = 0;
	};

	FLinearColor ReadColour(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, const FLinearColor& Default)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Obj.IsValid() && Obj->TryGetArrayField(Field, Arr) && Arr->Num() >= 3)
		{
			return FLinearColor((float)(*Arr)[0]->AsNumber(), (float)(*Arr)[1]->AsNumber(), (float)(*Arr)[2]->AsNumber());
		}
		return Default;
	}

	/**
	 * A texture field is one path/name or a list of candidates: the first that loads wins, so a pack texture can be
	 * tried first with an owned one as fallback. Empty (silently skipped) when no candidate loads.
	 */
	FString PickTexture(FGraph& G, const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		FString Single;
		if (Obj->TryGetStringField(Field, Single))
		{
			return Single;
		}
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (Obj->TryGetArrayField(Field, Arr))
		{
			for (const TSharedPtr<FJsonValue>& Candidate : *Arr)
			{
				const FString Path = G.Resolve(Candidate->AsString());
				if (!Path.IsEmpty() && LoadObject<UTexture>(nullptr, *Path))
				{
					return Path;
				}
			}
			UE_LOG(LogDLWorldMat, Display, TEXT("No candidate of \"%s\" loaded (%d tried)"), Field, Arr->Num());
		}
		return FString();
	}

	FSurface MakeSurface(FGraph& G, const TSharedPtr<FJsonObject>& Obj, float DefaultTile)
	{
		FSurface S;
		double Tile = DefaultTile;
		Obj->TryGetNumberField(TEXT("tile_m"), Tile);
		const FString Albedo = PickTexture(G, Obj, TEXT("albedo"));
		const FString Normal = PickTexture(G, Obj, TEXT("normal"));
		const FString Rough = PickTexture(G, Obj, TEXT("roughness"));
		bool bFar = true;
		Obj->TryGetBoolField(TEXT("far"), bFar);
		bFar = bFar && G.FarAlpha && G.FarMul > 1.f;
		double RoughConst = 0.85;
		Obj->TryGetNumberField(TEXT("roughness_const"), RoughConst);
		const FLinearColor Tint = ReadColour(Obj, TEXT("tint"), FLinearColor::White);

		S.Colour = G.Sample(Albedo, (float)Tile, 1);
		if (!S.Colour)
		{
			S.Colour = G.Colour(FLinearColor(0.18f, 0.16f, 0.13f), 1);
		}
		else if (bFar)
		{
			// Distance blend: the same albedo at a much larger tile, faded in with camera distance, so the
			// 4 m repeat does not read as a grid from rooftops and hills. One extra fetch, no new texture.
			if (UMaterialExpression* Far = G.Sample(Albedo, (float)Tile * G.FarMul, 1))
			{
				S.Colour = G.Lerp(S.Colour, 0, Far, 0, G.FarAlpha, 0, 2);
			}
		}
		if (!Tint.Equals(FLinearColor::White, 0.001f))
		{
			S.Colour = G.Mul(S.Colour, 0, G.Colour(Tint, 1), 0, 2);
		}
		S.Normal = G.Sample(Normal, (float)Tile, 1);
		if (!S.Normal)
		{
			S.Normal = G.Colour(FLinearColor(0.f, 0.f, 1.f), 1);
		}
		else if (bFar && G.FarNormalAlpha)
		{
			// Fine normal detail only shimmers far away: fade it toward flat there.
			S.Normal = G.Lerp(S.Normal, 0, G.Colour(FLinearColor(0.f, 0.f, 1.f), 1), 0, G.FarNormalAlpha, 0, 2);
		}
		if (UMaterialExpression* RoughTex = G.Sample(Rough, (float)Tile, 1))
		{
			S.Rough = RoughTex;
			S.RoughOut = 1;
		}
		else
		{
			S.Rough = G.Scalar((float)RoughConst, 1);
		}
		G.Row += 4;
		return S;
	}
}

namespace
{
	/**
	 * Creates or refreshes the ground cover of one region (grass, weeds, clover ...). The engine scatters these
	 * around the camera on its own, so nothing is stored in the map and nothing is loaded far away.
	 */
	/**
	 * 0 inside every town and village of DT_WorldLocations, 1 elsewhere, with a 10 m soft edge. One custom node with the
	 * places baked in as constants; it only runs when ground cover maps are made, never per pixel on screen.
	 */
	UMaterialExpression* MakeTownClearing(FGraph& G)
	{
		const UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/World/DT_WorldLocations.DT_WorldLocations"));
		if (!Table)
		{
			UE_LOG(LogDLWorldMat, Warning, TEXT("DT_WorldLocations not found: ground cover is not cleared in towns."));
			return nullptr;
		}
		FString Code = TEXT("float Keep = 1;\n");
		int32 Count = 0;
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			const FWorldLocationsRow* Row = reinterpret_cast<const FWorldLocationsRow*>(Pair.Value);
			if (Row->Kind != TEXT("Town") && Row->Kind != TEXT("Village"))
			{
				continue;
			}
			// Towns keep their grass outside the walls: clear 82% of the discovery radius (Hearthmere: 205 m, wall at 200 m).
			const float RadiusCm = FMath::Max(Row->DiscoverRadius_m * 0.82f, 40.f) * 100.f;
			Code += FString::Printf(TEXT("Keep *= saturate((distance(P, float2(%d, %d)) - %.0f) / 1000.0);\n"), Row->UE_X_cm, Row->UE_Y_cm, RadiusCm);
			++Count;
		}
		if (Count == 0)
		{
			return nullptr;
		}
		Code += TEXT("return Keep;");
		UMaterialExpressionWorldPosition* World = G.Add<UMaterialExpressionWorldPosition>(5);
		UMaterialExpressionComponentMask* XY = G.Add<UMaterialExpressionComponentMask>(6);
		XY->R = true;
		XY->G = true;
		XY->B = false;
		XY->A = false;
		XY->Input.Connect(0, World);
		UMaterialExpressionCustom* Custom = G.Add<UMaterialExpressionCustom>(7);
		Custom->Code = Code;
		Custom->OutputType = CMOT_Float1;
		Custom->Description = TEXT("Town ground cover clearing");
		Custom->Inputs.Reset();
		FCustomInput& In = Custom->Inputs.AddDefaulted_GetRef();
		In.InputName = TEXT("P");
		In.Input.Connect(0, XY);
		UE_LOG(LogDLWorldMat, Display, TEXT("Ground cover cleared in %d towns and villages"), Count);
		return Custom;
	}

	ULandscapeGrassType* MakeGrassType(const FString& Folder, const FString& LayerName, const TArray<TSharedPtr<FJsonValue>>& Entries, TArray<UPackage*>& OutPackages)
	{
		const FString AssetName = TEXT("LGT_") + LayerName;
		const FString PackagePath = Folder / AssetName;
		ULandscapeGrassType* Grass = LoadObject<ULandscapeGrassType>(nullptr, *(PackagePath + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Grass)
		{
			Grass = NewObject<ULandscapeGrassType>(CreatePackage(*PackagePath), *AssetName, RF_Public | RF_Standalone);
			FAssetRegistryModule::AssetCreated(Grass);
		}
		Grass->GrassVarieties.Reset();
		for (const TSharedPtr<FJsonValue>& Value : Entries)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			FString MeshPath;
			if (!Value->TryGetObject(Obj) || !(*Obj)->TryGetStringField(TEXT("mesh"), MeshPath))
			{
				continue;
			}
			UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *MeshPath);
			if (!Mesh)
			{
				UE_LOG(LogDLWorldMat, Warning, TEXT("Ground cover mesh not found: %s"), *MeshPath);
				continue;
			}
			double Density = 200.0, CullMetres = 45.0, ScaleMin = 0.8, ScaleMax = 1.3;
			(*Obj)->TryGetNumberField(TEXT("density"), Density);
			(*Obj)->TryGetNumberField(TEXT("cull_m"), CullMetres);
			(*Obj)->TryGetNumberField(TEXT("scale_min"), ScaleMin);
			(*Obj)->TryGetNumberField(TEXT("scale_max"), ScaleMax);
			// Grass v2 (8 Dec 2026), all optional, old json keeps the old look:
			//   start_cull_m  where the dithered fade-out starts (default 70% of cull_m; the M_DL_Grass material reads
			//                 PerInstanceFadeAmount, so tufts dissolve and sink instead of popping)
			//   wpo_m         wind/snow sway stops beyond this distance (default 30 m; far bands use 0 = no WPO at all)
			//   contact_shadow  screen-space contact shadow (cheap grounding, default off)
			//   min_lod       first LOD drawn (far bands use their low-poly LOD only)
			double StartCullMetres = CullMetres * 0.7, WpoMetres = 30.0;
			double MinLod = -1.0;
			bool bContactShadow = false;
			(*Obj)->TryGetNumberField(TEXT("start_cull_m"), StartCullMetres);
			(*Obj)->TryGetNumberField(TEXT("wpo_m"), WpoMetres);
			(*Obj)->TryGetNumberField(TEXT("min_lod"), MinLod);
			(*Obj)->TryGetBoolField(TEXT("contact_shadow"), bContactShadow);
			StartCullMetres = FMath::Clamp(StartCullMetres, 0.0, CullMetres);

			FGrassVariety& Variety = Grass->GrassVarieties.AddDefaulted_GetRef();
			Variety.GrassMesh = Mesh;
			FString MaterialPath;
			if ((*Obj)->TryGetStringField(TEXT("material"), MaterialPath))
			{
				// Recolour (autumn, ash ...) without a second mesh.
				if (UMaterialInterface* Override = LoadObject<UMaterialInterface>(nullptr, *MaterialPath))
				{
					Variety.OverrideMaterials.Add(Override);
				}
			}
			Variety.GrassDensity.Default = (float)Density;
			Variety.EndCullDistance.Default = FMath::RoundToInt(CullMetres * 100.0);
			Variety.StartCullDistance.Default = FMath::RoundToInt(StartCullMetres * 100.0);
			Variety.MinLOD = FMath::RoundToInt(MinLod);
			Variety.Scaling = EGrassScaling::Uniform;
			Variety.ScaleX = FFloatInterval((float)ScaleMin, (float)ScaleMax);
			Variety.RandomRotation = true;
			Variety.AlignToSurface = true;
			Variety.bUseGrid = true;
			Variety.PlacementJitter = 1.f;
			// Performance rules: ground cover casts no shadows and takes no decals.
			Variety.bCastDynamicShadow = false;
			Variety.bCastContactShadow = bContactShadow; // screen-space only, no shadow map cost
			Variety.bReceivesDecals = false;
			Variety.bAffectDistanceFieldLighting = false;
			// No wind animation beyond wpo_m (default 30 m). 0 turns WPO off for the variety.
			Variety.InstanceWorldPositionOffsetDisableDistance = WpoMetres <= 0.0 ? 1u : static_cast<uint32>(FMath::RoundToInt(WpoMetres * 100.0));
		}
		Grass->MarkPackageDirty();
		OutPackages.AddUnique(Grass->GetPackage());
		return Grass->GrassVarieties.Num() > 0 ? Grass : nullptr;
	}
}

UMaterial* UDLLandscapeMaterialLibrary::BuildLandscapeMaterial(const FString& MaterialAssetPath, const FString& ConfigJsonPath)
{
	FString JsonText;
	if (!FFileHelper::LoadFileToString(JsonText, *ConfigJsonPath))
	{
		UE_LOG(LogDLWorldMat, Error, TEXT("Cannot read %s"), *ConfigJsonPath);
		return nullptr;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonText), Root) || !Root.IsValid())
	{
		UE_LOG(LogDLWorldMat, Error, TEXT("Bad JSON in %s"), *ConfigJsonPath);
		return nullptr;
	}

	// Create the asset, or reuse it and wipe its graph.
	const FString AssetName = FPackageName::GetLongPackageAssetName(MaterialAssetPath);
	UMaterial* Mat = LoadObject<UMaterial>(nullptr, *(MaterialAssetPath + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
	const bool bNew = Mat == nullptr;
	if (bNew)
	{
		UPackage* Package = CreatePackage(*MaterialAssetPath);
		Mat = NewObject<UMaterial>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Mat);
	}
	Mat->PreEditChange(nullptr);
	Mat->GetExpressionCollection().Empty();
	UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
	Out->BaseColor = FColorMaterialInput();
	Out->Normal = FVectorMaterialInput();
	Out->Roughness = FScalarMaterialInput();
	Out->Specular = FScalarMaterialInput();
	Out->EmissiveColor = FColorMaterialInput();

	FGraph G;
	G.Mat = Mat;

	double NearTile = 4.0, MacroTile = 120.0, SlopeThreshold = 0.72, SlopeSharpness = 8.0, MacroMin = 0.72, MacroMax = 1.12, Specular = 0.3;
	Root->TryGetNumberField(TEXT("near_tile_m"), NearTile);
	Root->TryGetNumberField(TEXT("macro_tile_m"), MacroTile);
	Root->TryGetNumberField(TEXT("slope_threshold"), SlopeThreshold);
	Root->TryGetNumberField(TEXT("slope_sharpness"), SlopeSharpness);
	Root->TryGetNumberField(TEXT("macro_min"), MacroMin);
	Root->TryGetNumberField(TEXT("macro_max"), MacroMax);
	Root->TryGetNumberField(TEXT("specular"), Specular);

	// Slope mask shared by every layer: 0 on flat ground, 1 on cliffs. saturate((threshold - normal.z) * sharpness)
	UMaterialExpressionVertexNormalWS* VertexNormal = G.Add<UMaterialExpressionVertexNormalWS>(0);
	UMaterialExpressionComponentMask* NormalZ = G.Add<UMaterialExpressionComponentMask>(1);
	NormalZ->Input.Connect(0, VertexNormal);
	NormalZ->R = false; NormalZ->G = false; NormalZ->B = true; NormalZ->A = false;
	UMaterialExpressionSubtract* SlopeDiff = G.Add<UMaterialExpressionSubtract>(2);
	SlopeDiff->A.Connect(0, G.Scalar((float)SlopeThreshold, 1));
	SlopeDiff->B.Connect(0, NormalZ);
	UMaterialExpressionSaturate* Slope = G.Add<UMaterialExpressionSaturate>(4);
	Slope->Input.Connect(0, G.Mul(SlopeDiff, 0, G.Scalar((float)SlopeSharpness, 2), 0, 3));
	G.Row += 3;

	Root->TryGetStringField(TEXT("asset_search_root"), G.SearchRoot);

	// Distance blend (optional): FarAlpha = saturate((distance(camera, pixel) - near) / (far - near)). Every surface
	// then mixes in its albedo at tile * far_tile_multiplier and flattens its normal by normal_fade far away.
	const TSharedPtr<FJsonObject>* DistObj = nullptr;
	if (Root->TryGetObjectField(TEXT("distance_blend"), DistObj))
	{
		double FarMul = 4.0, NearM = 15.0, FarM = 60.0, NormalFade = 0.6;
		(*DistObj)->TryGetNumberField(TEXT("far_tile_multiplier"), FarMul);
		(*DistObj)->TryGetNumberField(TEXT("near_m"), NearM);
		(*DistObj)->TryGetNumberField(TEXT("far_m"), FarM);
		(*DistObj)->TryGetNumberField(TEXT("normal_fade"), NormalFade);
		UMaterialExpressionDistance* Dist = G.Add<UMaterialExpressionDistance>(1);
		Dist->A.Connect(0, G.Add<UMaterialExpressionWorldPosition>(0));
		Dist->B.Connect(0, G.Add<UMaterialExpressionCameraPositionWS>(0));
		UMaterialExpressionSubtract* DistNear = G.Add<UMaterialExpressionSubtract>(2);
		DistNear->A.Connect(0, Dist);
		DistNear->B.Connect(0, G.Scalar((float)NearM * 100.f, 1));
		const float InvRange = 1.f / FMath::Max((float)(FarM - NearM) * 100.f, 100.f);
		UMaterialExpressionSaturate* FarSat = G.Add<UMaterialExpressionSaturate>(4);
		FarSat->Input.Connect(0, G.Mul(DistNear, 0, G.Scalar(InvRange, 2), 0, 3));
		G.FarAlpha = FarSat;
		G.FarMul = (float)FarMul;
		if (NormalFade > 0.0)
		{
			G.FarNormalAlpha = G.Mul(FarSat, 0, G.Scalar((float)FMath::Min(NormalFade, 1.0), 4), 0, 5);
		}
		G.Row += 3;
		UE_LOG(LogDLWorldMat, Display, TEXT("Distance blend on: x%.1f tile from %.0f m to %.0f m"), FarMul, NearM, FarM);
	}

	// Rock sets, shared between the layers that name them.
	TMap<FString, FSurface> Rocks;
	const TSharedPtr<FJsonObject>* RocksObj = nullptr;
	if (Root->TryGetObjectField(TEXT("rocks"), RocksObj))
	{
		for (const auto& Pair : (*RocksObj)->Values)
		{
			if (const TSharedPtr<FJsonObject>* RockObj = nullptr; Pair.Value->TryGetObject(RockObj))
			{
				Rocks.Add(FString(Pair.Key), MakeSurface(G, *RockObj, 8.f));
			}
		}
	}

	UMaterialExpressionLandscapeLayerBlend* BlendColour = G.Add<UMaterialExpressionLandscapeLayerBlend>(7);
	G.Row += 2;
	UMaterialExpressionLandscapeLayerBlend* BlendNormal = G.Add<UMaterialExpressionLandscapeLayerBlend>(7);
	G.Row += 2;
	UMaterialExpressionLandscapeLayerBlend* BlendRough = G.Add<UMaterialExpressionLandscapeLayerBlend>(7);
	G.Row += 2;

	const TArray<TSharedPtr<FJsonValue>>* LayersArr = nullptr;
	if (!Root->TryGetArrayField(TEXT("layers"), LayersArr) || LayersArr->Num() == 0)
	{
		UE_LOG(LogDLWorldMat, Error, TEXT("No layers in %s"), *ConfigJsonPath);
		return nullptr;
	}
	// Ground cover: one grass type per region that asks for it, thinned out on slopes.
	FString GrassFolder = TEXT("/Game/World/Landscape/Grass");
	UMaterialExpressionLandscapeGrassOutput* GrassOutput = nullptr;
	UMaterialExpressionOneMinus* FlatGround = nullptr;
	UMaterialExpression* GrassMask = nullptr;
	TArray<UPackage*> PackagesToSave;

	// Water bed: a non-blended layer painted by carve_water.py under rivers and lakes. Wet mud and gravel there, and no
	// ground cover, so grass does not grow on the lake floor.
	const TSharedPtr<FJsonObject>* BedObj = nullptr;
	UMaterialExpressionLandscapeLayerSample* BedWeight = nullptr;
	UMaterialExpressionOneMinus* NotBed = nullptr;
	if (Root->TryGetObjectField(TEXT("bed"), BedObj))
	{
		FString BedLayer = TEXT("WaterBed");
		(*BedObj)->TryGetStringField(TEXT("name"), BedLayer);
		BedWeight = G.Add<UMaterialExpressionLandscapeLayerSample>(5);
		BedWeight->ParameterName = FName(*BedLayer);
		BedWeight->PreviewWeight = 0.f;
		NotBed = G.Add<UMaterialExpressionOneMinus>(6);
		NotBed->Input.Connect(0, BedWeight);
	}

	// Town ground (Whitie 6 Dec 2026: "the ground in the city is just a brownish repeated texture, i want it natural").
	// Its own non-blended layer, painted by Tools/paint_bare_ground.py (Saved/WorldBake/TownGroundMask.png) under
	// streets, building footprints, squares, worn verges and yard mud. Until now towns shared the river bed layer, so
	// every town floor was one wet-mud texture. Optional: without "town_ground" in the json nothing changes.
	const TSharedPtr<FJsonObject>* TownObj = nullptr;
	UMaterialExpressionLandscapeLayerSample* TownWeight = nullptr;
	UMaterialExpressionOneMinus* NotTown = nullptr;
	if (Root->TryGetObjectField(TEXT("town_ground"), TownObj))
	{
		FString TownLayer = TEXT("TownGround");
		(*TownObj)->TryGetStringField(TEXT("name"), TownLayer);
		TownWeight = G.Add<UMaterialExpressionLandscapeLayerSample>(5);
		TownWeight->ParameterName = FName(*TownLayer);
		TownWeight->PreviewWeight = 0.f;
		NotTown = G.Add<UMaterialExpressionOneMinus>(6);
		NotTown->Input.Connect(0, TownWeight);
	}

	// Ground cover output and the mask every grass type shares: flat ground, outside streets/footprints (TownGround) or
	// outside towns, never on river beds. Made once, on first use.
	auto EnsureGrassOutput = [&]() -> UMaterialExpressionLandscapeGrassOutput*
	{
		UMaterialExpressionLandscapeGrassOutput* NewOutput = G.Add<UMaterialExpressionLandscapeGrassOutput>(9);
		NewOutput->GrassTypes.Reset();
		FlatGround = G.Add<UMaterialExpressionOneMinus>(6);
		FlatGround->Input.Connect(0, Slope);
		GrassMask = FlatGround;
		if (NotTown)
		{
			// Town ground layer: grass grows in the yards and gardens between the houses and thins out on worn
			// ground; none on streets, squares or under buildings (painted at full weight there).
			GrassMask = G.Mul(FlatGround, 0, NotTown, 0, 7);
		}
		// No ground cover inside towns: the town floors and streets would have grass poking through.
		else if (UMaterialExpression* Towns = MakeTownClearing(G))
		{
			GrassMask = G.Mul(FlatGround, 0, Towns, 0, 7);
		}
		if (NotBed)
		{
			GrassMask = G.Mul(GrassMask, 0, NotBed, 0, 7);
		}
		return NewOutput;
	};

	int32 LayerCount = 0;
	for (const TSharedPtr<FJsonValue>& Value : *LayersArr)
	{
		const TSharedPtr<FJsonObject>* LayerObj = nullptr;
		FString Name;
		if (!Value->TryGetObject(LayerObj) || !(*LayerObj)->TryGetStringField(TEXT("name"), Name))
		{
			continue;
		}
		FSurface Ground = MakeSurface(G, *LayerObj, (float)NearTile);
		FString RockName;
		const FSurface* Rock = (*LayerObj)->TryGetStringField(TEXT("rock"), RockName) ? Rocks.Find(RockName) : nullptr;
		if (!RockName.IsEmpty() && !Rock)
		{
			UE_LOG(LogDLWorldMat, Warning, TEXT("Layer %s names an unknown rock set '%s'"), *Name, *RockName);
		}
		UMaterialExpression* Colour = Ground.Colour;
		UMaterialExpression* Normal = Ground.Normal;
		UMaterialExpression* Rough = Ground.Rough;
		int32 RoughOut = Ground.RoughOut;
		if (Rock)
		{
			Colour = G.Lerp(Ground.Colour, 0, Rock->Colour, 0, Slope, 0, 5);
			Normal = G.Lerp(Ground.Normal, 0, Rock->Normal, 0, Slope, 0, 5);
			Rough = G.Lerp(Ground.Rough, Ground.RoughOut, Rock->Rough, Rock->RoughOut, Slope, 0, 5);
			RoughOut = 0;
			G.Row += 1;
		}

		auto AddLayer = [&](UMaterialExpressionLandscapeLayerBlend* Blend, UMaterialExpression* Input, int32 OutputIndex)
		{
			FLayerBlendInput& L = Blend->Layers.AddDefaulted_GetRef();
			L.LayerName = FName(*Name);
			L.BlendType = LB_WeightBlend;
			L.PreviewWeight = LayerCount == 0 ? 1.f : 0.f;
			L.LayerInput.Connect(OutputIndex, Input);
		};
		AddLayer(BlendColour, Colour, 0);
		AddLayer(BlendNormal, Normal, 0);
		AddLayer(BlendRough, Rough, RoughOut);
		++LayerCount;

		const TArray<TSharedPtr<FJsonValue>>* GrassArr = nullptr;
		if ((*LayerObj)->TryGetArrayField(TEXT("grass"), GrassArr) && GrassArr->Num() > 0)
		{
			if (ULandscapeGrassType* GrassType = MakeGrassType(GrassFolder, Name, *GrassArr, PackagesToSave))
			{
				if (!GrassOutput)
				{
					GrassOutput = EnsureGrassOutput();
				}
				UMaterialExpressionLandscapeLayerSample* Weight = G.Add<UMaterialExpressionLandscapeLayerSample>(6);
				Weight->ParameterName = FName(*Name);
				Weight->PreviewWeight = 0.f;
				FGrassInput& Input = GrassOutput->GrassTypes.Emplace_GetRef(FName(*Name));
				Input.GrassType = GrassType;
				Input.Input.Connect(0, G.Mul(Weight, 0, GrassMask, 0, 8));
				G.Row += 1;
			}
		}

		// Grass v2 (8 Dec 2026): extra ground cover sets per region, each its own grass type LGT_<Layer>_<Set>, grown
		// only where a low-frequency noise says so: meadow patches of tall grass and flowers, clover drifts, a sparse
		// far band. json "grass_sets": [{"name", "patch": {"tile_m", "threshold", "sharpness", "channel" 1-3,
		// "invert"}, "grass": [...same entries as "grass"...]}]. Without "patch" the set grows wherever the layer does.
		// The noise only runs when grass maps are generated, never per pixel on screen.
		const TArray<TSharedPtr<FJsonValue>>* SetsArr = nullptr;
		if ((*LayerObj)->TryGetArrayField(TEXT("grass_sets"), SetsArr))
		{
			for (const TSharedPtr<FJsonValue>& SetValue : *SetsArr)
			{
				const TSharedPtr<FJsonObject>* SetObj = nullptr;
				FString SetName;
				const TArray<TSharedPtr<FJsonValue>>* SetGrass = nullptr;
				if (!SetValue->TryGetObject(SetObj) || !(*SetObj)->TryGetStringField(TEXT("name"), SetName)
					|| !(*SetObj)->TryGetArrayField(TEXT("grass"), SetGrass) || SetGrass->Num() == 0)
				{
					continue;
				}
				ULandscapeGrassType* SetType = MakeGrassType(GrassFolder, Name + TEXT("_") + SetName, *SetGrass, PackagesToSave);
				if (!SetType)
				{
					continue;
				}
				if (!GrassOutput)
				{
					GrassOutput = EnsureGrassOutput();
				}
				UMaterialExpressionLandscapeLayerSample* Weight = G.Add<UMaterialExpressionLandscapeLayerSample>(6);
				Weight->ParameterName = FName(*Name);
				Weight->PreviewWeight = 0.f;
				UMaterialExpression* SetMask = G.Mul(Weight, 0, GrassMask, 0, 8);
				const TSharedPtr<FJsonObject>* PatchObj = nullptr;
				if ((*SetObj)->TryGetObjectField(TEXT("patch"), PatchObj))
				{
					double PatchTile = 40.0, Threshold = 0.5, Sharpness = 4.0, Channel = 1.0;
					bool bInvert = false;
					(*PatchObj)->TryGetNumberField(TEXT("tile_m"), PatchTile);
					(*PatchObj)->TryGetNumberField(TEXT("threshold"), Threshold);
					(*PatchObj)->TryGetNumberField(TEXT("sharpness"), Sharpness);
					(*PatchObj)->TryGetNumberField(TEXT("channel"), Channel);
					(*PatchObj)->TryGetBoolField(TEXT("invert"), bInvert);
					if (UMaterialExpressionTextureSample* Noise = G.Sample(TEXT("/Engine/EngineMaterials/T_Default_MacroVariation.T_Default_MacroVariation"), (float)PatchTile, 7))
					{
						// saturate((noise - threshold) * sharpness + 0.5), or one minus that
						UMaterialExpressionSubtract* Diff = G.Add<UMaterialExpressionSubtract>(8);
						Diff->A.Connect(FMath::Clamp((int32)Channel, 1, 3), Noise);
						Diff->B.Connect(0, G.Scalar((float)Threshold, 7));
						UMaterialExpressionAdd* Centre = G.Add<UMaterialExpressionAdd>(9);
						Centre->A.Connect(0, G.Mul(Diff, 0, G.Scalar((float)Sharpness, 8), 0, 9));
						Centre->B.Connect(0, G.Scalar(0.5f, 8));
						UMaterialExpressionSaturate* Patch = G.Add<UMaterialExpressionSaturate>(10);
						Patch->Input.Connect(0, Centre);
						UMaterialExpression* PatchMask = Patch;
						if (bInvert)
						{
							UMaterialExpressionOneMinus* Inv = G.Add<UMaterialExpressionOneMinus>(10);
							Inv->Input.Connect(0, Patch);
							PatchMask = Inv;
						}
						SetMask = G.Mul(SetMask, 0, PatchMask, 0, 11);
					}
				}
				FGrassInput& Input = GrassOutput->GrassTypes.Emplace_GetRef(FName(*(Name + TEXT("_") + SetName)));
				Input.GrassType = SetType;
				Input.Input.Connect(0, SetMask);
				G.Row += 2;
				UE_LOG(LogDLWorldMat, Display, TEXT("Ground cover set %s_%s: %d varieties"), *Name, *SetName, SetType->GrassVarieties.Num());
			}
		}
	}

	// Macro variation: one low-frequency fetch that breaks up tiling across kilometres.
	// json "macro_texture" (path, bare name or candidate list) and "macro_channel" (1 R, 2 G, 3 B, 4 A) swap the
	// engine's default variation map for another one; the engine map stays the fallback.
	UMaterialExpression* FinalColour = BlendColour;
	FString MacroPath = PickTexture(G, Root, TEXT("macro_texture"));
	int32 MacroChannel = 1;
	Root->TryGetNumberField(TEXT("macro_channel"), MacroChannel);
	if (MacroPath.IsEmpty())
	{
		MacroPath = TEXT("/Engine/EngineMaterials/T_Default_MacroVariation.T_Default_MacroVariation");
		MacroChannel = 1;
	}
	if (UMaterialExpressionTextureSample* Macro = G.Sample(MacroPath, (float)MacroTile, 7))
	{
		UE_LOG(LogDLWorldMat, Display, TEXT("Macro variation: %s channel %d"), *MacroPath, MacroChannel);
		UMaterialExpressionLinearInterpolate* MacroRange = G.Add<UMaterialExpressionLinearInterpolate>(8);
		MacroRange->ConstA = (float)MacroMin;
		MacroRange->ConstB = (float)MacroMax;
		MacroRange->Alpha.Connect(FMath::Clamp(MacroChannel, 1, 4), Macro);
		FinalColour = G.Mul(BlendColour, 0, MacroRange, 0, 9);
	}
	UMaterialExpression* FinalNormal = BlendNormal;
	UMaterialExpression* FinalRough = BlendRough;
	G.Row += 2;

	// Overlays on every region, so the ground is never one texture: "patches" of a second surface (dirt, gravel, moss)
	// where a low-frequency noise is high on flat ground, and "height" surfaces (snow) above a world height, thinning
	// on steep rock. Each costs three texture fetches plus one noise fetch.
	const TArray<TSharedPtr<FJsonValue>>* OverlayArr = nullptr;
	if (Root->TryGetArrayField(TEXT("overlays"), OverlayArr))
	{
		UMaterialExpressionOneMinus* NotSteep = G.Add<UMaterialExpressionOneMinus>(6);
		NotSteep->Input.Connect(0, Slope);
		for (const TSharedPtr<FJsonValue>& Value : *OverlayArr)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			FString Kind;
			if (!Value->TryGetObject(Obj) || !(*Obj)->TryGetStringField(TEXT("kind"), Kind))
			{
				continue;
			}
			const FSurface Surface = MakeSurface(G, *Obj, (float)NearTile);
			double NoiseTile = 60.0, Threshold = 0.55, Sharpness = 6.0, Strength = 1.0;
			(*Obj)->TryGetNumberField(TEXT("noise_tile_m"), NoiseTile);
			(*Obj)->TryGetNumberField(TEXT("threshold"), Threshold);
			(*Obj)->TryGetNumberField(TEXT("sharpness"), Sharpness);
			(*Obj)->TryGetNumberField(TEXT("strength"), Strength);
			UMaterialExpressionTextureSample* Noise = G.Sample(TEXT("/Engine/EngineMaterials/T_Default_MacroVariation.T_Default_MacroVariation"), (float)NoiseTile, 7);
			if (!Noise)
			{
				continue;
			}
			UMaterialExpression* Mask = nullptr;
			if (Kind == TEXT("patches"))
			{
				// saturate((noise.g - threshold) * sharpness) * (1 - slope) * strength
				UMaterialExpressionSubtract* Diff = G.Add<UMaterialExpressionSubtract>(8);
				Diff->A.Connect(2, Noise);
				Diff->B.Connect(0, G.Scalar((float)Threshold, 7));
				UMaterialExpressionSaturate* Sat = G.Add<UMaterialExpressionSaturate>(9);
				Sat->Input.Connect(0, G.Mul(Diff, 0, G.Scalar((float)Sharpness, 8), 0, 9));
				Mask = G.Mul(G.Mul(Sat, 0, NotSteep, 0, 10), 0, G.Scalar((float)Strength, 9), 0, 10);
			}
			else if (Kind == TEXT("height"))
			{
				// saturate((z - start + noise * jitter) / fade) * lerp(1, 1 - slope, steep_clear) * strength
				double StartM = 650.0, FadeM = 80.0, JitterM = 60.0, SteepClear = 0.75;
				(*Obj)->TryGetNumberField(TEXT("start_m"), StartM);
				(*Obj)->TryGetNumberField(TEXT("fade_m"), FadeM);
				(*Obj)->TryGetNumberField(TEXT("jitter_m"), JitterM);
				(*Obj)->TryGetNumberField(TEXT("steep_clear"), SteepClear);
				UMaterialExpressionWorldPosition* World = G.Add<UMaterialExpressionWorldPosition>(7);
				UMaterialExpressionComponentMask* WZ = G.Add<UMaterialExpressionComponentMask>(8);
				WZ->R = false; WZ->G = false; WZ->B = true; WZ->A = false;
				WZ->Input.Connect(0, World);
				UMaterialExpressionAdd* Raised = G.Add<UMaterialExpressionAdd>(9);
				Raised->A.Connect(0, WZ);
				Raised->B.Connect(0, G.Mul(Noise, 2, G.Scalar((float)(JitterM * 100.0), 8), 0, 9));
				UMaterialExpressionSubtract* Above = G.Add<UMaterialExpressionSubtract>(10);
				Above->A.Connect(0, Raised);
				Above->B.Connect(0, G.Scalar((float)(StartM * 100.0), 9));
				UMaterialExpressionSaturate* Sat = G.Add<UMaterialExpressionSaturate>(11);
				Sat->Input.Connect(0, G.Mul(Above, 0, G.Scalar((float)(1.0 / FMath::Max(FadeM * 100.0, 1.0)), 10), 0, 11));
				UMaterialExpression* Steep = G.Lerp(G.Scalar(1.f, 10), 0, NotSteep, 0, G.Scalar((float)SteepClear, 10), 0, 11);
				Mask = G.Mul(G.Mul(Sat, 0, Steep, 0, 12), 0, G.Scalar((float)Strength, 11), 0, 12);
			}
			if (!Mask)
			{
				continue;
			}
			FinalColour = G.Lerp(FinalColour, 0, Surface.Colour, 0, Mask, 0, 13);
			FinalNormal = G.Lerp(FinalNormal, 0, Surface.Normal, 0, Mask, 0, 13);
			FinalRough = G.Lerp(FinalRough, 0, Surface.Rough, Surface.RoughOut, Mask, 0, 13);
			G.Row += 3;
			UE_LOG(LogDLWorldMat, Display, TEXT("Overlay %s added"), *Kind);
		}
	}

	// Town ground surface: trampled earth with patches of gravel and grassy soil, colour varied over tens of metres,
	// and a ragged edge so the region's own ground (grass) shows through in less trodden spots instead of a ruled line.
	// Around it the region ground is darkened a little where the mask fades out (trodden grass).
	if (TownWeight)
	{
		double EdgeTile = 7.0, PatchTile = 23.0, VarTile = 41.0, EdgeNoise = 0.6, EdgeSharpness = 2.5;
		double PatchThreshold = 0.5, PatchSharpness = 4.0, VarMin = 0.85, VarMax = 1.1, Worn = 0.82;
		(*TownObj)->TryGetNumberField(TEXT("edge_noise_tile_m"), EdgeTile);
		(*TownObj)->TryGetNumberField(TEXT("patch_noise_tile_m"), PatchTile);
		(*TownObj)->TryGetNumberField(TEXT("variation_tile_m"), VarTile);
		(*TownObj)->TryGetNumberField(TEXT("edge_noise"), EdgeNoise);
		(*TownObj)->TryGetNumberField(TEXT("edge_sharpness"), EdgeSharpness);
		(*TownObj)->TryGetNumberField(TEXT("patch_threshold"), PatchThreshold);
		(*TownObj)->TryGetNumberField(TEXT("patch_sharpness"), PatchSharpness);
		(*TownObj)->TryGetNumberField(TEXT("variation_min"), VarMin);
		(*TownObj)->TryGetNumberField(TEXT("variation_max"), VarMax);
		(*TownObj)->TryGetNumberField(TEXT("worn_tint"), Worn);
		const TSharedPtr<FJsonObject>* BaseObj = nullptr;
		const TSharedPtr<FJsonObject>* PatchObj = nullptr;
		const TCHAR* TownNoisePath = TEXT("/Engine/EngineMaterials/T_Default_MacroVariation.T_Default_MacroVariation");
		UMaterialExpressionTextureSample* EdgeN = G.Sample(TownNoisePath, (float)EdgeTile, 7);
		UMaterialExpressionTextureSample* PatchN = G.Sample(TownNoisePath, (float)PatchTile, 7);
		UMaterialExpressionTextureSample* VarN = G.Sample(TownNoisePath, (float)VarTile, 7);
		if ((*TownObj)->TryGetObjectField(TEXT("base"), BaseObj) && EdgeN && PatchN && VarN)
		{
			const FSurface Base = MakeSurface(G, *BaseObj, (float)NearTile);
			UMaterialExpression* TColour = Base.Colour;
			UMaterialExpression* TNormal = Base.Normal;
			UMaterialExpression* TRough = Base.Rough;
			int32 TRoughOut = Base.RoughOut;
			if ((*TownObj)->TryGetObjectField(TEXT("patch"), PatchObj))
			{
				const FSurface Patch = MakeSurface(G, *PatchObj, (float)NearTile);
				// saturate((noise.g - threshold) * sharpness)
				UMaterialExpressionSubtract* PDiff = G.Add<UMaterialExpressionSubtract>(8);
				PDiff->A.Connect(2, PatchN);
				PDiff->B.Connect(0, G.Scalar((float)PatchThreshold, 7));
				UMaterialExpressionSaturate* PMask = G.Add<UMaterialExpressionSaturate>(9);
				PMask->Input.Connect(0, G.Mul(PDiff, 0, G.Scalar((float)PatchSharpness, 8), 0, 9));
				TColour = G.Lerp(Base.Colour, 0, Patch.Colour, 0, PMask, 0, 10);
				TNormal = G.Lerp(Base.Normal, 0, Patch.Normal, 0, PMask, 0, 10);
				TRough = G.Lerp(Base.Rough, Base.RoughOut, Patch.Rough, Patch.RoughOut, PMask, 0, 10);
				TRoughOut = 0;
				G.Row += 2;
			}
			// Colour variation: lerp(min, max, noise.b) over tens of metres, so no two yards read the same.
			UMaterialExpressionLinearInterpolate* VarRange = G.Add<UMaterialExpressionLinearInterpolate>(8);
			VarRange->ConstA = (float)VarMin;
			VarRange->ConstB = (float)VarMax;
			VarRange->Alpha.Connect(3, VarN);
			TColour = G.Mul(TColour, 0, VarRange, 0, 11);
			// Ragged edge: saturate((weight - noise.r * edge_noise) * edge_sharpness). Full weight (streets, floors)
			// stays 1; the faint verge and yard paint turns into broken patches of bare earth.
			UMaterialExpressionSubtract* EDiff = G.Add<UMaterialExpressionSubtract>(8);
			EDiff->A.Connect(0, TownWeight);
			EDiff->B.Connect(0, G.Mul(EdgeN, 1, G.Scalar((float)EdgeNoise, 7), 0, 8));
			UMaterialExpressionSaturate* Ragged = G.Add<UMaterialExpressionSaturate>(10);
			Ragged->Input.Connect(0, G.Mul(EDiff, 0, G.Scalar((float)EdgeSharpness, 9), 0, 10));
			// Trodden region ground around it: colour * lerp(1, worn, weight).
			UMaterialExpression* WornMul = G.Lerp(G.Scalar(1.f, 10), 0, G.Scalar((float)Worn, 10), 0, TownWeight, 0, 11);
			FinalColour = G.Mul(FinalColour, 0, WornMul, 0, 12);
			FinalColour = G.Lerp(FinalColour, 0, TColour, 0, Ragged, 0, 13);
			FinalNormal = G.Lerp(FinalNormal, 0, TNormal, 0, Ragged, 0, 13);
			FinalRough = G.Lerp(FinalRough, 0, TRough, TRoughOut, Ragged, 0, 13);
			G.Row += 3;

			// Existing grass types (json "verge_grass_types": asset paths or bare names, e.g. a pack's pebbles and
			// tufts) on the ragged band where trodden ground meets grass: saturate(ragged * (1 - ragged) * 4) on flat
			// ground. Streets (ragged 1) and untouched ground (0) get none.
			const TArray<TSharedPtr<FJsonValue>>* VergeArr = nullptr;
			if ((*TownObj)->TryGetArrayField(TEXT("verge_grass_types"), VergeArr) && VergeArr->Num() > 0)
			{
				UMaterialExpressionOneMinus* NotRagged = G.Add<UMaterialExpressionOneMinus>(11);
				NotRagged->Input.Connect(0, Ragged);
				UMaterialExpressionOneMinus* VergeFlat = G.Add<UMaterialExpressionOneMinus>(11);
				VergeFlat->Input.Connect(0, Slope);
				UMaterialExpressionSaturate* Band = G.Add<UMaterialExpressionSaturate>(13);
				Band->Input.Connect(0, G.Mul(G.Mul(Ragged, 0, NotRagged, 0, 12), 0, G.Scalar(4.f, 12), 0, 13));
				UMaterialExpression* VergeMask = G.Mul(Band, 0, VergeFlat, 0, 14);
				if (NotBed)
				{
					VergeMask = G.Mul(VergeMask, 0, NotBed, 0, 14);
				}
				for (const TSharedPtr<FJsonValue>& Entry : *VergeArr)
				{
					const FString Path = G.Resolve(Entry->AsString());
					ULandscapeGrassType* GrassType = Path.IsEmpty() ? nullptr : LoadObject<ULandscapeGrassType>(nullptr, *Path);
					if (!GrassType)
					{
						UE_LOG(LogDLWorldMat, Warning, TEXT("Verge grass type not found: %s"), *Entry->AsString());
						continue;
					}
					if (!GrassOutput)
					{
						GrassOutput = G.Add<UMaterialExpressionLandscapeGrassOutput>(9);
						GrassOutput->GrassTypes.Reset();
					}
					FGrassInput& Input = GrassOutput->GrassTypes.Emplace_GetRef(FName(*(TEXT("TownVerge_") + GrassType->GetName())));
					Input.GrassType = GrassType;
					Input.Input.Connect(0, VergeMask);
					UE_LOG(LogDLWorldMat, Display, TEXT("Town verge ground cover: %s"), *Path);
				}
				G.Row += 2;
			}
			UE_LOG(LogDLWorldMat, Display, TEXT("Town ground layer added"));
		}
		else
		{
			UE_LOG(LogDLWorldMat, Warning, TEXT("town_ground needs a \"base\" surface and the macro noise texture: layer left plain"));
		}
	}

	if (BedWeight)
	{
		const FSurface Bed = MakeSurface(G, *BedObj, (float)NearTile);
		FinalColour = G.Lerp(FinalColour, 0, Bed.Colour, 0, BedWeight, 0, 10);
		FinalNormal = G.Lerp(FinalNormal, 0, Bed.Normal, 0, BedWeight, 0, 10);
		FinalRough = G.Lerp(FinalRough, 0, Bed.Rough, Bed.RoughOut, BedWeight, 0, 10);
		G.Row += 3;
		UE_LOG(LogDLWorldMat, Display, TEXT("Water bed layer added"));
	}

	// Void blight overlay: painted on top of any region, with emissive veins kept low enough for HDR displays.
	const TSharedPtr<FJsonObject>* VoidObj = nullptr;
	if (Root->TryGetObjectField(TEXT("void"), VoidObj))
	{
		FString VoidLayer = TEXT("VoidBlight");
		(*VoidObj)->TryGetStringField(TEXT("name"), VoidLayer);
		double VeinLevel = 0.22, VeinSharpness = 6.0;
		(*VoidObj)->TryGetNumberField(TEXT("vein_level"), VeinLevel);
		(*VoidObj)->TryGetNumberField(TEXT("vein_sharpness"), VeinSharpness);
		const FLinearColor Emissive = ReadColour(*VoidObj, TEXT("emissive"), FLinearColor(0.9f, 0.15f, 1.6f));

		UMaterialExpressionLandscapeLayerSample* Weight = G.Add<UMaterialExpressionLandscapeLayerSample>(6);
		Weight->ParameterName = FName(*VoidLayer);
		Weight->PreviewWeight = 0.f;
		const FSurface Void = MakeSurface(G, *VoidObj, (float)NearTile);

		FinalColour = G.Lerp(FinalColour, 0, Void.Colour, 0, Weight, 0, 10);
		FinalNormal = G.Lerp(FinalNormal, 0, Void.Normal, 0, Weight, 0, 10);
		FinalRough = G.Lerp(FinalRough, 0, Void.Rough, Void.RoughOut, Weight, 0, 10);

		// Veins glow where the blight albedo is darkest: saturate((level - albedo.r) * sharpness) * colour * weight
		UMaterialExpressionSubtract* VeinDiff = G.Add<UMaterialExpressionSubtract>(7);
		VeinDiff->A.Connect(0, G.Scalar((float)VeinLevel, 6));
		VeinDiff->B.Connect(1, Void.Colour);
		UMaterialExpressionSaturate* Vein = G.Add<UMaterialExpressionSaturate>(9);
		Vein->Input.Connect(0, G.Mul(VeinDiff, 0, G.Scalar((float)VeinSharpness, 7), 0, 8));
		UMaterialExpression* Glow = G.Mul(G.Mul(Vein, 0, G.Colour(Emissive, 9), 0, 10), 0, Weight, 0, 11);
		Out->EmissiveColor.Connect(0, Glow);
	}

	// cook_materials (8 Dec 2026): Unreal compiles at most 32 Landscape Grass outputs in one material. Past that the
	// material fails in the cook and the packaged game draws the whole landscape with the default checkerboard (the
	// editor under -nullrhi never compiles it, so nothing showed here). Keep the first 32 and fail the run loudly.
	constexpr int32 MaxGrassOutputs = 32;
	int32 GrassOverflow = 0;
	if (GrassOutput && GrassOutput->GrassTypes.Num() > MaxGrassOutputs)
	{
		GrassOverflow = GrassOutput->GrassTypes.Num() - MaxGrassOutputs;
		for (int32 i = MaxGrassOutputs; i < GrassOutput->GrassTypes.Num(); ++i)
		{
			UE_LOG(LogDLWorldMat, Error, TEXT("Too many ground cover types (%d, limit %d): dropped %s. Merge grass_sets in the json."),
				GrassOutput->GrassTypes.Num(), MaxGrassOutputs, *GrassOutput->GrassTypes[i].Name.ToString());
		}
		GrassOutput->GrassTypes.SetNum(MaxGrassOutputs);
	}

	Out->BaseColor.Connect(0, FinalColour);
	Out->Normal.Connect(0, FinalNormal);
	Out->Roughness.Connect(0, FinalRough);
	Out->Specular.Connect(0, G.Scalar((float)Specular, 11));

	Mat->PostEditChange();
	Mat->MarkPackageDirty();
	FAssetCompilingManager::Get().FinishAllCompilation();

	int32 ErrorCount = 0;
	if (FMaterialResource* Resource = Mat->GetMaterialResource(GMaxRHIShaderPlatform))
	{
		Resource->FinishCompilation();
		for (const FString& Error : Resource->GetCompileErrors())
		{
			UE_LOG(LogDLWorldMat, Error, TEXT("Material compile error: %s"), *Error);
			++ErrorCount;
		}
	}

	PackagesToSave.Add(Mat->GetPackage());
	const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, false);
	UE_LOG(LogDLWorldMat, Display, TEXT("%s %s: %d layers, %d with ground cover, %d rock sets, %d nodes, %d missing textures, %d compile errors, saved=%d"),
		bNew ? TEXT("Created") : TEXT("Rebuilt"), *MaterialAssetPath, LayerCount, GrassOutput ? GrassOutput->GrassTypes.Num() : 0, Rocks.Num(),
		Mat->GetExpressionCollection().Expressions.Num(), G.MissingTextures, ErrorCount, bSaved ? 1 : 0);
	return (bSaved && ErrorCount == 0 && GrassOverflow == 0) ? Mat : nullptr;
}

int32 UDLLandscapeMaterialCommandlet::Main(const FString& Params)
{
	FString MaterialPath = TEXT("/Game/World/Landscape/M_DL_Landscape");
	FString Config;
	FParse::Value(*Params, TEXT("Material="), MaterialPath);
	FParse::Value(*Params, TEXT("Config="), Config);
	if (Config.IsEmpty())
	{
		UE_LOG(LogDLWorldMat, Error, TEXT("-Config=<json> is required."));
		return 2;
	}
	const bool bOk = UDLLandscapeMaterialLibrary::BuildLandscapeMaterial(MaterialPath, Config) != nullptr;
	UE_LOG(LogDLWorldMat, Display, TEXT("DLLandscapeMaterial result: %s"), bOk ? TEXT("OK") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}
