#include "DLCreatorGrooms.h"
#include "CharacterCreator/DLAppearanceTypes.h"
#include "AssetCompilingManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Algo/BinarySearch.h"
#include "Async/ParallelFor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "GroomAsset.h"
#include "GroomAssetInterpolation.h"
#include "GroomAssetPhysics.h"
#include "GroomAssetRendering.h"
#include "GroomBindingAsset.h"
#include "HairDescription.h"
#include "HairAttributes.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "SkeletalMeshAttributes.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLCreatorGrooms, Log, All);

namespace
{
	// Hair volume baked into the strands when the grooms are built (the porcelain look). Read once per Build from the
	// console variables dl.Look.HairVolume / dl.Look.HairFlyaways (registered by the game module; set them for the
	// commandlet with -dpcvars=dl.Look.HairVolume=1.3), and overridden by -HairVolume=<x> / -HairFlyaways=<x> on the
	// command line. -NoHairVolume builds the shapes from before the porcelain pass (both 0).
	//  Volume: roots lift off the scalp and the hair stands a little further out (fuller silhouette), more strands on the
	//          grown styles, locks that differ in how tightly they hold together. 0 = off, 1 = the default look, 2 = big.
	//  Flyaways: a few loose strands leave their lock towards the tip, mostly away from the head. 0 = none, 1 = default.
	struct FVolumeLook
	{
		float Volume = 1.f;
		float Flyaways = 1.f;
	};
	FVolumeLook GVolume;

	float ReadLookSetting(const TCHAR* CVarName, const TCHAR* Switch, float Default)
	{
		float Value = Default;
		if (const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(CVarName))
		{
			Value = CVar->GetFloat();
		}
		FParse::Value(FCommandLine::Get(), Switch, Value);
		return FMath::Clamp(Value, 0.f, 3.f);
	}

	// Points of a mesh surface with normals, and a uniform grid to find the closest one quickly.
	struct FSurface
	{
		TArray<FVector3f> P;
		TArray<FVector3f> N;
		TArray<float> Margin;          // how far outside the surface hair must stay
		TArray<int32> SourceIds;        // vertex id in the mesh description (for correspondence)

		float Cell = 2.f;
		FIntVector Min, Dim;
		TArray<int32> CellStart;        // CSR grid
		TArray<int32> CellItems;

		int32 Num() const { return P.Num(); }

		FIntVector CellOf(const FVector3f& X) const
		{
			return FIntVector(FMath::FloorToInt(X.X / Cell), FMath::FloorToInt(X.Y / Cell), FMath::FloorToInt(X.Z / Cell)) - Min;
		}
		int32 Flat(const FIntVector& C) const { return (C.Z * Dim.Y + C.Y) * Dim.X + C.X; }
		bool Inside(const FIntVector& C) const { return C.X >= 0 && C.Y >= 0 && C.Z >= 0 && C.X < Dim.X && C.Y < Dim.Y && C.Z < Dim.Z; }

		void BuildGrid(float InCell)
		{
			Cell = InCell;
			FBox3f Box(ForceInit);
			for (const FVector3f& X : P) { Box += X; }
			Min = FIntVector(FMath::FloorToInt(Box.Min.X / Cell) - 1, FMath::FloorToInt(Box.Min.Y / Cell) - 1, FMath::FloorToInt(Box.Min.Z / Cell) - 1);
			const FIntVector Max(FMath::FloorToInt(Box.Max.X / Cell) + 2, FMath::FloorToInt(Box.Max.Y / Cell) + 2, FMath::FloorToInt(Box.Max.Z / Cell) + 2);
			Dim = Max - Min;
			const int32 NumCells = Dim.X * Dim.Y * Dim.Z;
			TArray<int32> Counts;
			Counts.Init(0, NumCells + 1);
			for (const FVector3f& X : P) { ++Counts[Flat(CellOf(X)) + 1]; }
			for (int32 i = 1; i <= NumCells; ++i) { Counts[i] += Counts[i - 1]; }
			CellStart = Counts;
			CellItems.SetNumUninitialized(P.Num());
			TArray<int32> Fill = Counts;
			for (int32 i = 0; i < P.Num(); ++i) { CellItems[Fill[Flat(CellOf(P[i]))]++] = i; }
		}

		// Closest point within Radius cells around X (INDEX_NONE if none).
		int32 Nearest(const FVector3f& X, int32 Radius, float& OutDist2) const
		{
			const FIntVector C = CellOf(X);
			int32 Best = INDEX_NONE;
			OutDist2 = TNumericLimits<float>::Max();
			for (int32 z = -Radius; z <= Radius; ++z)
			for (int32 y = -Radius; y <= Radius; ++y)
			for (int32 x = -Radius; x <= Radius; ++x)
			{
				const FIntVector Q = C + FIntVector(x, y, z);
				if (!Inside(Q)) { continue; }
				const int32 F = Flat(Q);
				for (int32 k = CellStart[F]; k < CellStart[F + 1]; ++k)
				{
					const int32 i = CellItems[k];
					const float D2 = (P[i] - X).SizeSquared();
					if (D2 < OutDist2) { OutDist2 = D2; Best = i; }
				}
			}
			return Best;
		}

		int32 NearestBrute(const FVector3f& X, float& OutDist2) const
		{
			int32 Best = INDEX_NONE;
			OutDist2 = TNumericLimits<float>::Max();
			for (int32 i = 0; i < P.Num(); ++i)
			{
				const float D2 = (P[i] - X).SizeSquared();
				if (D2 < OutDist2) { OutDist2 = D2; Best = i; }
			}
			return Best;
		}
	};

	// Reads LOD0 of a skeletal mesh: the triangles of sections whose slot name passes Filter.
	bool ReadSurface(USkeletalMesh* Mesh, TFunctionRef<bool(const FString&)> Filter, float Margin, TFunctionRef<bool(const FVector3f&)> Keep, FSurface& Out)
	{
		const FMeshDescription* MD = Mesh && Mesh->HasMeshDescription(0) ? Mesh->GetMeshDescription(0) : nullptr;
		if (!MD)
		{
			return false;
		}
		TPolygonGroupAttributesConstRef<FName> Slots = MD->PolygonGroupAttributes().GetAttributesRef<FName>(MeshAttribute::PolygonGroup::ImportedMaterialSlotName);
		const TVertexAttributesConstRef<FVector3f> Pos = MD->GetVertexPositions();
		TArray<FVector3f> NormalAcc;
		NormalAcc.Init(FVector3f::ZeroVector, MD->Vertices().GetArraySize());
		TBitArray<> Used(false, MD->Vertices().GetArraySize());
		const int32 First = Out.P.Num();
		for (const FTriangleID T : MD->Triangles().GetElementIDs())
		{
			const FPolygonGroupID G = MD->GetTrianglePolygonGroup(T);
			if (Slots.IsValid() && !Filter(Slots[G].ToString()))
			{
				continue;
			}
			TArrayView<const FVertexID> V = MD->GetTriangleVertices(T);
			const FVector3f A = Pos[V[0]], B = Pos[V[1]], C = Pos[V[2]];
			const FVector3f FN = FVector3f::CrossProduct(B - A, C - A); // area weighted
			for (int32 k = 0; k < 3; ++k)
			{
				NormalAcc[V[k].GetValue()] += FN;
				Used[V[k].GetValue()] = true;
			}
		}
		for (const FVertexID Id : MD->Vertices().GetElementIDs())
		{
			if (!Used[Id.GetValue()] || !Keep(Pos[Id]))
			{
				continue;
			}
			Out.P.Add(Pos[Id]);
			Out.N.Add(NormalAcc[Id.GetValue()].GetSafeNormal());
			Out.Margin.Add(Margin);
			Out.SourceIds.Add(Id.GetValue());
		}
		// Winding decides which way the cross product points: make the normals of this part face outwards.
		FVector3f Centroid = FVector3f::ZeroVector;
		for (int32 i = First; i < Out.P.Num(); ++i) { Centroid += Out.P[i]; }
		const int32 Added = Out.P.Num() - First;
		if (Added > 0)
		{
			Centroid /= Added;
			int32 Outward = 0;
			for (int32 i = First; i < Out.P.Num(); ++i) { Outward += FVector3f::DotProduct(Out.N[i], Out.P[i] - Centroid) > 0.f ? 1 : 0; }
			if (Outward * 2 < Added)
			{
				for (int32 i = First; i < Out.P.Num(); ++i) { Out.N[i] = -Out.N[i]; }
			}
			UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: %d surface points, %d%% faced outwards%s"), *Mesh->GetName(), Added, Outward * 100 / Added, Outward * 2 < Added ? TEXT(" (flipped)") : TEXT(""));
		}
		return Added > 0;
	}

	bool IsHeadSkin(const FString& Slot)
	{
		const FString S = Slot.ToLower();
		return S.Contains(TEXT("head")) && !S.Contains(TEXT("lod"));
	}

	// MetaHuman grooms were made on this head; same topology as ours, so each vertex says how the surface moved.
	const TCHAR* MetaHumanSourceHead = TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/GroomMesh/SKM_MH_Character_Head.SKM_MH_Character_Head");

	struct FDisplacementField
	{
		FSurface Source;
		TArray<FVector3f> Delta; // target - source per Source point

		FVector3f At(const FVector3f& X, bool& bNear) const
		{
			// Inverse distance weights over the source points within ~4 cm; nearest point otherwise.
			const FIntVector C = Source.CellOf(X);
			FVector3f Sum = FVector3f::ZeroVector;
			float WSum = 0.f;
			for (int32 z = -2; z <= 2; ++z)
			for (int32 y = -2; y <= 2; ++y)
			for (int32 x = -2; x <= 2; ++x)
			{
				const FIntVector Q = C + FIntVector(x, y, z);
				if (!Source.Inside(Q)) { continue; }
				const int32 F = Source.Flat(Q);
				for (int32 k = Source.CellStart[F]; k < Source.CellStart[F + 1]; ++k)
				{
					const int32 i = Source.CellItems[k];
					const float D2 = (Source.P[i] - X).SizeSquared();
					if (D2 < 16.f)
					{
						const float W = 1.f / (D2 + 0.25f);
						Sum += Delta[i] * W;
						WSum += W;
					}
				}
			}
			bNear = WSum > 0.f;
			if (bNear)
			{
				return Sum / WSum;
			}
			float D2;
			const int32 i = Source.NearestBrute(X, D2);
			return i != INDEX_NONE ? Delta[i] : FVector3f::ZeroVector;
		}
	};

	struct FStrands
	{
		FHairDescription Desc;
		TVertexAttributesRef<FVector3f> Pos;
		TArray<int32> Start, Count; // per strand
	};

	bool ReadStrands(FStrands& S)
	{
		S.Pos = S.Desc.VertexAttributes().GetAttributesRef<FVector3f>(HairAttribute::Vertex::Position);
		TStrandAttributesRef<int> VC = S.Desc.StrandAttributes().GetAttributesRef<int>(HairAttribute::Strand::VertexCount);
		if (!S.Pos.IsValid() || !VC.IsValid())
		{
			return false;
		}
		int32 Offset = 0;
		for (int32 i = 0; i < S.Desc.GetNumStrands(); ++i)
		{
			const int32 C = VC[FStrandID(i)];
			S.Start.Add(Offset);
			S.Count.Add(C);
			Offset += C;
		}
		return Offset == S.Desc.GetNumVertices();
	}

	FVector3f Rotate(const FVector3f& X, float YawDeg)
	{
		return FVector3f(FRotator3f(0.f, YawDeg, 0.f).RotateVector(X));
	}

	// Similarity fit (scale + move, one of four turns) of the strand roots onto the scalp.
	void FitToScalp(FStrands& S, const FSurface& Head, bool bDump, const FString& What)
	{
		// Scalp: the skull above the brows, and the back of the head.
		FBox3f HeadBox(ForceInit);
		for (const FVector3f& X : Head.P) { HeadBox += X; }
		const float TopZ = HeadBox.Max.Z;
		const float FrontY = HeadBox.Max.Y;
		FSurface Scalp;
		for (int32 i = 0; i < Head.Num(); ++i)
		{
			const FVector3f& X = Head.P[i];
			const bool bSkull = X.Z > TopZ - 11.f;
			const bool bBack = X.Y < FrontY - 12.f && X.Z > TopZ - 21.f;
			if (bSkull || bBack)
			{
				Scalp.P.Add(X);
			}
		}

		TArray<FVector3f> Roots;
		const int32 Step = FMath::Max(1, S.Start.Num() / 1500);
		for (int32 s = 0; s < S.Start.Num(); s += Step)
		{
			Roots.Add(S.Pos[FVertexID(S.Start[s])]);
		}
		FBox3f RootBox(ForceInit), ScalpBox(ForceInit);
		for (const FVector3f& R : Roots) { RootBox += R; }
		for (const FVector3f& X : Scalp.P) { ScalpBox += X; }

		float BestErr = TNumericLimits<float>::Max(), BestYaw = 0.f, BestS = 1.f;
		FVector3f BestT = FVector3f::ZeroVector;
		for (const float Yaw : { 0.f, 90.f, 180.f, 270.f })
		{
			TArray<FVector3f> R;
			FBox3f RB(ForceInit);
			for (const FVector3f& X : Roots) { R.Add(Rotate(X, Yaw)); RB += R.Last(); }
			float Sc = FMath::Clamp(ScalpBox.GetSize().X / FMath::Max(1.f, RB.GetSize().X), 0.85f, 1.3f);
			FVector3f T = FVector3f(ScalpBox.GetCenter().X, ScalpBox.GetCenter().Y, ScalpBox.Max.Z) - FVector3f(RB.GetCenter().X, RB.GetCenter().Y, RB.Max.Z) * Sc;
			float Err = 0.f;
			for (int32 Iter = 0; Iter < 30; ++Iter)
			{
				// Closest scalp point for each root, keep the best 80 %.
				TArray<TPair<float, int32>> Pairs;
				TArray<FVector3f> Y;
				Y.SetNum(R.Num());
				for (int32 i = 0; i < R.Num(); ++i)
				{
					float D2;
					const int32 j = Scalp.NearestBrute(R[i] * Sc + T, D2);
					Y[i] = Scalp.P[j];
					Pairs.Add({ D2, i });
				}
				Pairs.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
				const int32 Keep = FMath::Max(10, Pairs.Num() * 8 / 10);
				FVector3f XM = FVector3f::ZeroVector, YM = FVector3f::ZeroVector;
				Err = 0.f;
				for (int32 k = 0; k < Keep; ++k)
				{
					XM += R[Pairs[k].Value];
					YM += Y[Pairs[k].Value];
					Err += FMath::Sqrt(Pairs[k].Key);
				}
				XM /= Keep; YM /= Keep; Err /= Keep;
				float Num = 0.f, Den = 0.f;
				for (int32 k = 0; k < Keep; ++k)
				{
					const FVector3f A = R[Pairs[k].Value] - XM, B = Y[Pairs[k].Value] - YM;
					Num += FVector3f::DotProduct(A, B);
					Den += A.SizeSquared();
				}
				Sc = FMath::Clamp(Den > 0.f ? Num / Den : 1.f, 0.85f, 1.3f);
				T = YM - XM * Sc;
			}
			if (bDump)
			{
				UE_LOG(LogDLCreatorGrooms, Display, TEXT("  %s yaw %3.0f: scale %.3f move %s error %.2f cm"), *What, Yaw, Sc, *T.ToString(), Err);
			}
			// Ties: the grooms here are authored upright, facing +Y, near head height. Prefer no turn and a small move.
			Err *= 1.f + FMath::Abs(T.Z) / 20.f + (Yaw != 0.f ? 0.1f : 0.f);
			if (Err < BestErr)
			{
				BestErr = Err; BestYaw = Yaw; BestS = Sc; BestT = T;
			}
		}
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: fitted by shape, turn %.0f, scale %.3f, move %s, root error %.2f cm"), *What, BestYaw, BestS, *BestT.ToString(), BestErr);
		for (int32 v = 0; v < S.Desc.GetNumVertices(); ++v)
		{
			const FVertexID Id(v);
			S.Pos[Id] = Rotate(S.Pos[Id], BestYaw) * BestS + BestT;
		}
	}

