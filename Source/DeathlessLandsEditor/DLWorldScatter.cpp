#include "DLWorldScatter.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "LevelEditorSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodySetup.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "World/DLScatterCell.h"
#include "World/WorldTypes.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLScatter, Log, All);

namespace
{
	/** 8-bit mask stretched over the whole map. */
	struct FMask8
	{
		int32 W = 0, H = 0;
		TArray64<uint8> Data;

		bool Load(const FString& File)
		{
			FImage Image;
			if (!FImageUtils::LoadImage(*File, Image))
			{
				return false;
			}
			FImage Grey;
			Image.CopyTo(Grey, ERawImageFormat::G8, EGammaSpace::Linear);
			W = Grey.SizeX;
			H = Grey.SizeY;
			Data = MoveTemp(Grey.RawData);
			return W > 1 && H > 1 && Data.Num() == (int64)W * H;
		}

		/** U east, V south, both 0..1. */
		uint8 At(double U, double V) const
		{
			if (W == 0)
			{
				return 0;
			}
			const int32 X = FMath::Clamp(FMath::RoundToInt32(U * (W - 1)), 0, W - 1);
			const int32 Y = FMath::Clamp(FMath::RoundToInt32(V * (H - 1)), 0, H - 1);
			return Data[(int64)Y * W + X];
		}
	};

	struct FHeightField
	{
		int32 N = 0;
		TArray64<uint16> Data;
		double Quad = 196.85, ZScale = 300.0, CentreZ = 50000.0, Half = 0.0;

		bool Load(const FString& File)
		{
			FImage Image;
			if (!FImageUtils::LoadImage(*File, Image) || Image.SizeX != Image.SizeY)
			{
				return false;
			}
			FImage Grey;
			Image.CopyTo(Grey, ERawImageFormat::G16, EGammaSpace::Linear);
			N = Grey.SizeX;
			const TArrayView64<uint16> View = Grey.AsG16();
			Data.SetNumUninitialized(View.Num());
			FMemory::Memcpy(Data.GetData(), View.GetData(), View.Num() * sizeof(uint16));
			Half = (N - 1) * Quad * 0.5;
			return N > 2;
		}

		double Raw(int32 X, int32 Y) const
		{
			X = FMath::Clamp(X, 0, N - 1);
			Y = FMath::Clamp(Y, 0, N - 1);
			return Data[(int64)Y * N + X];
		}

		/** Terrain height in cm at a world position, the same way the landscape turns the heightmap into Z. */
		double ZAt(double WX, double WY) const
		{
			const double FX = (WX + Half) / Quad, FY = (WY + Half) / Quad;
			const int32 X0 = FMath::FloorToInt32(FX), Y0 = FMath::FloorToInt32(FY);
			const double AX = FX - X0, AY = FY - Y0;
			const double H = FMath::Lerp(FMath::Lerp(Raw(X0, Y0), Raw(X0 + 1, Y0), AX), FMath::Lerp(Raw(X0, Y0 + 1), Raw(X0 + 1, Y0 + 1), AX), AY);
			return CentreZ + (H - 32768.0) / 128.0 * ZScale;
		}

		FVector NormalAt(double WX, double WY) const
		{
			const double D = Quad * 1.5;
			const double DX = ZAt(WX + D, WY) - ZAt(WX - D, WY);
			const double DY = ZAt(WX, WY + D) - ZAt(WX, WY - D);
			return FVector(-DX, -DY, 2.0 * D).GetSafeNormal();
		}
	};

	struct FScatterMesh
	{
		UStaticMesh* Mesh = nullptr;
		float Weight = 1.f, ScaleMin = 1.f, ScaleMax = 1.f;
		float LeanDeg = 0.f, Stretch = 0.f; // random tilt and height-vs-width variation
	};

	struct FScatterLayer
	{
		FString Name;
		float ForestPerHa = 0.f, OpenPerHa = 0.f;
		float MinSlopeDeg = 0.f, MaxSlopeDeg = 35.f;
		float Align = 0.f, SinkCm = 10.f, CullM = 0.f;
		bool bCollide = false, bShadow = true, bAvoidPlaces = true;
		/** Optional ring around a town (a tree belt outside its walls): denser inside [RingMin, RingMax] of RingCentre,
		 *  allowed inside that town's clearing, but kept off the straight gate roads (RoadHalf either side of its axes). */
		FVector2D RingCentre = FVector2D::ZeroVector;
		double RingMinCm = 0.0, RingMaxCm = 0.0, RoadHalfCm = 0.0;
		float RingPerHa = 0.f;
		TArray<FScatterMesh> Meshes;
		float TotalWeight = 0.f;
	};

