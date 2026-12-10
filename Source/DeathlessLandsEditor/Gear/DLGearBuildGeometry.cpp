#include "Gear/DLGearBuildGeometry.h"

namespace DLGearBuild
{
	bool ReadMeshDescription(const FMeshDescription& MD, bool bSkeletal, FGeo& Out, const TArray<FString>& MorphPrefixes)
	{
		Out = FGeo();
		FStaticMeshConstAttributes SA(MD);
		TVertexAttributesConstRef<FVector3f> Positions = SA.GetVertexPositions();
		TVertexInstanceAttributesConstRef<FVector2f> UVs = SA.GetVertexInstanceUVs();
		TVertexInstanceAttributesConstRef<FVector3f> Normals = SA.GetVertexInstanceNormals();
		TPolygonGroupAttributesConstRef<FName> SlotNames = SA.GetPolygonGroupMaterialSlotNames();

		TArray<int32> VertexMap;
		VertexMap.Init(INDEX_NONE, MD.Vertices().GetArraySize());
		for (const FVertexID V : MD.Vertices().GetElementIDs())
		{
			VertexMap[V.GetValue()] = Out.Pos.Add(Positions[V]);
		}
		if (Out.Pos.Num() == 0)
		{
			return false;
		}

		TMap<FPolygonGroupID, int32> GroupMap;
		for (const FPolygonGroupID G : MD.PolygonGroups().GetElementIDs())
		{
			const FName Slot = SlotNames.IsValid() ? SlotNames[G] : FName(*FString::Printf(TEXT("Slot%d"), G.GetValue()));
			GroupMap.Add(G, Out.SlotNames.Add(Slot));
		}

		const bool bHasUV = UVs.IsValid() && UVs.GetNumChannels() > 0;
		for (const FTriangleID T : MD.Triangles().GetElementIDs())
		{
			TArrayView<const FVertexInstanceID> VI = MD.GetTriangleVertexInstances(T);
			for (int32 k = 0; k < 3; ++k)
			{
				Out.CornerVert.Add(VertexMap[MD.GetVertexInstanceVertex(VI[k]).GetValue()]);
				Out.CornerUV.Add(bHasUV ? UVs.Get(VI[k], 0) : FVector2f::ZeroVector);
				Out.CornerNormal.Add(Normals.IsValid() ? Normals[VI[k]] : FVector3f::ZeroVector);
			}
			const int32* Slot = GroupMap.Find(MD.GetTrianglePolygonGroup(T));
			Out.TriSlot.Add(Slot ? *Slot : 0);
		}

		if (bSkeletal)
		{
			FSkeletalMeshConstAttributes KA(MD);
			FSkinWeightsVertexAttributesConstRef Skin = KA.GetVertexSkinWeights();
			Out.Weights.SetNum(Out.Pos.Num());
			if (Skin.IsValid())
			{
				for (const FVertexID V : MD.Vertices().GetElementIDs())
				{
					const auto W = Skin.Get(V);
					TArray<FBoneWeight>& Dst = Out.Weights[VertexMap[V.GetValue()]];
					for (int32 i = 0; i < W.Num(); ++i)
					{
						Dst.Add(W[i]);
					}
				}
			}
			for (const FName& Name : KA.GetMorphTargetNames())
			{
				const FString S = Name.ToString();
				bool bWanted = MorphPrefixes.Num() == 0;
				for (const FString& P : MorphPrefixes) { bWanted |= S.StartsWith(P); }
				if (!bWanted)
				{
					continue;
				}
				TVertexAttributesConstRef<FVector3f> D = KA.GetVertexMorphPositionDelta(Name);
				if (!D.IsValid())
				{
					continue;
				}
				TArray<FVector3f>& Dst = Out.Morphs.Add(Name);
				Dst.SetNumZeroed(Out.Pos.Num());
				for (const FVertexID V : MD.Vertices().GetElementIDs())
				{
					Dst[VertexMap[V.GetValue()]] = D[V];
				}
			}
		}
		return true;
	}