	// How the MetaHuman source head's surface moves onto this hero head (same topology: matched by vertex id).
	bool MakeField(const FSurface& Head, FDisplacementField& Field, const FString& What)
	{
		USkeletalMesh* SourceMesh = LoadObject<USkeletalMesh>(nullptr, MetaHumanSourceHead, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!ReadSurface(SourceMesh, IsHeadSkin, 0.f, [](const FVector3f&) { return true; }, Field.Source))
		{
			UE_LOG(LogDLCreatorGrooms, Warning, TEXT("%s: MetaHuman source head missing"), *What);
			return false;
		}
		TMap<int32, int32> TargetById;
		for (int32 i = 0; i < Head.Num(); ++i) { TargetById.Add(Head.SourceIds[i], i); }
		Field.Delta.SetNum(Field.Source.Num());
		int32 Matched = 0;
		double MeanMove = 0.0;
		for (int32 i = 0; i < Field.Source.Num(); ++i)
		{
			if (const int32* T = TargetById.Find(Field.Source.SourceIds[i]))
			{
				Field.Delta[i] = Head.P[*T] - Field.Source.P[i];
				MeanMove += Field.Delta[i].Size();
				++Matched;
			}
			else
			{
				Field.Delta[i] = FVector3f::ZeroVector;
			}
		}
		if (Matched < Field.Source.Num() * 9 / 10)
		{
			UE_LOG(LogDLCreatorGrooms, Warning, TEXT("%s: only %d of %d head vertices match"), *What, Matched, Field.Source.Num());
			return false;
		}
		Field.Source.BuildGrid(2.f);
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: MetaHuman correspondence (%d vertices, mean move %.2f cm)"), *What, Matched, MeanMove / FMath::Max(1, Matched));
		return true;
	}

	bool FitByCorrespondence(FStrands& S, const FSurface& Head, const FString& What)
	{
		FDisplacementField Field;
		if (!MakeField(Head, Field, What))
		{
			return false;
		}
		ParallelFor(S.Start.Num(), [&](int32 s)
		{
			bool bNear;
			const FVector3f RootMove = Field.At(S.Pos[FVertexID(S.Start[s])], bNear);
			for (int32 k = 0; k < S.Count[s]; ++k)
			{
				const FVertexID Id(S.Start[s] + k);
				const FVector3f Local = Field.At(S.Pos[Id], bNear);
				S.Pos[Id] += bNear ? Local : RootMove;
			}
		});
		return true;
	}

	// Pushes strand points out of the head and upper body; what is pushed carries down the rest of the strand.
	void PushOut(FStrands& S, const FSurface& Collider, const FString& What)
	{
		TAtomic<int32> Pushed(0);
		ParallelFor(S.Start.Num(), [&](int32 s)
		{
			FVector3f Carry = FVector3f::ZeroVector;
			for (int32 k = 0; k < S.Count[s]; ++k)
			{
				const FVertexID Id(S.Start[s] + k);
				FVector3f X = S.Pos[Id] + Carry;
				float D2;
				const int32 i = Collider.Nearest(X, 1, D2);
				if (i != INDEX_NONE)
				{
					const float D = FVector3f::DotProduct(X - Collider.P[i], Collider.N[i]);
					if (D < Collider.Margin[i])
					{
						const FVector3f Push = Collider.N[i] * (Collider.Margin[i] - D);
						X += Push;
						Carry += Push;
						++Pushed;
					}
				}
				S.Pos[Id] = X;
				Carry *= 0.92f;
			}
		});
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: %d strand points pushed out of the skin"), *What, Pushed.Load());
	}

	UPackage* FreshPackage(const FString& ObjectPath, const FString& Name)
	{
		const FString PackageName = FPackageName::ObjectPathToPackageName(ObjectPath);
		UPackage* Package = CreatePackage(*PackageName);
		Package->FullyLoad();
		if (UObject* Old = StaticFindObject(UObject::StaticClass(), Package, *Name))
		{
			Old->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			Old->ClearFlags(RF_Public | RF_Standalone);
		}
		return Package;
	}

	const TCHAR* HairMaterialPath = TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/Materials/MI_Hair.MI_Hair");

	// Strand geometry, skinned to the head and never simulated: simulated strands had nothing to collide with, so they
	// swung through the head when the hero moved and left bald patches. One material slot per group (Hair0, Hair1, ...),
	// so that every part of a style can have its own colour. GroupWidths: strand width per group id, for hair grown
	// here (the engine keeps the widths of a group relative to its widest strand); fitted grooms keep their own.
	void ConfigureGroups(UGroomAsset* Groom, TConstArrayView<float> GroupWidths)
	{
		for (FHairGroupsLOD& Group : Groom->GetHairGroupsLOD())
		{
			for (FHairLODSettings& LOD : Group.LODs)
			{
				LOD.GeometryType = EGroomGeometryType::Strands;
				LOD.BindingType = EGroomBindingType::Skinning;
				LOD.Simulation = EGroomOverrideType::Disable;
				// A lower LOD drops strands: the ones left get thicker by about as much, so the hair keeps its fullness
				// (no see-through, thinning hair at a distance). Only where the groom does not set its own thickness.
				if (GVolume.Volume > 0.f && LOD.CurveDecimation > 0.05f && LOD.CurveDecimation < 0.999f && FMath::IsNearlyEqual(LOD.ThicknessScale, 1.f))
				{
					LOD.ThicknessScale = FMath::Clamp(FMath::Pow(1.f / LOD.CurveDecimation, 0.5f * FMath::Min(GVolume.Volume, 1.f)), 1.f, 2.5f);
				}
			}
		}
		for (FHairGroupsPhysics& Physics : Groom->GetHairGroupsPhysics())
		{
			Physics.SolverSettings.EnableSimulation = false;
		}
		TArray<FHairGroupsRendering>& Rendering = Groom->GetHairGroupsRendering();
		auto SlotName = [](int32 Group) { return FName(*FString::Printf(TEXT("Hair%d"), Group)); };
		if (UMaterialInterface* HairMat = LoadObject<UMaterialInterface>(nullptr, HairMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			TArray<FHairGroupsMaterial> Slots;
			for (int32 i = 0; i < FMath::Max(Rendering.Num(), 1); ++i)
			{
				FHairGroupsMaterial& Slot = Slots.AddDefaulted_GetRef();
				Slot.Material = HairMat;
				Slot.SlotName = SlotName(i);
			}
			Groom->SetHairGroupsMaterials(Slots);
		}
		const TArray<FHairGroupInfoWithVisibility>& Info = Groom->GetHairGroupsInfo();
		for (int32 i = 0; i < Rendering.Num(); ++i)
		{
			Rendering[i].MaterialSlotName = SlotName(i);
			const int32 Id = Info.IsValidIndex(i) ? Info[i].GroupID : i;
			if (GroupWidths.IsValidIndex(Id) && GroupWidths[Id] > 0.f)
			{
				Rendering[i].GeometrySettings.HairWidth = GroupWidths[Id];
				Rendering[i].GeometrySettings.HairWidth_Override = true;
			}
		}
	}

	// Commits the strands, builds the render data, and binds the groom to the hero head so the strands follow its
	// skinning and face morphs.
	bool FinishGroom(UGroomAsset* Groom, FHairDescription&& Desc, TConstArrayView<float> GroupWidths, int32 WantedGroups, USkeletalMesh* Head, const TCHAR* Name, bool bFemale, const FString& What, TArray<UPackage*>& ToSave)
	{
		Groom->SetHairGroupsCards({});
		Groom->SetHairGroupsMeshes({});
		Groom->CommitHairDescription(MoveTemp(Desc), EHairDescriptionType::Source);
		// After the commit: rebuilding the groups resets their settings.
		ConfigureGroups(Groom, GroupWidths);
		const bool bCached = Groom->CacheDerivedDatas();
		ConfigureGroups(Groom, GroupWidths);
		const int32 NumGroups = Groom->GetNumHairGroups();
		const bool bGroups = WantedGroups <= 0 || NumGroups == WantedGroups;
		{
			FString Parts;
			const TArray<FHairGroupsRendering>& Rendering = Groom->GetHairGroupsRendering();
			for (int32 i = 0; i < Rendering.Num(); ++i)
			{
				Parts += FString::Printf(TEXT(" [%s %s]"), *Rendering[i].MaterialSlotName.ToString(),
					Rendering[i].GeometrySettings.HairWidth_Override ? *FString::Printf(TEXT("%.3f cm"), Rendering[i].GeometrySettings.HairWidth) : TEXT("own width"));
			}
			UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: %d groups, %d material slots,%s, simulation %d"), *What, NumGroups, Groom->GetHairGroupsMaterials().Num(), *Parts,
				Groom->GetHairGroupsPhysics().Num() > 0 && Groom->GetHairGroupsPhysics()[0].SolverSettings.EnableSimulation ? 1 : 0);
		}
		if (!bCached || !bGroups)
		{
			UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: groom build failed (cached %d, %d groups, wanted %d)"), *What, bCached ? 1 : 0, NumGroups, WantedGroups);
		}
		FAssetRegistryModule::AssetCreated(Groom);
		Groom->MarkPackageDirty();
		ToSave.Add(Groom->GetPackage());

		const FString BindingPath = DLCreator::GetGroomPath(Name, bFemale, true);
		const FString BindingName = FPackageName::ObjectPathToObjectName(BindingPath);
		UPackage* BindingPackage = FreshPackage(BindingPath, BindingName);
		UGroomBindingAsset* Binding = NewObject<UGroomBindingAsset>(BindingPackage, *BindingName, RF_Public | RF_Standalone | RF_Transactional);
		Binding->SetGroomBindingType(EGroomBindingMeshType::SkeletalMesh);
		Binding->SetGroom(Groom);
		Binding->SetTargetSkeletalMesh(Head);
		Binding->SetNumInterpolationPoints(100);
		Binding->Build();
		FAssetCompilingManager::Get().FinishAllCompilation();
		FAssetRegistryModule::AssetCreated(Binding);
		Binding->MarkPackageDirty();
		ToSave.Add(BindingPackage);

		FBox3f Box(ForceInit);
		const FHairDescription Check = Groom->GetHairDescription();
		const TVertexAttributesConstRef<FVector3f> CP = Check.VertexAttributes().GetAttributesRef<FVector3f>(HairAttribute::Vertex::Position);
		for (int32 v = 0; v < Check.GetNumVertices(); v += 7) { Box += CP[FVertexID(v)]; }
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s -> %s (%d strands, %d points, bounds %s) + %s"), *What, *Groom->GetPathName(), Check.GetNumStrands(), Check.GetNumVertices(), *Box.ToString(), *BindingPath);
		return bCached && bGroups;
	}

	void LiftFitted(FStrands& S, const FSurface& Skin, bool bTied, const FString& What);
	bool IsTiedStyle(const DLCreator::FGroomStyle& Style);

	bool BuildOne(const DLCreator::FGroomStyle& Style, bool bFemale, bool bDump, TArray<UPackage*>& ToSave)
	{
		const FString What = FString::Printf(TEXT("%s (%s)"), Style.Name, bFemale ? TEXT("female") : TEXT("male"));
		UGroomAsset* Source = LoadObject<UGroomAsset>(nullptr, Style.Source, nullptr, LOAD_NoWarn | LOAD_Quiet);
		USkeletalMesh* Head = LoadObject<USkeletalMesh>(nullptr, DLCreator::GetHumanHeadMeshPath(bFemale), nullptr, LOAD_NoWarn | LOAD_Quiet);
		USkeletalMesh* Body = LoadObject<USkeletalMesh>(nullptr, DLCreator::GetHumanBodyMeshPath(bFemale), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Source || !Head)
		{
			UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: missing groom %s or head"), *What, Style.Source);
			return false;
		}

		FSurface HeadSkin;
		const bool bBrows = FCString::Strcmp(Style.Name, TEXT("Brows")) == 0;
		ReadSurface(Head, IsHeadSkin, bBrows ? 0.03f : 0.12f, [](const FVector3f&) { return true; }, HeadSkin);
		if (HeadSkin.Num() == 0)
		{
			UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: no head skin"), *What);
			return false;
		}

		FStrands S;
		S.Desc = Source->GetHairDescription();
		if (!ReadStrands(S) || S.Start.Num() < 10)
		{
			UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: groom has no readable strands"), *What);
			return false;
		}

		bool bFitted = false;
		if (Style.bMetaHumanSource)
		{
			bFitted = FitByCorrespondence(S, HeadSkin, What);
		}
		if (!bFitted)
		{
			FitToScalp(S, HeadSkin, bDump, What);
		}
		if (!bBrows)
		{
			HeadSkin.BuildGrid(1.5f);
			LiftFitted(S, HeadSkin, IsTiedStyle(Style), What);
		}

		// Collider: head skin and the shoulders, chest and back below it.
		FSurface Collider = HeadSkin;
		if (Body && !bBrows)
		{
			float NeckZ = TNumericLimits<float>::Max();
			for (const FVector3f& X : HeadSkin.P) { NeckZ = FMath::Min(NeckZ, X.Z); }
			ReadSurface(Body, [](const FString&) { return true; }, 0.5f, [NeckZ](const FVector3f& X) { return X.Z > NeckZ - 45.f; }, Collider);
		}
		Collider.BuildGrid(1.5f);
		PushOut(S, Collider, What);

		// Fitted copy.
		const FString GroomPath = DLCreator::GetGroomPath(Style.Name, bFemale, false);
		const FString GroomName = FPackageName::ObjectPathToObjectName(GroomPath);
		UPackage* GroomPackage = FreshPackage(GroomPath, GroomName);
		UGroomAsset* Groom = DuplicateObject<UGroomAsset>(Source, GroomPackage, *GroomName);
		Groom->SetFlags(RF_Public | RF_Standalone);
		return FinishGroom(Groom, MoveTemp(S.Desc), TConstArrayView<float>(), 0, Head, Style.Name, bFemale, What, ToSave);
	}

	// ===============================================================================================================
	// Hair grown strand by strand on the hero's own head: the "proc:" styles and the beards.
	// Head space: X to the side, +Y forward, +Z up, cm.
	// ===============================================================================================================