	struct FScatterRegion
	{
		FString Name;
		FMask8 Mask;
		TArray<FScatterLayer> Layers;
		FIntRect PixelBounds;
	};

	/** Instances that can share one component: same mesh and same draw settings. */
	struct FBatchKey
	{
		UStaticMesh* Mesh = nullptr;
		bool bCollide = false, bShadow = false;
		int32 CullCm = 0;

		bool operator==(const FBatchKey& O) const { return Mesh == O.Mesh && bCollide == O.bCollide && bShadow == O.bShadow && CullCm == O.CullCm; }
		friend uint32 GetTypeHash(const FBatchKey& K) { return HashCombine(HashCombine(GetTypeHash(K.Mesh), GetTypeHash(K.CullCm)), (K.bCollide ? 1u : 0u) | (K.bShadow ? 2u : 0u)); }
	};

	struct FClearing
	{
		FVector2D Centre;
		double RadiusSq;
	};

	uint32 Hash3(int32 A, int32 B, int32 C)
	{
		return HashCombineFast(HashCombineFast(GetTypeHash(A), GetTypeHash(B)), GetTypeHash(C));
	}

	bool ReadMeshes(const TArray<TSharedPtr<FJsonValue>>& Array, TArray<FScatterMesh>& Out, int32& Missing)
	{
		for (const TSharedPtr<FJsonValue>& Value : Array)
		{
			const TSharedPtr<FJsonObject> Obj = Value->AsObject();
			if (!Obj)
			{
				continue;
			}
			FScatterMesh Entry;
			const FString Path = Obj->GetStringField(TEXT("mesh"));
			Entry.Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
			if (!Entry.Mesh)
			{
				UE_LOG(LogDLScatter, Warning, TEXT("Mesh not found, skipped: %s"), *Path);
				++Missing;
				continue;
			}
			Entry.Weight = Obj->HasField(TEXT("weight")) ? (float)Obj->GetNumberField(TEXT("weight")) : 1.f;
			Entry.ScaleMin = Obj->HasField(TEXT("scale_min")) ? (float)Obj->GetNumberField(TEXT("scale_min")) : 0.9f;
			Entry.ScaleMax = Obj->HasField(TEXT("scale_max")) ? (float)Obj->GetNumberField(TEXT("scale_max")) : 1.2f;
			Entry.LeanDeg = Obj->HasField(TEXT("lean_deg")) ? (float)Obj->GetNumberField(TEXT("lean_deg")) : 0.f;
			Entry.Stretch = Obj->HasField(TEXT("stretch")) ? (float)Obj->GetNumberField(TEXT("stretch")) : 0.f;
			Out.Add(Entry);
		}
		return Out.Num() > 0;
	}
}