	void VertexNormals(const FGeo& G, TArray<FVector3f>& Out)
	{
		Out.Init(FVector3f::ZeroVector, G.NumVerts());
		for (int32 t = 0; t < G.NumTris(); ++t)
		{
			const int32 A = G.CornerVert[t * 3], B = G.CornerVert[t * 3 + 1], C = G.CornerVert[t * 3 + 2];
			const FVector3f N = FVector3f::CrossProduct(G.Pos[B] - G.Pos[A], G.Pos[C] - G.Pos[A]);
			// UE meshes wind clockwise seen from outside: flip to point out, then check against the imported normals below.
			Out[A] -= N; Out[B] -= N; Out[C] -= N;
		}
		// Make the sign agree with the imported corner normals (some sources wind the other way).
		double Agree = 0.0;
		for (int32 c = 0; c < G.CornerVert.Num(); ++c)
		{
			Agree += FVector3f::DotProduct(Out[G.CornerVert[c]], G.CornerNormal[c]);
		}
		for (FVector3f& N : Out)
		{
			N = (Agree < 0.0 ? -N : N).GetSafeNormal();
		}
	}

	void WriteStaticMeshDescription(const FGeo& G, FMeshDescription& MD)
	{
		FStaticMeshAttributes A(MD);
		A.Register();
		TVertexAttributesRef<FVector3f> Positions = A.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector2f> UVs = A.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector3f> Normals = A.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector4f> Colors = A.GetVertexInstanceColors();
		const bool bColors = G.Color.Num() == G.NumVerts();
		TPolygonGroupAttributesRef<FName> Slots = A.GetPolygonGroupMaterialSlotNames();
		const bool bPatternUV = G.UV1.Num() == G.NumVerts() && G.UV2.Num() == G.NumVerts();
		UVs.SetNumChannels(bPatternUV ? 3 : 1);

		MD.ReserveNewVertices(G.NumVerts());
		MD.ReserveNewVertexInstances(G.NumTris() * 3);
		MD.ReserveNewTriangles(G.NumTris());
		TArray<FVertexID> V;
		for (const FVector3f& P : G.Pos)
		{
			const FVertexID Id = MD.CreateVertex();
			Positions[Id] = P;
			V.Add(Id);
		}
		TArray<FPolygonGroupID> Groups;
		for (const FName& S : G.SlotNames)
		{
			const FPolygonGroupID Id = MD.CreatePolygonGroup();
			Slots[Id] = S;
			Groups.Add(Id);
		}
		for (int32 t = 0; t < G.NumTris(); ++t)
		{
			FVertexInstanceID I[3];
			for (int32 k = 0; k < 3; ++k)
			{
				I[k] = MD.CreateVertexInstance(V[G.CornerVert[t * 3 + k]]);
				UVs.Set(I[k], 0, G.CornerUV[t * 3 + k]);
				Normals[I[k]] = G.CornerNormal[t * 3 + k];
				if (bColors) { Colors[I[k]] = G.Color[G.CornerVert[t * 3 + k]]; }
				if (bPatternUV)
				{
					UVs.Set(I[k], 1, G.UV1[G.CornerVert[t * 3 + k]]);
					UVs.Set(I[k], 2, G.UV2[G.CornerVert[t * 3 + k]]);
				}
			}
			MD.CreateTriangle(Groups[G.TriSlot[t]], TArrayView<const FVertexInstanceID>(I, 3));
		}
	}