	uint32 Mix(uint32 X)
	{
		X ^= X >> 16; X *= 0x7feb352dU; X ^= X >> 15; X *= 0x846ca68bU; X ^= X >> 16;
		return X;
	}
	float Rand01(uint32 Seed, uint32 Salt) { return (Mix(Seed ^ Mix(Salt + 0x9e3779b9U)) & 0xffffffU) / 16777216.f; }
	float RandPM(uint32 Seed, uint32 Salt) { return Rand01(Seed, Salt) * 2.f - 1.f; }
	FVector3f RandDir(uint32 Seed, uint32 Salt)
	{
		const float Z = RandPM(Seed, Salt), A = Rand01(Seed, Salt + 101U) * UE_TWO_PI, R = FMath::Sqrt(FMath::Max(0.f, 1.f - Z * Z));
		return FVector3f(R * FMath::Cos(A), R * FMath::Sin(A), Z);
	}
	// 0 at A, 1 at B (either order).
	float Smooth(float A, float B, float V)
	{
		const float T = FMath::Clamp((V - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	// Away from the head's vertical axis, level (head space): the way a full head of hair stands out.
	FVector3f AwayFromAxis(const FVector3f& Center, const FVector3f& X, const FVector3f& Fallback)
	{
		const FVector3f Away(X.X - Center.X, X.Y - Center.Y, 0.f);
		return Away.SizeSquared() > 1.e-4f ? Away.GetSafeNormal() : Fallback;
	}

	// How far a strand point is moved out for root lift (GVolume): it rises off the scalp over the first 2.5 cm, holds,
	// and keeps half of it down the length. Dir: along the scalp normal at the root, turning to level and away from the
	// head further down (a fuller silhouette instead of hair pushed upwards).
	FVector3f RootLiftAt(const FVector3f& Center, const FVector3f& RootNormal, const FVector3f& X, float Along, float Lift)
	{
		const float Out = Smooth(1.f, 8.f, Along);
		const FVector3f Dir = (RootNormal * (1.f - Out) + AwayFromAxis(Center, X, RootNormal) * Out).GetSafeNormal();
		return Dir * (Lift * Smooth(0.f, 2.5f, Along) * FMath::Lerp(1.f, 0.5f, Smooth(4.f, 16.f, Along)));
	}

	// Smooth random value 0..1 over space (value noise): a random value per corner of a Cell sized grid, blended
	// smoothly between the 8 corners, so points close together get nearly the same value and there is no step at a
	// cell boundary.
	float SmoothNoise01(const FVector3f& P, float Cell, uint32 Salt)
	{
		const FVector3f G = P / Cell;
		const int32 X0 = FMath::FloorToInt(G.X), Y0 = FMath::FloorToInt(G.Y), Z0 = FMath::FloorToInt(G.Z);
		const float FX = Smooth(0.f, 1.f, G.X - X0), FY = Smooth(0.f, 1.f, G.Y - Y0), FZ = Smooth(0.f, 1.f, G.Z - Z0);
		float Sum = 0.f;
		for (int32 c = 0; c < 8; ++c)
		{
			const int32 DX = c & 1, DY = (c >> 1) & 1, DZ = (c >> 2) & 1;
			const uint32 Corner = Mix((uint32)(X0 + DX + 4096) * 73856093U ^ (uint32)(Y0 + DY + 4096) * 19349663U ^ (uint32)(Z0 + DZ + 4096) * 83492791U);
			Sum += Rand01(Corner, Salt) * (DX ? FX : 1.f - FX) * (DY ? FY : 1.f - FY) * (DZ ? FZ : 1.f - FZ);
		}
		return Sum;
	}

	// Fitted styles whose hair is gathered at a tie (ponytail, braids, knot): their scalp hair is slicked back to the
	// tie, so it gets no root lift (only the flyaways), like the tied hair grown here (GrowLocks, Target).
	bool IsTiedStyle(const DLCreator::FGroomStyle& Style)
	{
		for (const TCHAR* Part : Style.Parts)
		{
			if (Part && (FCString::Stricmp(Part, TEXT("Ponytail")) == 0 || FCString::Stricmp(Part, TEXT("Braids")) == 0
				|| FCString::Stricmp(Part, TEXT("Tail")) == 0 || FCString::Stricmp(Part, TEXT("Tails")) == 0 || FCString::Stricmp(Part, TEXT("Knot")) == 0))
			{
				return true;
			}
		}
		return false;
	}

	// Volume for the grooms made elsewhere (fitted, not grown here): every strand rooted on the scalp lifts off it and
	// the rest of the strand moves out with it. Strands rooted close together lift by nearly the same amount (smooth
	// noise over about 1.6 cm), so the hair keeps its locks instead of becoming an even shell, without steps between
	// neighbouring strands. A few long strands become flyaways. Tied styles (bTied) get the flyaways only. PushOut runs
	// after this. Skin: the head skin with its grid built.
	void LiftFitted(FStrands& S, const FSurface& Skin, bool bTied, const FString& What)
	{
		if ((GVolume.Volume <= 0.f && GVolume.Flyaways <= 0.f) || Skin.Num() == 0)
		{
			return;
		}
		FBox3f Box(ForceInit), Skull(ForceInit);
		for (const FVector3f& X : Skin.P) { Box += X; }
		for (const FVector3f& X : Skin.P)
		{
			if (X.Z > Box.Max.Z - 7.f) { Skull += X; }
		}
		const float Radius = Skull.IsValid ? FMath::Max(Skull.GetSize().X * 0.5f, 5.f) : 7.5f;
		const FVector3f Mid = Skull.IsValid ? Skull.GetCenter() : Box.GetCenter();
		const FVector3f Center(Mid.X, Mid.Y, Box.Max.Z - 1.2f * Radius);
		TAtomic<int32> Lifted(0), Loose(0);
		ParallelFor(S.Start.Num(), [&](int32 s)
		{
			const int32 Count = S.Count[s];
			if (Count < 3)
			{
				return;
			}
			const FVector3f Root = S.Pos[FVertexID(S.Start[s])];
			float D2;
			const int32 Near = Skin.Nearest(Root, 1, D2);
			if (Near == INDEX_NONE || D2 > 4.f)
			{
				return; // not rooted on the scalp
			}
			float Length = 0.f;
			for (int32 k = 1; k < Count; ++k)
			{
				Length += FVector3f::Dist(S.Pos[FVertexID(S.Start[s] + k)], S.Pos[FVertexID(S.Start[s] + k - 1)]);
			}
			if (Length < 0.3f)
			{
				return;
			}
			const FVector3f N = Skin.N[Near];
			const uint32 Seed = Mix((uint32)s * 2654435761U + 11U);
			const FVector3f Out = (Root - Center).GetSafeNormal();
			const float Up = Smooth(-0.3f, 0.9f, Out.Z);
			const float Lift = bTied ? 0.f : 0.45f * GVolume.Volume * (0.55f + 0.9f * SmoothNoise01(Root, 1.6f, 1)) * FMath::Lerp(0.4f, 1.f, Up) * FMath::Min(1.f, Length / 5.f);
			const bool bFly = Length > 6.f && Rand01(Seed, 2) < 0.006f * GVolume.Flyaways;
			const FVector3f FlyDir = (RandDir(Seed, 3) + Out * 1.2f).GetSafeNormal();
			const float FlyReach = FMath::Min(0.12f * Length, 3.f) * (0.5f + Rand01(Seed, 4));
			const float FlyFrom = 0.25f + 0.4f * Rand01(Seed, 5);
			float Along = 0.f;
			FVector3f Prev = Root;
			for (int32 k = 1; k < Count; ++k)
			{
				const FVertexID Id(S.Start[s] + k);
				const FVector3f X = S.Pos[Id];
				Along += FVector3f::Dist(X, Prev);
				Prev = X;
				FVector3f Move = FVector3f::ZeroVector;
				if (Lift > 0.f)
				{
					Move += RootLiftAt(Center, N, X, Along, Lift);
				}
				if (bFly)
				{
					Move += FlyDir * (FlyReach * FMath::Square(Smooth(FlyFrom, 1.f, Along / Length)));
				}
				S.Pos[Id] = X + Move;
			}
			Lifted += Lift > 0.f ? 1 : 0;
			Loose += bFly ? 1 : 0;
		});
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: volume %.2f, %d of %d strands lifted off the scalp, %d flyaways"),
			*What, GVolume.Volume, Lifted.Load(), S.Start.Num(), Loose.Load());
	}

	// Where scalp hair grows: the roots of the MetaHuman reference groom, moved onto this head. Their density gives a
	// natural hairline (forehead, temples, sideburns, around the ears, nape).
	const TCHAR* GrowthGroom = TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom.Hair_MyAdvancedGroom");

	struct FGrowth
	{
		static constexpr float Radius = 0.8f;
		FSurface Roots;
		float Full = 1.f; // roots within Radius of a point well inside the hairline

		int32 Count(const FVector3f& X) const
		{
			const FIntVector C = Roots.CellOf(X);
			int32 N = 0;
			for (int32 z = -1; z <= 1; ++z)
			for (int32 y = -1; y <= 1; ++y)
			for (int32 x = -1; x <= 1; ++x)
			{
				const FIntVector Q = C + FIntVector(x, y, z);
				if (!Roots.Inside(Q)) { continue; }
				const int32 F = Roots.Flat(Q);
				for (int32 k = Roots.CellStart[F]; k < Roots.CellStart[F + 1]; ++k)
				{
					N += (Roots.P[Roots.CellItems[k]] - X).SizeSquared() < Radius * Radius ? 1 : 0;
				}
			}
			return N;
		}
		float At(const FVector3f& X) const { return Smooth(0.3f * Full, 0.8f * Full, (float)Count(X)); }
	};

	bool BuildGrowth(const FSurface& Head, FGrowth& Out, const FString& What)
	{
		UGroomAsset* Ref = LoadObject<UGroomAsset>(nullptr, GrowthGroom, nullptr, LOAD_NoWarn | LOAD_Quiet);
		FDisplacementField Field;
		if (!Ref || !MakeField(Head, Field, What))
		{
			return false;
		}
		FStrands S;
		S.Desc = Ref->GetHairDescription();
		if (!ReadStrands(S) || S.Start.Num() < 1000)
		{
			return false;
		}
		Out.Roots.P.SetNumUninitialized(S.Start.Num());
		ParallelFor(S.Start.Num(), [&](int32 s)
		{
			const FVector3f R = S.Pos[FVertexID(S.Start[s])];
			bool bNear;
			Out.Roots.P[s] = R + Field.At(R, bNear);
		});
		Out.Roots.BuildGrid(FGrowth::Radius);
		TArray<int32> Counts;
		for (const FVector3f& X : Head.P)
		{
			const int32 N = Out.Count(X);
			if (N > 0) { Counts.Add(N); }
		}
		if (Counts.Num() < 200)
		{
			return false;
		}
		Counts.Sort();
		Out.Full = (float)Counts[Counts.Num() * 6 / 10];
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: hair growth from %d reference roots, %d of %d head points under hair, full density %.0f roots per %.1f cm"),
			*What, S.Start.Num(), Counts.Num(), Head.Num(), Out.Full, FGrowth::Radius);
		return true;
	}

	// Closes the holes in the mask of where scalp hair grows (the reference groom is thin at the back of the head: that
	// was a bald patch in every grown style and a pale patch in the scalp shade), and makes the shade that is drawn on
	// the skin under the hair: the mask blurred over 2 cm, so it is gone at the hairline instead of ending in a dark step.
	void FinishScalp(const FSurface& Skin, TConstArrayView<FIntVector> Tris, const FVector3f& Nose, TArray<float>& Growth, TArray<float>& Shade, const FString& What)
	{
		const int32 Num = Skin.Num();
		Shade.Init(0.f, Num);
		if (Num == 0 || Tris.Num() == 0 || Growth.Num() != Num)
		{
			return;
		}
		// Neighbours of every point.
		TArray<int32> First;
		First.Init(0, Num + 1);
		for (const FIntVector& T : Tris)
		{
			for (int32 k = 0; k < 3; ++k) { First[T[k] + 1] += 2; }
		}
		for (int32 i = 1; i <= Num; ++i) { First[i] += First[i - 1]; }
		TArray<int32> Links;
		Links.SetNumUninitialized(First[Num]);
		{
			TArray<int32> Fill(First.GetData(), Num);
			for (const FIntVector& T : Tris)
			{
				for (int32 k = 0; k < 3; ++k)
				{
					Links[Fill[T[k]]++] = T[(k + 1) % 3];
					Links[Fill[T[k]]++] = T[(k + 2) % 3];
				}
			}
		}
		// Distance over the skin from the points that start at 0, through the points that pass Through.
		constexpr float Far = 1.e9f;
		struct FNode
		{
			float D;
			int32 V;
			bool operator<(const FNode& Other) const { return D < Other.D; }
		};
		auto Spread = [&](TArray<float>& Dist, TFunctionRef<bool(int32)> Through, float Max)
		{
			TArray<FNode> Heap;
			for (int32 i = 0; i < Num; ++i)
			{
				if (Dist[i] == 0.f) { Heap.HeapPush(FNode{ 0.f, i }); }
			}
			while (Heap.Num() > 0)
			{
				FNode Top;
				Heap.HeapPop(Top);
				if (Top.D > Dist[Top.V])
				{
					continue;
				}
				for (int32 k = First[Top.V]; k < First[Top.V + 1]; ++k)
				{
					const int32 N = Links[k];
					const float D = Top.D + FVector3f::Dist(Skin.P[N], Skin.P[Top.V]);
					if (D < Dist[N] && D <= Max && Through(N))
					{
						Dist[N] = D;
						Heap.HeapPush(FNode{ D, N });
					}
				}
			}
		};

		// Holes: bare skin that cannot be reached from the nose without crossing hair. A gap in the hairline narrower
		// than two Leak does not count as a way in.
		constexpr float Leak = 0.45f;
		TBitArray<> Bare(false, Num);
		TArray<float> ToHair;
		ToHair.Init(Far, Num);
		int32 Hairy = 0;
		for (int32 i = 0; i < Num; ++i)
		{
			Bare[i] = Growth[i] < 0.5f;
			if (!Bare[i]) { ToHair[i] = 0.f; ++Hairy; }
		}
		Spread(ToHair, [](int32) { return true; }, Far * 0.5f);
		int32 Seed = INDEX_NONE;
		float SeedDist = Far;
		for (int32 i = 0; i < Num; ++i)
		{
			const float D = FVector3f::DistSquared(Skin.P[i], Nose);
			if (Bare[i] && ToHair[i] > 2.f && D < SeedDist) { SeedDist = D; Seed = i; }
		}
		int32 Filled = 0;
		if (Seed != INDEX_NONE && Hairy > 0)
		{
			TArray<float> Open;
			Open.Init(Far, Num);
			Open[Seed] = 0.f;
			TArray<int32> Stack;
			Stack.Add(Seed);
			while (Stack.Num() > 0)
			{
				const int32 V = Stack.Pop(EAllowShrinking::No);
				for (int32 k = First[V]; k < First[V + 1]; ++k)
				{
					const int32 N = Links[k];
					if (Bare[N] && ToHair[N] > Leak && Open[N] != 0.f)
					{
						Open[N] = 0.f;
						Stack.Add(N);
					}
				}
			}
			Spread(Open, [&Bare](int32 N) { return (bool)Bare[N]; }, Leak + 0.6f);
			TArray<int32> Holes;
			FBox3f Box(ForceInit);
			for (int32 i = 0; i < Num; ++i)
			{
				if (Bare[i] && Open[i] >= Far && ToHair[i] < Far * 0.5f)
				{
					Holes.Add(i);
					Box += Skin.P[i];
				}
			}
			if (Holes.Num() * 2 > Hairy)
			{
				UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: hair mask not closed, %d points look enclosed against %d under hair"), *What, Holes.Num(), Hairy);
			}
			else
			{
				for (const int32 i : Holes) { Growth[i] = 1.f; }
				Filled = Holes.Num();
				if (Filled > 0)
				{
					UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: closed %d points of bare skin inside the hair (%s to %s)"), *What, Filled, *Box.Min.ToString(), *Box.Max.ToString());
				}
			}
		}
		else
		{
			UE_LOG(LogDLCreatorGrooms, Warning, TEXT("%s: hair mask not closed (no bare skin found at the nose)"), *What);
		}

		// Soften the per-point steps of the mask.
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const TArray<float> Old = Growth;
			for (int32 i = 0; i < Num; ++i)
			{
				float Sum = 0.f;
				for (int32 k = First[i]; k < First[i + 1]; ++k) { Sum += Old[Links[k]]; }
				const int32 Count = First[i + 1] - First[i];
				if (Count > 0) { Growth[i] = 0.5f * Old[i] + 0.5f * Sum / Count; }
			}
		}

		// The shade.
		FSurface Grid;
		Grid.P = Skin.P;
		Grid.BuildGrid(2.f);
		ParallelFor(Num, [&](int32 i)
		{
			const FVector3f& X = Grid.P[i];
			const FIntVector C = Grid.CellOf(X);
			float Sum = 0.f, Weight = 0.f;
			for (int32 z = -1; z <= 1; ++z)
			for (int32 y = -1; y <= 1; ++y)
			for (int32 x = -1; x <= 1; ++x)
			{
				const FIntVector Q = C + FIntVector(x, y, z);
				if (!Grid.Inside(Q)) { continue; }
				const int32 Cell = Grid.Flat(Q);
				for (int32 k = Grid.CellStart[Cell]; k < Grid.CellStart[Cell + 1]; ++k)
				{
					const int32 j = Grid.CellItems[k];
					const float D2 = FVector3f::DistSquared(Grid.P[j], X);
					if (D2 < 4.f)
					{
						const float W = FMath::Exp(-D2 * 0.5f);
						Sum += W * Growth[j];
						Weight += W;
					}
				}
			}
			Shade[i] = Weight > 0.f ? Smooth(0.35f, 0.95f, Sum / Weight) : 0.f;
		});
		int32 Shaded = 0;
		for (const float V : Shade) { Shaded += V > 0.5f ? 1 : 0; }
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: scalp of %d points under hair (%d closed), %d shaded"), *What, Hairy + Filled, Filled, Shaded);
	}