int32 UDLWorldScatterCommandlet::Main(const FString& Params)
{
	FString Map = TEXT("/Game/World/L_DeathlessLands");
	FString ConfigPath, HeightmapPath, MaskFolder;
	float ScaleXY = 196.85f, ScaleZ = 300.f, CentreZ = 50000.f;
	FParse::Value(*Params, TEXT("Map="), Map);
	FParse::Value(*Params, TEXT("Config="), ConfigPath);
	FParse::Value(*Params, TEXT("Heightmap="), HeightmapPath);
	FParse::Value(*Params, TEXT("Masks="), MaskFolder);
	FParse::Value(*Params, TEXT("ScaleXY="), ScaleXY);
	FParse::Value(*Params, TEXT("ScaleZ="), ScaleZ);
	FParse::Value(*Params, TEXT("CentreZ="), CentreZ);

	auto Fail = [](const FString& Why)
	{
		UE_LOG(LogDLScatter, Error, TEXT("%s"), *Why);
		UE_LOG(LogDLScatter, Display, TEXT("DLWorldScatter result: FAILED"));
		return 1;
	};

	const double T0 = FPlatformTime::Seconds();
	const FString ManifestPath = FPaths::ProjectSavedDir() / TEXT("WorldBake/scatter_packages.txt");
	{
		TArray<FString> Old;
		FFileHelper::LoadFileToStringArray(Old, *ManifestPath);
		for (const FString& File : Old)
		{
			if (!File.IsEmpty() && IFileManager::Get().FileExists(*File))
			{
				return Fail(TEXT("Squares of the previous run still exist. Run this step through Tools/rebuild_world.ps1, which deletes them first."));
			}
		}
	}

	// ---- Config ------------------------------------------------------------------------------------------------
	FString JsonText;
	TSharedPtr<FJsonObject> Config;
	if (!FFileHelper::LoadFileToString(JsonText, *ConfigPath) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonText), Config) || !Config)
	{
		return Fail(FString::Printf(TEXT("Cannot read config %s"), *ConfigPath));
	}
	const double CellCm = (Config->HasField(TEXT("cell_m")) ? Config->GetNumberField(TEXT("cell_m")) : 256.0) * 100.0;
	const double DensityScale = Config->HasField(TEXT("density_scale")) ? Config->GetNumberField(TEXT("density_scale")) : 1.0;
	const double SeaMinCm = (Config->HasField(TEXT("sea_min_m")) ? Config->GetNumberField(TEXT("sea_min_m")) : 1.0) * 100.0;
	const int32 WaterMax = Config->HasField(TEXT("water_mask_max")) ? (int32)Config->GetNumberField(TEXT("water_mask_max")) : 40;
	const int32 Seed = Config->HasField(TEXT("seed")) ? (int32)Config->GetNumberField(TEXT("seed")) : 1337;
	const double PlaceClearM = Config->HasField(TEXT("place_clear_m")) ? Config->GetNumberField(TEXT("place_clear_m")) : 12.0;

	FHeightField Height;
	Height.Quad = ScaleXY;
	Height.ZScale = ScaleZ;
	Height.CentreZ = CentreZ;
	if (!Height.Load(HeightmapPath))
	{
		return Fail(FString::Printf(TEXT("Cannot read heightmap %s"), *HeightmapPath));
	}
	FMask8 Forest, Water, Void;
	if (!Forest.Load(MaskFolder / TEXT("ForestMask.png")))
	{
		return Fail(TEXT("Cannot read ForestMask.png"));
	}
	Water.Load(MaskFolder / TEXT("WaterMask.png"));
	Void.Load(MaskFolder / TEXT("VoidBlightMask.png"));
	UE_LOG(LogDLScatter, Display, TEXT("Heightmap %d px, forest %d px, water %d px, blight %d px; ground at the map centre %.0f cm"),
		Height.N, Forest.W, Water.W, Void.W, Height.ZAt(0, 0));

	int32 MissingMeshes = 0;
	TMap<FString, TArray<FScatterMesh>> Kits;
	const TSharedPtr<FJsonObject>* KitsObj = nullptr;
	if (Config->TryGetObjectField(TEXT("kits"), KitsObj))
	{
		for (const auto& Pair : (*KitsObj)->Values)
		{
			ReadMeshes(Pair.Value->AsArray(), Kits.Add(FString(Pair.Key)), MissingMeshes);
		}
	}

	TArray<FScatterRegion> Regions;
	const TSharedPtr<FJsonObject>* RegionsObj = nullptr;
	if (!Config->TryGetObjectField(TEXT("regions"), RegionsObj))
	{
		return Fail(TEXT("Config has no \"regions\"."));
	}
	for (const auto& RegionPair : (*RegionsObj)->Values)
	{
		FScatterRegion& Region = Regions.AddDefaulted_GetRef();
		Region.Name = FString(RegionPair.Key);
		if (!Region.Mask.Load(MaskFolder / FString::Printf(TEXT("RegionMask_%s.png"), *Region.Name)))
		{
			UE_LOG(LogDLScatter, Warning, TEXT("No mask for region %s, skipped."), *Region.Name);
			Regions.Pop();
			continue;
		}
		// Pixel bounds of the region, so only its part of the map is walked.
		FIntRect Bounds(MAX_int32, MAX_int32, MIN_int32, MIN_int32);
		for (int32 Y = 0; Y < Region.Mask.H; Y += 4)
		{
			const uint8* Row = &Region.Mask.Data[(int64)Y * Region.Mask.W];
			for (int32 X = 0; X < Region.Mask.W; X += 4)
			{
				if (Row[X] > 127)
				{
					Bounds.Min.X = FMath::Min(Bounds.Min.X, X);
					Bounds.Min.Y = FMath::Min(Bounds.Min.Y, Y);
					Bounds.Max.X = FMath::Max(Bounds.Max.X, X);
					Bounds.Max.Y = FMath::Max(Bounds.Max.Y, Y);
				}
			}
		}
		Region.PixelBounds = Bounds;

		const TArray<TSharedPtr<FJsonValue>>* LayerArray = nullptr;
		if (!RegionPair.Value->AsObject()->TryGetArrayField(TEXT("layers"), LayerArray))
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& LayerValue : *LayerArray)
		{
			const TSharedPtr<FJsonObject> Obj = LayerValue->AsObject();
			FScatterLayer Layer;
			Layer.Name = Obj->GetStringField(TEXT("name"));
			auto Num = [&Obj](const TCHAR* Field, double Default) { return Obj->HasField(Field) ? Obj->GetNumberField(Field) : Default; };
			auto Flag = [&Obj](const TCHAR* Field, bool Default) { return Obj->HasField(Field) ? Obj->GetBoolField(Field) : Default; };
			Layer.ForestPerHa = (float)Num(TEXT("forest_per_ha"), 0.0);
			Layer.OpenPerHa = (float)Num(TEXT("open_per_ha"), 0.0);
			Layer.MinSlopeDeg = (float)Num(TEXT("min_slope_deg"), 0.0);
			Layer.MaxSlopeDeg = (float)Num(TEXT("max_slope_deg"), 35.0);
			Layer.Align = (float)Num(TEXT("align"), 0.0);
			Layer.SinkCm = (float)Num(TEXT("sink_cm"), 10.0);
			Layer.CullM = (float)Num(TEXT("cull_m"), 0.0);
			Layer.bCollide = Flag(TEXT("collide"), false);
			Layer.bShadow = Flag(TEXT("shadow"), true);
			Layer.bAvoidPlaces = Flag(TEXT("avoid_places"), true);
			// Ring centre is in data metres (X east, Y north) like the design tables.
			Layer.RingCentre = FVector2D(Num(TEXT("ring_x_m"), 0.0) * 100.0, -Num(TEXT("ring_y_m"), 0.0) * 100.0);
			Layer.RingMinCm = Num(TEXT("ring_min_m"), 0.0) * 100.0;
			Layer.RingMaxCm = Num(TEXT("ring_max_m"), 0.0) * 100.0;
			Layer.RingPerHa = (float)Num(TEXT("ring_per_ha"), 0.0);
			Layer.RoadHalfCm = Num(TEXT("road_half_m"), 0.0) * 100.0;
			FString KitName;
			const TArray<TSharedPtr<FJsonValue>>* MeshArray = nullptr;
			if (Obj->TryGetStringField(TEXT("kit"), KitName) && Kits.Contains(KitName))
			{
				Layer.Meshes = Kits[KitName];
			}
			else if (Obj->TryGetArrayField(TEXT("meshes"), MeshArray))
			{
				ReadMeshes(*MeshArray, Layer.Meshes, MissingMeshes);
			}
			for (const FScatterMesh& Entry : Layer.Meshes)
			{
				Layer.TotalWeight += Entry.Weight;
			}
			if (Layer.Meshes.Num() == 0 || Layer.TotalWeight <= 0.f)
			{
				UE_LOG(LogDLScatter, Warning, TEXT("%s/%s has no usable meshes, skipped."), *Region.Name, *Layer.Name);
				continue;
			}
			Region.Layers.Add(MoveTemp(Layer));
		}
	}
	if (Regions.Num() == 0)
	{
		return Fail(TEXT("No usable regions in the config."));
	}

	// What each mesh costs, so heavy ones show up in the log before they show up in the frame rate.
	{
		TSet<UStaticMesh*> Seen;
		for (const FScatterRegion& Region : Regions)
		{
			for (const FScatterLayer& Layer : Region.Layers)
			{
				for (const FScatterMesh& Entry : Layer.Meshes)
				{
					if (!Seen.Contains(Entry.Mesh))
					{
						Seen.Add(Entry.Mesh);
						const FBoxSphereBounds B = Entry.Mesh->GetBounds();
						UE_LOG(LogDLScatter, Display, TEXT("Mesh %s: %d triangles, %d detail levels, nanite %s, height %.1f m, simple collision %s"),
							*Entry.Mesh->GetName(), Entry.Mesh->GetNumTriangles(0), Entry.Mesh->GetNumLODs(),
							Entry.Mesh->HasValidNaniteData() ? TEXT("yes") : TEXT("no"), B.BoxExtent.Z * 0.02,
							(Entry.Mesh->GetBodySetup() && Entry.Mesh->GetBodySetup()->AggGeom.GetElementCount() > 0) ? TEXT("yes") : TEXT("no"));
					}
				}
			}
		}
	}

	// ---- Map and the places to keep clear ----------------------------------------------------------------------
	if (!GEditor)
	{
		return Fail(TEXT("No editor."));
	}
	ULevelEditorSubsystem* LES = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	if (!LES || !LES->LoadLevel(Map))
	{
		return Fail(FString::Printf(TEXT("Cannot load %s"), *Map));
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World || !World->IsPartitionedWorld())
	{
		return Fail(TEXT("The map is not a World Partition map."));
	}

	TArray<FClearing> Clearings;
	if (const UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/World/DT_WorldLocations.DT_WorldLocations")))
	{
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			const FWorldLocationsRow* Row = reinterpret_cast<const FWorldLocationsRow*>(Pair.Value);
			// Towns and villages get their whole footprint cleared; every other place a small ring so nothing grows on it.
			const bool bSettled = Row->Kind == TEXT("Town") || Row->Kind == TEXT("Village") || Row->Kind == TEXT("Camp");
			const double Radius = (bSettled ? FMath::Max<double>(Row->DiscoverRadius_m, 60.0) : PlaceClearM) * 100.0;
			Clearings.Add({ FVector2D(Row->UE_X_cm, Row->UE_Y_cm), Radius * Radius });
		}
	}
	if (const UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/World/DT_EnemySettlements.DT_EnemySettlements")))
	{
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			const FEnemySettlementsRow* Row = reinterpret_cast<const FEnemySettlementsRow*>(Pair.Value);
			const double Radius = FMath::Max(Row->Radius_m, 30) * 100.0;
			Clearings.Add({ FVector2D(Row->X_m * 100.0, -Row->Y_m * 100.0), Radius * Radius });
		}
	}

	// Areas dressed by PCG Biome Core instead (Tools/place_biomes.py): nothing from this baker grows there.
	TArray<FClearing> BiomeZones;
	const TArray<TSharedPtr<FJsonValue>>* ZoneValues = nullptr;
	if (Config->TryGetArrayField(TEXT("biome_zones"), ZoneValues))
	{
		for (const TSharedPtr<FJsonValue>& Value : *ZoneValues)
		{
			const TSharedPtr<FJsonObject> Zone = Value->AsObject();
			const double R = Zone->GetNumberField(TEXT("r_m")) * 100.0;
			BiomeZones.Add({ FVector2D(Zone->GetNumberField(TEXT("x_m")) * 100.0, -Zone->GetNumberField(TEXT("y_m")) * 100.0), R * R });
		}
	}

	// ---- Scatter -----------------------------------------------------------------------------------------------
	const double Half = Height.Half;
	const double Span = Half * 2.0;
	TMap<FIntPoint, TMap<FBatchKey, TArray<FTransform>>> Cells;
	int64 Total = 0;

	for (int32 RegionIndex = 0; RegionIndex < Regions.Num(); ++RegionIndex)
	{
		const FScatterRegion& Region = Regions[RegionIndex];
		if (Region.PixelBounds.Min.X > Region.PixelBounds.Max.X)
		{
			continue;
		}
		const double MinX = (double)Region.PixelBounds.Min.X / (Region.Mask.W - 1) * Span - Half;
		const double MaxX = (double)Region.PixelBounds.Max.X / (Region.Mask.W - 1) * Span - Half;
		const double MinY = (double)Region.PixelBounds.Min.Y / (Region.Mask.H - 1) * Span - Half;
		const double MaxY = (double)Region.PixelBounds.Max.Y / (Region.Mask.H - 1) * Span - Half;

		for (int32 LayerIndex = 0; LayerIndex < Region.Layers.Num(); ++LayerIndex)
		{
			const FScatterLayer& Layer = Region.Layers[LayerIndex];
			const double PeakPerHa = FMath::Max3(Layer.ForestPerHa, Layer.OpenPerHa, Layer.RingPerHa) * DensityScale;
			if (PeakPerHa <= 0.0)
			{
				continue;
			}
			// One candidate per lattice square at the peak density; thinner areas keep a share of them.
			const double Step = FMath::Sqrt(1.0e8 / PeakPerHa);
			const int32 LayerSeed = Seed + RegionIndex * 131 + LayerIndex * 17;
			const FBatchKey KeyBase{ nullptr, Layer.bCollide, Layer.bShadow, FMath::RoundToInt32(Layer.CullM * 100.f) };
			int64 Placed = 0;

			const int32 I0 = FMath::FloorToInt32(MinX / Step), I1 = FMath::CeilToInt32(MaxX / Step);
			const int32 J0 = FMath::FloorToInt32(MinY / Step), J1 = FMath::CeilToInt32(MaxY / Step);
			for (int32 J = J0; J <= J1; ++J)
			{
				for (int32 I = I0; I <= I1; ++I)
				{
					FRandomStream Rng((int32)Hash3(I, J, LayerSeed));
					const double X = (I + Rng.FRand()) * Step;
					const double Y = (J + Rng.FRand()) * Step;
					const double U = (X + Half) / Span, V = (Y + Half) / Span;
					if (U <= 0.0 || V <= 0.0 || U >= 1.0 || V >= 1.0 || Region.Mask.At(U, V) <= 127)
					{
						continue;
					}
					if (Water.At(U, V) > WaterMax || Void.At(U, V) > 127)
					{
						continue;
					}
					const double ForestAmount = Forest.At(U, V) / 255.0;
					double PerHa = FMath::Lerp((double)Layer.OpenPerHa, (double)Layer.ForestPerHa, ForestAmount) * DensityScale;
					bool bInRing = false;
					if (Layer.RingMaxCm > 0.0)
					{
						const FVector2D Local = FVector2D(X, Y) - Layer.RingCentre;
						const double R = Local.Size();
						bInRing = R >= Layer.RingMinCm && R <= Layer.RingMaxCm;
						if (bInRing && (FMath::Abs(Local.X) < Layer.RoadHalfCm || FMath::Abs(Local.Y) < Layer.RoadHalfCm))
						{
							continue;   // gate road
						}
						if (bInRing)
						{
							// Thin out towards the outer edge so the belt fades into the fields.
							const double Edge = FMath::Clamp((Layer.RingMaxCm - R) / FMath::Max(Layer.RingMaxCm - Layer.RingMinCm, 1.0) * 2.0, 0.25, 1.0);
							PerHa = FMath::Max(PerHa, Layer.RingPerHa * DensityScale * Edge);
						}
					}
					if (Rng.FRand() * PeakPerHa >= PerHa)
					{
						continue;
					}
					const double Z = Height.ZAt(X, Y);
					if (Z < SeaMinCm)
					{
						continue;
					}
					bool bInBiome = false;
					for (const FClearing& Zone : BiomeZones)
					{
						bInBiome |= FVector2D::DistSquared(Zone.Centre, FVector2D(X, Y)) < Zone.RadiusSq;
					}
					if (bInBiome)
					{
						continue;
					}
					const FVector Normal = Height.NormalAt(X, Y);
					const double SlopeDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Normal.Z, -1.0, 1.0)));
					if (SlopeDeg < Layer.MinSlopeDeg || SlopeDeg > Layer.MaxSlopeDeg)
					{
						continue;
					}
					if (Layer.bAvoidPlaces)
					{
						bool bBlocked = false;
						for (const FClearing& Clearing : Clearings)
						{
							if (bInRing && FVector2D::DistSquared(Clearing.Centre, Layer.RingCentre) < 1.0e4)
							{
								continue;   // the belt grows inside its own town's clearing, outside the walls
							}
							if (FVector2D::DistSquared(Clearing.Centre, FVector2D(X, Y)) < Clearing.RadiusSq)
							{
								bBlocked = true;
								break;
							}
						}
						if (bBlocked)
						{
							continue;
						}
					}

					float Pick = Rng.FRand() * Layer.TotalWeight;
					const FScatterMesh* Chosen = &Layer.Meshes.Last();
					for (const FScatterMesh& Entry : Layer.Meshes)
					{
						Pick -= Entry.Weight;
						if (Pick <= 0.f)
						{
							Chosen = &Entry;
							break;
						}
					}
					const float Scale = Rng.FRandRange(Chosen->ScaleMin, Chosen->ScaleMax);
					const FQuat Yaw(FVector::UpVector, Rng.FRand() * UE_TWO_PI);
					const FVector Up = FMath::Lerp(FVector::UpVector, Normal, (double)Layer.Align).GetSafeNormal();
					FQuat Rotation = FQuat::FindBetweenNormals(FVector::UpVector, Up) * Yaw;
					if (Chosen->LeanDeg > 0.f)
					{
						const float LeanDir = Rng.FRand() * UE_TWO_PI;
						const FVector LeanAxis(FMath::Cos(LeanDir), FMath::Sin(LeanDir), 0.0);
						Rotation = FQuat(LeanAxis, FMath::DegreesToRadians(Rng.FRandRange(0.f, Chosen->LeanDeg))) * Rotation;
					}
					const float Tall = Chosen->Stretch > 0.f ? 1.f + Rng.FRandRange(-Chosen->Stretch, Chosen->Stretch) : 1.f;

					FBatchKey Key = KeyBase;
					Key.Mesh = Chosen->Mesh;
					const FIntPoint Cell(FMath::FloorToInt32(X / CellCm), FMath::FloorToInt32(Y / CellCm));
					Cells.FindOrAdd(Cell).FindOrAdd(Key).Emplace(Rotation, FVector(X, Y, Z - Layer.SinkCm * Scale), FVector(Scale, Scale, Scale * Tall));
					++Placed;
				}
			}
			Total += Placed;
			UE_LOG(LogDLScatter, Display, TEXT("%s / %s: %lld placed (one per %.1f m at most)"), *Region.Name, *Layer.Name, Placed, Step / 100.0);
		}
	}

	// ---- One actor per square ----------------------------------------------------------------------------------
	TArray<ADLScatterCell*> Spawned;
	int32 Components = 0;
	for (auto& CellPair : Cells)
	{
		const FVector2D Centre((CellPair.Key.X + 0.5) * CellCm, (CellPair.Key.Y + 0.5) * CellCm);
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ADLScatterCell* Actor = World->SpawnActor<ADLScatterCell>(FVector(Centre.X, Centre.Y, Height.ZAt(Centre.X, Centre.Y)), FRotator::ZeroRotator, SpawnParams);
		if (!Actor)
		{
			continue;
		}
		Actor->SetActorLabel(FString::Printf(TEXT("Scatter_%+04d_%+04d"), CellPair.Key.X, CellPair.Key.Y));
		Actor->SetFolderPath(TEXT("DL_World/Scatter"));
		Actor->Tags.Add(TEXT("DL_Scatter"));
		int32 Index = 0;
		for (auto& Batch : CellPair.Value)
		{
			const FName Name(*FString::Printf(TEXT("%s_%d"), *Batch.Key.Mesh->GetName(), Index++));
			if (Actor->AddMeshInstances(Batch.Key.Mesh, Batch.Value, Batch.Key.bCollide, Batch.Key.bShadow, (float)Batch.Key.CullCm, Name))
			{
				++Components;
			}
		}
		Actor->MarkPackageDirty();
		Spawned.Add(Actor);
	}
	UE_LOG(LogDLScatter, Display, TEXT("%lld instances in %d squares (%d components), %.0f s. Saving..."), Total, Spawned.Num(), Components, FPlatformTime::Seconds() - T0);

	const bool bSaved = UEditorLoadingAndSavingUtils::SaveDirtyPackages(true, true);

	TArray<FString> Files;
	for (const ADLScatterCell* Actor : Spawned)
	{
		if (const UPackage* Package = Actor->GetPackage())
		{
			Files.Add(FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension())));
		}
	}
	const bool bManifest = FFileHelper::SaveStringArrayToFile(Files, *ManifestPath);
	const bool bOk = bSaved && bManifest && Files.Num() == Spawned.Num() && Spawned.Num() > 0;
	UE_LOG(LogDLScatter, Display, TEXT("Saved=%d, %d square files listed in %s, %d meshes missing, %.0f s total"),
		bSaved, Files.Num(), *ManifestPath, MissingMeshes, FPlatformTime::Seconds() - T0);
	UE_LOG(LogDLScatter, Display, TEXT("DLWorldScatter result: %s"), bOk ? TEXT("OK") : TEXT("FAILED"));
	return bOk ? 0 : 1;
}