	void WriteSkeletalMeshDescription(const FGeo& G, const FMeshDescription& BodyMD, FMeshDescription& MD)
	{
		FSkeletalMeshAttributes A(MD);
		A.Register();
		WriteStaticMeshDescription(G, MD);   // same element layout; FSkeletalMeshAttributes extends the static set

		// Bones: the build makes the mesh's skeleton from these, so copy the body's exactly (same order = same indices).
		FSkeletalMeshConstAttributes BodyA(BodyMD);
		if (BodyA.HasBones())
		{
			const int32 NumBones = BodyA.GetNumBones();
			A.ReserveNewBones(NumBones);
			FSkeletalMeshConstAttributes::FBoneNameAttributesConstRef SrcNames = BodyA.GetBoneNames();
			FSkeletalMeshConstAttributes::FBoneParentIndexAttributesConstRef SrcParents = BodyA.GetBoneParentIndices();
			FSkeletalMeshConstAttributes::FBonePoseAttributesConstRef SrcPoses = BodyA.GetBonePoses();
			FSkeletalMeshAttributes::FBoneNameAttributesRef DstNames = A.GetBoneNames();
			FSkeletalMeshAttributes::FBoneParentIndexAttributesRef DstParents = A.GetBoneParentIndices();
			FSkeletalMeshAttributes::FBonePoseAttributesRef DstPoses = A.GetBonePoses();
			for (int32 b = 0; b < NumBones; ++b)
			{
				const FBoneID Id = A.CreateBone();
				DstNames.Set(Id, SrcNames.Get(FBoneID(b)));
				DstParents.Set(Id, SrcParents.Get(FBoneID(b)));
				DstPoses.Set(Id, SrcPoses.Get(FBoneID(b)));
			}
		}

		FSkinWeightsVertexAttributesRef Skin = A.GetVertexSkinWeights();
		int32 Vi = 0;
		for (const FVertexID V : MD.Vertices().GetElementIDs())
		{
			if (G.Weights.IsValidIndex(Vi) && G.Weights[Vi].Num() > 0)
			{
				Skin.Set(V, G.Weights[Vi]);
			}
			++Vi;
		}

		for (const TPair<FName, TArray<FVector3f>>& M : G.Morphs)
		{
			A.RegisterMorphTargetAttribute(M.Key, false);
			TVertexAttributesRef<FVector3f> D = A.GetVertexMorphPositionDelta(M.Key);
			int32 i = 0;
			for (const FVertexID V : MD.Vertices().GetElementIDs())
			{
				D[V] = M.Value.IsValidIndex(i) ? M.Value[i] : FVector3f::ZeroVector;
				++i;
			}
		}
	}

	void ComponentSpaceRefPose(const FReferenceSkeleton& Ref, TArray<FTransform>& Out)
	{
		const TArray<FTransform>& Local = Ref.GetRefBonePose();
		Out.SetNum(Local.Num());
		for (int32 i = 0; i < Local.Num(); ++i)
		{
			const int32 P = Ref.GetParentIndex(i);
			Out[i] = P == INDEX_NONE ? Local[i] : Local[i] * Out[P];
		}
	}

	FVector ClosestPointOnTriangle(const FVector& P, const FVector& A, const FVector& B, const FVector& C, FVector& Bary)
	{
		const FVector AB = B - A, AC = C - A, AP = P - A;
		const double d1 = AB | AP, d2 = AC | AP;
		if (d1 <= 0 && d2 <= 0) { Bary = FVector(1, 0, 0); return A; }
		const FVector BP = P - B;
		const double d3 = AB | BP, d4 = AC | BP;
		if (d3 >= 0 && d4 <= d3) { Bary = FVector(0, 1, 0); return B; }
		const double vc = d1 * d4 - d3 * d2;
		if (vc <= 0 && d1 >= 0 && d3 <= 0)
		{
			const double v = d1 / (d1 - d3);
			Bary = FVector(1 - v, v, 0);
			return A + AB * v;
		}
		const FVector CP = P - C;
		const double d5 = AB | CP, d6 = AC | CP;
		if (d6 >= 0 && d5 <= d6) { Bary = FVector(0, 0, 1); return C; }
		const double vb = d5 * d2 - d1 * d6;
		if (vb <= 0 && d2 >= 0 && d6 <= 0)
		{
			const double w = d2 / (d2 - d6);
			Bary = FVector(1 - w, 0, w);
			return A + AC * w;
		}
		const double va = d3 * d6 - d5 * d4;
		if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
		{
			const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
			Bary = FVector(0, 1 - w, w);
			return B + (C - B) * w;
		}
		const double Denom = 1.0 / (va + vb + vc);
		const double v = vb * Denom, w = vc * Denom;
		Bary = FVector(1 - v - w, v, w);
		return A + AB * v + AC * w;
	}