	// A per-point value of a head skin (grid built) at any point near it: for the lower LODs of the head.
	float SampleSkin(const FSurface& Skin, TConstArrayView<float> Values, const FVector3f& X)
	{
		const FIntVector C = Skin.CellOf(X);
		float Sum = 0.f, Weight = 0.f;
		for (int32 z = -1; z <= 1; ++z)
		for (int32 y = -1; y <= 1; ++y)
		for (int32 x = -1; x <= 1; ++x)
		{
			const FIntVector Q = C + FIntVector(x, y, z);
			if (!Skin.Inside(Q)) { continue; }
			const int32 Cell = Skin.Flat(Q);
			for (int32 k = Skin.CellStart[Cell]; k < Skin.CellStart[Cell + 1]; ++k)
			{
				const int32 j = Skin.CellItems[k];
				const float D2 = FVector3f::DistSquared(Skin.P[j], X);
				if (D2 < 1.f)
				{
					const float W = 1.f / (D2 * D2 + 1.e-6f);
					Sum += W * Values[j];
					Weight += W;
				}
			}
		}
		if (Weight > 0.f)
		{
			return Sum / Weight;
		}
		float D2 = 0.f;
		const int32 Near = Skin.Nearest(X, 2, D2);
		return Near != INDEX_NONE && D2 < 9.f ? Values[Near] : 0.f;
	}

	// Lip-ness of the face texture: the same measure M_DL_HumanFaceMale uses to keep stubble off the lips.
	struct FLipMap
	{
		int32 W = 0, H = 0;
		TArray<uint8> Lip;

		bool Load()
		{
			UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/Materials/T_Head_BC_VT.T_Head_BC_VT"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Tex || !Tex->Source.IsValid() || Tex->Source.GetFormat() != TSF_BGRA8)
			{
				return false;
			}
			const int32 SW = Tex->Source.GetSizeX(), SH = Tex->Source.GetSizeY();
			TArray64<uint8> Data;
			if (SW < 16 || SH < 16 || !Tex->Source.GetMipData(Data, 0) || Data.Num() < (int64)SW * SH * 4)
			{
				return false;
			}
			auto Texel = [&](int32 X, int32 Y) { const int64 i = ((int64)Y * SW + X) * 4; return FColor(Data[i + 2], Data[i + 1], Data[i], 255); };
			// The texture's own average skin colour: the patch DLCreatorBuild's AverageColor reads.
			const int32 Skip = FMath::Max(1, SW / 512);
			FLinearColor Sum(0, 0, 0, 0);
			int64 N = 0;
			for (int32 Y = SH * 30 / 100; Y < SH * 50 / 100; Y += Skip)
			{
				for (int32 X = SW * 35 / 100; X < SW * 65 / 100; X += Skip)
				{
					const FColor C = Texel(X, Y);
					if (C.R + C.G + C.B < 60) { continue; }
					Sum += FLinearColor(C);
					++N;
				}
			}
			if (N == 0)
			{
				return false;
			}
			const FLinearColor Ref = Sum / (float)N;
			const float RefRatio = 1.12f * Ref.R / FMath::Max(Ref.G, 0.01f);
			const int32 Stride = FMath::Max(1, SW / 1024);
			W = SW / Stride;
			H = SH / Stride;
			Lip.SetNumUninitialized(W * H);
			for (int32 Y = 0; Y < H; ++Y)
			{
				for (int32 X = 0; X < W; ++X)
				{
					const FLinearColor C(Texel(X * Stride, Y * Stride));
					Lip[Y * W + X] = (uint8)(255.f * FMath::Clamp((C.R / (C.G + 0.01f) - RefRatio) * 5.f, 0.f, 1.f));
				}
			}
			return true;
		}

		float At(const FVector2f& UV) const
		{
			if (W == 0)
			{
				return 0.f;
			}
			const int32 X = FMath::Clamp((int32)(FMath::Frac(UV.X) * W), 0, W - 1), Y = FMath::Clamp((int32)(FMath::Frac(UV.Y) * H), 0, H - 1);
			return Lip[Y * W + X] / 255.f;
		}
	};

	// One hero head, ready to grow hair on.
	struct FHeadModel
	{
		bool bFemale = false;
		USkeletalMesh* Mesh = nullptr;
		FSurface Skin;                 // head skin, LOD0
		TArray<FIntVector> Tris;       // its triangles (indices into Skin)
		TArray<FVector2f> UV;          // per skin point
		TArray<float> Growth;          // per skin point: scalp hair
		TArray<float> Shade;           // per skin point: hair-coloured skin under the hair, gone at the hairline
		bool bRefGrowth = false;       // Growth comes from the reference groom (not from the helmet line)
		TArray<float> Beard, Mustache, Goatee; // per skin point: facial hair areas (men)
		FSurface Collider;             // head skin, shoulders, chest and back
		FVector3f Nose = FVector3f::ZeroVector, Center = FVector3f::ZeroVector;
		float TopZ = 0.f, MinZ = 0.f, Radius = 7.5f;
		// The mouth, as heights against the nose tip.
		float LipTop = -3.2f, LipBottom = -5.3f, MouthHalf = 2.6f;

		FVector3f Dir(const FVector3f& P) const { return (P - Center).GetSafeNormal(); }
		float LipMid() const { return 0.5f * (LipTop + LipBottom); }
	};

	void BuildBeardAreas(FHeadModel& H, const FString& What)
	{
		const int32 Num = H.Skin.Num();
		H.Beard.Init(0.f, Num);
		H.Mustache.Init(0.f, Num);
		H.Goatee.Init(0.f, Num);
		FLipMap Map;
		const bool bMap = Map.Load();
		TArray<float> Lip;
		Lip.Init(0.f, Num);
		// Front-most skin over (X, Z): what lies behind it around the mouth is the inside of the mouth.
		TMap<FIntPoint, float> Front;
		auto Key = [](const FVector3f& P) { return FIntPoint(FMath::FloorToInt(P.X / 0.3f), FMath::FloorToInt(P.Z / 0.3f)); };
		for (const FVector3f& P : H.Skin.P)
		{
			float& Y = Front.FindOrAdd(Key(P), -TNumericLimits<float>::Max());
			Y = FMath::Max(Y, P.Y);
		}
		auto Outer = [&](const FVector3f& P) { return P.Y > Front.FindChecked(Key(P)) - 0.7f; };

		float Top = -TNumericLimits<float>::Max(), Bottom = TNumericLimits<float>::Max(), Half = 0.f;
		int32 LipPoints = 0;
		for (int32 i = 0; i < Num; ++i)
		{
			const FVector3f& P = H.Skin.P[i];
			Lip[i] = bMap ? Map.At(H.UV[i]) : 0.f;
			const float X = FMath::Abs(P.X), DZ = P.Z - H.Nose.Z, DY = P.Y - H.Nose.Y;
			if (Lip[i] > 0.6f && X < 3.6f && DZ < -2.f && DZ > -7.5f && DY > -4.5f && Outer(P))
			{
				if (X < 1.f)
				{
					Top = FMath::Max(Top, DZ);
					Bottom = FMath::Min(Bottom, DZ);
				}
				Half = FMath::Max(Half, X);
				++LipPoints;
			}
		}
		const bool bLips = LipPoints > 50 && Top > -4.6f && Top < -1.8f && Bottom > -7.5f && Bottom < -4.f && Half > 1.6f && Half < 3.6f;
		if (bLips)
		{
			H.LipTop = Top;
			H.LipBottom = Bottom;
			H.MouthHalf = Half;
		}
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: lips %s (texture %d, %d lip points): top %.1f, bottom %.1f, half width %.1f cm against the nose tip"),
			*What, bLips ? TEXT("found") : TEXT("NOT found, using defaults"), bMap ? 1 : 0, LipPoints, H.LipTop, H.LipBottom, H.MouthHalf);

		const float Mid = H.LipMid(), Wide = H.MouthHalf;
		int32 Painted = 0;
		for (int32 i = 0; i < Num; ++i)
		{
			const FVector3f& P = H.Skin.P[i];
			const float X = FMath::Abs(P.X), DZ = P.Z - H.Nose.Z, DY = P.Y - H.Nose.Y;
			float NotLip = 1.f - Lip[i];
			if (!bLips && X < Wide && DZ < H.LipTop && DZ > H.LipBottom)
			{
				NotLip = 0.f;
			}
			const bool bMouthZone = X < 4.f && DZ < -1.f && DZ > H.LipBottom - 1.f;
			const float Seen = (!bMouthZone || Outer(P)) ? NotLip : 0.f;
			// The shaved-beard mask of the face material (DLCreatorBuild PaintHeadMasks).
			const float Line = FMath::Lerp(-2.1f, 0.8f, Smooth(2.2f, 7.2f, X));
			float M = 1.f - Smooth(Line - 1.0f, Line + 0.4f, DZ);
			M *= Smooth(-15.f, -11.5f, DZ);
			M *= Smooth(-10.f, -7.8f, DY);
			M *= Smooth(H.MinZ + 3.f, H.MinZ + 6.f, P.Z);
			// Upper lip: from under the nose to the mouth line, a little wider than the mouth.
			const float Mu = (1.f - Smooth(-1.9f, -1.35f, DZ)) * (1.f - Smooth(Wide + 0.5f, Wide + 1.0f, X)) * Smooth(Mid - 0.6f, Mid, DZ) * Smooth(-7.f, -5.5f, DY);
			// Chin and the strips beside the mouth that join it to the mustache.
			const float Chin = M * (1.f - Smooth(Wide + 0.5f, Wide + 1.1f, X)) * (1.f - Smooth(Mid - 0.2f, Mid + 0.3f, DZ)) * Smooth(-7.f, -5.f, DY);
			H.Beard[i] = FMath::Max(M, Mu) * Seen;
			H.Mustache[i] = Mu * Seen;
			H.Goatee[i] = FMath::Max(Mu, Chin) * Seen;
			Painted += H.Beard[i] > 0.5f ? 1 : 0;
		}
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: beard grows on %d head points"), *What, Painted);
	}

	// The head's skin: its points, triangles, landmarks and where scalp hair grows on it. H.Mesh is set by the caller.
	bool BuildHeadSkin(FHeadModel& H, const FString& What)
	{
		if (!ReadSurface(H.Mesh, IsHeadSkin, 0.12f, [](const FVector3f&) { return true; }, H.Skin))
		{
			UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: no head skin"), *What);
			return false;
		}
		const FMeshDescription* MD = H.Mesh->GetMeshDescription(0);
		const int32 Num = H.Skin.Num();

		// Triangles and texture coordinates.
		TArray<int32> IndexOf;
		IndexOf.Init(INDEX_NONE, MD->Vertices().GetArraySize());
		for (int32 i = 0; i < Num; ++i) { IndexOf[H.Skin.SourceIds[i]] = i; }
		H.UV.Init(FVector2f::ZeroVector, Num);
		TPolygonGroupAttributesConstRef<FName> Slots = MD->PolygonGroupAttributes().GetAttributesRef<FName>(MeshAttribute::PolygonGroup::ImportedMaterialSlotName);
		TVertexInstanceAttributesConstRef<FVector2f> UVs = MD->VertexInstanceAttributes().GetAttributesRef<FVector2f>(MeshAttribute::VertexInstance::TextureCoordinate);
		for (const FTriangleID T : MD->Triangles().GetElementIDs())
		{
			if (Slots.IsValid() && !IsHeadSkin(Slots[MD->GetTrianglePolygonGroup(T)].ToString()))
			{
				continue;
			}
			TArrayView<const FVertexID> V = MD->GetTriangleVertices(T);
			TArrayView<const FVertexInstanceID> VI = MD->GetTriangleVertexInstances(T);
			const FIntVector Tri(IndexOf[V[0].GetValue()], IndexOf[V[1].GetValue()], IndexOf[V[2].GetValue()]);
			if (Tri.X == INDEX_NONE || Tri.Y == INDEX_NONE || Tri.Z == INDEX_NONE)
			{
				continue;
			}
			H.Tris.Add(Tri);
			if (UVs.IsValid())
			{
				for (int32 k = 0; k < 3; ++k) { H.UV[Tri[k]] = UVs.Get(VI[k], 0); }
			}
		}

		// Landmarks.
		FBox3f Box(ForceInit);
		for (const FVector3f& P : H.Skin.P) { Box += P; }
		H.TopZ = Box.Max.Z;
		H.MinZ = Box.Min.Z;
		H.Nose = FVector3f(0.f, -TNumericLimits<float>::Max(), 0.f);
		FBox3f Skull(ForceInit);
		for (const FVector3f& P : H.Skin.P)
		{
			if (FMath::Abs(P.X) < 1.5f && P.Z > H.MinZ + 12.f && P.Y > H.Nose.Y) { H.Nose = P; }
			if (P.Z > H.TopZ - 7.f) { Skull += P; }
		}
		H.Radius = Skull.GetSize().X * 0.5f;
		H.Center = FVector3f(Skull.GetCenter().X, Skull.GetCenter().Y, H.TopZ - 1.2f * H.Radius);

		// Hairline.
		H.Growth.Init(0.f, Num);
		FGrowth Growth;
		const bool bGrowth = BuildGrowth(H.Skin, Growth, What);
		for (int32 i = 0; i < Num; ++i)
		{
			const FVector3f& P = H.Skin.P[i];
			if (bGrowth)
			{
				H.Growth[i] = Growth.At(P);
			}
			else
			{
				// No reference groom: the helmet line of the face material (a straight cut across the forehead).
				const float DZ = P.Z - H.Nose.Z, DY = P.Y - H.Nose.Y;
				const float Hairline = FMath::Lerp(-3.f, 7.f, Smooth(-17.f, -8.f, DY));
				H.Growth[i] = Smooth(0.5f, 0.75f, FMath::Clamp(0.5f + (DZ - Hairline) / 5.f, 0.f, 1.f));
			}
		}
		if (!bGrowth)
		{
			UE_LOG(LogDLCreatorGrooms, Warning, TEXT("%s: no reference hairline, using the helmet line"), *What);
		}
		H.bRefGrowth = bGrowth;
		FinishScalp(H.Skin, H.Tris, H.Nose, H.Growth, H.Shade, What);
		return H.Tris.Num() > 0;
	}

	bool BuildHeadModel(bool bFemale, FHeadModel& H)
	{
		const FString What = bFemale ? TEXT("Female head") : TEXT("Male head");
		H.bFemale = bFemale;
		H.Mesh = LoadObject<USkeletalMesh>(nullptr, DLCreator::GetHumanHeadMeshPath(bFemale), nullptr, LOAD_NoWarn | LOAD_Quiet);
		USkeletalMesh* Body = LoadObject<USkeletalMesh>(nullptr, DLCreator::GetHumanBodyMeshPath(bFemale), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!BuildHeadSkin(H, What))
		{
			return false;
		}
		const int32 Num = H.Skin.Num();
		int32 Hairy = 0;
		for (const float G : H.Growth) { Hairy += G > 0.5f ? 1 : 0; }

		// Collider: head skin and the shoulders, chest and back below it.
		H.Collider = H.Skin;
		if (Body)
		{
			ReadSurface(Body, [](const FString&) { return true; }, 0.5f, [MinZ = H.MinZ](const FVector3f& X) { return X.Z > MinZ - 45.f; }, H.Collider);
		}
		H.Collider.BuildGrid(1.5f);
		H.Skin.BuildGrid(1.5f);

		if (!bFemale)
		{
			BuildBeardAreas(H, What);
		}
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: %d skin points, %d triangles, %d under hair, nose tip %s, skull centre %s radius %.1f, top Z %.1f"),
			*What, Num, H.Tris.Num(), Hairy, *H.Nose.ToString(), *H.Center.ToString(), H.Radius, H.TopZ);
		return H.Tris.Num() > 0 && Hairy > 100;
	}

	// How the hair of one area of the head is grown.
	struct FLook
	{
		float Length = 8.f;          // cm
		float LengthVar = 0.15f;     // +- share of the length, per lock
		float FadeLow = 1.f;         // length at the bottom of the hairline against the top of the head (1 = same)
		FVector3f Comb = FVector3f(0.f, -0.3f, -1.f); // where it is combed to; with bMirror X means "away from the middle"
		bool bMirror = true;
		float Lift = 0.25f;          // 0 = leaves the scalp lying flat, 1 = standing straight up
		float Stiff = 1.5f;          // cm before it starts to hang
		float Fall = 6.f;            // cm over which it gives in to gravity
		float Gravity = 1.f;         // how far it gives in; 0 = spikes that keep their direction
		float Hug = 0.f;             // pulled back onto the scalp when it drifts off (combed flat, tied back)
		float Turn = 0.5f;           // how fast it follows its direction, per cm
		float Volume = 0.3f;         // cm the top layers stand off the skin
		float Wave = 0.f, WaveLen = 7.f;    // cm sideways at the tips, cm per wave
		float Curl = 0.f, CurlPitch = 2.f;  // helix radius in cm, cm per turn
		float Clump = 0.45f;         // how much a lock narrows towards its tip
		float Jitter = 0.12f;        // random comb direction per lock
		float Frizz = 0.03f;         // stray at the tip, as a share of the length
		float Lock = 1.1f;           // lock size on the scalp in cm (0 = every strand on its own)
		float Step = 0.6f;           // cm between points
		float Width = 0.035f;        // strand width at the root, cm
		int32 Group = 0;             // the part of the style it belongs to
		// Volume (set by MakeAiry from GVolume; 0 = off, as for the beards).
		float RootLift = 0.f;        // cm a lock rises off the scalp near its root (and keeps half of it down the length)
		float ClumpVar = 0.f;        // +- share of Clump per lock: some locks hold together, some open up
		float Flyaway = 0.f;         // share of the strands that leave their lock towards the tip
		float FlyawayReach = 0.12f;  // how far a flyaway gets from its lock, as a share of the length (at most 3 cm)
	};

	struct FRoot
	{
		FVector3f P = FVector3f::ZeroVector, N = FVector3f::UpVector;
		FVector3f Bary = FVector3f::ZeroVector;
		int32 Tri = 0;
		uint32 Seed = 0;
		const FLook* Look = nullptr;
		float LengthScale = 1.f;
		int32 Tie = INDEX_NONE;
	};

	// The strands of one groom, groups in order.
	struct FProc
	{
		// Hair is cut at run time by dropping whole control points (the length sliders work on each point's share of
		// its strand's length): a strand needs enough of them to get shorter instead of vanishing. Their places differ
		// from strand to strand, so that a cut moves through the hair evenly and not in steps.
		static constexpr int32 MinPoints = 9;

		TArray<FVector3f> Points;
		TArray<float> Widths;
		TArray<int32> Start, Count, Group;
		int32 NumGroups = 1;
		TArray<float> GroupWidth; // widest strand of each group, cm

		void Add(TConstArrayView<FVector3f> P, float Width, int32 InGroup)
		{
			if (P.Num() < 2 || InGroup < 0)
			{
				return;
			}
			if (!GroupWidth.IsValidIndex(InGroup))
			{
				GroupWidth.SetNumZeroed(InGroup + 1);
			}
			GroupWidth[InGroup] = FMath::Max(GroupWidth[InGroup], Width);
			// Full width for most of the length, thinning out over the last third.
			auto Taper = [Width](float U) { return Width * FMath::Lerp(1.f, 0.3f, Smooth(0.65f, 1.f, U)); };
			const uint32 Seed = (uint32)Start.Num() * 2654435761U + 97U;
			Start.Add(Points.Num());
			Group.Add(InGroup);
			if (P.Num() >= MinPoints)
			{
				Count.Add(P.Num());
				for (int32 k = 0; k < P.Num(); ++k)
				{
					Points.Add(P[k]);
					Widths.Add(Taper((float)k / (P.Num() - 1)));
				}
				return;
			}
			// Same shape, MinPoints points along it.
			TArray<float, TInlineAllocator<16>> Len;
			Len.Add(0.f);
			for (int32 k = 1; k < P.Num(); ++k)
			{
				Len.Add(Len.Last() + FVector3f::Dist(P[k], P[k - 1]));
			}
			const float Total = Len.Last();
			const float Phase = Rand01(Seed, 77);
			Count.Add(MinPoints);
			int32 Seg = 1;
			for (int32 k = 0; k < MinPoints; ++k)
			{
				const float U = k == 0 ? 0.f : k == MinPoints - 1 ? 1.f : (k - 0.5f + Phase) / (MinPoints - 1);
				const float At = U * Total;
				while (Seg < P.Num() - 1 && Len[Seg] < At)
				{
					++Seg;
				}
				const float Span = Len[Seg] - Len[Seg - 1];
				const float T = Span > 1.e-6f ? FMath::Clamp((At - Len[Seg - 1]) / Span, 0.f, 1.f) : 0.f;
				Points.Add(FMath::Lerp(P[Seg - 1], P[Seg], T));
				Widths.Add(Taper(U));
			}
		}
	};

	float Interp(const FHeadModel& H, TConstArrayView<float> Values, const FRoot& R)
	{
		const FIntVector& T = H.Tris[R.Tri];
		return R.Bary.X * Values[T.X] + R.Bary.Y * Values[T.Y] + R.Bary.Z * Values[T.Z];
	}

	float WeightedArea(const FHeadModel& H, TConstArrayView<float> Weight)
	{
		double Total = 0.0;
		for (const FIntVector& T : H.Tris)
		{
			const float Area = 0.5f * FVector3f::CrossProduct(H.Skin.P[T.Y] - H.Skin.P[T.X], H.Skin.P[T.Z] - H.Skin.P[T.X]).Size();
			Total += (double)Area * (Weight[T.X] + Weight[T.Y] + Weight[T.Z]) / 3.0;
		}
		return (float)Total;
	}

	// Roots spread evenly over the skin, as many per cm2 as Weight says.
	void SampleRoots(const FHeadModel& H, TConstArrayView<float> Weight, int32 Count, uint32 Seed, TArray<FRoot>& Out)
	{
		TArray<double> Cum;
		Cum.Reserve(H.Tris.Num());
		double Total = 0.0;
		for (const FIntVector& T : H.Tris)
		{
			const float Area = 0.5f * FVector3f::CrossProduct(H.Skin.P[T.Y] - H.Skin.P[T.X], H.Skin.P[T.Z] - H.Skin.P[T.X]).Size();
			Total += (double)Area * (Weight[T.X] + Weight[T.Y] + Weight[T.Z]) / 3.0;
			Cum.Add(Total);
		}
		if (Total <= 0.0 || Count <= 0)
		{
			return;
		}
		Out.Reserve(Out.Num() + Count);
		for (int32 i = 0; i < Count; ++i)
		{
			const uint32 S = Mix(Seed + (uint32)i * 7919U);
			const double U = ((double)i + Rand01(S, 1)) / Count * Total;
			const int32 T = FMath::Min((int32)Algo::LowerBound(Cum, U), H.Tris.Num() - 1);
			const float R1 = FMath::Sqrt(Rand01(S, 2)), R2 = Rand01(S, 3);
			const FVector3f B(1.f - R1, R1 * (1.f - R2), R1 * R2);
			const FIntVector& Tri = H.Tris[T];
			if (B.X * Weight[Tri.X] + B.Y * Weight[Tri.Y] + B.Z * Weight[Tri.Z] < 0.12f)
			{
				continue; // the soft edge of the area: thins out, then stops
			}
			FRoot& R = Out.AddDefaulted_GetRef();
			R.P = H.Skin.P[Tri.X] * B.X + H.Skin.P[Tri.Y] * B.Y + H.Skin.P[Tri.Z] * B.Z;
			R.N = (H.Skin.N[Tri.X] * B.X + H.Skin.N[Tri.Y] * B.Y + H.Skin.N[Tri.Z] * B.Z).GetSafeNormal();
			R.Bary = B;
			R.Tri = T;
			R.Seed = S;
		}
	}

	// The middle strand of a lock: its points, and how its cross-section has turned at each of them.
	struct FGuide
	{
		TArray<FVector3f> P;
		TArray<FQuat4f> Q;
		float Step = 0.5f;
	};

	// Grows a strand from the scalp: it starts in the direction it is combed, gives in to gravity along its length,
	// and slides over the head and shoulders instead of passing through them. Target: a point to run to (tied hair).
	void GrowGuide(const FHeadModel& H, const FLook& L, const FVector3f& Root, const FVector3f& Normal, uint32 Seed, float Length, float Layer, const FVector3f* Target, FGuide& Out)
	{
		const int32 Num = FMath::Clamp(FMath::CeilToInt(Length / FMath::Max(L.Step, 0.05f)) + 1, 4, 44);
		const float Step = Length / (Num - 1);
		Out.Step = Step;
		const float Side = !L.bMirror ? 1.f : (FMath::Abs(Root.X - H.Center.X) < 0.35f ? (Rand01(Seed, 9) < 0.5f ? -1.f : 1.f) : (Root.X > H.Center.X ? 1.f : -1.f));
		FVector3f Comb = FVector3f(L.Comb.X * Side, L.Comb.Y, L.Comb.Z).GetSafeNormal();
		Comb = (Comb + RandDir(Seed, 11) * L.Jitter).GetSafeNormal();
		const FVector3f First = Target ? (*Target - Root).GetSafeNormal() : Comb;
		FVector3f Tangent = First - Normal * FVector3f::DotProduct(First, Normal);
		if (Tangent.SizeSquared() < 1.e-4f)
		{
			Tangent = FVector3f::CrossProduct(Normal, FVector3f(1.f, 0.f, 0.f));
		}
		Tangent.Normalize();
		FVector3f D = (Tangent * (1.f - L.Lift) + Normal * L.Lift).GetSafeNormal();
		const FVector3f Keep = D;
		const FVector3f Down(0.f, -0.05f, -1.f);
		FVector3f P = Root + Normal * 0.02f;
		FQuat4f Q = FQuat4f::Identity;
		Out.P.Reset(Num);
		Out.Q.Reset(Num);
		Out.P.Add(P);
		Out.Q.Add(Q);
		FVector3f ContactN = Normal;
		bool bContact = true;
		float Height = 0.f;
		for (int32 k = 1; k < Num; ++k)
		{
			const float S = k * Step;
			FVector3f Want;
			if (Target)
			{
				Want = (*Target - P).GetSafeNormal();
			}
			else if (L.Gravity <= 0.f)
			{
				Want = Keep;
			}
			else
			{
				const float G = L.Gravity * Smooth(L.Stiff, L.Stiff + L.Fall, S);
				Want = (Comb * (1.f - G) + Down * G).GetSafeNormal();
			}
			if (bContact)
			{
				// On the skin: slide along it, never steer into it.
				const float In = FVector3f::DotProduct(Want, ContactN);
				if (In < 0.f)
				{
					Want = (Want - ContactN * In).GetSafeNormal();
				}
			}
			else if (L.Hug > 0.f && Height > 0.f)
			{
				Want = (Want - ContactN * (L.Hug * Smooth(0.f, 1.f, Height))).GetSafeNormal();
			}
			const FVector3f Prev = P, PrevD = D;
			D = (D + (Want - D) * FMath::Min(1.f, Step * L.Turn)).GetSafeNormal();
			P += D * Step;
			float D2;
			const int32 i = H.Collider.Nearest(P, 1, D2);
			bContact = false;
			Height = 0.f;
			if (i != INDEX_NONE)
			{
				ContactN = H.Collider.N[i];
				const float Margin = H.Collider.Margin[i] + Layer;
				const float Depth = FVector3f::DotProduct(P - H.Collider.P[i], ContactN);
				if (Depth < Margin)
				{
					P += ContactN * (Margin - Depth);
					bContact = true;
				}
				else
				{
					Height = Depth - Margin;
					bContact = Height < 0.25f;
				}
			}
			const FVector3f Moved = P - Prev;
			if (Moved.SizeSquared() > 1.e-6f)
			{
				D = Moved.GetSafeNormal();
			}
			Q = FQuat4f::FindBetweenNormals(PrevD, D) * Q;
			Q.Normalize();
			Out.P.Add(P);
			Out.Q.Add(Q);
			if (Target && FVector3f::DistSquared(P, *Target) < FMath::Square(Step * 1.1f))
			{
				break;
			}
		}
	}

	// Grows every root: roots that share a cell of their look's lock size make one lock, which follows its middle
	// strand and narrows towards the tip. Tied hair (FRoot::Tie) runs to its tie point.
	void GrowLocks(const FHeadModel& H, TConstArrayView<FRoot> Roots, TConstArrayView<FVector3f> TiePos, FProc& Out)
	{
		TArray<TArray<int32>> Locks;
		TMap<uint64, int32> ByCell;
		for (int32 i = 0; i < Roots.Num(); ++i)
		{
			const FRoot& R = Roots[i];
			const float Size = R.Look->Lock;
			if (Size <= 0.f)
			{
				Locks.AddDefaulted_GetRef().Add(i);
				continue;
			}
			const uint64 X = (uint64)(uint32)(FMath::FloorToInt(R.P.X / Size) + 8192), Y = (uint64)(uint32)(FMath::FloorToInt(R.P.Y / Size) + 8192), Z = (uint64)(uint32)(FMath::FloorToInt(R.P.Z / Size) + 8192);
			uint64 Key = (X << 40) ^ (Y << 20) ^ Z;
			Key ^= (uint64)(UPTRINT)R.Look * 0x9E3779B97F4A7C15ULL;
			Key ^= (uint64)(R.Tie + 2) * 0xC2B2AE3D27D4EB4FULL;
			int32& Lock = ByCell.FindOrAdd(Key, INDEX_NONE);
			if (Lock == INDEX_NONE)
			{
				Lock = Locks.AddDefaulted();
			}
			Locks[Lock].Add(i);
		}

		struct FLockOut
		{
			TArray<FVector3f> Points;
			TArray<int32> Counts;
			int32 Group = 0;
			float Width = 0.035f;
		};
		TArray<FLockOut> Outs;
		Outs.SetNum(Locks.Num());
		ParallelFor(Locks.Num(), [&](int32 LockIndex)
		{
			const TArray<int32>& Members = Locks[LockIndex];
			FVector3f Mean = FVector3f::ZeroVector;
			for (const int32 M : Members) { Mean += Roots[M].P; }
			Mean /= (float)Members.Num();
			int32 Middle = Members[0];
			float Best = TNumericLimits<float>::Max();
			for (const int32 M : Members)
			{
				const float D = FVector3f::DistSquared(Roots[M].P, Mean);
				if (D < Best) { Best = D; Middle = M; }
			}
			const FRoot& GR = Roots[Middle];
			const FLook& L = *GR.Look;
			const uint32 Seed = GR.Seed;
			const FVector3f* Target = TiePos.IsValidIndex(GR.Tie) ? &TiePos[GR.Tie] : nullptr;
			const float UpShare = Smooth(-0.3f, 0.9f, H.Dir(GR.P).Z);
			float Length = L.Length * GR.LengthScale * FMath::Lerp(L.FadeLow, 1.f, Smooth(-0.35f, 0.55f, H.Dir(GR.P).Z)) * (1.f + RandPM(Seed, 21) * L.LengthVar);
			if (Target)
			{
				Length = FVector3f::Dist(GR.P, *Target) * 1.6f + 2.f;
			}
			const float Layer = L.Volume * UpShare * (0.55f + 0.45f * Rand01(Seed, 23)) + 0.08f * Rand01(Seed, 25);
			FGuide Guide;
			GrowGuide(H, L, GR.P, GR.N, Seed, FMath::Max(Length, 0.2f), Layer, Target, Guide);
			const int32 Num = Guide.P.Num();
			const FVector3f D0 = (Guide.P[1] - Guide.P[0]).GetSafeNormal();
			FVector3f E1 = FVector3f::CrossProduct(D0, GR.N);
			if (E1.SizeSquared() < 1.e-4f)
			{
				E1 = FVector3f::CrossProduct(D0, FVector3f(0.f, 0.f, 1.f));
			}
			E1.Normalize();
			const FVector3f E2 = FVector3f::CrossProduct(D0, E1);
			const float LockPhase = Rand01(Seed, 31) * UE_TWO_PI;
			// Volume: locks differ in how tightly they hold together, and stand off the scalp at the root (more on the
			// crown than at the nape). Tied hair stays tight.
			const float LockClump = FMath::Clamp(L.Clump * (1.f + L.ClumpVar * RandPM(Seed, 41)), 0.f, 0.95f);
			const float LockLift = Target ? 0.f : L.RootLift * (0.6f + 0.8f * Rand01(Seed, 43)) * FMath::Lerp(0.45f, 1.f, UpShare);

			FLockOut& O = Outs[LockIndex];
			O.Group = L.Group;
			O.Width = L.Width;
			O.Points.Reserve(Members.Num() * Num);
			for (const int32 M : Members)
			{
				const FRoot& R = Roots[M];
				const FVector3f Offset = R.P - GR.P;
				const int32 Count = Target ? Num : FMath::Clamp(FMath::RoundToInt(Num * (1.f - 0.2f * Rand01(R.Seed, 3))), FMath::Min(Num, 3), Num);
				const FVector3f Stray = RandDir(R.Seed, 5) * (L.Frizz * Length * Rand01(R.Seed, 6));
				const float Phase = LockPhase + RandPM(R.Seed, 7) * 0.45f;
				const float CurlR = L.Curl * (0.8f + 0.4f * Rand01(R.Seed, 9));
				const float Spread = 1.f + RandPM(R.Seed, 13) * 0.25f;
				// A flyaway: from somewhere along its length it no longer follows the lock and drifts out from the head.
				const bool bFly = !Target && L.Flyaway > 0.f && Rand01(R.Seed, 51) < L.Flyaway;
				const FVector3f FlyDir = (RandDir(R.Seed, 53) + H.Dir(R.P) * 1.2f).GetSafeNormal();
				const float FlyReach = FMath::Min(L.FlyawayReach * Length, 3.f) * (0.5f + Rand01(R.Seed, 55));
				const float FlyFrom = 0.25f + 0.4f * Rand01(R.Seed, 57);
				O.Counts.Add(Count);
				for (int32 k = 0; k < Count; ++k)
				{
					if (k == 0)
					{
						O.Points.Add(R.P + R.N * 0.02f);
						continue;
					}
					const float U = (float)k / (Num - 1);
					const float S = k * Guide.Step;
					const float Loose = bFly ? Smooth(FlyFrom, 1.f, U) : 0.f;
					const float Narrow = FMath::Lerp(FMath::Lerp(1.f, (1.f - LockClump) * Spread, Smooth(0.f, 1.f, U)), 1.2f, Loose);
					FVector3f X = Guide.P[k] + Guide.Q[k].RotateVector(Offset) * Narrow;
					if (LockLift > 0.f)
					{
						X += RootLiftAt(H.Center, GR.N, Guide.P[k], S, LockLift);
					}
					if (bFly)
					{
						X += FlyDir * (FlyReach * Loose * Loose);
					}
					if (L.Wave > 0.f)
					{
						X += Guide.Q[k].RotateVector(E1) * (L.Wave * Smooth(1.5f, 9.f, S) * FMath::Sin(Phase + UE_TWO_PI * S / L.WaveLen));
					}
					if (CurlR > 0.f)
					{
						const float A = Phase + UE_TWO_PI * S / L.CurlPitch;
						X += Guide.Q[k].RotateVector(E1 * FMath::Cos(A) + E2 * FMath::Sin(A)) * (CurlR * Smooth(0.2f, 1.6f, S));
					}
					X += Stray * (U * U);
					O.Points.Add(X);
				}
			}
		});

		for (int32 G = 0; G < Out.NumGroups; ++G)
		{
			for (const FLockOut& O : Outs)
			{
				if (O.Group != G)
				{
					continue;
				}
				int32 At = 0;
				for (const int32 Count : O.Counts)
				{
					Out.Add(MakeArrayView(O.Points.GetData() + At, Count), O.Width, G);
					At += Count;
				}
			}
		}
	}

	// A tail of hair from a tie point: one spine that leaves the head and hangs, and a bundle of strands around it.
	void GrowTail(const FHeadModel& H, const FLook& L, const FVector3f& From, const FVector3f& Out0, float Radius, int32 Strands, uint32 Seed, FProc& Out)
	{
		const int32 Num = FMath::Clamp(FMath::CeilToInt(L.Length / FMath::Max(L.Step, 0.05f)) + 1, 6, 44);
		const float Step = L.Length / (Num - 1);
		TArray<FVector3f> Spine;
		TArray<FQuat4f> Turn;
		FVector3f P = From, D = Out0.GetSafeNormal();
		FQuat4f Q = FQuat4f::Identity;
		Spine.Add(P);
		Turn.Add(Q);
		const FVector3f Down(0.f, -0.05f, -1.f);
		for (int32 k = 1; k < Num; ++k)
		{
			const float G = Smooth(L.Stiff, L.Stiff + L.Fall, k * Step);
			const FVector3f Want = (Out0.GetSafeNormal() * (1.f - G) + Down * G).GetSafeNormal();
			const FVector3f Prev = P, PrevD = D;
			D = (D + (Want - D) * FMath::Min(1.f, Step * L.Turn)).GetSafeNormal();
			P += D * Step;
			float D2;
			const int32 i = H.Collider.Nearest(P, 1, D2);
			if (i != INDEX_NONE)
			{
				// The whole bundle has to clear the skin, not just its middle.
				const float Margin = H.Collider.Margin[i] + Radius * 0.75f * Smooth(0.f, 4.f, k * Step);
				const float Depth = FVector3f::DotProduct(P - H.Collider.P[i], H.Collider.N[i]);
				if (Depth < Margin)
				{
					P += H.Collider.N[i] * (Margin - Depth);
				}
			}
			const FVector3f Moved = P - Prev;
			if (Moved.SizeSquared() > 1.e-6f)
			{
				D = Moved.GetSafeNormal();
			}
			Q = FQuat4f::FindBetweenNormals(PrevD, D) * Q;
			Q.Normalize();
			Spine.Add(P);
			Turn.Add(Q);
		}
		FVector3f E1 = FVector3f::CrossProduct(Out0.GetSafeNormal(), FVector3f(0.f, 0.f, 1.f));
		if (E1.SizeSquared() < 1.e-4f)
		{
			E1 = FVector3f(1.f, 0.f, 0.f);
		}
		E1.Normalize();
		const FVector3f E2 = FVector3f::CrossProduct(Out0.GetSafeNormal(), E1);
		TArray<FVector3f> Pts;
		for (int32 i = 0; i < Strands; ++i)
		{
			const uint32 S = Mix(Seed + (uint32)i * 6151U);
			const float A = Rand01(S, 1) * UE_TWO_PI, Rr = FMath::Sqrt(Rand01(S, 2));
			const FVector3f Dir = E1 * FMath::Cos(A) + E2 * FMath::Sin(A);
			const int32 Count = FMath::Clamp(FMath::RoundToInt(Num * (1.f - 0.3f * FMath::Square(Rand01(S, 3)))), 4, Num);
			const float Phase = Rand01(Seed, 77) * UE_TWO_PI + RandPM(S, 4) * 0.5f;
			const FVector3f Stray = RandDir(S, 5) * (L.Frizz * L.Length * Rand01(S, 6));
			// Flyaways of the tail: they leave the bundle on its outside, part way down.
			const bool bFly = L.Flyaway > 0.f && Rand01(S, 51) < L.Flyaway;
			const float FlyReach = FMath::Min(L.FlyawayReach * L.Length, 3.f) * (0.5f + Rand01(S, 55));
			const float FlyFrom = 0.3f + 0.4f * Rand01(S, 57);
			Pts.Reset();
			for (int32 k = 0; k < Count; ++k)
			{
				const float Len = k * Step, U = Len / L.Length;
				// Tight at the tie, full a hand below it, thinning to the tip.
				const float Rk = FMath::Lerp(0.35f, Radius, Smooth(0.f, 4.f, Len)) * (1.f - 0.6f * Smooth(0.55f, 1.f, U));
				FVector3f X = Spine[k] + Turn[k].RotateVector(Dir) * (Rr * Rk);
				if (bFly)
				{
					X += Turn[k].RotateVector(Dir) * (FlyReach * FMath::Square(Smooth(FlyFrom, 1.f, U)));
				}
				if (L.Wave > 0.f)
				{
					X += Turn[k].RotateVector(E1) * (L.Wave * Smooth(2.f, 8.f, Len) * FMath::Sin(Phase + UE_TWO_PI * Len / L.WaveLen));
				}
				X += Stray * (U * U);
				Pts.Add(X);
			}
			Out.Add(Pts, L.Width, L.Group);
		}
	}

	// A bun: strands wound round a ball that sits on the scalp at the tie point.
	void GrowBun(const FLook& L, const FVector3f& Base, const FVector3f& Axis, float Radius, int32 Strands, uint32 Seed, FProc& Out)
	{
		const FVector3f Center = Base + Axis * (Radius * 0.7f);
		TArray<FVector3f> Pts;
		for (int32 i = 0; i < Strands; ++i)
		{
			const uint32 S = Mix(Seed + (uint32)i * 4093U);
			const FVector3f A = (Axis + RandDir(S, 1) * 0.5f).GetSafeNormal();
			FVector3f E1 = FVector3f::CrossProduct(A, FVector3f(1.f, 0.f, 0.f));
			if (E1.SizeSquared() < 1.e-4f)
			{
				E1 = FVector3f::CrossProduct(A, FVector3f(0.f, 1.f, 0.f));
			}
			E1.Normalize();
			const FVector3f E2 = FVector3f::CrossProduct(A, E1);
			const float SinPhi = RandPM(S, 2) * 0.92f, CosPhi = FMath::Sqrt(1.f - SinPhi * SinPhi);
			const float R = Radius * (0.8f + 0.2f * Rand01(S, 3));
			const float A0 = Rand01(S, 4) * UE_TWO_PI, Arc = (0.9f + 0.7f * Rand01(S, 5)) * UE_PI;
			const int32 Num = 16;
			Pts.Reset();
			for (int32 k = 0; k < Num; ++k)
			{
				const float Ang = A0 + Arc * k / (Num - 1);
				Pts.Add(Center + A * (R * SinPhi) + (E1 * FMath::Cos(Ang) + E2 * FMath::Sin(Ang)) * (R * CosPhi));
			}
			Out.Add(Pts, L.Width, L.Group);
		}
	}

	// Keeps every strand point (but its root) outside the head and upper body; a push carries down the strand.
	void PushOutProc(FProc& S, const FSurface& Collider)
	{
		ParallelFor(S.Start.Num(), [&](int32 s)
		{
			FVector3f Carry = FVector3f::ZeroVector;
			for (int32 k = 1; k < S.Count[s]; ++k)
			{
				FVector3f& X = S.Points[S.Start[s] + k];
				X += Carry;
				float D2;
				const int32 i = Collider.Nearest(X, 1, D2);
				if (i != INDEX_NONE)
				{
					const float D = FVector3f::DotProduct(X - Collider.P[i], Collider.N[i]);
					if (D < Collider.Margin[i])
					{
						const FVector3f Push = Collider.N[i] * (Collider.Margin[i] - D);
						X += Push;
						Carry += Push;
					}
				}
				Carry *= 0.9f;
			}
		});
	}

	// A hair style: how the top, the sides and the back of the head are grown, and what is added on top of that.
	struct FRecipe
	{
		int32 Strands = 24000;
		int32 NumGroups = 1;
		FLook Top, Sides, Back;
		float TopFrom = 0.62f;       // how far down the top area reaches (height of the direction from the skull centre)
		float TopDensity = 1.f;      // more roots per cm2 on top (a crest, a long top over shaved sides)
		float CrestHalf = 0.f;       // > 0: the top area is a strip this wide each side of the middle, front to nape
		// A fringe: an extra layer rooted behind the front hairline.
		bool bFringe = false;
		FLook Fringe;
		int32 FringeStrands = 2600;
		// Tied back: the scalp hair runs to tie points (directions from the skull centre) and a tail or a bun grows there.
		TArray<FVector3f> Ties;
		FLook Tail;
		FVector3f TailOut = FVector3f(0.f, -0.75f, 0.35f); // X is "away from the middle"
		float TailRadius = 1.8f;
		int32 TailStrands = 6000;    // each
		bool bBun = false;
	};

	FLook ShortLook(float Length, float Lift, int32 Group)
	{
		FLook L;
		L.Length = Length;
		L.LengthVar = 0.12f;
		L.Comb = FVector3f(0.f, 0.15f, -1.f);
		L.Lift = Lift;
		L.Stiff = 0.5f;
		L.Fall = 2.f;
		L.Gravity = Lift > 0.6f ? 0.f : 0.25f;
		L.Lock = 0.f;
		L.Frizz = 0.f;
		L.Jitter = 0.2f;
		L.Step = 0.3f;
		L.Width = 0.045f;
		L.Volume = 0.f;
		L.Group = Group;
		return L;
	}

	FLook LongLook(float Length, const FVector3f& Comb, float Volume, int32 Group)
	{
		FLook L;
		L.Length = Length;
		L.LengthVar = 0.1f;
		L.Comb = Comb;
		L.Lift = 0.15f;
		L.Stiff = 1.f;
		L.Fall = 5.f;
		L.Jitter = 0.06f;
		L.Lock = 1.2f;
		L.Clump = 0.4f;
		L.Volume = Volume;
		L.Frizz = 0.02f;
		L.Step = 0.9f;
		L.Group = Group;
		return L;
	}

	FLook FringeLook(int32 Group)
	{
		FLook L;
		L.Length = 6.5f;
		L.LengthVar = 0.1f;
		L.Comb = FVector3f(0.12f, 1.f, -0.45f);
		L.Lift = 0.3f;
		L.Stiff = 1.5f;
		L.Fall = 3.5f;
		L.Jitter = 0.08f;
		L.Lock = 0.8f;
		L.Clump = 0.5f;
		L.Volume = 0.35f;
		L.Frizz = 0.02f;
		L.Step = 0.5f;
		L.Group = Group;
		return L;
	}

	// Scalp hair pulled to a tie point.
	FLook TiedLook(int32 Group)
	{
		FLook L;
		L.Lift = 0.08f;
		L.Gravity = 0.f;
		L.Hug = 0.9f;
		L.Turn = 0.9f;
		L.Jitter = 0.f;
		L.Lock = 1.f;
		L.Clump = 0.9f;
		L.Volume = 0.3f;
		L.Frizz = 0.f;
		L.Step = 0.7f;
		L.Group = Group;
		return L;
	}

	bool MakeRecipe(const FString& Name, FRecipe& R)
	{
		if (Name == TEXT("Buzz"))
		{
			R.Strands = 26000;
			R.Top = R.Sides = R.Back = ShortLook(0.7f, 0.7f, 0);
			return true;
		}
		if (Name == TEXT("Crop"))
		{
			R.NumGroups = 3;
			FLook& T = R.Top;
			T.Length = 4.6f; T.LengthVar = 0.2f; T.Comb = FVector3f(0.25f, 1.f, 0.1f); T.bMirror = false; T.Lift = 0.5f; T.Stiff = 1.5f; T.Fall = 5.f; T.Gravity = 0.35f;
			T.Jitter = 0.3f; T.Lock = 0.9f; T.Clump = 0.55f; T.Volume = 0.2f; T.Step = 0.5f; T.Width = 0.04f; T.Group = 0;
			R.Sides = ShortLook(1.6f, 0.3f, 1);
			R.Sides.FadeLow = 0.55f;
			R.Back = ShortLook(1.8f, 0.3f, 2);
			R.Back.Comb = FVector3f(0.f, 0.f, -1.f);
			R.Back.FadeLow = 0.55f;
			return true;
		}
		if (Name == TEXT("Slick"))
		{
			R.NumGroups = 3;
			FLook& T = R.Top;
			T.Length = 13.f; T.LengthVar = 0.12f; T.Comb = FVector3f(0.f, -1.f, 0.12f); T.bMirror = false; T.Lift = 0.22f; T.Stiff = 6.f; T.Fall = 10.f; T.Gravity = 0.6f; T.Hug = 0.7f;
			T.Jitter = 0.05f; T.Lock = 1.f; T.Clump = 0.35f; T.Volume = 0.5f; T.Step = 0.6f; T.Group = 0;
			R.Sides = T;
			R.Sides.Length = 7.f; R.Sides.Comb = FVector3f(0.f, -1.f, -0.25f); R.Sides.Lift = 0.08f; R.Sides.Stiff = 3.f; R.Sides.Fall = 6.f; R.Sides.Gravity = 0.35f; R.Sides.Hug = 0.8f; R.Sides.Volume = 0.2f; R.Sides.Group = 1;
			R.Back = R.Sides;
			R.Back.Comb = FVector3f(0.f, -0.2f, -1.f); R.Back.Gravity = 0.8f; R.Back.Hug = 0.6f; R.Back.Group = 2;
			return true;
		}
		if (Name == TEXT("Long") || Name == TEXT("Wavy"))
		{
			const bool bWavy = Name == TEXT("Wavy");
			R.Strands = bWavy ? 24000 : 26000;
			R.NumGroups = 4;
			R.Top = LongLook(bWavy ? 26.f : 36.f, FVector3f(0.85f, -0.4f, -0.25f), 1.1f, 1);
			R.Top.Lift = 0.2f; R.Top.Stiff = 3.f; R.Top.Fall = 7.f;
			R.Sides = LongLook(bWavy ? 22.f : 30.f, FVector3f(0.25f, -0.2f, -1.f), 0.6f, 2);
			R.Back = LongLook(bWavy ? 22.f : 30.f, FVector3f(0.f, -0.25f, -1.f), 0.6f, 3);
			R.bFringe = true;
			R.FringeStrands = 3000;
			R.Fringe = FringeLook(0);
			if (bWavy)
			{
				for (FLook* L : { &R.Top, &R.Sides, &R.Back })
				{
					L->Wave = 0.8f; L->WaveLen = 6.5f; L->Clump = 0.5f; L->Step = 0.7f;
				}
				// Parted in the middle and swept to both sides, down to the cheekbones.
				R.Fringe.Length = 13.f; R.Fringe.Comb = FVector3f(0.9f, 0.5f, -0.35f); R.Fringe.Stiff = 2.5f; R.Fringe.Fall = 5.f; R.Fringe.Wave = 0.4f; R.Fringe.WaveLen = 6.5f;
			}
			return true;
		}
		if (Name == TEXT("Mohawk"))
		{
			R.Strands = 26000;
			R.NumGroups = 2;
			R.CrestHalf = 2.3f;
			R.TopDensity = 3.f;
			FLook& T = R.Top;
			T.Length = 10.f; T.LengthVar = 0.15f; T.FadeLow = 0.5f; T.Comb = FVector3f(0.f, -0.5f, 0.6f); T.bMirror = false; T.Lift = 0.9f; T.Gravity = 0.f;
			T.Jitter = 0.06f; T.Lock = 0.9f; T.Clump = 0.6f; T.Volume = 0.f; T.Frizz = 0.01f; T.Step = 0.6f; T.Width = 0.04f; T.Group = 0;
			R.Sides = R.Back = ShortLook(0.4f, 0.7f, 1);
			return true;
		}
		if (Name == TEXT("Undercut"))
		{
			R.NumGroups = 2;
			R.TopFrom = 0.5f;
			R.TopDensity = 2.f;
			FLook& T = R.Top;
			T.Length = 13.f; T.LengthVar = 0.12f; T.Comb = FVector3f(0.8f, -0.5f, 0.15f); T.bMirror = false; T.Lift = 0.4f; T.Stiff = 4.f; T.Fall = 8.f; T.Gravity = 0.9f;
			T.Jitter = 0.08f; T.Lock = 1.1f; T.Clump = 0.45f; T.Volume = 0.8f; T.Step = 0.6f; T.Group = 0;
			R.Sides = R.Back = ShortLook(0.5f, 0.7f, 1);
			return true;
		}
		if (Name == TEXT("Curls"))
		{
			R.Strands = 20000;
			R.NumGroups = 3;
			FLook L;
			L.Length = 9.f; L.LengthVar = 0.25f; L.Comb = FVector3f(0.3f, 0.f, -0.6f); L.Lift = 0.75f; L.Stiff = 2.f; L.Fall = 9.f; L.Gravity = 0.5f;
			L.Jitter = 0.35f; L.Lock = 1.3f; L.Clump = 0.25f; L.Curl = 0.55f; L.CurlPitch = 1.9f; L.Frizz = 0.03f; L.Volume = 0.6f; L.Step = 0.28f;
			R.Top = R.Sides = R.Back = L;
			R.Sides.Length = R.Back.Length = 8.f;
			R.Top.Group = 0; R.Sides.Group = 1; R.Back.Group = 2;
			return true;
		}
		if (Name == TEXT("PonyHigh") || Name == TEXT("Twin") || Name == TEXT("Knot"))
		{
			R.Strands = 20000;
			R.Top = R.Sides = R.Back = TiedLook(0);
			FLook& T = R.Tail;
			T.Length = 32.f; T.Stiff = 2.5f; T.Fall = 10.f; T.Turn = 0.25f; T.Wave = 0.35f; T.WaveLen = 9.f; T.Frizz = 0.015f; T.Step = 0.85f; T.Group = 1;
			if (Name == TEXT("Knot"))
			{
				R.NumGroups = 2;
				R.Ties = { FVector3f(0.f, -0.3f, 0.95f) };
				R.bBun = true;
				R.TailRadius = 2.5f;
				R.TailStrands = 5200;
				return true;
			}
			R.NumGroups = 3;
			R.bFringe = true;
			R.Fringe = FringeLook(2);
			if (Name == TEXT("Twin"))
			{
				R.Ties = { FVector3f(0.74f, -0.3f, 0.6f), FVector3f(-0.74f, -0.3f, 0.6f) };
				R.TailOut = FVector3f(0.85f, -0.15f, 0.1f);
				R.TailRadius = 1.5f;
				R.TailStrands = 4500;
				T.Length = 34.f;
				T.Stiff = 1.5f;
				T.Fall = 6.f;
			}
			else
			{
				R.Ties = { FVector3f(0.f, -0.62f, 0.78f) };
				R.TailStrands = 7000;
			}
			return true;
		}
		return false;
	}

	// Tight locks of few strands read as wet hair. Every grown style gets more roots, looser locks and a little stray
	// hair, so it looks dry and full; tied hair stays pulled tight on the scalp.
	void AiryLook(FLook& L)
	{
		L.Clump *= 0.5f;
		if (L.Length > 3.f && L.Hug < 0.85f)
		{
			L.Frizz = FMath::Max(L.Frizz, 0.03f);
			L.Jitter += 0.03f;
			L.Volume += 0.15f;
		}
		// Volume (GVolume): free hair stands off the scalp at the root and further out from the head, locks vary, and
		// a few strands fly away. Short hair (a buzz, the shaved sides) only gets a little of it; tied hair keeps
		// lying flat on the scalp but its tail gets flyaways too.
		const float V = GVolume.Volume, F = GVolume.Flyaways;
		const bool bFree = L.Hug < 0.85f;
		if (bFree && L.Length > 1.5f)
		{
			const float Long = Smooth(1.5f, 6.f, L.Length);
			L.Volume += 0.25f * V * Long;
			L.Lift = FMath::Min(L.Lift + 0.06f * V * Long, 0.95f);
			L.RootLift = 0.55f * V * Long;
		}
		L.ClumpVar = (bFree ? 0.35f : 0.15f) * FMath::Min(V, 1.5f);
		L.Flyaway = L.Length > 5.f ? 0.012f * F : 0.f;
		L.FlyawayReach = 0.12f;
	}

	void MakeAiry(FRecipe& R)
	{
		// A few more strands with volume: the lifted hair covers more scalp and the silhouette must not get thin.
		const float More = 1.f + 0.12f * FMath::Min(GVolume.Volume, 2.f);
		R.Strands = FMath::RoundToInt(R.Strands * 1.6f * More);
		R.FringeStrands = FMath::RoundToInt(R.FringeStrands * 1.6f * More);
		R.TailStrands = FMath::RoundToInt(R.TailStrands * 1.5f * More);
		R.TailRadius *= 1.f + 0.12f * FMath::Min(GVolume.Volume, 2.f);
		for (FLook* L : { &R.Top, &R.Sides, &R.Back, &R.Fringe, &R.Tail })
		{
			AiryLook(*L);
		}
	}

	bool GenerateHair(const FHeadModel& H, const FString& Name, FProc& Out)
	{
		FRecipe R;
		if (!MakeRecipe(Name, R))
		{
			UE_LOG(LogDLCreatorGrooms, Error, TEXT("No hair recipe called %s"), *Name);
			return false;
		}
		MakeAiry(R);
		Out.NumGroups = R.NumGroups;
		const uint32 Seed = Mix(GetTypeHash(Name) + (H.bFemale ? 17U : 0U));
		auto IsTop = [&](const FVector3f& P)
		{
			if (R.CrestHalf > 0.f)
			{
				return FMath::Abs(P.X - H.Center.X) < R.CrestHalf;
			}
			const FVector3f D = H.Dir(P);
			return D.Z > R.TopFrom || (D.Y > 0.45f && FMath::Abs(D.X) < 0.62f);
		};

		// Scalp roots; the top can be denser.
		TArray<float> Weight = H.Growth;
		if (R.TopDensity != 1.f)
		{
			for (int32 i = 0; i < Weight.Num(); ++i)
			{
				Weight[i] *= IsTop(H.Skin.P[i]) ? 1.f : 1.f / R.TopDensity;
			}
		}
		TArray<FRoot> Roots;
		SampleRoots(H, Weight, R.Strands, Seed, Roots);

		// Tie points: on the scalp, where the given direction from the skull centre leaves the head.
		TArray<FVector3f> TieBase, TieNormal, TiePos;
		for (const FVector3f& Dir : R.Ties)
		{
			const FVector3f Want = Dir.GetSafeNormal();
			int32 Best = INDEX_NONE;
			float BestDot = -2.f;
			for (int32 i = 0; i < H.Skin.Num(); ++i)
			{
				const float Dot = FVector3f::DotProduct(H.Dir(H.Skin.P[i]), Want);
				if (H.Growth[i] > 0.5f && Dot > BestDot) { BestDot = Dot; Best = i; }
			}
			if (Best == INDEX_NONE)
			{
				UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: no scalp for a tie point"), *Name);
				return false;
			}
			TieBase.Add(H.Skin.P[Best]);
			TieNormal.Add(H.Skin.N[Best]);
			TiePos.Add(H.Skin.P[Best] + H.Skin.N[Best] * 0.7f);
		}

		for (FRoot& Root : Roots)
		{
			const FVector3f D = H.Dir(Root.P);
			Root.Look = IsTop(Root.P) ? &R.Top : ((FMath::Abs(D.X) > 0.55f && D.Y > -0.5f) ? &R.Sides : &R.Back);
			if (TiePos.Num() > 0)
			{
				float BestDot = -2.f;
				for (int32 t = 0; t < R.Ties.Num(); ++t)
				{
					const float Dot = FVector3f::DotProduct(D, R.Ties[t].GetSafeNormal());
					if (Dot > BestDot) { BestDot = Dot; Root.Tie = t; }
				}
			}
		}
		int32 NumTop = 0;
		for (const FRoot& Root : Roots) { NumTop += Root.Look == &R.Top ? 1 : 0; }

		if (R.bFringe)
		{
			// The band behind the front hairline.
			TArray<float> Front;
			Front.SetNumUninitialized(H.Skin.Num());
			for (int32 i = 0; i < Front.Num(); ++i)
			{
				const FVector3f D = H.Dir(H.Skin.P[i]);
				Front[i] = H.Growth[i] * Smooth(0.4f, 0.58f, D.Y) * (1.f - Smooth(0.5f, 0.68f, FMath::Abs(D.X)));
			}
			const int32 First = Roots.Num();
			SampleRoots(H, Front, R.FringeStrands, Seed + 101U, Roots);
			for (int32 i = First; i < Roots.Num(); ++i) { Roots[i].Look = &R.Fringe; }
		}

		GrowLocks(H, Roots, TiePos, Out);

		for (int32 t = 0; t < TiePos.Num(); ++t)
		{
			if (R.bBun)
			{
				GrowBun(R.Tail, TieBase[t], TieNormal[t], R.TailRadius, R.TailStrands, Seed + 201U + t, Out);
			}
			else
			{
				const float Side = R.Ties[t].X >= 0.f ? 1.f : -1.f;
				const FVector3f Away = (TieNormal[t] * 0.8f + FVector3f(R.TailOut.X * Side, R.TailOut.Y, R.TailOut.Z)).GetSafeNormal();
				GrowTail(H, R.Tail, TieBase[t] + TieNormal[t] * 0.9f, Away, R.TailRadius, R.TailStrands, Seed + 301U + t, Out);
			}
		}
		// GrowLocks wrote its groups in order; the tails and buns were added after it: put the strands back in group order.
		if (TiePos.Num() > 0)
		{
			FProc Sorted;
			Sorted.NumGroups = Out.NumGroups;
			for (int32 G = 0; G < Out.NumGroups; ++G)
			{
				for (int32 s = 0; s < Out.Start.Num(); ++s)
				{
					if (Out.Group[s] == G)
					{
						Sorted.Start.Add(Sorted.Points.Num());
						Sorted.Count.Add(Out.Count[s]);
						Sorted.Group.Add(G);
						Sorted.Points.Append(Out.Points.GetData() + Out.Start[s], Out.Count[s]);
						Sorted.Widths.Append(Out.Widths.GetData() + Out.Start[s], Out.Count[s]);
					}
				}
			}
			Sorted.GroupWidth = Out.GroupWidth;
			Out = MoveTemp(Sorted);
		}
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s (%s): %d scalp roots (%d on top), %d strands, %d points, %d tie points"),
			*Name, H.bFemale ? TEXT("female") : TEXT("male"), Roots.Num(), NumTop, Out.Start.Num(), Out.Points.Num(), TiePos.Num());
		return true;
	}

	// Beards: every hair on its own, short ones standing off the skin, long ones hanging from the chin.
	bool GenerateBeard(const FHeadModel& H, const FString& Name, FProc& Out)
	{
		if (H.Beard.Num() == 0)
		{
			return false;
		}
		FLook Cheek = ShortLook(0.9f, 0.5f, 0);
		Cheek.Comb = FVector3f(0.f, 0.3f, -1.f);
		Cheek.Gravity = 0.25f;
		Cheek.Width = 0.03f;
		FLook Chin = Cheek;
		FLook Lip = Cheek;
		Lip.Length = 1.f; Lip.Comb = FVector3f(0.9f, 0.25f, -0.55f); Lip.Lift = 0.3f; Lip.Gravity = 0.4f; Lip.Fall = 1.5f; Lip.Jitter = 0.1f;
		const TArray<float>* Weight = &H.Beard;
		float PerCm2 = 110.f;
		if (Name == TEXT("Mustache"))
		{
			Weight = &H.Mustache;
			Lip.Length = 1.4f;
			PerCm2 = 160.f;
		}
		else if (Name == TEXT("Goatee"))
		{
			Weight = &H.Goatee;
			Chin.Length = 2.6f; Chin.Comb = FVector3f(0.f, 0.35f, -1.f); Chin.Gravity = 0.6f; Chin.Fall = 3.f;
			Cheek = Chin;
			Lip.Length = 1.2f;
			PerCm2 = 140.f;
		}
		else if (Name == TEXT("BeardShort"))
		{
			Lip.Length = 0.9f;
		}
		else if (Name == TEXT("BeardFull"))
		{
			Cheek.Length = 1.8f; Cheek.Gravity = 0.4f; Cheek.Jitter = 0.25f;
			Chin = Cheek;
			Chin.Length = 3.f; Chin.Comb = FVector3f(0.f, 0.35f, -1.f); Chin.Gravity = 0.6f; Chin.Fall = 3.f;
			Lip.Length = 1.4f;
		}
		else if (Name == TEXT("BeardLong"))
		{
			Cheek.Length = 3.f; Cheek.Comb = FVector3f(-0.15f, 0.2f, -1.f); Cheek.Lift = 0.4f; Cheek.Gravity = 0.8f; Cheek.Fall = 3.f;
			Chin = Cheek;
			Chin.Length = 11.f; Chin.Comb = FVector3f(-0.3f, 0.3f, -1.f); Chin.Lift = 0.45f; Chin.Stiff = 1.f; Chin.Fall = 4.f; Chin.Gravity = 1.f;
			Chin.Lock = 0.7f; Chin.Clump = 0.5f; Chin.Wave = 0.25f; Chin.WaveLen = 4.f; Chin.Step = 0.6f; Chin.Frizz = 0.02f;
			Lip.Length = 2.2f; Lip.Comb = FVector3f(0.8f, 0.2f, -0.8f);
		}
		else
		{
			UE_LOG(LogDLCreatorGrooms, Error, TEXT("No beard recipe called %s"), *Name);
			return false;
		}
		const float Area = WeightedArea(H, *Weight);
		const int32 Count = FMath::Clamp(FMath::RoundToInt(Area * PerCm2), 0, 16000);
		TArray<FRoot> Roots;
		SampleRoots(H, *Weight, Count, Mix(GetTypeHash(Name)), Roots);
		const float Mid = H.LipMid();
		for (FRoot& Root : Roots)
		{
			const float X = FMath::Abs(Root.P.X), DZ = Root.P.Z - H.Nose.Z;
			const float OnLip = Interp(H, H.Mustache, Root);
			const float OnChin = (1.f - Smooth(2.2f, 4.5f, X)) * (1.f - Smooth(Mid - 0.2f, Mid + 0.5f, DZ));
			if (OnLip > 0.5f)
			{
				Root.Look = &Lip;
			}
			else
			{
				// Lengths run smoothly from the cheeks into the chin.
				Root.Look = OnChin > 0.5f ? &Chin : &Cheek;
				Root.LengthScale = FMath::Lerp(Cheek.Length, Chin.Length, OnChin) / Root.Look->Length;
			}
		}
		Out.NumGroups = 1;
		GrowLocks(H, Roots, {}, Out);
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: %.0f cm2 of beard, %d strands, %d points"), *Name, Area, Out.Start.Num(), Out.Points.Num());
		return Out.Start.Num() > 200;
	}

	bool BuildProc(const TCHAR* Name, const FString& Recipe, bool bBeard, const FHeadModel& H, TArray<UPackage*>& ToSave)
	{
		const FString What = FString::Printf(TEXT("%s (%s)"), Name, H.bFemale ? TEXT("female") : TEXT("male"));
		FProc S;
		if (!(bBeard ? GenerateBeard(H, Recipe, S) : GenerateHair(H, Recipe, S)) || S.Start.Num() == 0)
		{
			UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: nothing grown"), *What);
			return false;
		}
		PushOutProc(S, H.Collider);
		TArray<int32> PerGroup;
		PerGroup.Init(0, S.NumGroups);
		for (const int32 G : S.Group) { ++PerGroup[G]; }
		for (int32 G = 0; G < S.NumGroups; ++G)
		{
			UE_LOG(LogDLCreatorGrooms, Display, TEXT("%s: part %d has %d strands"), *What, G, PerGroup[G]);
			if (PerGroup[G] == 0)
			{
				UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: part %d is empty"), *What, G);
				return false;
			}
		}

		FHairDescription Desc;
		Desc.VertexAttributes().RegisterAttribute<float>(HairAttribute::Vertex::Width);
		Desc.StrandAttributes().RegisterAttribute<int>(HairAttribute::Strand::GroupID);
		Desc.InitializeVertices(S.Points.Num());
		Desc.InitializeStrands(S.Start.Num());
		TVertexAttributesRef<FVector3f> Pos = Desc.VertexAttributes().GetAttributesRef<FVector3f>(HairAttribute::Vertex::Position);
		TVertexAttributesRef<float> Width = Desc.VertexAttributes().GetAttributesRef<float>(HairAttribute::Vertex::Width);
		TStrandAttributesRef<int> VertexCount = Desc.StrandAttributes().GetAttributesRef<int>(HairAttribute::Strand::VertexCount);
		TStrandAttributesRef<int> GroupId = Desc.StrandAttributes().GetAttributesRef<int>(HairAttribute::Strand::GroupID);
		if (!Pos.IsValid() || !Width.IsValid() || !VertexCount.IsValid() || !GroupId.IsValid())
		{
			UE_LOG(LogDLCreatorGrooms, Error, TEXT("%s: hair description attributes missing"), *What);
			return false;
		}
		for (int32 v = 0; v < S.Points.Num(); ++v)
		{
			Pos[FVertexID(v)] = S.Points[v];
			Width[FVertexID(v)] = S.Widths[v];
		}
		for (int32 s = 0; s < S.Start.Num(); ++s)
		{
			VertexCount[FStrandID(s)] = S.Count[s];
			GroupId[FStrandID(s)] = S.Group[s];
		}

		const FString GroomPath = DLCreator::GetGroomPath(Name, H.bFemale, false);
		const FString GroomName = FPackageName::ObjectPathToObjectName(GroomPath);
		UPackage* GroomPackage = FreshPackage(GroomPath, GroomName);
		UGroomAsset* Groom = NewObject<UGroomAsset>(GroomPackage, *GroomName, RF_Public | RF_Standalone | RF_Transactional);
		Groom->SetNumGroup(S.NumGroups);
		return FinishGroom(Groom, MoveTemp(Desc), S.GroupWidth, S.NumGroups, H.Mesh, Name, H.bFemale, What, ToSave);
	}
}