	void FTriGrid::Build(const TArray<FVector3f>& InPos, const TArray<int32>& InCornerVert, float InCell)
	{
		CellSize = InCell;
		Pos = InPos;
		CornerVert = InCornerVert;
		Cells.Reset();
		TriNormal.SetNum(CornerVert.Num() / 3);
		// Vertex normals (outward, sign-checked against the mesh centre) give each triangle a reliable outward side.
		TArray<FVector3f> VN;
		VN.Init(FVector3f::ZeroVector, Pos.Num());
		FVector3f Centre = FVector3f::ZeroVector;
		for (const FVector3f& P : Pos) { Centre += P; }
		Centre /= FMath::Max(1, Pos.Num());
		double Out = 0.0;
		for (int32 t = 0; t < TriNormal.Num(); ++t)
		{
			const FVector3f& A = Pos[CornerVert[t * 3]];
			const FVector3f& B = Pos[CornerVert[t * 3 + 1]];
			const FVector3f& C = Pos[CornerVert[t * 3 + 2]];
			TriNormal[t] = FVector3f::CrossProduct(B - A, C - A).GetSafeNormal();
			Out += FVector3f::DotProduct(TriNormal[t], (A + B + C) / 3.f - Centre);
		}
		if (Out < 0.0)
		{
			for (FVector3f& N : TriNormal) { N = -N; }
		}
		for (int32 t = 0; t < TriNormal.Num(); ++t)
		{
			FVector Lo(TNumericLimits<double>::Max()), Hi(-TNumericLimits<double>::Max());
			for (int32 k = 0; k < 3; ++k)
			{
				const FVector P(Pos[CornerVert[t * 3 + k]]);
				Lo = Lo.ComponentMin(P);
				Hi = Hi.ComponentMax(P);
			}
			const FIntVector C0 = Cell(Lo), C1 = Cell(Hi);
			for (int32 x = C0.X; x <= C1.X; ++x)
				for (int32 y = C0.Y; y <= C1.Y; ++y)
					for (int32 z = C0.Z; z <= C1.Z; ++z)
						Cells.FindOrAdd(FIntVector(x, y, z)).Add(t);
		}
	}

	int32 FTriGrid::Nearest(const FVector& P, float MaxDist, FVector& OutPoint, FVector& OutBary, FVector& OutNormal) const
	{
		const FIntVector C = Cell(P);
		const int32 MaxRing = FMath::CeilToInt(MaxDist / CellSize) + 1;
		double Best = (double)MaxDist * MaxDist;
		int32 BestTri = INDEX_NONE;
		for (int32 Ring = 0; Ring <= MaxRing; ++Ring)
		{
			// Every cell on the shell of this ring.
			for (int32 x = -Ring; x <= Ring; ++x)
				for (int32 y = -Ring; y <= Ring; ++y)
					for (int32 z = -Ring; z <= Ring; ++z)
					{
						if (FMath::Max3(FMath::Abs(x), FMath::Abs(y), FMath::Abs(z)) != Ring)
						{
							continue;
						}
						const TArray<int32>* List = Cells.Find(C + FIntVector(x, y, z));
						if (!List)
						{
							continue;
						}
						for (int32 t : *List)
						{
							FVector Bary;
							const FVector Q = ClosestPointOnTriangle(P, FVector(Pos[CornerVert[t * 3]]), FVector(Pos[CornerVert[t * 3 + 1]]),
								FVector(Pos[CornerVert[t * 3 + 2]]), Bary);
							const double D = FVector::DistSquared(P, Q);
							if (D < Best)
							{
								Best = D;
								BestTri = t;
								OutPoint = Q;
								OutBary = Bary;
							}
						}
					}
			// Anything in a further ring is at least (Ring * CellSize) away.
			if (BestTri != INDEX_NONE && FMath::Square(Ring * (double)CellSize) > Best)
			{
				break;
			}
		}
		if (BestTri != INDEX_NONE)
		{
			OutNormal = FVector(TriNormal[BestTri]);
		}
		return BestTri;
	}

	float FTriGrid::Signed(const FVector& P, float MaxDist, int32* OutTri, FVector* OutBary) const
	{
		FVector Q, Bary, N;
		const int32 T = Nearest(P, MaxDist, Q, Bary, N);
		if (OutTri) { *OutTri = T; }
		if (OutBary) { *OutBary = Bary; }
		if (T == INDEX_NONE)
		{
			return MaxDist;
		}
		const double D = FVector::Dist(P, Q);
		return (float)(((P - Q) | N) < 0.0 ? -D : D);
	}
}