namespace DLCreatorGrooms
{
	FScalp MakeScalp(USkeletalMesh* Head)
	{
		FScalp Out;
		TSharedRef<FHeadModel> H = MakeShared<FHeadModel>();
		H->Mesh = Head;
		if (!Head || !BuildHeadSkin(*H, Head->GetName()) || !H->bRefGrowth)
		{
			return Out;
		}
		H->Skin.BuildGrid(1.5f);
		Out.Growth = [H](const FVector3f& X) { return SampleSkin(H->Skin, H->Growth, X); };
		Out.Shade = [H](const FVector3f& X) { return SampleSkin(H->Skin, H->Shade, X); };
		return Out;
	}

	int32 Build(TArray<UPackage*>& ToSave, bool bDump, const FString& Only)
	{
		TArray<FString> Filter;
		Only.ParseIntoArray(Filter, TEXT(","), true);
		auto Wanted = [&Filter](const TCHAR* Name) { return Filter.Num() == 0 || Filter.Contains(FString(Name)); };
		int32 Errors = 0;
		GVolume.Volume = ReadLookSetting(TEXT("dl.Look.HairVolume"), TEXT("HairVolume="), 1.f);
		GVolume.Flyaways = ReadLookSetting(TEXT("dl.Look.HairFlyaways"), TEXT("HairFlyaways="), 1.f);
		if (FParse::Param(FCommandLine::Get(), TEXT("NoHairVolume")))
		{
			GVolume = FVolumeLook{ 0.f, 0.f };
		}
		UE_LOG(LogDLCreatorGrooms, Display, TEXT("Hair volume %.2f, flyaways %.2f (dl.Look.HairVolume / dl.Look.HairFlyaways, -HairVolume= / -HairFlyaways=, -NoHairVolume)"),
			GVolume.Volume, GVolume.Flyaways);
		for (const bool bFemale : { true, false })
		{
			FHeadModel Model;
			int32 ModelState = 0; // 0 not built yet, 1 ready, -1 failed
			auto Grow = [&](const TCHAR* Name, const FString& Recipe, bool bBeard)
			{
				if (ModelState == 0)
				{
					ModelState = BuildHeadModel(bFemale, Model) ? 1 : -1;
				}
				if (ModelState < 0 || !BuildProc(Name, Recipe, bBeard, Model, ToSave))
				{
					++Errors;
				}
			};
			for (const DLCreator::FGroomStyle& Style : DLCreator::GetGroomStyles())
			{
				if (!Style.Name || !Wanted(Style.Name))
				{
					continue;
				}
				const FString Source(Style.Source);
				if (Style.IsMeshHair())
				{
					continue;   // creator_mesh_hair: skinned meshes, built by DLCreatorBuild -MeshHair
				}
				if (Source.StartsWith(TEXT("proc:")))
				{
					Grow(Style.Name, Source.RightChop(5), false);
				}
				else if (!BuildOne(Style, bFemale, bDump, ToSave))
				{
					++Errors;
				}
			}
			if (Wanted(DLCreator::GetBrowsGroom().Name) && !BuildOne(DLCreator::GetBrowsGroom(), bFemale, bDump, ToSave))
			{
				++Errors;
			}
			if (!bFemale)
			{
				for (const DLCreator::FBeardStyle& Beard : DLCreator::GetBeardStyles())
				{
					if (Beard.Name && Wanted(Beard.Name))
					{
						Grow(Beard.Name, Beard.Recipe, true);
					}
				}
			}
		}
		// A name nothing answers to must not pass as "built".
		for (const FString& Entry : Filter)
		{
			bool bKnown = Entry == DLCreator::GetBrowsGroom().Name;
			for (const DLCreator::FGroomStyle& Style : DLCreator::GetGroomStyles()) { bKnown = bKnown || (Style.Name && Entry == Style.Name); }
			for (const DLCreator::FBeardStyle& Beard : DLCreator::GetBeardStyles()) { bKnown = bKnown || (Beard.Name && Entry == Beard.Name); }
			if (!bKnown)
			{
				UE_LOG(LogDLCreatorGrooms, Error, TEXT("-GroomOnly: no hair style, beard or eyebrows called '%s'"), *Entry);
				++Errors;
			}
		}
		return Errors;
	}
}
