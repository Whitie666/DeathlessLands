#include "Gear/DLGearBuildCommandlet.h"
#include "Gear/DLGearBuildGeometry.h"

#include "Gear/DLGearVisualTypes.h"
#include "Gear/DLGearVisualComponent.h"
#include "Gear/DLGearVisualSettings.h"
#include "CharacterCreator/DLAppearanceTypes.h"

#include "Animation/MorphTarget.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetCompilingManager.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Dom/JsonObject.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "LODUtilities.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLGearBuild, Log, All);

namespace DLGearBuild
{
	// ------------------------------------------------------------------ constants

	const TCHAR* RawRoot = TEXT("/Game/DL/Gear/_Raw");
	const TCHAR* MaterialRoot = TEXT("/Game/DL/Gear/Materials");
	const TCHAR* CalibAsset = TEXT("/Game/DL/Gear/_Raw/SM_DLGear_Calib");

	/** Body regions by bone. Left/right pairs are next to each other (even = left). */
	enum EFam : int32
	{
		Fam_Torso, Fam_Neck, Fam_Head,
		Fam_Clav_L, Fam_Clav_R, Fam_UArm_L, Fam_UArm_R, Fam_LArm_L, Fam_LArm_R, Fam_Hand_L, Fam_Hand_R,
		Fam_Thigh_L, Fam_Thigh_R, Fam_Calf_L, Fam_Calf_R, Fam_Foot_L, Fam_Foot_R,
		Fam_Num
	};

	EFam MirrorFam(EFam F)
	{
		if (F < Fam_Clav_L) { return F; }
		return (EFam)(((F - Fam_Clav_L) % 2 == 0) ? F + 1 : F - 1);
	}

	/** Family of a bone by its name (UE5 mannequin / MetaHuman names, twist and finger bones included). */
	int32 FamilyOfName(const FString& InName)
	{
		const FString N = InName.ToLower();
		const bool bL = N.EndsWith(TEXT("_l")) || N.Contains(TEXT("_l_")), bR = N.EndsWith(TEXT("_r")) || N.Contains(TEXT("_r_"));
		auto Side = [&](EFam Left) -> int32 { return bL ? Left : (bR ? Left + 1 : INDEX_NONE); };
		if (N.StartsWith(TEXT("pelvis")) || N.StartsWith(TEXT("spine"))) { return Fam_Torso; }
		if (N.StartsWith(TEXT("neck"))) { return Fam_Neck; }
		if (N.StartsWith(TEXT("head")) || N.StartsWith(TEXT("facial")) || N.Contains(TEXT("jaw")) || N.Contains(TEXT("eye"))) { return Fam_Head; }
		if (N.StartsWith(TEXT("clavicle"))) { return Side(Fam_Clav_L); }
		if (N.StartsWith(TEXT("upperarm"))) { return Side(Fam_UArm_L); }
		if (N.StartsWith(TEXT("lowerarm"))) { return Side(Fam_LArm_L); }
		// Feet before hands: the MetaHuman toe bones are called indextoe / middletoe / ringtoe and would pass as fingers.
		if (N.StartsWith(TEXT("foot")) || N.StartsWith(TEXT("ball")) || N.Contains(TEXT("toe"))) { return Side(Fam_Foot_L); }
		if (N.StartsWith(TEXT("hand")) || N.StartsWith(TEXT("thumb")) || N.StartsWith(TEXT("index")) || N.StartsWith(TEXT("middle"))
			|| N.StartsWith(TEXT("ring")) || N.StartsWith(TEXT("pinky"))) { return Side(Fam_Hand_L); }
		if (N.StartsWith(TEXT("thigh"))) { return Side(Fam_Thigh_L); }
		if (N.StartsWith(TEXT("calf"))) { return Side(Fam_Calf_L); }
		return INDEX_NONE;
	}

	// ------------------------------------------------------------------ body

	struct FBody
	{
		USkeletalMesh* Mesh = nullptr;
		FString Tag;                     // "F" or "M"
		bool bWrite = true;              // false: loaded only as the reference body (-Sex= the other one)
		FMeshDescription MD;             // LOD0 copy (bones for the gear meshes come from here)
		FGeo Geo;
		TArray<FVector3f> VNormal;
		TArray<int32> Weld;              // per vertex: the first vertex at the same place (itself on a mesh without split seams)
		TArray<FTransform> CS;           // component-space reference pose
		TArray<int32> BoneFam;           // per bone
		TArray<int32> Fam;               // per vertex: dominant family
		TArray<float> T;                 // per vertex: position along the family's segment (0 = start bone, 1 = end bone)
		TArray<int8> Level;              // per vertex: the creator's hide level (0 hands .. 7 feet, vertex colour blue * 7), -1 = none
		bool bHasLevels = false;         // false: no painted hide regions on this body, so no piece may hide skin on it
		FVector Fwd = FVector::ForwardVector, Left = FVector::RightVector, Up = FVector::UpVector;
		FVector SegA[Fam_Num], SegB[Fam_Num];
		FTriGrid Grid;
		FTriGrid GridExt[2];             // body with every slider morph at +0.7 / every _Neg morph at +0.7 (built on first use)
		bool bGridExt[2] = { false, false };
		TArray<FName> SliderMorphs;      // DL_* (and _Neg), not DLJ_
		// Head measurement (from body head vertices, or the separate head mesh, or the head bone)
		FVector HeadCentre = FVector::ZeroVector;
		double HeadW = 16.0, HeadH = 22.0, HeadD = 19.0, HeadTop = 0.0, HeadFront = 0.0;
		double ToeOutDeg = 0.0;
		FString HeadSource;

		FVector Bone(const TCHAR* Name) const
		{
			const int32 I = Mesh->GetRefSkeleton().FindBoneIndex(FName(Name));
			return I == INDEX_NONE ? FVector::ZeroVector : CS[I].GetLocation();
		}
		bool HasBone(const TCHAR* Name) const { return Mesh->GetRefSkeleton().FindBoneIndex(FName(Name)) != INDEX_NONE; }
		FQuat BoneRot(FName Name) const
		{
			const int32 I = Mesh->GetRefSkeleton().FindBoneIndex(Name);
			return I == INDEX_NONE ? FQuat::Identity : CS[I].GetRotation();
		}
		FVector BoneScale(FName Name) const
		{
			const int32 I = Mesh->GetRefSkeleton().FindBoneIndex(Name);
			return I == INDEX_NONE ? FVector::OneVector : CS[I].GetScale3D();
		}
		/** Coordinates of P in the body frame: X forward, Y character-left, Z up. */
		FVector ToBody(const FVector& P) const { return FVector(P | Fwd, P | Left, P | Up); }
	};

	bool LoadBody(USkeletalMesh* Mesh, const FString& Tag, USkeletalMesh* HeadMesh, FBody& B)
	{
		B.Mesh = Mesh;
		B.Tag = Tag;
		if (!Mesh->CloneMeshDescription(0, B.MD))
		{
			UE_LOG(LogDLGearBuild, Error, TEXT("%s: no mesh description for LOD0 (re-import or run DLCreatorBuild first)"), *Mesh->GetPathName());
			return false;
		}
		ReadMeshDescription(B.MD, true, B.Geo, { TEXT("DL") });

		// Hide regions. DLCreatorBuild paints every vertex's region into the vertex colour's blue channel (level / 7) and
		// M_DL_HumanBody cuts the skin by it (DLHide_<Region>, level = floor(blue * 7 + 0.5) per pixel). Read it back the
		// way the material gets it: the 8-bit colours of the built LOD0 wherever its vertices sit on their mesh description
		// vertex (checked by position), else the description's own colours rounded to 8 bits.
		{
			auto ToLevel = [](float Blue01) { return (int8)FMath::Clamp(FMath::FloorToInt(Blue01 * 7.f + 0.5f), 0, 7); };
			const int32 NumV = B.Geo.NumVerts();
			TArray<int8> FromMD, FromLOD;
			FromMD.Init(-1, NumV);
			FromLOD.Init(-1, NumV);
			{
				FStaticMeshConstAttributes SA(B.MD);
				TVertexInstanceAttributesConstRef<FVector4f> Colors = SA.GetVertexInstanceColors();
				if (Colors.IsValid())
				{
					int32 Vi = 0;   // same order as ReadMeshDescription numbers the vertices
					for (const FVertexID V : B.MD.Vertices().GetElementIDs())
					{
						TArrayView<const FVertexInstanceID> Inst = B.MD.GetVertexVertexInstanceIDs(V);
						if (Inst.Num() > 0 && FromMD.IsValidIndex(Vi))
						{
							FromMD[Vi] = ToLevel(FMath::RoundToInt(FMath::Clamp(Colors[Inst[0]].Z, 0.f, 1.f) * 255.f) / 255.f);
						}
						++Vi;
					}
				}
			}
			int32 Mapped = 0, Moved = 0;
			if (const FSkeletalMeshModel* Model = Mesh->GetImportedModel())
			{
				if (Model->LODModels.Num() > 0)
				{
					const FSkeletalMeshLODModel& LOD = Model->LODModels[0];
					for (const FSkelMeshSection& Sec : LOD.Sections)
					{
						for (int32 i = 0; i < Sec.SoftVertices.Num(); ++i)
						{
							const int32 R = (int32)Sec.BaseVertexIndex + i;
							const int32 Imp = LOD.MeshToImportVertexMap.IsValidIndex(R) ? LOD.MeshToImportVertexMap[R] : INDEX_NONE;
							if (!FromLOD.IsValidIndex(Imp)) { continue; }
							++Mapped;
							Moved += FVector3f::DistSquared(Sec.SoftVertices[i].Position, B.Geo.Pos[Imp]) > 0.01f ? 1 : 0;
							FromLOD[Imp] = ToLevel(Sec.SoftVertices[i].Color.B / 255.f);
						}
					}
				}
			}
			// Render vertices that are not where their description vertex is: the map is not what this code expects, so leave it.
			const bool bUseLOD = Mesh->GetHasVertexColors() && Mapped > 0 && Moved * 50 <= Mapped;
			int32 Differ = 0, Used = 0, Count[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
			B.Level.Init(-1, NumV);
			for (int32 v = 0; v < NumV; ++v)
			{
				const bool bFromLOD = bUseLOD && FromLOD[v] >= 0;
				Differ += bFromLOD && FromMD[v] >= 0 && FromLOD[v] != FromMD[v] ? 1 : 0;
				B.Level[v] = bFromLOD ? FromLOD[v] : FromMD[v];
				if (B.Level[v] >= 0) { ++Count[B.Level[v]]; }
			}
			for (int32 l = 0; l < 8; ++l) { Used += Count[l] > 30 ? 1 : 0; }
			B.bHasLevels = Used >= 6;   // an unpainted mesh is one flat colour
			UE_LOG(LogDLGearBuild, Display, TEXT("Body %s hide levels (vertices): hands %d, forearms %d, upper arms %d, torso %d, hips %d, thighs %d, shins %d, feet %d. Built LOD0 colours %s (%d render vertices mapped, %d off their vertex, %d levels differ from the mesh description)%s"),
				*Tag, Count[0], Count[1], Count[2], Count[3], Count[4], Count[5], Count[6], Count[7],
				bUseLOD ? TEXT("used") : TEXT("not used"), Mapped, Moved, Differ,
				B.bHasLevels ? TEXT("") : TEXT(" -> not a painted creator body: pieces built on it hide no skin"));
			if (!B.bHasLevels) { B.Level.Init(-1, NumV); }
		}

		// Morphs that only exist as morph target objects (made by a tool, not imported): read them from the LOD model.
		if (FSkeletalMeshModel* Model = Mesh->GetImportedModel())
		{
			const FSkeletalMeshLODModel& LOD = Model->LODModels[0];
			for (UMorphTarget* MT : Mesh->GetMorphTargets())
			{
				if (!MT || B.Geo.Morphs.Contains(MT->GetFName()) || !MT->GetFName().ToString().StartsWith(TEXT("DL")))
				{
					continue;
				}
				const TArray<FMorphTargetLODModel>& L = MT->GetMorphLODModels();
				if (L.Num() == 0)
				{
					continue;
				}
				TArray<FVector3f>& Dst = B.Geo.Morphs.Add(MT->GetFName());
				Dst.SetNumZeroed(B.Geo.NumVerts());
				for (const FMorphTargetDelta& D : L[0].Vertices)
				{
					const int32 Imp = LOD.MeshToImportVertexMap.IsValidIndex(D.SourceIdx) ? LOD.MeshToImportVertexMap[D.SourceIdx] : INDEX_NONE;
					if (Dst.IsValidIndex(Imp))
					{
						Dst[Imp] = D.PositionDelta;
					}
				}
			}
		}
		for (const TPair<FName, TArray<FVector3f>>& M : B.Geo.Morphs)
		{
			if (!M.Key.ToString().StartsWith(TEXT("DLJ_")))
			{
				B.SliderMorphs.Add(M.Key);
			}
		}
		B.SliderMorphs.Sort(FNameLexicalLess());

		VertexNormals(B.Geo, B.VNormal);
		// Vertices at the same place (a mesh split along a seam) count as one: they get one normal, so a shell pushed out
		// along it does not crack there, and the edge between them is not an open edge.
		{
			const int32 NumV = B.Geo.NumVerts();
			TMap<FIntVector, int32> FirstAt;
			TArray<FVector3f> Sum;
			Sum.Init(FVector3f::ZeroVector, NumV);
			B.Weld.SetNum(NumV);
			int32 Shared = 0;
			for (int32 v = 0; v < NumV; ++v)
			{
				const FVector3f& Pt = B.Geo.Pos[v];
				const FIntVector Key(FMath::RoundToInt(Pt.X * 200.f), FMath::RoundToInt(Pt.Y * 200.f), FMath::RoundToInt(Pt.Z * 200.f));
				const int32 First = FirstAt.FindOrAdd(Key, v);
				B.Weld[v] = First;
				Shared += First != v ? 1 : 0;
				Sum[First] += B.VNormal[v];
			}
			if (Shared > 0)
			{
				for (int32 v = 0; v < NumV; ++v) { B.VNormal[v] = Sum[B.Weld[v]].GetSafeNormal(); }
				UE_LOG(LogDLGearBuild, Display, TEXT("Body %s: %d vertices sit on another vertex (split seams), treated as one"), *Tag, Shared);
			}
		}
		ComponentSpaceRefPose(Mesh->GetRefSkeleton(), B.CS);
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
		B.BoneFam.SetNum(Ref.GetNum());
		for (int32 i = 0; i < Ref.GetNum(); ++i)
		{
			int32 F = FamilyOfName(Ref.GetBoneName(i).ToString());
			for (int32 P = Ref.GetParentIndex(i); F == INDEX_NONE && P != INDEX_NONE; P = Ref.GetParentIndex(P))
			{
				F = B.BoneFam.IsValidIndex(P) ? B.BoneFam[P] : INDEX_NONE;
			}
			B.BoneFam[i] = F == INDEX_NONE ? Fam_Torso : F;
		}

		// Body axes: up = Z, left = clavicle_r to clavicle_l (symmetric, so left and right sockets mirror exactly),
		// forward = up x left. Both feet (heel to toe) only confirm which way is front; a toe-out does not yaw the frame.
		B.Up = FVector::UpVector;
		const int32 ClavL = Mesh->GetRefSkeleton().FindBoneIndex(TEXT("clavicle_l"));
		const int32 ClavR = Mesh->GetRefSkeleton().FindBoneIndex(TEXT("clavicle_r"));
		const int32 FootL = Mesh->GetRefSkeleton().FindBoneIndex(TEXT("foot_l")), BallL = Mesh->GetRefSkeleton().FindBoneIndex(TEXT("ball_l"));
		const int32 FootR = Mesh->GetRefSkeleton().FindBoneIndex(TEXT("foot_r")), BallR = Mesh->GetRefSkeleton().FindBoneIndex(TEXT("ball_r"));
		if (ClavL == INDEX_NONE || ClavR == INDEX_NONE || FootL == INDEX_NONE || BallL == INDEX_NONE || FootR == INDEX_NONE || BallR == INDEX_NONE)
		{
			UE_LOG(LogDLGearBuild, Error, TEXT("%s: clavicle_l/_r, foot_l/_r or ball_l/_r missing, cannot tell front from back"), *Mesh->GetName());
			return false;
		}
		FVector L = B.Bone(TEXT("clavicle_l")) - B.Bone(TEXT("clavicle_r"));
		L.Z = 0;
		B.Left = L.GetSafeNormal();
		B.Fwd = FVector::CrossProduct(B.Up, B.Left).GetSafeNormal();
		FVector FeetF = (B.Bone(TEXT("ball_l")) - B.Bone(TEXT("foot_l"))) + (B.Bone(TEXT("ball_r")) - B.Bone(TEXT("foot_r")));
		FeetF.Z = 0;
		if (B.Left.IsNearlyZero() || FeetF.IsNearlyZero())
		{
			UE_LOG(LogDLGearBuild, Error, TEXT("%s: clavicles or feet coincide, cannot tell front from back"), *Mesh->GetName());
			return false;
		}
		if ((B.Fwd | FeetF) <= 0)
		{
			UE_LOG(LogDLGearBuild, Error, TEXT("%s: the feet point backwards relative to clavicle_r -> clavicle_l (bones swapped?)"), *Mesh->GetName());
			return false;
		}
		const FVector FootLF = FVector(B.Bone(TEXT("ball_l")) - B.Bone(TEXT("foot_l"))) * FVector(1, 1, 0);
		B.ToeOutDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FootLF.GetSafeNormal() | B.Fwd, -1.0, 1.0)));

		// Segments per family.
		auto Seg = [&](EFam Fm, const TCHAR* A, const TCHAR* Bn, const FVector& Fallback = FVector::ZeroVector)
		{
			B.SegA[Fm] = B.Bone(A);
			B.SegB[Fm] = B.HasBone(Bn) ? B.Bone(Bn) : B.SegA[Fm] + Fallback;
		};
		Seg(Fam_Torso, TEXT("pelvis"), TEXT("neck_01"));
		Seg(Fam_Neck, TEXT("neck_01"), TEXT("head"));
		Seg(Fam_Head, TEXT("head"), TEXT("__none__"), B.Up * 22.0);
		for (int32 s = 0; s < 2; ++s)
		{
			const TCHAR* X = s == 0 ? TEXT("_l") : TEXT("_r");
			auto N = [&](const TCHAR* Base) { return FString(Base) + X; };
			B.SegA[Fam_Clav_L + s] = B.Bone(*N(TEXT("clavicle")));     B.SegB[Fam_Clav_L + s] = B.Bone(*N(TEXT("upperarm")));
			B.SegA[Fam_UArm_L + s] = B.Bone(*N(TEXT("upperarm")));     B.SegB[Fam_UArm_L + s] = B.Bone(*N(TEXT("lowerarm")));
			B.SegA[Fam_LArm_L + s] = B.Bone(*N(TEXT("lowerarm")));     B.SegB[Fam_LArm_L + s] = B.Bone(*N(TEXT("hand")));
			B.SegA[Fam_Hand_L + s] = B.Bone(*N(TEXT("hand")));
			B.SegB[Fam_Hand_L + s] = B.HasBone(*N(TEXT("middle_01"))) ? B.Bone(*N(TEXT("middle_01")))
				: B.SegA[Fam_Hand_L + s] + (B.SegB[Fam_LArm_L + s] - B.SegA[Fam_LArm_L + s]).GetSafeNormal() * 9.0;
			B.SegA[Fam_Thigh_L + s] = B.Bone(*N(TEXT("thigh")));       B.SegB[Fam_Thigh_L + s] = B.Bone(*N(TEXT("calf")));
			B.SegA[Fam_Calf_L + s] = B.Bone(*N(TEXT("calf")));         B.SegB[Fam_Calf_L + s] = B.Bone(*N(TEXT("foot")));
			B.SegA[Fam_Foot_L + s] = B.Bone(*N(TEXT("foot")));         B.SegB[Fam_Foot_L + s] = B.Bone(*N(TEXT("ball")));
		}

		// Dominant family and segment parameter per vertex.
		const int32 NV = B.Geo.NumVerts();
		B.Fam.SetNum(NV);
		B.T.SetNum(NV);
		for (int32 v = 0; v < NV; ++v)
		{
			float Sum[Fam_Num] = { 0 };
			for (const FBoneWeight& W : B.Geo.Weights[v])
			{
				const int32 Bi = W.GetBoneIndex();
				if (B.BoneFam.IsValidIndex(Bi)) { Sum[B.BoneFam[Bi]] += W.GetWeight(); }
			}
			int32 Best = Fam_Torso;
			for (int32 f = 1; f < Fam_Num; ++f) { if (Sum[f] > Sum[Best]) { Best = f; } }
			B.Fam[v] = Best;
			const FVector P(B.Geo.Pos[v]);
			const FVector A = B.SegA[Best], D = B.SegB[Best] - A;
			B.T[v] = D.SizeSquared() > 1e-4 ? (float)(((P - A) | D) / D.SizeSquared()) : 0.f;
		}

		B.Grid.Build(B.Geo.Pos, B.Geo.CornerVert, 4.f);

		// Head size: body head vertices if the body has a head, else the separate head mesh, else the bone.
		auto MeasureHead = [&](const TArray<FVector3f>& Pts, const FString& Src)
		{
			FVector Lo(TNumericLimits<double>::Max()), Hi(-TNumericLimits<double>::Max());
			for (const FVector3f& P : Pts) { const FVector Q = B.ToBody(FVector(P)); Lo = Lo.ComponentMin(Q); Hi = Hi.ComponentMax(Q); }
			const FVector C = (Lo + Hi) * 0.5;
			B.HeadCentre = B.Fwd * C.X + B.Left * C.Y + B.Up * C.Z;
			B.HeadW = Hi.Y - Lo.Y; B.HeadD = Hi.X - Lo.X; B.HeadH = Hi.Z - Lo.Z;
			B.HeadTop = Hi.Z; B.HeadFront = Hi.X;
			B.HeadSource = Src;
		};
		TArray<FVector3f> HeadPts;
		const double NeckTopZ = B.Bone(TEXT("head")).Z - 2.0;
		for (int32 v = 0; v < NV; ++v)
		{
			if (B.Fam[v] == Fam_Head && B.Geo.Pos[v].Z > NeckTopZ) { HeadPts.Add(B.Geo.Pos[v]); }
		}
		if (HeadPts.Num() > 300)
		{
			MeasureHead(HeadPts, TEXT("body head vertices"));
		}
		else if (HeadMesh)
		{
			FMeshDescription HMD;
			FGeo HG;
			if (HeadMesh->CloneMeshDescription(0, HMD) && ReadMeshDescription(HMD, false, HG, {}))
			{
				TArray<FVector3f> Pts;
				for (const FVector3f& P : HG.Pos) { if (P.Z > NeckTopZ) { Pts.Add(P); } }
				if (Pts.Num() > 300) { MeasureHead(Pts, HeadMesh->GetName()); }
				else { UE_LOG(LogDLGearBuild, Warning, TEXT("%s: only %d head vertices above the neck, using the head bone"), *HeadMesh->GetName(), Pts.Num()); }
			}
		}
		if (B.HeadSource.IsEmpty())
		{
			const FVector H = B.Bone(TEXT("head"));
			const double W = Tag == TEXT("F") ? 15.5 : 16.5;
			B.HeadW = W; B.HeadH = 23.0; B.HeadD = 19.5;
			B.HeadCentre = H + B.Up * 8.5 + B.Fwd * 1.5;
			const FVector C = B.ToBody(B.HeadCentre);
			B.HeadTop = C.Z + B.HeadH * 0.5; B.HeadFront = C.X + B.HeadD * 0.5;
			B.HeadSource = TEXT("head bone (no head geometry found: pass -HeadF/-HeadM for a better helmet fit)");
		}
		UE_LOG(LogDLGearBuild, Display, TEXT("Body %s: %s, %d verts, %d tris, %d slider morphs, %d jiggle morphs, head from %s (W %.1f H %.1f), left toe-out %.1f deg"),
			*Tag, *Mesh->GetPathName(), NV, B.Geo.NumTris(), B.SliderMorphs.Num(), B.Geo.Morphs.Num() - B.SliderMorphs.Num(), *B.HeadSource, B.HeadW, B.HeadH, B.ToeOutDeg);
		return true;
	}

	/** Region selection: vertices of a family with segment parameter in [T0, T1]. */
	struct FRegion { EFam Fam; float T0; float T1; };

	void RegionVerts(const FBody& B, const TArray<FRegion>& R, bool bBothSides, TArray<int32>& Out)
	{
		Out.Reset();
		for (int32 v = 0; v < B.Geo.NumVerts(); ++v)
		{
			for (const FRegion& X : R)
			{
				const bool bHit = (B.Fam[v] == X.Fam || (bBothSides && B.Fam[v] == MirrorFam(X.Fam))) && B.T[v] >= X.T0 && B.T[v] <= X.T1;
				if (bHit) { Out.Add(v); break; }
			}
		}
	}

	/** Median distance of region vertices from the family's bone axis. */
	double LimbRadius(const FBody& B, EFam F, float T0, float T1)
	{
		TArray<double> D;
		const FVector A = B.SegA[F], Dir = (B.SegB[F] - A).GetSafeNormal();
		for (int32 v = 0; v < B.Geo.NumVerts(); ++v)
		{
			if (B.Fam[v] == F && B.T[v] >= T0 && B.T[v] <= T1)
			{
				const FVector P = FVector(B.Geo.Pos[v]) - A;
				D.Add((P - (P | Dir) * Dir).Size());
			}
		}
		if (D.Num() == 0) { return 5.0; }
		D.Sort();
		return D[D.Num() / 2];
	}

	// ------------------------------------------------------------------ hide regions

	// The creator's hide levels as bits (level = vertex colour blue * 7; neighbours on the body are neighbours in value).
	constexpr int32 Lv_Hands = 1 << 0, Lv_Forearms = 1 << 1, Lv_UpperArms = 1 << 2, Lv_Torso = 1 << 3;
	constexpr int32 Lv_Hips = 1 << 4, Lv_Thighs = 1 << 5, Lv_Shins = 1 << 6, Lv_Feet = 1 << 7;

	/** Level bits -> EDLBodyRegion bits (what FDLGearLookRow::HideBodyRegions holds). */
	int32 LevelsToRegions(int32 Levels)
	{
		static const EDLBodyRegion Map[8] = { EDLBodyRegion::Hands, EDLBodyRegion::Forearms, EDLBodyRegion::UpperArms, EDLBodyRegion::Torso,
			EDLBodyRegion::Hips, EDLBodyRegion::Thighs, EDLBodyRegion::Shins, EDLBodyRegion::Feet };
		int32 Out = 0;
		for (int32 L = 0; L < 8; ++L) { if (Levels & (1 << L)) { Out |= (int32)Map[L]; } }
		return Out;
	}

	/** Every level the pixels of a body triangle can have: the material rounds the interpolated level, so all between its corners. */
	int32 TriLevels(const FBody& B, int32 Tri)
	{
		int32 Lo = 8, Hi = -1;
		for (int32 k = 0; k < 3; ++k)
		{
			const int32 L = B.Level[B.Geo.CornerVert[Tri * 3 + k]];
			if (L < 0) { return 0; }
			Lo = FMath::Min(Lo, L); Hi = FMath::Max(Hi, L);
		}
		int32 Out = 0;
		for (int32 L = Lo; L <= Hi; ++L) { Out |= 1 << L; }
		return Out;
	}

	const TCHAR* LevelName(int32 Level)
	{
		static const TCHAR* Names[8] = { TEXT("hands"), TEXT("forearms"), TEXT("upper arms"), TEXT("torso"), TEXT("hips"), TEXT("thighs"), TEXT("shins"), TEXT("feet") };
		return Names[FMath::Clamp(Level, 0, 7)];
	}

	/** "torso+upper arms" for the log and the report. */
	FString LevelNames(int32 Levels)
	{
		FString Out;
		for (int32 L = 0; L < 8; ++L) { if (Levels & (1 << L)) { Out += (Out.IsEmpty() ? TEXT("") : TEXT("+")) + FString(LevelName(L)); } }
		return Out.IsEmpty() ? FString(TEXT("nothing")) : Out;
	}

	/** Hide levels a slot may take over when its piece covers them completely. Coats never hide: under one is another piece or bare skin. */
	int32 SlotMayHide(EDLGearSlot Slot)
	{
		switch (Slot)
		{
		case EDLGearSlot::Chest: return Lv_Torso | Lv_UpperArms | Lv_Forearms;
		case EDLGearSlot::Hands: return Lv_Hands | Lv_Forearms;
		case EDLGearSlot::Legs:  return Lv_Hips | Lv_Thighs | Lv_Shins;
		case EDLGearSlot::Boots: return Lv_Feet | Lv_Shins;
		default:                 return 0;
		}
	}

	// ------------------------------------------------------------------ assets

	bool SaveAsset(UObject* Asset)
	{
		UPackage* Pkg = Asset->GetOutermost();
		Pkg->MarkPackageDirty();
		const FString File = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		const bool bOk = UPackage::SavePackage(Pkg, Asset, *File, Args);
		if (!bOk)
		{
			UE_LOG(LogDLGearBuild, Error, TEXT("Could not save %s"), *File);
		}
		return bOk;
	}

	FString ObjectPath(const FString& PackagePath)
	{
		return PackagePath.Contains(TEXT(".")) ? PackagePath : PackagePath + TEXT(".") + FPackageName::GetShortName(PackagePath);
	}

	template <typename T>
	T* LoadAsset(const FString& PackagePath)
	{
		return PackagePath.IsEmpty() ? nullptr : LoadObject<T>(nullptr, *ObjectPath(PackagePath), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	/** Existing asset at Path, or a duplicate of Template there. */
	template <typename T>
	T* MakeAsset(const FString& Path, T* Template)
	{
		if (T* Existing = LoadAsset<T>(Path))
		{
			return Existing;
		}
		IAssetTools& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		return Cast<T>(Tools.DuplicateAsset(FPackageName::GetShortName(Path), FPackageName::GetLongPackagePath(Path), Template));
	}

	// ------------------------------------------------------------------ writing gear meshes

	/** Rebuilds a skeletal gear mesh from G (bones, weights and morphs from the body). */
	FString LastMorphCheck;   // WriteSkeletal's check of the mesh it saved
	bool LastMorphsOk = true;

	USkeletalMesh* WriteSkeletal(FBody& B, FGeo& G, const FString& Path, const TArray<FSkeletalMaterial>& Materials, int32 NumLODs)
	{
		USkeletalMesh* Mesh = MakeAsset<USkeletalMesh>(Path, B.Mesh);
		if (!Mesh)
		{
			UE_LOG(LogDLGearBuild, Error, TEXT("Could not create %s"), *Path);
			return nullptr;
		}
		Mesh->Modify();
		// What the duplicate brought from the body and the gear must not have.
		Mesh->UnregisterAllMorphTarget();
		Mesh->GetMeshOnlySocketList().Reset();
		Mesh->SetPostProcessAnimBlueprint(nullptr);
		Mesh->SetPhysicsAsset(nullptr);
		while (Mesh->GetLODNum() > 1)
		{
			FSkeletalMeshUpdateContext Ctx;
			Ctx.SkeletalMesh = Mesh;
			FLODUtilities::RemoveLOD(Ctx, Mesh->GetLODNum() - 1);
		}
		TArray<FSkeletalMaterial> Mats = Materials;
		for (FSkeletalMaterial& M : Mats) { if (M.MaterialSlotName.IsNone()) { M.MaterialSlotName = M.ImportedMaterialSlotName; } }
		Mesh->SetMaterials(Mats);
		if (FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(0))
		{
			Info->LODMaterialMap.Reset();
			Info->BuildSettings.bRecomputeNormals = false;
			Info->BuildSettings.bRecomputeTangents = true;
			Info->BuildSettings.bUseMikkTSpace = true;
		}

		// Painted shells carry their part masks in the vertex colours (M_DL_Gear reads them); others have none.
		Mesh->SetHasVertexColors(G.Color.Num() == G.NumVerts());
		FMeshDescription MD;
		WriteSkeletalMeshDescription(G, B.MD, MD);
		Mesh->CreateMeshDescription(0, MoveTemp(MD));
		Mesh->CommitMeshDescription(0);
		Mesh->Build();

		// Morph targets: the build makes them from the mesh description. If this engine build did not, make them here.
		int32 Have = 0;
		for (const TPair<FName, TArray<FVector3f>>& M : G.Morphs) { Have += Mesh->FindMorphTarget(M.Key) ? 1 : 0; }
		if (Have < G.Morphs.Num())
		{
			FSkeletalMeshModel* Model = Mesh->GetImportedModel();
			FSkeletalMeshLODModel& LOD = Model->LODModels[0];
			for (const TPair<FName, TArray<FVector3f>>& M : G.Morphs)
			{
				if (Mesh->FindMorphTarget(M.Key))
				{
					continue;
				}
				TArray<FMorphTargetDelta> Deltas;
				for (int32 r = 0; r < LOD.MeshToImportVertexMap.Num(); ++r)
				{
					const int32 Imp = LOD.MeshToImportVertexMap[r];
					if (M.Value.IsValidIndex(Imp) && !M.Value[Imp].IsNearlyZero(1e-4f))
					{
						FMorphTargetDelta D;
						D.PositionDelta = M.Value[Imp];
						D.TangentZDelta = FVector3f::ZeroVector;
						D.SourceIdx = r;
						Deltas.Add(D);
					}
				}
				UMorphTarget* MT = NewObject<UMorphTarget>(Mesh, M.Key);
				MT->PopulateDeltas(Deltas, 0, LOD.Sections);
				Mesh->RegisterMorphTarget(MT, false);
			}
			Mesh->InitMorphTargetsAndRebuildRenderData();
			UE_LOG(LogDLGearBuild, Display, TEXT("  %s: %d morphs made from LOD deltas (the build made %d)"), *Mesh->GetName(), G.Morphs.Num() - Have, Have);
		}

		// LOD1 for crowds (townsfolk run the body at LOD 1): 50% triangles, same bones.
		if (NumLODs > 1)
		{
			Mesh->SetLODSettings(nullptr);
			while (Mesh->GetLODNum() < NumLODs) { Mesh->AddLODInfo(); }
			for (int32 l = 1; l < NumLODs; ++l)
			{
				FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(l);
				Info->ReductionSettings.TerminationCriterion = SkeletalMeshTerminationCriterion::SMTC_NumOfTriangles;
				Info->ReductionSettings.NumOfTrianglesPercentage = FMath::Pow(0.5f, (float)l);
				Info->ReductionSettings.BaseLOD = 0;
				Info->ReductionSettings.bRemapMorphTargets = true;   // else LOD1 (crowds, far heroes) never follows the body
				Info->bHasBeenSimplified = true;
			}
			FLODUtilities::RegenerateLOD(Mesh, nullptr, NumLODs, true, false);
		}
		Mesh->PostEditChange();

		// Check what was saved: every morph of the piece must have deltas on LOD0 (and on LOD1 when there is one), or the
		// piece will not follow the body. The result goes into the row's note (MorphCheck) and the log.
		int32 Lod0 = 0, Lod1 = 0;
		for (UMorphTarget* MT : Mesh->GetMorphTargets())
		{
			if (!MT) { continue; }
			const TArray<FMorphTargetLODModel>& L = MT->GetMorphLODModels();
			Lod0 += L.IsValidIndex(0) && L[0].NumVertices > 0 ? 1 : 0;
			Lod1 += L.IsValidIndex(1) && L[1].NumVertices > 0 ? 1 : 0;
		}
		LastMorphCheck = FString::Printf(TEXT("morphs with deltas: LOD0 %d of %d%s"), Lod0, G.Morphs.Num(),
			Mesh->GetLODNum() > 1 ? *FString::Printf(TEXT(", LOD1 %d"), Lod1) : TEXT(""));
		LastMorphsOk = Lod0 >= G.Morphs.Num();
		UE_LOG(LogDLGearBuild, Display, TEXT("  %s: %s"), *Mesh->GetName(), *LastMorphCheck);
		SaveAsset(Mesh);
		return Mesh;
	}

	/**
	 * Lets go of gear meshes that are built and saved. Every skeletal piece starts as a copy of the whole body asset, and a
	 * saved asset stays in memory for the rest of the run (RF_Standalone), so without this a full build keeps more than two
	 * hundred body copies alive. The look rows only hold soft references, so nothing here needs the objects again.
	 */
	void ReleaseBuilt(TArray<UObject*>& Built)
	{
		if (Built.Num() == 0) { return; }
		FAssetCompilingManager::Get().FinishAllCompilation();
		for (UObject* Asset : Built)
		{
			if (!Asset) { continue; }
			UPackage* Pkg = Asset->GetOutermost();
			ForEachObjectWithPackage(Pkg, [](UObject* Inner) { Inner->ClearFlags(RF_Standalone); return true; }, true);
			Pkg->ClearFlags(RF_Standalone);
		}
		Built.Reset();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}

	/** Rebuilds a static mesh at Path from G. Template supplies materials when the asset is new. */
	UStaticMesh* WriteStatic(const FGeo& G, const FString& Path, UStaticMesh* Template, const TArray<FStaticMaterial>* Materials)
	{
		UStaticMesh* SM = LoadAsset<UStaticMesh>(Path);
		if (!SM && Template)
		{
			SM = MakeAsset<UStaticMesh>(Path, Template);
		}
		if (!SM)
		{
			UPackage* Pkg = CreatePackage(*Path);
			SM = NewObject<UStaticMesh>(Pkg, *FPackageName::GetShortName(Path), RF_Public | RF_Standalone);
		}
		SM->Modify();
		if (Materials)
		{
			SM->SetStaticMaterials(*Materials);
		}
		if (SM->GetNumSourceModels() == 0)
		{
			SM->AddSourceModel();
		}
		FMeshDescription MD;
		WriteStaticMeshDescription(G, MD);
		SM->CreateMeshDescription(0, MoveTemp(MD));
		SM->CommitMeshDescription(0);
		SM->Build(false);
		SM->PostEditChange();
		SaveAsset(SM);
		return SM;
	}

	// ------------------------------------------------------------------ calibration (Blender axes -> Unreal)

	struct FCalib { FVector Front = FVector(-1, 0, 0), Up = FVector(0, 0, 1), LeftAxis = FVector(0, 1, 0); bool bOk = false; };

	FCalib ReadCalib()
	{
		FCalib C;
		UStaticMesh* SM = LoadAsset<UStaticMesh>(CalibAsset);
		const FMeshDescription* MD = SM ? SM->GetMeshDescription(0) : nullptr;
		FGeo G;
		if (!MD || !ReadMeshDescription(*MD, false, G, {}))
		{
			UE_LOG(LogDLGearBuild, Warning, TEXT("No %s (dlgear_ue_import.py imports it): assuming Blender front -Y arrives as Unreal +Y"), CalibAsset);
			C.Front = FVector(0, 1, 0); C.Up = FVector(0, 0, 1); C.LeftAxis = FVector(1, 0, 0);
			return C;
		}
		// The three tips: 10 cm front, 6 cm up, 3 cm left (in Blender). Longest = front, etc.
		TArray<FVector> Tips;
		for (const FVector3f& P : G.Pos) { Tips.Add(FVector(P)); }
		Tips.Sort([](const FVector& A, const FVector& B) { return A.SizeSquared() > B.SizeSquared(); });
		C.Front = Tips[0].GetSafeNormal();
		for (const FVector& P : Tips) { if (FMath::Abs(P.GetSafeNormal() | C.Front) < 0.3) { C.Up = P.GetSafeNormal(); break; } }
		for (const FVector& P : Tips)
		{
			const FVector N = P.GetSafeNormal();
			if (FMath::Abs(N | C.Front) < 0.3 && FMath::Abs(N | C.Up) < 0.3 && P.Size() > 0.5) { C.LeftAxis = N; break; }
		}
		C.bOk = true;
		UE_LOG(LogDLGearBuild, Display, TEXT("Calibration: Blender front -> %s, up -> %s, left -> %s"), *C.Front.ToString(), *C.Up.ToString(), *C.LeftAxis.ToString());
		return C;
	}

	// ------------------------------------------------------------------ sockets

	/** One DLG_* socket on one body: its frame in component space, size measure and the region used to sample morphs. */
	struct FSocketDef
	{
		FName Name;
		FName Bone;
		FVector Pos = FVector::ZeroVector;
		FQuat Frame = FQuat::Identity;     // component space; X = forward or bone direction, Z = up-ish
		double Size = 1.0;                 // what scales between bodies (head width, limb radius ...)
		double Length = 0.0;               // limb length, for long parts
		TArray<int32> Region;              // sample vertices for DT_GearSocketFit
		bool bLong = false;                // frame follows the limb
	};

	FQuat UprightFrame(const FBody& B)
	{
		return FRotationMatrix::MakeFromXZ(B.Fwd, B.Up).ToQuat();
	}

	FQuat LimbFrame(const FBody& B, EFam F)
	{
		const FVector Dir = (B.SegB[F] - B.SegA[F]).GetSafeNormal();
		FVector Front = B.Fwd - (B.Fwd | Dir) * Dir;
		if (Front.IsNearlyZero()) { Front = B.Up - (B.Up | Dir) * Dir; }
		return FRotationMatrix::MakeFromXY(Dir, FVector::CrossProduct(Dir, Front.GetSafeNormal())).ToQuat();
	}

	/** Builds every socket of a body. Right-side sockets mirror the left recipe on the right family. */
	void MakeSockets(const FBody& B, TArray<FSocketDef>& Out)
	{
		Out.Reset();
		auto Add = [&](const TCHAR* Name, const TCHAR* Bone) -> FSocketDef& { FSocketDef& S = Out.AddDefaulted_GetRef(); S.Name = Name; S.Bone = Bone; return S; };

		{	// Head: centre of the head.
			FSocketDef& S = Add(TEXT("DLG_Head"), TEXT("head"));
			S.Pos = B.HeadCentre; S.Frame = UprightFrame(B); S.Size = B.HeadW;
			RegionVerts(B, { { Fam_Head, 0.f, 2.f } }, false, S.Region);
		}
		{	// Neck: middle of the neck. Size mixes neck width and shoulder span (gorgets and mantles share it).
			FSocketDef& S = Add(TEXT("DLG_Neck"), TEXT("neck_01"));
			S.Pos = FMath::Lerp(B.SegA[Fam_Neck], B.SegB[Fam_Neck], 0.35); S.Frame = UprightFrame(B);
			RegionVerts(B, { { Fam_Neck, 0.f, 1.f }, { Fam_Clav_L, 0.f, 1.f } }, true, S.Region);
			const double Span = FVector::Dist(B.SegA[Fam_UArm_L], B.SegA[Fam_UArm_R]);
			S.Size = Span;
		}
		{	// Pelvis: belts with tassets on both hips.
			FSocketDef& S = Add(TEXT("DLG_Pelvis"), TEXT("pelvis"));
			S.Pos = (B.SegA[Fam_Thigh_L] + B.SegA[Fam_Thigh_R]) * 0.5 + B.Up * 6.0; S.Frame = UprightFrame(B);
			S.Size = FVector::Dist(B.SegA[Fam_Thigh_L], B.SegA[Fam_Thigh_R]);
			RegionVerts(B, { { Fam_Torso, -0.1f, 0.15f } }, false, S.Region);
		}
		for (int32 s = 0; s < 2; ++s)
		{
			const TCHAR* X = s == 0 ? TEXT("_l") : TEXT("_r");
			auto Nm = [&](const TCHAR* Base) { return FName(*(FString(Base) + X)); };
			const EFam UArm = (EFam)(Fam_UArm_L + s), LArm = (EFam)(Fam_LArm_L + s), Thigh = (EFam)(Fam_Thigh_L + s), Calf = (EFam)(Fam_Calf_L + s);
			const FVector Out1 = s == 0 ? B.Left : -B.Left;
			{	// Shoulder: top of the shoulder joint.
				FSocketDef& S = Add(*Nm(TEXT("DLG_Shoulder")).ToString(), *Nm(TEXT("clavicle")).ToString());
				S.Size = LimbRadius(B, UArm, 0.15f, 0.4f);
				S.Pos = B.SegA[UArm]; S.Frame = UprightFrame(B);
				RegionVerts(B, { { UArm, 0.f, 0.3f }, { (EFam)(Fam_Clav_L + s), 0.5f, 1.f } }, false, S.Region);
			}
			{	// Forearm: middle of the forearm, frame along the bone.
				FSocketDef& S = Add(*Nm(TEXT("DLG_Forearm")).ToString(), *Nm(TEXT("lowerarm")).ToString());
				S.Size = LimbRadius(B, LArm, 0.2f, 0.8f); S.Length = FVector::Dist(B.SegA[LArm], B.SegB[LArm]);
				S.Pos = FMath::Lerp(B.SegA[LArm], B.SegB[LArm], 0.55); S.Frame = LimbFrame(B, LArm); S.bLong = true;
				RegionVerts(B, { { LArm, 0.2f, 0.85f } }, false, S.Region);
			}
			{	// Hip: outside of the hip joint (single tassets).
				FSocketDef& S = Add(*Nm(TEXT("DLG_Hip")).ToString(), TEXT("pelvis"));
				const double R = LimbRadius(B, Thigh, 0.1f, 0.4f);
				S.Size = R; S.Length = FVector::Dist(B.SegA[Thigh], B.SegB[Thigh]);
				S.Pos = B.SegA[Thigh] + Out1 * R * 0.9; S.Frame = UprightFrame(B);
				RegionVerts(B, { { Thigh, 0.f, 0.25f } }, false, S.Region);
			}
			{	// Thigh: cuisses.
				FSocketDef& S = Add(*Nm(TEXT("DLG_Thigh")).ToString(), *Nm(TEXT("thigh")).ToString());
				S.Size = LimbRadius(B, Thigh, 0.2f, 0.6f); S.Length = FVector::Dist(B.SegA[Thigh], B.SegB[Thigh]);
				S.Pos = FMath::Lerp(B.SegA[Thigh], B.SegB[Thigh], 0.42); S.Frame = LimbFrame(B, Thigh); S.bLong = true;
				RegionVerts(B, { { Thigh, 0.15f, 0.75f } }, false, S.Region);
			}
			{	// Knee: front of the knee.
				FSocketDef& S = Add(*Nm(TEXT("DLG_Knee")).ToString(), *Nm(TEXT("calf")).ToString());
				const double R = LimbRadius(B, Calf, 0.f, 0.15f);
				S.Size = R; S.Pos = B.SegA[Calf] + B.Fwd * R * 0.55; S.Frame = UprightFrame(B);
				RegionVerts(B, { { Calf, 0.f, 0.12f }, { Thigh, 0.9f, 1.05f } }, false, S.Region);
			}
			{	// Shin: greaves.
				FSocketDef& S = Add(*Nm(TEXT("DLG_Shin")).ToString(), *Nm(TEXT("calf")).ToString());
				S.Size = LimbRadius(B, Calf, 0.2f, 0.8f); S.Length = FVector::Dist(B.SegA[Calf], B.SegB[Calf]);
				S.Pos = FMath::Lerp(B.SegA[Calf], B.SegB[Calf], 0.55); S.Frame = LimbFrame(B, Calf); S.bLong = true;
				RegionVerts(B, { { Calf, 0.15f, 0.9f } }, false, S.Region);
			}
		}
	}

	FSocketDef* FindSocket(TArray<FSocketDef>& Sockets, FName Name)
	{
		return Sockets.FindByPredicate([&](const FSocketDef& S) { return S.Name == Name; });
	}

	/** Puts the sockets on the body mesh (mesh-only sockets; old DLG_* ones are replaced). RefScale = reference body's size. */
	void ApplySockets(FBody& B, const TArray<FSocketDef>& Sockets, const TMap<FName, double>& RefSize, bool bDry)
	{
		if (bDry) { return; }
		USkeletalMesh* Mesh = B.Mesh;
		Mesh->Modify();
		TArray<TObjectPtr<USkeletalMeshSocket>>& List = Mesh->GetMeshOnlySocketList();
		List.RemoveAll([](const TObjectPtr<USkeletalMeshSocket>& S) { return S && S->SocketName.ToString().StartsWith(TEXT("DLG_")); });
		for (const FSocketDef& D : Sockets)
		{
			const int32 BoneIdx = Mesh->GetRefSkeleton().FindBoneIndex(D.Bone);
			if (BoneIdx == INDEX_NONE)
			{
				UE_LOG(LogDLGearBuild, Warning, TEXT("%s: bone %s missing, socket %s skipped"), *B.Tag, *D.Bone.ToString(), *D.Name.ToString());
				continue;
			}
			const FTransform& BoneT = B.CS[BoneIdx];
			USkeletalMeshSocket* S = NewObject<USkeletalMeshSocket>(Mesh);
			S->SocketName = D.Name;
			S->BoneName = D.Bone;
			S->RelativeLocation = BoneT.InverseTransformPosition(D.Pos);
			S->RelativeRotation = (BoneT.GetRotation().Inverse() * D.Frame).Rotator();
			const double* R = RefSize.Find(D.Name);
			const double Scale = (R && *R > 0.0) ? D.Size / *R : 1.0;
			S->RelativeScale = FVector(Scale) / BoneT.GetScale3D();
			List.Add(S);
		}
		Mesh->PostEditChange();
		SaveAsset(Mesh);
	}

	/** DT_GearSocketFit rows for one body: socket movement and growth per slider morph, in socket space. */
	void SocketFitRows(const FBody& B, const TArray<FSocketDef>& Sockets, const TMap<FName, double>& RefSize, TMap<FName, FDLGearSocketFitRow>& Out)
	{
		for (const FSocketDef& D : Sockets)
		{
			if (D.Region.Num() < 8) { continue; }
			FDLGearSocketFitRow Row;
			FVector C0 = FVector::ZeroVector;
			for (int32 v : D.Region) { C0 += FVector(B.Geo.Pos[v]); }
			C0 /= D.Region.Num();
			double S0 = 0;
			for (int32 v : D.Region) { S0 += FVector::Dist(FVector(B.Geo.Pos[v]), C0); }
			S0 /= D.Region.Num();
			const double* R = RefSize.Find(D.Name);
			const double SockScale = (R && *R > 0.0) ? D.Size / *R : 1.0;
			for (const FName& M : B.SliderMorphs)
			{
				const TArray<FVector3f>& Delta = B.Geo.Morphs[M];
				FVector Mean = FVector::ZeroVector;
				for (int32 v : D.Region) { Mean += FVector(Delta[v]); }
				Mean /= D.Region.Num();
				double S1 = 0;
				for (int32 v : D.Region) { S1 += FVector::Dist(FVector(B.Geo.Pos[v] + Delta[v]), C0 + Mean); }
				S1 /= D.Region.Num();
				const FVector Local = D.Frame.UnrotateVector(Mean) / SockScale;
				const float Grow = S0 > 1e-3 ? (float)(S1 / S0 - 1.0) : 0.f;
				if (Local.Size() > 0.05) { Row.Offset.Add(M, Local); }
				if (FMath::Abs(Grow) > 0.005f) { Row.Scale.Add(M, Grow); }
			}
			Out.Add(FName(*(B.Tag + TEXT("_") + D.Name.ToString())), Row);
		}
	}

	// ------------------------------------------------------------------ rigid parts

	struct FPart
	{
		FString Id, Part, Kind, Fit, Keep, RawAsset;
		TArray<FString> Assets, Looks;
		FString Outward;     // pauldrons: which canonical side faces away from the body ("front" or "left")
		bool bTownsfolk = false;
	};

	/** Socket a fit uses (left side for paired parts). */
	FName SocketForFit(const FPart& P)
	{
		if (P.Fit == TEXT("collar") || P.Kind == TEXT("gorget")) { return TEXT("DLG_Neck"); }
		if (P.Fit == TEXT("belt")) { return TEXT("DLG_Pelvis"); }
		if (P.Kind == TEXT("helmet")) { return TEXT("DLG_Head"); }
		if (P.Kind == TEXT("pauldron")) { return TEXT("DLG_Shoulder_l"); }
		if (P.Kind == TEXT("vambrace")) { return TEXT("DLG_Forearm_l"); }
		if (P.Kind == TEXT("greave")) { return TEXT("DLG_Shin_l"); }
		if (P.Kind == TEXT("cuisse")) { return TEXT("DLG_Thigh_l"); }
		if (P.Kind == TEXT("knee")) { return TEXT("DLG_Knee_l"); }
		if (P.Kind == TEXT("tasset")) { return TEXT("DLG_Hip_l"); }
		return TEXT("DLG_Head");
	}

	bool IsPaired(const FPart& P)
	{
		return !(P.Fit == TEXT("collar") || P.Fit == TEXT("belt") || P.Kind == TEXT("helmet") || P.Kind == TEXT("gorget"));
	}

	/**
	 * Places a raw part (canonical frame from Blender, converted with the calibration) onto the reference body and returns
	 * the geometry in the socket's local space. Also reports the inside-the-skin fraction after the safety pass.
	 */
	bool FitRigid(const FBody& B, const FSocketDef& S, const FPart& P, const FCalib& C, const FGeo& Raw, FGeo& Out, FString& Note, float& Inside)
	{
		// Raw vertices in canonical coordinates: f = front, l = character-left, u = up.
		TArray<FVector> Can;
		FVector Lo(TNumericLimits<double>::Max()), Hi(-TNumericLimits<double>::Max());
		for (const FVector3f& Q : Raw.Pos)
		{
			const FVector V(Q);
			const FVector Cn(V | C.Front, V | C.LeftAxis, V | C.Up);
			Can.Add(Cn);
			Lo = Lo.ComponentMin(Cn); Hi = Hi.ComponentMax(Cn);
		}
		const FVector Mid = (Lo + Hi) * 0.5, Ext = Hi - Lo;
		for (FVector& V : Can) { V -= Mid; }

		// Canonical axes -> body directions (component space). Default: upright, model front = body front.
		FVector AxF = B.Fwd, AxL = B.Left, AxU = B.Up;
		double Scale = 1.0;
		FVector Centre = S.Pos;
		const double W = B.HeadW, H = B.HeadH;
		const FVector HC = B.HeadCentre;

		if (S.bLong)
		{
			// Long parts: the model's longest axis runs along the limb; its wider end goes to the joint nearer the body.
			int32 LongAx = Ext.X >= Ext.Y && Ext.X >= Ext.Z ? 0 : (Ext.Y >= Ext.Z ? 1 : 2);
			auto Width = [&](bool bHigh)
			{
				double Sum = 0; int32 N = 0;
				for (const FVector& V : Can)
				{
					const double t = V[LongAx] / FMath::Max(1e-3, Ext[LongAx]);
					if ((bHigh && t > 0.35) || (!bHigh && t < -0.35)) { FVector Q = V; Q[LongAx] = 0; Sum += Q.Size(); ++N; }
				}
				return N ? Sum / N : 0.0;
			};
			const double Sign = Width(true) >= Width(false) ? -1.0 : 1.0;   // wide end -> start of the bone (frame -X)
			const FVector Dir = S.Frame.GetAxisX(), Side = S.Frame.GetAxisY();
			// Remaining two canonical axes: prefer the model's front (f) as body front, else up.
			const int32 FrontAx = LongAx == 0 ? 2 : 0;
			const int32 SideAx = 3 - LongAx - FrontAx;
			FVector Axes[3];
			Axes[LongAx] = Dir * Sign;
			Axes[FrontAx] = (B.Fwd - (B.Fwd | Dir) * Dir).GetSafeNormal();
			Axes[SideAx] = Side * ((FVector::CrossProduct(Axes[LongAx], Axes[FrontAx]) | Side) >= 0 ? 1.0 : -1.0);
			AxF = Axes[0]; AxL = Axes[1]; AxU = Axes[2];
			double Cross = 0;
			for (int32 a = 0; a < 3; ++a) { if (a != LongAx) { Cross = FMath::Max(Cross, Ext[a]); } }
			const double LenK = P.Kind == TEXT("vambrace") ? 0.62 : (P.Kind == TEXT("greave") ? 0.72 : 0.6);
			Scale = FMath::Max(LenK * S.Length / FMath::Max(1e-3, Ext[LongAx]), 2.0 * S.Size * 1.18 / FMath::Max(1e-3, Cross));
			if (P.Kind == TEXT("cuisse")) { Centre += Axes[FrontAx] * S.Size * 0.15; }
			Note += FString::Printf(TEXT("long axis %c, wide end %s; "), TEXT("FLU")[LongAx], Sign < 0 ? TEXT("+") : TEXT("-"));
		}
		else if (P.Kind == TEXT("helmet"))
		{
			const FVector HB = B.ToBody(HC);
			auto At = [&](double DF, double DU) { return B.Fwd * (HB.X + DF) + B.Left * HB.Y + B.Up * DU; };
			if (P.Fit == TEXT("hood"))         { Scale = W * 1.38 / Ext.Y; Centre = At(-1.5, B.HeadTop + 3.0 - Ext.Z * Scale * 0.5); }
			else if (P.Fit == TEXT("circlet")) { Scale = W * 1.03 / Ext.Y; Centre = At(0.0, B.HeadTop - 0.30 * H); }
			else if (P.Fit == TEXT("mask"))    { Scale = W * 1.05 / Ext.Y; Centre = At(B.HeadFront - HB.X - Ext.X * Scale * 0.5 + 1.0, B.HeadTop - 0.55 * H); }
			else if (P.Fit == TEXT("hat"))
			{
				// Fit the hat band to the head and sit it at the brow. The band is the bottom of the hat's main mass, not
				// the model's lowest point: tails, plumes, straps or tassels hanging below it (the turban's long tail) made
				// the whole hat float a head-height above the skull. Slice the model along Z; the band starts at the lowest
				// slice at least 60% as wide as the widest slice. It is also centred on the band, not on the bounding box
				// (a tail to one side shifted the hat sideways).
				const int32 NumBins = 40;
				TArray<FBox> Bins;
				Bins.Init(FBox(ForceInit), NumBins);
				auto BinOf = [&](double Z) { return FMath::Clamp((int32)((Z / FMath::Max(1e-3, Ext.Z) + 0.5) * NumBins), 0, NumBins - 1); };
				for (const FVector& V : Can) { Bins[BinOf(V.Z)] += V; }
				double MaxW = 0;
				for (const FBox& Bx : Bins) { if (Bx.IsValid) { MaxW = FMath::Max(MaxW, Bx.Max.Y - Bx.Min.Y); } }
				int32 Band = 0;
				while (Band < NumBins - 1 && !(Bins[Band].IsValid && Bins[Band].Max.Y - Bins[Band].Min.Y >= 0.6 * MaxW)) { ++Band; }
				const double BandZ = (double)Band / NumBins * Ext.Z - Ext.Z * 0.5;
				FBox BandBox(ForceInit);
				for (const FVector& V : Can) { if (V.Z >= BandZ && V.Z < BandZ + Ext.Z * 0.2) { BandBox += V; } }
				double BandW = BandBox.IsValid ? BandBox.Max.Y - BandBox.Min.Y : Ext.Y;
				BandW = FMath::Clamp(BandW, Ext.Y * 0.3, Ext.Y);
				Scale = W * 1.12 / BandW;
				const FVector BandC = BandBox.IsValid ? FVector(BandBox.GetCenter().X, BandBox.GetCenter().Y, BandZ) : FVector(0.0, 0.0, -Ext.Z * 0.5);
				Centre = At(0.0, B.HeadTop - 0.42 * H) - (AxF * BandC.X + AxL * BandC.Y + AxU * BandC.Z) * Scale;
				if (Band > 0) { Note += FString::Printf(TEXT("hat band at %.0f%% of the height (parts hang below it); "), 100.0 * Band / NumBins); }
			}
			else                               { Scale = W * 1.22 / Ext.Y; Centre = At(0.5, B.HeadTop + 1.5 - Ext.Z * Scale * 0.5); }
		}
		else if (P.Kind == TEXT("gorget"))
		{
			const double NeckW = LimbRadius(B, Fam_Neck, 0.f, 1.f) * 2.0;
			Scale = FMath::Max(NeckW * 1.6 / Ext.Y, 1e-3);
			Centre = S.Pos - B.Up * Ext.Z * Scale * 0.15;
		}
		else if (P.Fit == TEXT("collar"))
		{
			const double Span = S.Size + 2.0 * LimbRadius(B, Fam_UArm_L, 0.15f, 0.4f);
			Scale = Span * 1.1 / Ext.Y;
			const FVector Shoulders = (B.SegA[Fam_UArm_L] + B.SegA[Fam_UArm_R]) * 0.5;
			Centre = Shoulders + B.Up * (6.0 - Ext.Z * Scale * 0.35);
		}
		else if (P.Fit == TEXT("belt"))
		{
			Scale = S.Size * 2.1 / Ext.Y;
			Centre = S.Pos - B.Up * Ext.Z * Scale * 0.3;
		}
		else if (P.Kind == TEXT("pauldron"))
		{
			if (P.Outward == TEXT("front"))
			{	// Modelled with the outer side facing the camera: canonical front -> out of the body, canonical left -> body front.
				AxF = B.Left; AxL = B.Fwd;
			}
			const double R = S.Size;
			Scale = 2.0 * R * 1.55 / FMath::Max(1e-3, FMath::Max(Ext.X, Ext.Y));
			Centre = S.Pos + B.Up * R * 0.55 + B.Left * R * 0.2;
		}
		else if (P.Kind == TEXT("knee"))
		{
			Scale = 2.0 * S.Size * 1.25 / FMath::Max(1e-3, FMath::Max(Ext.Y, Ext.Z));
			Centre = S.Pos;
		}
		else if (P.Kind == TEXT("tasset"))
		{
			Scale = 0.42 * S.Length / FMath::Max(1e-3, Ext.Z);
			Centre = S.Pos - B.Up * Ext.Z * Scale * 0.45;
		}

		// Never mirror the model: the target axes must have the same handedness as the calibration axes.
		if ((((C.Front ^ C.LeftAxis) | C.Up) >= 0.0) != (((AxF ^ AxL) | AxU) >= 0.0))
		{
			AxL = -AxL;
			Note += TEXT("side axis flipped to keep the model unmirrored; ");
		}

		// Place, then the safety pass: grow wrapping parts / push sitting parts out until almost nothing is inside the skin.
		const bool bWraps = S.bLong || P.Kind == TEXT("helmet") || P.Kind == TEXT("gorget") || P.Fit == TEXT("belt") || P.Fit == TEXT("collar");
		FVector Push = P.Kind == TEXT("knee") ? B.Fwd : B.Left;
		if (P.Kind == TEXT("pauldron")) { Push = (B.Up + B.Left).GetSafeNormal(); }
		TArray<FVector> World;
		auto Place = [&]()
		{
			World.SetNum(Can.Num());
			for (int32 i = 0; i < Can.Num(); ++i) { World[i] = Centre + (AxF * Can[i].X + AxL * Can[i].Y + AxU * Can[i].Z) * Scale; }
		};
		auto InsideFrac = [&]()
		{
			int32 N = 0;
			for (int32 i = 0; i < World.Num(); i += 3) { N += B.Grid.Signed(World[i], 6.f) < -0.05f ? 1 : 0; }
			return (float)N / FMath::Max(1, (World.Num() + 2) / 3);
		};
		Place();
		Inside = InsideFrac();
		int32 Steps = 0;
		double BestScale = Scale;
		FVector BestCentre = Centre;
		float BestInside = Inside;
		while (Inside > 0.02f && Steps < 12)
		{
			if (bWraps) { Scale *= 1.03; } else { Centre += Push * 0.4; }
			Place();
			Inside = InsideFrac();
			++Steps;
			if (Inside < BestInside) { BestInside = Inside; BestScale = Scale; BestCentre = Centre; }
		}
		// Keep the best step, not the last one.
		Scale = BestScale; Centre = BestCentre;
		Place();
		const float InsideBefore = BestInside;

		// Conform: whatever is still inside the skin (open plates centred through a limb, a boot smaller than the foot) is
		// pushed out along the skin normal to a small clearance, and the push is spread over neighbours so the plate bends
		// a little instead of creasing. Vertices at the same place (UV seams) move together.
		const float Clear = 0.3f;
		const int32 NV = World.Num();
		TArray<int32> Same;
		Same.SetNumUninitialized(NV);
		{
			TMap<FIntVector, int32> FirstAt;
			for (int32 v = 0; v < NV; ++v)
			{
				const FIntVector K(FMath::RoundToInt(World[v].X * 200.0), FMath::RoundToInt(World[v].Y * 200.0), FMath::RoundToInt(World[v].Z * 200.0));
				const int32* F = FirstAt.Find(K);
				Same[v] = F ? *F : v;
				if (!F) { FirstAt.Add(K, v); }
			}
		}
		TArray<FVector> Disp;
		Disp.Init(FVector::ZeroVector, NV);
		TArray<bool> Pinned;
		Pinned.Init(false, NV);
		int32 NumPushed = 0;
		for (int32 v = 0; v < NV; ++v)
		{
			if (Same[v] != v) { continue; }
			FVector Q, Bary, N;
			const int32 T = B.Grid.Nearest(World[v], 15.f, Q, Bary, N);
			if (T == INDEX_NONE) { continue; }
			const double D = ((World[v] - Q) | N) < 0 ? -FVector::Dist(World[v], Q) : FVector::Dist(World[v], Q);
			if (D < Clear) { Disp[v] = N * (Clear - D); Pinned[v] = true; ++NumPushed; }
		}
		if (NumPushed > 0)
		{
			TArray<TArray<int32>> Adj;
			Adj.SetNum(NV);
			for (int32 t = 0; t * 3 + 2 < Raw.CornerVert.Num(); ++t)
			{
				for (int32 k = 0; k < 3; ++k)
				{
					const int32 A = Same[Raw.CornerVert[t * 3 + k]], Bv = Same[Raw.CornerVert[t * 3 + (k + 1) % 3]];
					if (A != Bv) { Adj[A].AddUnique(Bv); Adj[Bv].AddUnique(A); }
				}
			}
			// Spread: free vertices take a share of their neighbours' push; pushed vertices keep at least their own.
			for (int32 Pass = 0; Pass < 6; ++Pass)
			{
				TArray<FVector> Next = Disp;
				for (int32 v = 0; v < NV; ++v)
				{
					if (Same[v] != v || Adj[v].Num() == 0) { continue; }
					FVector Avg = FVector::ZeroVector;
					for (int32 n : Adj[v]) { Avg += Disp[n]; }
					Avg /= Adj[v].Num();
					const FVector Mixed = FMath::Lerp(Disp[v], Avg, 0.5);
					Next[v] = Pinned[v] && Mixed.SizeSquared() < Disp[v].SizeSquared() ? Disp[v] : Mixed;
				}
				Disp = MoveTemp(Next);
			}
			for (int32 v = 0; v < NV; ++v) { World[v] += Disp[Same[v]]; }
		}
		Inside = InsideFrac();
		Note += FString::Printf(TEXT("scale %.2f, %d safety steps, %.1f%% inside before the push-out, %d points pushed, %.1f%% inside"),
			Scale, Steps, InsideBefore * 100.f, NumPushed, Inside * 100.f);

		// To socket space (the socket carries the body's size and moves with its bone).
		Out = Raw;
		for (int32 i = 0; i < World.Num(); ++i) { Out.Pos[i] = FVector3f(S.Frame.UnrotateVector(World[i] - S.Pos)); }
		for (int32 c = 0; c < Out.CornerNormal.Num(); ++c)
		{
			const FVector N(Raw.CornerNormal[c]);
			const FVector Cn(N | C.Front, N | C.LeftAxis, N | C.Up);
			Out.CornerNormal[c] = FVector3f(S.Frame.UnrotateVector(AxF * Cn.X + AxL * Cn.Y + AxU * Cn.Z).GetSafeNormal());
		}
		return true;
	}

	// ------------------------------------------------------------------ soft parts

	struct FShellRecipe
	{
		TArray<FRegion> Regions;
		int32 FullLevels = 0;   // creator hide levels (Lv_*) the shell takes over whole: every body triangle that touches them
		float Offset = 0.5f;
		float Flare = 0.f;      // cm the open ends of the piece stand out further (bell sleeves, skirt hems, boot tops, cuffs)
		float OpenDeg = 0.f;    // coats: half angle (round the trunk, 0 = straight ahead) of the open front; 0 = closed
	};

	/**
	 * Shape of each style, so two styles of one class are never the same mesh (Whitie 6 Dec: combination meshes, "make
	 * sure the materials and meshes make sense"). Negative = the class default. Sleeve/Forearm/Tunic/CoatLen are bone
	 * parameters (0 = body end of the bone, 1 = far end); Shaft is where a boot starts down the calf (0.1 knee-high, 0.85
	 * ankle), Cuff where a glove starts down the forearm (0.3 long gauntlet, 0.8 wrist). Breeches end the trousers down the
	 * calf (they then leave the shin skin alone; high boots of the same style cover it).
	 */
	struct FStyleShape
	{
		float Sleeve = -1.f, Forearm = -1.f, Tunic = 0.f, Collar = 1.3f, Loose = 0.f, Flare = 0.f;
		float Breeches = -1.f, Shaft = -1.f, BootFlare = 0.f, Cuff = -1.f, CuffFlare = 0.f;
		float CoatLen = 0.7f, CoatOpen = 0.f, CoatArm = 0.45f, CoatFlare = 1.f;
	};

	FStyleShape StyleShape(EDLArmorClass Class, FName Style)
	{
		FStyleShape S;
		const FString N = Style.ToString();
		switch (Class)
		{
		case EDLArmorClass::Cloth:
			if (N == TEXT("Wrap"))        { S.Sleeve = 0.55f; S.Loose = 0.15f; S.Shaft = 0.82f; S.Cuff = 0.8f; S.CoatLen = 0.45f; S.CoatOpen = 28.f; S.CoatArm = 0.1f; }
			if (N == TEXT("Acolyte"))     { S.Tunic = 0.4f; S.Flare = 0.8f; S.Shaft = 0.55f; S.Cuff = 0.6f; S.CoatLen = 1.55f; S.CoatFlare = 2.5f; }
			if (N == TEXT("Magister"))    { S.Forearm = 0.7f; S.Flare = 1.6f; S.Shaft = 0.5f; S.Cuff = 0.55f; S.CoatLen = 1.0f; S.CoatOpen = 18.f; S.CoatFlare = 2.f; }
			if (N == TEXT("Archon"))      { S.Forearm = 1.0f; S.Tunic = 0.25f; S.Flare = 2.2f; S.Shaft = 0.45f; S.Cuff = 0.7f; S.CoatLen = 1.75f; S.CoatOpen = 30.f; S.CoatArm = 0.6f; S.CoatFlare = 3.f; }
			break;
		case EDLArmorClass::Leather:
			if (N == TEXT("Hide"))        { S.Sleeve = 0.15f; S.Loose = 0.1f; S.Breeches = 0.6f; S.Shaft = 0.15f; S.BootFlare = 1.2f; S.Cuff = 0.45f; S.CoatLen = 0.25f; S.CoatOpen = 45.f; S.CoatArm = 0.1f; S.CoatFlare = 0.5f; }
			if (N == TEXT("Studded"))     { S.CoatLen = 0.65f; S.CoatOpen = 25.f; S.CoatArm = 0.3f; }
			if (N == TEXT("Ranger"))      { S.Sleeve = 0.55f; S.Breeches = 0.75f; S.Shaft = 0.2f; S.Cuff = 0.5f; S.CuffFlare = 0.6f; S.CoatLen = 1.0f; S.CoatOpen = 22.f; S.CoatFlare = 1.5f; }
			if (N == TEXT("Shadowstalker")) { S.Sleeve = 1.0f; S.Forearm = 0.2f; S.Loose = -0.1f; S.Shaft = 0.4f; S.Cuff = 0.35f; S.CoatLen = 1.6f; S.CoatOpen = 35.f; S.CoatArm = 0.9f; S.CoatFlare = 1.f; }
			break;
		case EDLArmorClass::Mail:
			if (N == TEXT("Ringmail"))    { S.Sleeve = 0.5f; S.Tunic = 0.45f; S.Flare = 0.5f; S.CoatLen = 0.7f; }
			if (N == TEXT("Scale"))       { S.Shaft = 0.4f; S.CoatLen = 0.75f; S.CoatArm = 0.1f; }
			if (N == TEXT("Lamellar"))    { S.Tunic = 0.35f; S.Flare = 1.0f; S.Shaft = 0.3f; S.Cuff = 0.5f; S.CoatLen = 1.0f; S.CoatOpen = 20.f; S.CoatArm = 0.2f; }
			if (N == TEXT("Dragonscale")) { S.Shaft = 0.2f; S.BootFlare = 0.8f; S.Cuff = 0.4f; S.CuffFlare = 0.8f; S.CoatLen = 1.5f; S.CoatOpen = 25.f; S.CoatFlare = 2.f; }
			break;
		case EDLArmorClass::Plate:
			if (N == TEXT("Footman"))     { S.CoatLen = 0.7f; }
			if (N == TEXT("Knight"))      { S.Shaft = 0.1f; S.BootFlare = 0.6f; S.Cuff = 0.5f; S.CuffFlare = 1.2f; S.CoatLen = 0.75f; S.CoatArm = 0.1f; S.CoatFlare = 0.8f; }
			if (N == TEXT("Templar"))     { S.Tunic = 0.3f; S.Flare = 0.6f; S.Shaft = 0.2f; S.Cuff = 0.55f; S.CoatLen = 1.25f; S.CoatArm = 0.1f; S.CoatFlare = 1.5f; }
			if (N == TEXT("Warlord"))     { S.Shaft = 0.15f; S.BootFlare = 1.f; S.Cuff = 0.4f; S.CuffFlare = 1.5f; S.CoatLen = 1.7f; S.CoatOpen = 40.f; S.CoatArm = 0.7f; S.CoatFlare = 3.f; }
			break;
		default:
			break;
		}
		return S;
	}

	/**
	 * Cut heights per slot, armour class and style. FullLevels are the creator's hide regions the piece takes over whole:
	 * the shell gets every triangle of them, so the body material may cut them out (HideBodyRegions) without leaving a
	 * hole. The bone ranges add what reaches past those regions: the hem over the waistband, the cuff over the sleeve, the
	 * boot shaft. Styles change sleeves, hems, collars, boot shafts, glove cuffs and coat cut (StyleShape).
	 */
	FShellRecipe ShellRecipe(EDLGearSlot Slot, EDLArmorClass Class, FName Style)
	{
		FShellRecipe R;
		const int32 C = (int32)Class;   // 0 cloth, 1 leather, 2 mail, 3 plate
		const FStyleShape S = StyleShape(Class, Style);
		switch (Slot)
		{
		case EDLGearSlot::Chest:
		{
			// Sleeve end along the upper arm. A full sleeve takes the whole upper arm; leather stops above the elbow.
			const float ClassSleeve[4] = { 1.0f, 0.55f, 1.0f, 1.0f };
			const float Sleeve = S.Sleeve >= 0.f ? S.Sleeve : ClassSleeve[C];
			const bool bFullSleeve = Sleeve >= 1.f;
			R.FullLevels = Lv_Torso | (bFullSleeve ? Lv_UpperArms : 0);
			// The hem starts below the top of any trousers (0.2), so the two always overlap.
			R.Regions = { { Fam_Torso, 0.10f, S.Collar }, { Fam_Clav_L, -0.3f, 1.3f }, { Fam_UArm_L, -0.3f, bFullSleeve ? 1.08f : Sleeve } };
			const float Forearm = S.Forearm >= 0.f ? S.Forearm : (C >= 2 ? 0.28f : 0.f);
			if (bFullSleeve && Forearm > 0.f) { R.Regions.Add({ Fam_LArm_L, -0.08f, Forearm }); }
			if (S.Tunic > 0.f) { R.Regions[0].T0 = -0.8f; R.Regions.Add({ Fam_Thigh_L, -0.4f, S.Tunic }); }
			const float Off[4] = { 0.35f, 0.55f, 0.8f, 1.1f };
			R.Offset = FMath::Max(0.2f, Off[C] + S.Loose);
			R.Flare = S.Flare;
			break;
		}
		case EDLGearSlot::Hands:
		{
			R.FullLevels = Lv_Hands;
			const float Cuff = S.Cuff >= 0.f ? S.Cuff : (C == 0 ? 0.55f : 0.72f);
			R.Regions = { { Fam_Hand_L, -0.5f, 3.f }, { Fam_LArm_L, Cuff, 1.08f } };
			const float Off[4] = { 0.22f, 0.3f, 0.4f, 0.5f };
			R.Offset = Off[C];
			R.Flare = S.CuffFlare;
			break;
		}
		case EDLGearSlot::Legs:
		{
			// Down to the ankle and round the whole seat: hips, thighs and shins are taken over whole. Breeches stop on the
			// calf and leave the shins to the boots.
			const bool bBreeches = S.Breeches > 0.f;
			R.FullLevels = Lv_Hips | Lv_Thighs | (bBreeches ? 0 : Lv_Shins);
			R.Regions = { { Fam_Torso, -0.8f, 0.2f }, { Fam_Thigh_L, -0.4f, 1.1f }, { Fam_Calf_L, -0.1f, bBreeches ? S.Breeches : 1.06f } };
			const float Off[4] = { 0.35f, 0.5f, 0.75f, 1.0f };
			R.Offset = FMath::Max(0.2f, Off[C] + S.Loose);
			break;
		}
		case EDLGearSlot::Boots:
		{
			R.FullLevels = Lv_Feet;
			const float Shaft = S.Shaft >= 0.f ? S.Shaft : (C == 0 ? 0.7f : 0.5f);
			R.Regions = { { Fam_Foot_L, -0.6f, 3.5f }, { Fam_Calf_L, Shaft, 1.1f } };
			const float Off[4] = { 0.6f, 0.8f, 1.0f, 1.2f };
			R.Offset = Off[C];
			R.Flare = S.BootFlare;
			break;
		}
		case EDLGearSlot::Coat:
		{
			// From below the neck down over the seat in one piece (the torso range used to start above the hips, which left a
			// band round the hips without coat between the jacket and the thighs). CoatLen <= 1 ends on the thigh, above 1 the
			// coat goes on down the calf to CoatLen - 1. An open front shows the chest piece under it.
			R.Regions = { { Fam_Torso, -0.8f, FMath::Min(S.Collar, 0.95f + (S.CoatArm > 0.5f ? 0.2f : 0.f)) }, { Fam_Clav_L, -0.1f, 1.1f },
				{ Fam_UArm_L, -0.1f, S.CoatArm }, { Fam_Thigh_L, -0.4f, FMath::Min(S.CoatLen, 1.05f) } };
			if (S.CoatLen > 1.f) { R.Regions.Add({ Fam_Calf_L, -0.05f, S.CoatLen - 1.f }); }
			R.Offset = C == 0 ? 1.7f : 1.5f;
			R.Flare = S.CoatFlare;
			R.OpenDeg = S.CoatOpen;
			break;
		}
		default:
			break;
		}
		return R;
	}

	/**
	 * Extra distance (cm) at the open ends of a piece: the last 30% of a range that stops inside a limb (sleeve end, skirt
	 * hem) or, for boots and gloves, the first 30% of the range (the shaft top, the cuff). Smooth, so the flare is a bell.
	 */
	float FlareAt(const FBody& B, int32 V, EDLGearSlot Slot, const FShellRecipe& R)
	{
		if (R.Flare <= 0.f) { return 0.f; }
		auto Smooth = [](float A, float E, float X) { const float K = FMath::Clamp((X - A) / (E - A), 0.f, 1.f); return K * K * (3.f - 2.f * K); };
		const int32 F = B.Fam[V];
		const float T = B.T[V];
		const bool bTopOpen = Slot == EDLGearSlot::Boots || Slot == EDLGearSlot::Hands;
		float Best = 0.f;
		for (const FRegion& X : R.Regions)
		{
			if (X.Fam == Fam_Torso || (F != X.Fam && F != MirrorFam(X.Fam)) || T < X.T0 || T > X.T1) { continue; }
			const float Span = FMath::Max(0.05f, (X.T1 - X.T0) * 0.3f);
			if (bTopOpen && X.T0 > 0.f && (X.Fam == Fam_Calf_L || X.Fam == Fam_LArm_L)) { Best = FMath::Max(Best, Smooth(X.T0 + Span, X.T0, T)); }
			if (!bTopOpen && X.T1 < 1.f) { Best = FMath::Max(Best, Smooth(X.T1 - Span, X.T1, T)); }
		}
		// A tunic skirt flares a little only: the coat over it stands 1.8 cm out on the thigh.
		if (Slot == EDLGearSlot::Chest && (F == Fam_Thigh_L || F == Fam_Thigh_R)) { return FMath::Min(R.Flare, 0.4f) * Best; }
		return R.Flare * Best;
	}

	/** Angle (degrees, 0..180) of a point round the trunk's upright axis, 0 = straight ahead. */
	float TrunkAngle(const FBody& B, const FVector& P)
	{
		FVector Rad = P - B.SegA[Fam_Torso];
		Rad -= (Rad | B.Up) * B.Up;
		if (Rad.SizeSquared() < 1e-4) { return 180.f; }
		Rad.Normalize();
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp((double)(Rad | B.Fwd), -1.0, 1.0)));
	}

	/** A morph that moves no vertex of a piece by more than this (cm) is left out of the piece: a boot needs no chest slider. */
	constexpr float MinMorphDelta = 0.01f;

	/**
	 * Distance of one shell vertex from the skin: the recipe's offset, shaped where two pieces overlap so that they never
	 * share a surface whatever their classes are. Trousers hug the body at the waistband and below mid calf (at most 0.3 cm),
	 * a chest hem stands 0.25 cm further out than the rest of the chest, a glove cuff 0.25 cm further than the hand, and
	 * every boot is at least 0.6 cm out, a tunic skirt 1.3 cm and a coat's skirt 1.8 cm. So hem > waistband, boot shaft > trouser leg,
	 * cuff > sleeve, coat > tunic, for every class mix.
	 */
	float ShellOffsetAt(const FBody& B, int32 V, EDLGearSlot Slot, float Base)
	{
		auto Smooth = [](float A, float E, float X) { const float K = FMath::Clamp((X - A) / (E - A), 0.f, 1.f); return K * K * (3.f - 2.f * K); };
		const int32 F = B.Fam[V];
		const float T = B.T[V];
		const float Snug = FMath::Min(Base, 0.3f);
		switch (Slot)
		{
		case EDLGearSlot::Legs:
			if (F == Fam_Torso) { return FMath::Lerp(Base, Snug, Smooth(0.02f, 0.09f, T)); }                      // snug before the hem starts (0.10)
			if (F == Fam_Calf_L || F == Fam_Calf_R) { return FMath::Lerp(Base, Snug, Smooth(0.36f, 0.48f, T)); }   // snug before a boot shaft starts (0.5)
			break;
		case EDLGearSlot::Chest:
			if (F == Fam_Torso) { return Base + 0.25f * (1.f - Smooth(0.14f, 0.24f, T)); }
			if (F == Fam_Thigh_L || F == Fam_Thigh_R) { return FMath::Max(Base, 1.0f) + 0.3f; }   // tunic skirt: outside trousers of any class
			break;
		case EDLGearSlot::Coat:
			if (F >= Fam_Thigh_L && F <= Fam_Calf_R) { return Base + 0.3f; }   // outside any tunic skirt (1.3 + 0.4 flare) and boot top
			break;
		case EDLGearSlot::Hands:
			if (F == Fam_LArm_L || F == Fam_LArm_R) { return Base + 0.25f; }
			break;
		default:
			break;
		}
		return Base;
	}

	/**
	 * Part masks for a stand-in shell, so it reads as made of parts and not as one dyed suit (Whitie 6 Dec: "combination
	 * meshes ... not one way colored", "make sure the materials and meshes make sense"). The build only writes where
	 * things are; the style's material instance (MI_DL_Gear_<Class>_<Style>, made by dlgear_ue_import.py) decides what is
	 * drawn there, per pixel, so bands and seams stay crisp whatever the vertex spacing:
	 *   UV1 = (distance from the nearest hem / cuff / collar edge in cm, height along the limb or trunk in cm)
	 *   UV2 = (cos, sin) of the angle round the limb or trunk, 0 = straight to the front (interpolates cleanly at the back)
	 *   colour R = sleeve zone (arms under a chest or coat piece; the cuff zone of gloves and boots)
	 *   colour G = patch zone (knee front, elbow back, toe cap, back of the hand)
	 *   colour B = trunk (front strip and side panels allowed), colour A = legs (side stripes allowed)
	 * Rim strips (the cloth thickness at open edges) get distance 0, so they are always binding.
	 */
	void PaintShell(const FBody& B, EDLGearSlot Slot, const TArray<int32>& BodyVert, int32 FirstRim, const TArray<bool>& Open, FGeo& Out)
	{
		const int32 NV = Out.NumVerts();
		// Distance from the nearest open edge, along the shell's own edges (Dijkstra; the shell is a few thousand vertices).
		TArray<float> EdgeDist;
		EdgeDist.Init(1e6f, NV);
		TArray<TArray<int32>> Adj;
		Adj.SetNum(NV);
		for (int32 t = 0; t < Out.NumTris(); ++t)
		{
			for (int32 k = 0; k < 3; ++k)
			{
				const int32 A = Out.CornerVert[t * 3 + k], Bv = Out.CornerVert[t * 3 + (k + 1) % 3];
				if (A < FirstRim && Bv < FirstRim) { Adj[A].AddUnique(Bv); Adj[Bv].AddUnique(A); }
			}
		}
		TArray<int32> Heap;
		auto Less = [&](int32 X, int32 Y) { return EdgeDist[X] < EdgeDist[Y]; };
		for (int32 v = 0; v < NV; ++v)
		{
			if (v >= FirstRim || (Open.IsValidIndex(v) && Open[v])) { EdgeDist[v] = 0.f; if (v < FirstRim) { Heap.HeapPush(v, Less); } }
		}
		while (Heap.Num() > 0)
		{
			int32 V = INDEX_NONE;
			Heap.HeapPop(V, Less, EAllowShrinking::No);
			for (int32 N : Adj[V])
			{
				const float D = EdgeDist[V] + FVector3f::Distance(Out.Pos[V], Out.Pos[N]);
				if (D < EdgeDist[N]) { EdgeDist[N] = D; Heap.HeapPush(N, Less); }
			}
		}

		const bool bTorsoSlot = Slot == EDLGearSlot::Chest || Slot == EDLGearSlot::Coat;
		const bool bCuffSlot = Slot == EDLGearSlot::Boots || Slot == EDLGearSlot::Hands;
		Out.Color.SetNumZeroed(NV);
		Out.UV1.SetNumZeroed(NV);
		Out.UV2.SetNumZeroed(NV);
		for (int32 v = 0; v < NV; ++v)
		{
			const int32 Bv = BodyVert[v];
			const int32 F = B.Fam[Bv];
			const float T = B.T[Bv];
			const FVector Pos(B.Geo.Pos[Bv]);
			const FVector Axis = (B.SegB[F] - B.SegA[F]).GetSafeNormal();
			const FVector OnAxis = B.SegA[F] + (B.SegB[F] - B.SegA[F]) * FMath::Clamp((double)T, 0.0, 1.0);
			FVector Rad = Pos - OnAxis;
			Rad -= (Rad | Axis) * Axis;
			const FVector Front = (B.Fwd - (B.Fwd | Axis) * Axis).GetSafeNormal();
			const FVector Side = FVector::CrossProduct(Axis, Front);
			const FVector2f Dir = FVector2f((float)(Rad | Front), (float)(Rad | Side)).GetSafeNormal();
			const float AbsAng = FMath::RadiansToDegrees(FMath::Abs(FMath::Atan2(Dir.Y, Dir.X)));
			const bool bArm = F >= Fam_UArm_L && F <= Fam_LArm_R;
			const bool bTorso = F == Fam_Torso || F == Fam_Clav_L || F == Fam_Clav_R;
			const bool bLeg = F >= Fam_Thigh_L && F <= Fam_Calf_R;
			const bool bFoot = F == Fam_Foot_L || F == Fam_Foot_R;
			const bool bHand = F == Fam_Hand_L || F == Fam_Hand_R;
			const float E = v >= FirstRim ? 0.f : EdgeDist[v];
			// Height: up the trunk, along a limb from its body end.
			const float Along = (float)((Pos - B.SegA[F]) | (bTorso ? B.Up : Axis));

			float Sleeve = 0.f, Patch = 0.f;
			if (bTorsoSlot && bArm) { Sleeve = 1.f; }
			if (bCuffSlot && E < 6.f) { Sleeve = 1.f; }
			if (bLeg && AbsAng < 60.f && ((F <= Fam_Thigh_R && T > 0.8f) || (F >= Fam_Calf_L && T < 0.15f))) { Patch = 1.f; }   // knee
			if (bArm && AbsAng > 120.f && ((F <= Fam_UArm_R && T > 0.8f) || (F >= Fam_LArm_L && T < 0.15f))) { Patch = 1.f; }   // elbow
			if (bFoot && T > 0.55f) { Patch = 1.f; }      // toe cap
			if (bHand && AbsAng > 100.f) { Patch = 1.f; }  // back of the hand
			Out.Color[v] = FVector4f(Sleeve, Patch, bTorso ? 1.f : 0.f, bLeg ? 1.f : 0.f);
			Out.UV1[v] = FVector2f(FMath::Min(E, 100.f), Along);
			Out.UV2[v] = Dir;
		}
	}

	/**
	 * Shell: the body's triangles in the region, pushed out along the normal. Keeps the body's weights and every morph that
	 * moves it, jiggle included at full strength (the game scales jiggle by the row's JiggleFollow; scaling it here too
	 * applied it twice). OutLevels: the creator hide levels the shell covers completely, so those may be hidden under it.
	 */
	void MakeShell(const FBody& B, const FShellRecipe& R, EDLGearSlot Slot, FName SlotName, FGeo& Out, int32& OutLevels,
		bool bPaint = false)
	{
		const int32 NumV = B.Geo.NumVerts(), NumT = B.Geo.NumTris();
		TArray<int32> Verts;
		RegionVerts(B, R.Regions, true, Verts);
		TArray<bool> bInRegion, bByLevel, bTake;
		bInRegion.Init(false, NumV);
		bByLevel.Init(false, NumV);
		bTake.Init(false, NumT);
		for (int32 v : Verts) { bInRegion[v] = true; }
		const int32 Full = B.bHasLevels ? R.FullLevels : 0;
		OutLevels = Full;
		// Triangles in the bone ranges (two corners or more), and every triangle that can show a hide level the piece takes over whole ...
		for (int32 t = 0; t < NumT; ++t)
		{
			int32 In = 0;
			for (int32 k = 0; k < 3; ++k) { In += bInRegion[B.Geo.CornerVert[t * 3 + k]] ? 1 : 0; }
			const bool bLevel = Full != 0 && (TriLevels(B, t) & Full) != 0;
			bTake[t] = In >= 2 || bLevel;
			// Open front (coats): drop trunk and thigh triangles straight ahead; never one that a hidden level needs.
			if (bTake[t] && !bLevel && R.OpenDeg > 0.f)
			{
				FVector Mid = FVector::ZeroVector;
				bool bArmTri = false;
				for (int32 k = 0; k < 3; ++k)
				{
					const int32 V = B.Geo.CornerVert[t * 3 + k];
					Mid += FVector(B.Geo.Pos[V]) / 3.0;
					bArmTri |= B.Fam[V] >= Fam_Clav_L && B.Fam[V] <= Fam_Hand_R;
				}
				// Not up at the collar: the coat stays closed round the neck (the top 8% of the trunk).
				const double Height = (Mid - B.SegA[Fam_Torso]) | B.Up, Top = (B.SegB[Fam_Torso] - B.SegA[Fam_Torso]) | B.Up;
				if (!bArmTri && Height < Top * 0.92 && TrunkAngle(B, Mid) < R.OpenDeg) { bTake[t] = false; }
			}
			if (bLevel) { for (int32 k = 0; k < 3; ++k) { bByLevel[B.Geo.CornerVert[t * 3 + k]] = true; } }
		}
		// ... plus one ring of triangles round those, so the edge of the piece is never the edge of the hidden skin
		// (on the lower LODs the two are simplified separately).
		if (Full != 0)
		{
			for (int32 t = 0; t < NumT; ++t)
			{
				for (int32 k = 0; k < 3 && !bTake[t]; ++k) { bTake[t] = bByLevel[B.Geo.CornerVert[t * 3 + k]]; }
			}
		}

		Out = FGeo();
		Out.SlotNames = { SlotName };
		TArray<int32> NewIndex, BodyVert;   // body vertex -> shell vertex, and shell vertex -> body vertex
		NewIndex.Init(INDEX_NONE, NumV);
		for (int32 t = 0; t < NumT; ++t)
		{
			if (!bTake[t]) { continue; }
			for (int32 k = 0; k < 3; ++k)
			{
				const int32 V = B.Geo.CornerVert[t * 3 + k];
				if (NewIndex[V] == INDEX_NONE)
				{
					NewIndex[V] = Out.Pos.Add(B.Geo.Pos[V] + B.VNormal[V] * (ShellOffsetAt(B, V, Slot, R.Offset) + FlareAt(B, V, Slot, R)));
					Out.Weights.Add(B.Geo.Weights[V]);
					BodyVert.Add(V);
				}
				Out.CornerVert.Add(NewIndex[V]);
				Out.CornerUV.Add(B.Geo.CornerUV[t * 3 + k]);
				Out.CornerNormal.Add(B.Geo.CornerNormal[t * 3 + k]);
			}
			Out.TriSlot.Add(0);
		}

		const int32 FirstRim = Out.NumVerts();
		TArray<bool> Open;
		Open.Init(false, FirstRim);
		// Rim: every open edge of the shell gets a strip down to the skin, so nobody looks under a hem, up a sleeve or into a
		// collar and through the piece (the skin behind it may be hidden). Seen from outside it is the thickness of the cloth.
		{
			// Edges are told apart by where their ends are on the body, so a seam between split vertices is not an open edge.
			auto EdgeKey = [&](int32 V0, int32 V1)
			{
				const int32 W0 = B.Weld[BodyVert[V0]], W1 = B.Weld[BodyVert[V1]];
				return ((uint64)(uint32)FMath::Min(W0, W1) << 32) | (uint64)(uint32)FMath::Max(W0, W1);
			};
			const int32 ShellTris = Out.NumTris();
			TMap<uint64, int32> EdgeUse;
			EdgeUse.Reserve(ShellTris * 2);
			for (int32 t = 0; t < ShellTris; ++t)
			{
				for (int32 k = 0; k < 3; ++k) { ++EdgeUse.FindOrAdd(EdgeKey(Out.CornerVert[t * 3 + k], Out.CornerVert[t * 3 + (k + 1) % 3])); }
			}
			TMap<int32, int32> Twin;   // shell vertex on an open edge -> its copy on the skin
			auto TwinOf = [&](int32 V) -> int32
			{
				if (const int32* Have = Twin.Find(V)) { return *Have; }
				const int32 Bv = BodyVert[V];
				const int32 New = Out.Pos.Add(B.Geo.Pos[Bv] + B.VNormal[Bv] * 0.02f);
				Out.Weights.Add(B.Geo.Weights[Bv]);
				BodyVert.Add(Bv);
				Twin.Add(V, New);
				return New;
			};
			for (int32 t = 0; t < ShellTris; ++t)
			{
				for (int32 k = 0; k < 3; ++k)
				{
					const int32 C0 = t * 3 + k, C1 = t * 3 + (k + 1) % 3, C2 = t * 3 + (k + 2) % 3;
					const int32 V0 = Out.CornerVert[C0], V1 = Out.CornerVert[C1];
					if (EdgeUse.FindRef(EdgeKey(V0, V1)) != 1) { continue; }
					Open[V0] = true; Open[V1] = true;
					// The strip faces away from the triangle it hangs on: in that triangle's plane, square to the edge.
					const FVector3f Edge = (Out.Pos[V1] - Out.Pos[V0]).GetSafeNormal();
					const FVector3f ToThird = Out.Pos[Out.CornerVert[C2]] - Out.Pos[V0];
					FVector3f Face = -(ToThird - Edge * FVector3f::DotProduct(ToThird, Edge)).GetSafeNormal();
					if (Face.IsNearlyZero()) { Face = B.VNormal[BodyVert[V0]]; }
					const FVector2f UV0 = Out.CornerUV[C0], UV1 = Out.CornerUV[C1], Step(0.004f, 0.004f);
					const int32 Skin0 = TwinOf(V0), Skin1 = TwinOf(V1);
					// Wound against the edge's own direction, which makes the outside the side away from the triangle.
					const int32 QuadVert[6] = { V1, V0, Skin0, V1, Skin0, Skin1 };
					const FVector2f QuadUV[6] = { UV1, UV0, UV0 + Step, UV1, UV0 + Step, UV1 + Step };
					for (int32 q = 0; q < 6; ++q)
					{
						Out.CornerVert.Add(QuadVert[q]);
						Out.CornerUV.Add(QuadUV[q]);
						Out.CornerNormal.Add(Face);
					}
					Out.TriSlot.Add(0);
					Out.TriSlot.Add(0);
				}
			}
		}

		for (const TPair<FName, TArray<FVector3f>>& M : B.Geo.Morphs)
		{
			float Max = 0.f;
			for (const int32 Bv : BodyVert) { Max = FMath::Max(Max, M.Value[Bv].SizeSquared()); }
			if (Max < FMath::Square(MinMorphDelta)) { continue; }
			TArray<FVector3f>& D = Out.Morphs.Add(M.Key);
			D.SetNumZeroed(Out.NumVerts());
			for (int32 v = 0; v < BodyVert.Num(); ++v) { D[v] = M.Value[BodyVert[v]]; }
		}
		if (bPaint)
		{
			PaintShell(B, Slot, BodyVert, FirstRim, Open, Out);
		}
	}

	/** Bone weights of the body surface at a triangle + barycentric point, merged and cut to 8 influences. */
	void BodyWeightsAt(const FBody& B, int32 Tri, const FVector& Bary, TArray<FBoneWeight>& Out)
	{
		TMap<int32, float> Sum;
		for (int32 k = 0; k < 3; ++k)
		{
			for (const FBoneWeight& W : B.Geo.Weights[B.Geo.CornerVert[Tri * 3 + k]]) { Sum.FindOrAdd(W.GetBoneIndex()) += W.GetWeight() * Bary[k]; }
		}
		Sum.ValueSort([](float A, float Bv) { return A > Bv; });
		Out.Reset();
		float Total = 0;
		for (const TPair<int32, float>& P : Sum) { if (Out.Num() < 8 && P.Value > 0.002f) { Out.Add(FBoneWeight((FBoneIndexType)P.Key, P.Value)); Total += P.Value; } }
		for (FBoneWeight& W : Out) { W.SetWeight(W.GetWeight() / FMath::Max(Total, 1e-4f)); }
	}

	/**
	 * Fitted: an owned-pack mesh moved onto the body by its bones (each vertex follows its own bones from the source's
	 * reference pose to the body's), then kept just outside the skin, then given body weights and morphs (jiggle at full
	 * strength: the game scales it by the row's JiggleFollow).
	 */
	bool FitSoft(const FBody& B, const TArray<USkeletalMesh*>& Sources, EDLGearSlot Slot, EDLArmorClass Class,
		FGeo& Out, TArray<FSkeletalMaterial>& OutMats, FString& Note, float& Inside, bool bConform = true)
	{
		Out = FGeo();
		OutMats.Reset();
		int32 Unmapped = 0;
		bool bBadBones = false;
		for (USkeletalMesh* Src : Sources)
		{
			FMeshDescription SMD;
			FGeo G;
			if (!Src->CloneMeshDescription(0, SMD) || !ReadMeshDescription(SMD, true, G, { TEXT("__none__") }))
			{
				Note += Src->GetName() + TEXT(": no mesh description; ");
				continue;
			}
			TArray<FTransform> SrcCS;
			ComponentSpaceRefPose(Src->GetRefSkeleton(), SrcCS);
			// Source bone -> body bone (by name, else the nearest named parent).
			const FReferenceSkeleton& SR = Src->GetRefSkeleton();
			// Anchor[i] = the source bone whose name the body has (i itself, else its nearest such parent), INDEX_NONE if
			// none. A vertex is carried in its anchor's space, so extra bones (skirt, cape, helper) keep their offset.
			TArray<int32> BoneMap, Anchor;
			BoneMap.Init(0, SR.GetNum());
			Anchor.Init(INDEX_NONE, SR.GetNum());
			TArray<bool> BoneUsed;
			BoneUsed.Init(false, SR.GetNum());
			for (int32 v = 0; v < G.NumVerts(); ++v)
			{
				for (const FBoneWeight& W : G.Weights[v]) { if (BoneUsed.IsValidIndex(W.GetBoneIndex())) { BoneUsed[W.GetBoneIndex()] = true; } }
			}
			int32 UsedBones = 0, UsedUnmatched = 0, NoAnchor = 0;
			for (int32 i = 0; i < SR.GetNum(); ++i)   // parents come before children in a reference skeleton
			{
				const int32 J = B.Mesh->GetRefSkeleton().FindBoneIndex(SR.GetBoneName(i));
				const int32 Parent = SR.GetParentIndex(i);
				if (J != INDEX_NONE) { Anchor[i] = i; BoneMap[i] = J; }
				else if (Parent != INDEX_NONE) { Anchor[i] = Anchor[Parent]; BoneMap[i] = BoneMap[Parent]; }
				if (BoneUsed[i])
				{
					++UsedBones;
					UsedUnmatched += J == INDEX_NONE ? 1 : 0;
					NoAnchor += Anchor[i] == INDEX_NONE ? 1 : 0;
				}
			}
			Unmapped += UsedUnmatched;
			if (UsedBones > 0 && (NoAnchor > 0 || UsedUnmatched * 2 > UsedBones))
			{
				Note += FString::Printf(TEXT("%s: %d of %d weighted bones have no body match (%d with no matched parent); "),
					*Src->GetName(), UsedUnmatched, UsedBones, NoAnchor);
				bBadBones = true;
			}
			const int32 Base = Out.NumVerts();
			for (int32 v = 0; v < G.NumVerts(); ++v)
			{
				const FVector P(G.Pos[v]);
				FVector Q = FVector::ZeroVector;
				float WSum = 0;
				TArray<FBoneWeight> Mapped;
				for (const FBoneWeight& W : G.Weights[v])
				{
					const int32 Sb = W.GetBoneIndex(), Tb = BoneMap.IsValidIndex(Sb) ? BoneMap[Sb] : 0;
					const int32 Ab = Anchor.IsValidIndex(Sb) ? Anchor[Sb] : INDEX_NONE;
					Q += (Ab == INDEX_NONE ? P : B.CS[Tb].TransformPosition(SrcCS[Ab].InverseTransformPosition(P))) * W.GetWeight();
					WSum += W.GetWeight();
					Mapped.Add(FBoneWeight((FBoneIndexType)Tb, W.GetWeight()));
				}
				Out.Pos.Add(FVector3f(WSum > 0 ? Q / WSum : P));
				Out.Weights.Add(Mapped);
			}
			const int32 SlotBase = Out.SlotNames.Num();
			for (const FName& S : G.SlotNames) { Out.SlotNames.Add(S); }
			for (const FSkeletalMaterial& M : Src->GetMaterials()) { OutMats.Add(M); }
			for (int32 c = 0; c < G.CornerVert.Num(); ++c) { Out.CornerVert.Add(G.CornerVert[c] + Base); }
			Out.CornerUV.Append(G.CornerUV);
			Out.CornerNormal.Append(G.CornerNormal);
			for (int32 s : G.TriSlot) { Out.TriSlot.Add(s + SlotBase); }
		}
		if (Out.NumVerts() == 0)
		{
			return false;
		}
		if (Unmapped > 0) { Note += FString::Printf(TEXT("%d weighted source bones had no body match (kept their offset); "), Unmapped); }
		if (bBadBones)
		{
			Note += TEXT("most of the rig does not match the body, using a shell instead; ");
			Out = FGeo();
			OutMats.Reset();
			return false;
		}
		if (!bConform)
		{
			return true;   // rigid owned pieces (helmets): moved by their bones only, never bent
		}

		// Conform: never inside the skin; tight slots pulled in where they float. Displacement smoothed over neighbours.
		const float ClassMin[4] = { 0.3f, 0.5f, 0.7f, 1.0f };
		const float MinOff = ClassMin[(int32)Class];
		const bool bTight = Slot != EDLGearSlot::Coat;
		const float MaxGap = 2.5f;
		const int32 NV = Out.NumVerts();
		TArray<FVector> Disp;
		Disp.Init(FVector::ZeroVector, NV);
		TArray<int32> NearTri;
		TArray<FVector> NearBary;
		TArray<float> NearDist;
		NearTri.SetNum(NV); NearBary.SetNum(NV); NearDist.SetNum(NV);
		for (int32 v = 0; v < NV; ++v)
		{
			FVector Q, Bary, N;
			const FVector P(Out.Pos[v]);
			const int32 T = B.Grid.Nearest(P, 40.f, Q, Bary, N);
			NearTri[v] = T; NearBary[v] = Bary;
			if (T == INDEX_NONE) { NearDist[v] = 40.f; continue; }
			const double D = ((P - Q) | N) < 0 ? -FVector::Dist(P, Q) : FVector::Dist(P, Q);
			NearDist[v] = (float)D;
			if (D < MinOff) { Disp[v] = N * (MinOff - D); }
			else if (bTight && D > MaxGap && D < 12.0) { Disp[v] = -N * ((D - MaxGap) * 0.65); }
		}
		// Neighbour smoothing (2 passes) so the push does not crease the cloth.
		TArray<TArray<int32>> Adj;
		Adj.SetNum(NV);
		for (int32 t = 0; t < Out.NumTris(); ++t)
			for (int32 k = 0; k < 3; ++k) { Adj[Out.CornerVert[t * 3 + k]].AddUnique(Out.CornerVert[t * 3 + (k + 1) % 3]); }
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			TArray<FVector> Next = Disp;
			for (int32 v = 0; v < NV; ++v)
			{
				if (Adj[v].Num() == 0) { continue; }
				FVector Avg = FVector::ZeroVector;
				for (int32 n : Adj[v]) { Avg += Disp[n]; }
				Avg /= Adj[v].Num();
				Next[v] = FMath::Lerp(Disp[v], Avg, 0.5);
				// Never let smoothing put a vertex back inside.
				if (NearDist[v] < MinOff && (Next[v].Size() < Disp[v].Size())) { Next[v] = Disp[v]; }
			}
			Disp = MoveTemp(Next);
		}
		for (int32 v = 0; v < NV; ++v) { Out.Pos[v] += FVector3f(Disp[v]); }

		// Weights and morphs from the nearest skin point. Coats keep their own (mapped) weights: skirts must not split.
		TMap<FName, TArray<FVector3f>> Morphs;
		for (const TPair<FName, TArray<FVector3f>>& M : B.Geo.Morphs)
		{
			Morphs.Add(M.Key).SetNumZeroed(NV);
		}
		for (int32 v = 0; v < NV; ++v)
		{
			const int32 T = NearTri[v];
			if (T == INDEX_NONE) { continue; }
			if (bTight) { BodyWeightsAt(B, T, NearBary[v], Out.Weights[v]); }
			const float Gap = FMath::Abs(NearDist[v]);
			const float Fall = bTight ? 1.f : FMath::Clamp(1.f - (Gap - 3.f) / 10.f, 0.f, 1.f);
			for (TPair<FName, TArray<FVector3f>>& M : Morphs)
			{
				const TArray<FVector3f>& Src = B.Geo.Morphs[M.Key];
				FVector3f D = FVector3f::ZeroVector;
				for (int32 k = 0; k < 3; ++k) { D += Src[B.Geo.CornerVert[T * 3 + k]] * (float)NearBary[v][k]; }
				M.Value[v] = D * Fall;
			}
		}
		// Only morphs that move this piece.
		for (auto It = Morphs.CreateIterator(); It; ++It)
		{
			float Max = 0.f;
			for (const FVector3f& D : It.Value()) { Max = FMath::Max(Max, D.SizeSquared()); }
			if (Max < FMath::Square(MinMorphDelta)) { It.RemoveCurrent(); }
		}
		Out.Morphs = MoveTemp(Morphs);

		int32 In = 0;
		for (int32 v = 0; v < NV; v += 2) { In += B.Grid.Signed(FVector(Out.Pos[v]), 6.f) < -0.05f ? 1 : 0; }
		Inside = (float)In / FMath::Max(1, (NV + 1) / 2);
		Note += FString::Printf(TEXT("%d verts, %.1f%% inside after conform"), NV, Inside * 100.f);
		return true;
	}

	/**
	 * Which of the candidate hide levels a finished piece covers completely. A level may be hidden only when the piece lies
	 * over every vertex of every body triangle that can show that level: hidden skin that is not covered is a hole in the
	 * character, while skin under a piece is harmless (fitted pieces are kept outside the skin). "Over" = the piece is found
	 * within 0.6 cm of a point up to 3.3 cm out from the vertex, along the skin's normal or straight away from the bone
	 * (in a fold the normal points at more skin). Openings and loose rims count as not covered. OutOpen: what was left open.
	 */
	int32 CoveredLevels(const FBody& B, const FGeo& G, int32 Candidates, FString& OutOpen)
	{
		OutOpen.Reset();
		if (!B.bHasLevels || Candidates == 0 || G.NumTris() == 0) { return 0; }
		FTriGrid Grid;
		Grid.Build(G.Pos, G.CornerVert, 3.f);
		TArray<uint8> Need;   // per body vertex: the candidate levels its triangles can show
		Need.Init(0, B.Geo.NumVerts());
		for (int32 t = 0; t < B.Geo.NumTris(); ++t)
		{
			const int32 Lv = TriLevels(B, t) & Candidates;
			if (Lv == 0) { continue; }
			for (int32 k = 0; k < 3; ++k) { Need[B.Geo.CornerVert[t * 3 + k]] |= (uint8)Lv; }
		}
		int32 Total[8] = { 0, 0, 0, 0, 0, 0, 0, 0 }, Open[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
		for (int32 v = 0; v < B.Geo.NumVerts(); ++v)
		{
			if (Need[v] == 0) { continue; }
			const FVector P(B.Geo.Pos[v]), N(B.VNormal[v]);
			const int32 Fm = B.Fam[v];
			const FVector SegStart = B.SegA[Fm], SegDir = B.SegB[Fm] - SegStart;
			const double Along = SegDir.SizeSquared() > 1e-4 ? FMath::Clamp(((P - SegStart) | SegDir) / SegDir.SizeSquared(), 0.0, 1.0) : 0.0;
			const FVector Away = (P - (SegStart + SegDir * Along)).GetSafeNormal();
			bool bOver = false;
			for (int32 d = 0; d < 2 && !bOver; ++d)
			{
				const FVector Dir = d == 0 ? N : Away;
				if (Dir.IsNearlyZero()) { continue; }
				for (int32 h = 0; h < 6 && !bOver; ++h)
				{
					FVector Q, Bary, TriN;
					bOver = Grid.Nearest(P + Dir * (0.3 + 0.6 * h), 0.6f, Q, Bary, TriN) != INDEX_NONE;
				}
			}
			for (int32 L = 0; L < 8; ++L)
			{
				if (Need[v] & (1 << L)) { ++Total[L]; Open[L] += bOver ? 0 : 1; }
			}
		}
		int32 Out = 0;
		for (int32 L = 0; L < 8; ++L)
		{
			if ((Candidates & (1 << L)) == 0 || Total[L] == 0) { continue; }
			if (Open[L] == 0) { Out |= 1 << L; continue; }
			OutOpen += FString::Printf(TEXT("%s%s %d of %d"), OutOpen.IsEmpty() ? TEXT("") : TEXT(", "), LevelName(L), Open[L], Total[L]);
		}
		return Out;
	}

	/** Fraction of gear vertices inside the skin when every slider morph is at Weight (both deformed). */
	float InsideAtExtreme(FBody& B, const FGeo& G, float Weight, bool bNeg)
	{
		auto Use = [&](const FName& N) { return N.ToString().EndsWith(TEXT("_Neg")) == bNeg; };
		if (!B.bGridExt[bNeg])
		{
			TArray<FVector3f> Pos = B.Geo.Pos;
			for (const FName& M : B.SliderMorphs)
			{
				if (!Use(M)) { continue; }
				const TArray<FVector3f>& D = B.Geo.Morphs[M];
				for (int32 v = 0; v < Pos.Num(); ++v) { Pos[v] += D[v] * Weight; }
			}
			B.GridExt[bNeg].Build(Pos, B.Geo.CornerVert, 4.f);
			B.bGridExt[bNeg] = true;
		}
		const FTriGrid& Grid = B.GridExt[bNeg];
		int32 In = 0, N = 0;
		for (int32 v = 0; v < G.NumVerts(); v += 3)
		{
			FVector P(G.Pos[v]);
			for (const TPair<FName, TArray<FVector3f>>& M : G.Morphs)
			{
				if (Use(M.Key) && !M.Key.ToString().StartsWith(TEXT("DLJ_"))) { P += FVector(M.Value[v]) * Weight; }
			}
			In += Grid.Signed(P, 6.f) < -0.1f ? 1 : 0;
			++N;
		}
		return (float)In / FMath::Max(1, N);
	}

	// ------------------------------------------------------------------ owned sources

	/** "CasualSet04_Elves Top_c" / "Medieval_Assassin_Girl SKM_corset + SKM_sleeves + SKM_leather*" -> assets. */
	template <typename T>
	TArray<T*> FindOwned(const FString& SourceAsset, IAssetRegistry& AR)
	{
		TArray<T*> Out;
		FString Pack, Rest;
		if (!SourceAsset.TrimStartAndEnd().Split(TEXT(" "), &Pack, &Rest))
		{
			return Out;
		}
		TArray<FString> Names;
		Rest.ParseIntoArray(Names, TEXT("+"));
		TArray<FAssetData> All;
		AR.GetAssetsByClass(T::StaticClass()->GetClassPathName(), All, true);
		for (FString N : Names)
		{
			N.TrimStartAndEndInline();
			for (const FAssetData& A : All)
			{
				if (!A.PackagePath.ToString().Contains(Pack) || !A.AssetName.ToString().MatchesWildcard(N, ESearchCase::IgnoreCase))
				{
					continue;
				}
				if (T* Obj = Cast<T>(A.GetAsset())) { Out.AddUnique(Obj); }
			}
		}
		return Out;
	}

	// ------------------------------------------------------------------ misc

	FString ClassName(EDLArmorClass C) { return StaticEnum<EDLArmorClass>()->GetNameStringByValue((int64)C); }
	FString SlotName(EDLGearSlot S) { return StaticEnum<EDLGearSlot>()->GetNameStringByValue((int64)S); }

	bool IsTownsfolk(const FDLGearLookRow& R)
	{
		return (R.ArmorClass == EDLArmorClass::Cloth || R.ArmorClass == EDLArmorClass::Leather) && R.MinRarity == EDLGearRarity::Common
			&& R.SetId.IsNone();
	}
}

using namespace DLGearBuild;

UDLGearBuildCommandlet::UDLGearBuildCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

namespace
{
	// Worse of two row statuses (a row with a rigid part and a soft mesh keeps the worse result of both steps).
	int32 StatusRank(const FString& S)
	{
		if (S == TEXT("Ready")) { return 0; }
		if (S == TEXT("NeedsReview")) { return 1; }
		return 2;   // Failed, NeedsFit, NeedsImport, ...
	}
	void Worsen(FString& Status, const FString& New)
	{
		if (StatusRank(New) > StatusRank(Status)) { Status = New; }
	}
}

int32 UDLGearBuildCommandlet::Main(const FString& Params)
{
	TArray<FString> Tokens, Switches;
	TMap<FString, FString> Args;
	ParseCommandLine(*Params, Tokens, Switches, Args);
	auto Arg = [&](const TCHAR* K, const FString& Def = FString()) { const FString* V = Args.Find(K); return V ? *V : Def; };
	const bool bDry = Switches.Contains(TEXT("DryRun"));
	const bool bTownsfolk = Switches.Contains(TEXT("Townsfolk"));
	const FString StepsArg = Arg(TEXT("Steps"), TEXT("sockets,rigid,soft"));
	const bool bSockets = StepsArg.Contains(TEXT("sockets")), bRigid = StepsArg.Contains(TEXT("rigid")), bSoft = StepsArg.Contains(TEXT("soft"));
	TArray<FString> Only;
	Arg(TEXT("Only")).ParseIntoArray(Only, TEXT(","));
	const FString SexArg = Arg(TEXT("Sex"), TEXT("Both"));
	const FString ReportPath = Arg(TEXT("Report"), FPaths::ProjectSavedDir() / TEXT("DLGear/gear_build_report.json"));
	const FString PartMapPath = Arg(TEXT("PartMap"), FPaths::ProjectSavedDir() / TEXT("DLGear/part_map.json"));

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	AR.SearchAllAssets(true);

	// ---- bodies
	auto FindBody = [&](const FString& Explicit, bool bFemale) -> USkeletalMesh*
	{
		if (!Explicit.IsEmpty()) { return LoadAsset<USkeletalMesh>(Explicit); }
		// The bodies the game itself loads (UDLAppearanceComponent): the MetaHuman-based hero body, else the older one.
		for (const TCHAR* Known : { DLCreator::GetHumanBodyMeshPath(bFemale), DLCreator::GetBodyMeshPath(bFemale, false) })
		{
			if (USkeletalMesh* M = LoadObject<USkeletalMesh>(nullptr, Known, nullptr, LOAD_NoWarn | LOAD_Quiet)) { return M; }
		}
		// Neither exists: any skeletal mesh named *Body* that wears the creator's skin material.
		TArray<FAssetData> All;
		AR.GetAssetsByClass(USkeletalMesh::StaticClass()->GetClassPathName(), All, true);
		USkeletalMesh* Pick = nullptr;
		for (const FAssetData& A : All)
		{
			const FString N = A.AssetName.ToString(), Path = A.PackagePath.ToString();
			if (!N.Contains(TEXT("Body")) || Path.Contains(TEXT("/DL/Gear")) || Path.Contains(TEXT("Paragon")))
			{
				continue;
			}
			const bool bF = N.Contains(TEXT("Female")) || N.EndsWith(TEXT("_F")) || N.Contains(TEXT("_F_"));
			const bool bM = !bF && (N.Contains(TEXT("Male")) || N.EndsWith(TEXT("_M")) || N.Contains(TEXT("_M_")));
			if ((bFemale && !bF) || (!bFemale && !bM))
			{
				continue;
			}
			USkeletalMesh* M = Cast<USkeletalMesh>(A.GetAsset());
			if (!M) { continue; }
			for (const FSkeletalMaterial& Mat : M->GetMaterials())
			{
				const UMaterial* Base = Mat.MaterialInterface ? Mat.MaterialInterface->GetBaseMaterial() : nullptr;
				if (Base && Base->GetName() == TEXT("M_DL_HumanBody"))
				{
					if (Pick) { UE_LOG(LogDLGearBuild, Warning, TEXT("Two %s bodies found (%s, %s): pass -Body%s="), bFemale ? TEXT("female") : TEXT("male"), *Pick->GetPathName(), *M->GetPathName(), bFemale ? TEXT("F") : TEXT("M")); }
					else { Pick = M; }
					break;
				}
			}
		}
		return Pick;
	};
	auto FindHead = [&](const FString& Explicit, USkeletalMesh* Body) -> USkeletalMesh*
	{
		if (!Explicit.IsEmpty()) { return LoadAsset<USkeletalMesh>(Explicit); }
		if (!Body) { return nullptr; }
		// The creator's head for this body is "<body>_Head" next to it. It has its own face skeleton, so no skeleton check.
		if (USkeletalMesh* M = LoadAsset<USkeletalMesh>(Body->GetPackage()->GetName() + TEXT("_Head"))) { return M; }
		TArray<FAssetData> All;
		AR.GetAssetsByClass(USkeletalMesh::StaticClass()->GetClassPathName(), All, true);
		for (const FAssetData& A : All)
		{
			if (A.AssetName.ToString().Contains(TEXT("Head")) && A.PackagePath == FName(*FPackageName::GetLongPackagePath(Body->GetPackage()->GetName())))
			{
				if (USkeletalMesh* M = Cast<USkeletalMesh>(A.GetAsset())) { if (M->GetSkeleton() == Body->GetSkeleton()) { return M; } }
			}
		}
		return nullptr;
	};

	TArray<FBody> Bodies;
	Bodies.Reserve(2);
	for (int32 s = 0; s < 2; ++s)
	{
		const bool bF = s == 0;
		const FString Tag = bF ? TEXT("F") : TEXT("M");
		const bool bWriteThis = SexArg == TEXT("Both") || SexArg == Tag;
		USkeletalMesh* Mesh = FindBody(Arg(bF ? TEXT("BodyF") : TEXT("BodyM")), bF);
		if (!Mesh)
		{
			UE_LOG(LogDLGearBuild, Error, TEXT("[DLGearBuild] No %s creator body found (looked for %s, then for skeletal meshes named *Body* with M_DL_HumanBody). Pass -Body%s=/Game/..."), bF ? TEXT("female") : TEXT("male"), DLCreator::GetHumanBodyMeshPath(bF), *Tag);
			continue;
		}
		FBody& B = Bodies.AddDefaulted_GetRef();
		B.bWrite = bWriteThis;
		if (!LoadBody(Mesh, Tag, FindHead(Arg(bF ? TEXT("HeadF") : TEXT("HeadM")), Mesh), B))
		{
			Bodies.Pop();
		}
	}
	// The female body is the reference: rigid parts are baked on her and every socket scale is relative to her.
	// Without her, sockets and rigid parts would silently be built on the male, so those steps stop here.
	if ((bSockets || bRigid) && (Bodies.Num() == 0 || Bodies[0].Tag != TEXT("F")))
	{
		UE_LOG(LogDLGearBuild, Error, TEXT("[DLGearBuild] RESULT: FAILED (the female body is needed as the reference for sockets and rigid parts)"));
		return 1;
	}
	if (Bodies.Num() == 0)
	{
		UE_LOG(LogDLGearBuild, Error, TEXT("[DLGearBuild] RESULT: FAILED (no body)"));
		return 1;
	}
	FBody& RefBody = Bodies[0];   // female when both: rigid parts are baked on her, the male socket scales them

	// ---- sockets (always measured; written with -Steps=sockets)
	TArray<TArray<FSocketDef>> Sockets;
	Sockets.SetNum(Bodies.Num());
	for (int32 i = 0; i < Bodies.Num(); ++i) { MakeSockets(Bodies[i], Sockets[i]); }
	TMap<FName, double> RefSize;
	for (const FSocketDef& S : Sockets[0]) { RefSize.Add(S.Name, S.Size); }

	TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> JRows, JSockets;
	if (bSockets)
	{
		TMap<FName, FDLGearSocketFitRow> FitRows;
		for (int32 i = 0; i < Bodies.Num(); ++i)
		{
			if (!Bodies[i].bWrite) { continue; }
			ApplySockets(Bodies[i], Sockets[i], RefSize, bDry);
			SocketFitRows(Bodies[i], Sockets[i], RefSize, FitRows);
			for (const FSocketDef& S : Sockets[i])
			{
				TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
				J->SetStringField(TEXT("body"), Bodies[i].Tag);
				J->SetStringField(TEXT("socket"), S.Name.ToString());
				J->SetStringField(TEXT("bone"), S.Bone.ToString());
				J->SetNumberField(TEXT("size"), S.Size);
				J->SetNumberField(TEXT("scale"), RefSize.Contains(S.Name) ? S.Size / RefSize[S.Name] : 1.0);
				J->SetNumberField(TEXT("region_verts"), S.Region.Num());
				JSockets.Add(MakeShared<FJsonValueObject>(J));
			}
		}
		if (!bDry)
		{
			const FString FitPath = UDLGearVisualSettings::Get()->SocketFit.ToSoftObjectPath().GetLongPackageName();
			UDataTable* DT = LoadAsset<UDataTable>(FitPath);
			if (!DT)
			{
				UPackage* Pkg = CreatePackage(*FitPath);
				DT = NewObject<UDataTable>(Pkg, *FPackageName::GetShortName(FitPath), RF_Public | RF_Standalone);
			}
			DT->Modify();
			DT->RowStruct = FDLGearSocketFitRow::StaticStruct();
			// Replace only the rows of the bodies written in this run ("F_*", "M_*"); the other body's rows stay.
			TArray<FName> Old = DT->GetRowNames();
			for (const FName& N : Old)
			{
				for (const FBody& WB : Bodies)
				{
					if (WB.bWrite && N.ToString().StartsWith(WB.Tag + TEXT("_"))) { DT->RemoveRow(N); break; }
				}
			}
			for (const TPair<FName, FDLGearSocketFitRow>& R : FitRows) { DT->AddRow(R.Key, R.Value); }
			SaveAsset(DT);
		}
		UE_LOG(LogDLGearBuild, Display, TEXT("[DLGearBuild] sockets: %d per body, %d socket-fit rows"), Sockets[0].Num(), FitRows.Num());
	}

	// ---- looks table
	UDataTable* Looks = UDLGearVisualSettings::Get()->Looks.LoadSynchronous();
	if (!Looks)
	{
		UE_LOG(LogDLGearBuild, Error, TEXT("[DLGearBuild] DT_GearLooks not found (import the tables first)"));
		return 1;
	}
	Looks->Modify();
	auto Wanted = [&](FName RowName, const FDLGearLookRow& R)
	{
		if (R.Slot == EDLGearSlot::Underwear) { return false; }   // the creator owns underwear meshes: never refit them here
		if (Only.Num() > 0) { return Only.Contains(RowName.ToString()); }
		return !bTownsfolk || IsTownsfolk(R);
	};
	auto AddResult = [&](FName Row, const FString& Kind, const FString& Status, const FString& Note, const TMap<FString, FString>& Fields)
	{
		TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
		J->SetStringField(TEXT("row"), Row.ToString());
		J->SetStringField(TEXT("kind"), Kind);
		J->SetStringField(TEXT("status"), Status);
		J->SetStringField(TEXT("note"), Note);
		for (const TPair<FString, FString>& F : Fields) { J->SetStringField(F.Key, F.Value); }
		JRows.Add(MakeShared<FJsonValueObject>(J));
		UE_LOG(LogDLGearBuild, Display, TEXT("[DLGearBuild] %s %s: %s (%s)"), *Kind, *Row.ToString(), *Status, *Note);
	};

	int32 NumOk = 0, NumBad = 0;

	TMap<FName, FString> RigidStatus;   // look row -> rigid result of this run (the soft step keeps the worse one)
	// ---- rigid parts
	if (bRigid)
	{
		const FCalib Calib = ReadCalib();
		FString MapText;
		TArray<FPart> Parts;
		if (FFileHelper::LoadFileToString(MapText, *PartMapPath))
		{
			TSharedPtr<FJsonObject> Root;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(MapText), Root) && Root.IsValid())
			{
				for (const TSharedPtr<FJsonValue>& V : Root->GetArrayField(TEXT("parts")))
				{
					const TSharedPtr<FJsonObject> O = V->AsObject();
					FPart& P = Parts.AddDefaulted_GetRef();
					P.Id = O->GetStringField(TEXT("id")); P.Part = O->GetStringField(TEXT("part")); P.Kind = O->GetStringField(TEXT("kind"));
					P.Fit = O->GetStringField(TEXT("fit")); P.RawAsset = O->GetStringField(TEXT("raw_asset"));
					O->TryGetBoolField(TEXT("townsfolk"), P.bTownsfolk);
					for (const TSharedPtr<FJsonValue>& A : O->GetArrayField(TEXT("assets"))) { P.Assets.Add(A->AsString()); }
					for (const TSharedPtr<FJsonValue>& L : O->GetArrayField(TEXT("looks"))) { P.Looks.Add(L->AsString()); }
					const TSharedPtr<FJsonObject>* Orient;
					if (O->TryGetObjectField(TEXT("orient"), Orient)) { (*Orient)->TryGetStringField(TEXT("outward"), P.Outward); }
				}
			}
		}
		else
		{
			UE_LOG(LogDLGearBuild, Error, TEXT("[DLGearBuild] %s missing (run_gear.bat passes -PartMap)"), *PartMapPath);
		}

		for (const FPart& P : Parts)
		{
			bool bAny = Only.Num() == 0 && (!bTownsfolk || P.bTownsfolk);
			for (const FString& L : P.Looks) { bAny |= Only.Contains(L); }
			if (!bAny && !Only.Contains(P.Id)) { continue; }
			UStaticMesh* Raw = LoadAsset<UStaticMesh>(P.RawAsset);
			const FMeshDescription* RawMD = Raw ? Raw->GetMeshDescription(0) : nullptr;
			FGeo RawGeo;
			if (!RawMD || !ReadMeshDescription(*RawMD, false, RawGeo, {}))
			{
				for (const FString& L : P.Looks) { AddResult(*L, TEXT("rigid"), TEXT("NeedsImport"), TEXT("no raw import ") + P.RawAsset, {}); }
				++NumBad;
				continue;
			}
			const FName SockName = SocketForFit(P);
			FSocketDef* S = FindSocket(Sockets[0], SockName);
			FGeo Fitted;
			FString Note;
			float Inside = 0;
			if (!S || !FitRigid(RefBody, *S, P, Calib, RawGeo, Fitted, Note, Inside))
			{
				const FString Why = !S ? TEXT("no socket ") + SockName.ToString() : TEXT("fit failed: ") + Note;
				for (const FString& L : P.Looks) { AddResult(*L, TEXT("rigid"), TEXT("Failed"), Why, {}); RigidStatus.Add(FName(*L), TEXT("Failed")); }
				++NumBad;
				continue;
			}
			for (const FString& AssetPath : P.Assets)
			{
				UStaticMesh* Out = bDry ? nullptr : WriteStatic(Fitted, AssetPath, Raw, &Raw->GetStaticMaterials());
				for (const FString& L : P.Looks)
				{
					FDLGearLookRow* Row = Looks->FindRow<FDLGearLookRow>(*L, TEXT("DLGearBuild"), false);
					if (!Row || Row->RigidMesh.ToSoftObjectPath().GetLongPackageName() != AssetPath) { continue; }
					// Sockets: paired parts on both sides (right mirrored); one-piece parts on their single socket.
					Row->RigidSockets.Reset();
					if (IsPaired(P))
					{
						const FString L0 = SockName.ToString();
						Row->RigidSockets = { SockName, FName(*(L0.LeftChop(2) + TEXT("_r"))) };
						Row->bMirrorRightSide = true;
					}
					else
					{
						Row->RigidSockets = { SockName };
						Row->bMirrorRightSide = false;
					}
					const FString Status = Inside <= 0.03f ? TEXT("Ready") : TEXT("NeedsReview");
					if (!bDry && Out) { Row->Status = *Status; Row->RigidMesh = Out; RigidStatus.Add(FName(*L), Status); }
					TMap<FString, FString> F;
					F.Add(TEXT("RigidMesh"), AssetPath);
					F.Add(TEXT("RigidSockets"), FString::JoinBy(Row->RigidSockets, TEXT(","), [](const FName& N) { return N.ToString(); }));
					F.Add(TEXT("bMirrorRightSide"), Row->bMirrorRightSide ? TEXT("True") : TEXT("False"));
					F.Add(TEXT("part"), P.Id);
					AddResult(*L, TEXT("rigid"), Status, Note, F);
					++NumOk;
				}
			}
		}

		// Owned-pack helmets (skeletal or static pieces from Warrior / Assassin girl): moved onto the head by their bones.
		for (const TPair<FName, uint8*>& It : Looks->GetRowMap())
		{
			FDLGearLookRow* Row = reinterpret_cast<FDLGearLookRow*>(It.Value);
			if (Row->Source != FName(TEXT("Owned")) || Row->DeformKind != EDLGearDeformKind::None || !Wanted(It.Key, *Row)) { continue; }
			FGeo G;
			TArray<FStaticMaterial> Mats;
			for (USkeletalMesh* Src : FindOwned<USkeletalMesh>(Row->SourceAsset, AR))
			{
				TArray<FSkeletalMaterial> SkMats;
				FString N;
				float In = 0;
				FGeo One;
				if (FitSoft(RefBody, { Src }, EDLGearSlot::Helmet, EDLArmorClass::Plate, One, SkMats, N, In, false))
				{
					const int32 Base = G.NumVerts(), SlotBase = G.SlotNames.Num();
					G.Pos.Append(One.Pos);
					for (int32 c : One.CornerVert) { G.CornerVert.Add(c + Base); }
					G.CornerUV.Append(One.CornerUV); G.CornerNormal.Append(One.CornerNormal);
					for (int32 s : One.TriSlot) { G.TriSlot.Add(s + SlotBase); }
					G.SlotNames.Append(One.SlotNames);
					for (const FSkeletalMaterial& M : SkMats) { Mats.Add(FStaticMaterial(M.MaterialInterface, M.MaterialSlotName, M.ImportedMaterialSlotName)); }
				}
			}
			for (UStaticMesh* Src : FindOwned<UStaticMesh>(Row->SourceAsset, AR))
			{
				const FMeshDescription* SMD = Src->GetMeshDescription(0);
				FGeo One;
				if (SMD && ReadMeshDescription(*SMD, false, One, {}))
				{
					const int32 Base = G.NumVerts(), SlotBase = G.SlotNames.Num();
					G.Pos.Append(One.Pos);   // static owned pieces are modelled in place on their character (assumed same scale)
					for (int32 c : One.CornerVert) { G.CornerVert.Add(c + Base); }
					G.CornerUV.Append(One.CornerUV); G.CornerNormal.Append(One.CornerNormal);
					for (int32 s : One.TriSlot) { G.TriSlot.Add(s + SlotBase); }
					G.SlotNames.Append(One.SlotNames);
					Mats.Append(Src->GetStaticMaterials());
				}
			}
			if (G.NumVerts() == 0)
			{
				AddResult(It.Key, TEXT("owned-rigid"), TEXT("NeedsFit"), TEXT("source not found: ") + Row->SourceAsset, {});
				++NumBad;
				continue;
			}
			FSocketDef* S = FindSocket(Sockets[0], Row->RigidSockets.Num() ? Row->RigidSockets[0] : FName(TEXT("DLG_Head")));
			if (!S) { continue; }
			// Safety: grow until it clears the head.
			float Scale = 1.f;
			int32 Steps = 0;
			auto InsideFrac = [&](float Sc)
			{
				int32 N = 0;
				for (int32 v = 0; v < G.NumVerts(); v += 3) { N += RefBody.Grid.Signed(S->Pos + (FVector(G.Pos[v]) - S->Pos) * Sc, 6.f) < -0.05f ? 1 : 0; }
				return (float)N / FMath::Max(1, (G.NumVerts() + 2) / 3);
			};
			float Inside = InsideFrac(Scale);
			while (Inside > 0.02f && Steps++ < 10) { Scale *= 1.03f; Inside = InsideFrac(Scale); }
			for (FVector3f& P : G.Pos) { P = FVector3f(S->Frame.UnrotateVector((FVector(P) - S->Pos) * Scale)); }
			for (FVector3f& N : G.CornerNormal) { N = FVector3f(S->Frame.UnrotateVector(FVector(N))); }
			const FString Path = Row->RigidMesh.ToSoftObjectPath().GetLongPackageName();
			UStaticMesh* Out = bDry ? nullptr : WriteStatic(G, Path, nullptr, &Mats);
			const FString Status = Inside <= 0.03f ? TEXT("Ready") : TEXT("NeedsReview");
			if (Out) { Row->RigidMesh = Out; Row->Status = *Status; RigidStatus.Add(It.Key, Status); }
			TMap<FString, FString> F;
			F.Add(TEXT("RigidMesh"), Path);
			AddResult(It.Key, TEXT("owned-rigid"), Status, FString::Printf(TEXT("scale %.2f, %.1f%% inside"), Scale, Inside * 100.f), F);
			++NumOk;
		}
	}

	// ---- soft parts
	struct FBuiltSoft { USkeletalMesh* Mesh = nullptr; int32 Levels = 0; bool bReview = false; FString Row; };
	TMap<FString, FBuiltSoft> BuiltSoft;   // shell path -> what this run built there
	TMap<FString, FString> FittedFrom;     // fitted path -> source asset written there in this run
	if (bSoft)
	{
		for (const TPair<FName, uint8*>& It : Looks->GetRowMap())
		{
			FDLGearLookRow* Row = reinterpret_cast<FDLGearLookRow*>(It.Value);
			if (Row->DeformKind == EDLGearDeformKind::None || !Wanted(It.Key, *Row)) { continue; }
			const FString Cls = ClassName(Row->ArmorClass), Slot = SlotName(Row->Slot);
			const bool bOwned = Row->Source == FName(TEXT("Owned"));
			TArray<USkeletalMesh*> Sources = bOwned ? FindOwned<USkeletalMesh>(Row->SourceAsset, AR) : TArray<USkeletalMesh*>();
			const FString Folder = FString::Printf(TEXT("/Game/DL/Gear/%s/%s"), *Cls, *Row->Style.ToString());
			FString Notes, Status = TEXT("Ready");
			TMap<FString, FString> F;
			// Skin this row may hide: only hide levels its piece covers completely, on every body built in this run.
			int32 HideLevels = SlotMayHide(Row->Slot);
			int32 NumBuilt = 0;
			TArray<UObject*> Built;
			int32 NumWanted = 0;
			for (FBody& B : Bodies)
			{
				if (!B.bWrite) { continue; }
				++NumWanted;
				FGeo G;
				TArray<FSkeletalMaterial> Mats;
				FString Note, How;
				float Inside = 0;
				int32 Levels = 0;
				bool bOk = false;
				if (Sources.Num() > 0)
				{
					bOk = FitSoft(B, Sources, Row->Slot, Row->ArmorClass, G, Mats, Note, Inside);
					How = TEXT("fitted");
					// An owned "coat" that is only a scarf or a belt bit (the 6 Dec audit: 3 Warrior cloth pieces of 15-20 cm)
					// is no coat: build the style's coat shell instead and say so.
					if (bOk && Row->Slot == EDLGearSlot::Coat)
					{
						float Lo = 1e9f, Hi = -1e9f;
						for (const FVector3f& P : G.Pos) { const float H = (float)(FVector(P) | B.Up); Lo = FMath::Min(Lo, H); Hi = FMath::Max(Hi, H); }
						if (Hi - Lo < 45.f)
						{
							Note += FString::Printf(TEXT(" owned coat is only %.0f cm tall (scarf/belt), coat shell used instead;"), Hi - Lo);
							bOk = false;
						}
					}
					if (bOk)
					{
						FString Open;
						Levels = CoveredLevels(B, G, SlotMayHide(Row->Slot), Open);
						if (!Open.IsEmpty()) { Note += FString::Printf(TEXT(", skin vertices not under the piece: %s"), *Open); }
					}
				}
				bool bShell = false;
				if (!bOk)
				{
					// Shell: the look's own shape, or the stand-in for a look whose model is still missing.
					const FShellRecipe R = ShellRecipe(Row->Slot, Row->ArmorClass, Row->Style);
					if (R.Regions.Num() == 0) { continue; }
					bShell = true;
					// The same Slot/Class/Style shell is identical for every row (themed sets): build it once per run.
					const FString ShellPath = FString::Printf(TEXT("%s/SK_Gear_%s_%s_%s_Shell_%s"), *Folder, *Slot, *Cls, *Row->Style.ToString(), *B.Tag);
					if (const FBuiltSoft* Done = BuiltSoft.Find(ShellPath))
					{
						HideLevels &= Done->Levels;
						++NumBuilt;
						if (Done->bReview) { Worsen(Status, TEXT("NeedsReview")); }
						if (bOwned) { Worsen(Status, TEXT("NeedsReview")); }
						if (Done->Mesh) { (B.Tag == TEXT("F") ? Row->MeshFemale : Row->MeshMale) = Done->Mesh; }
						F.Add(B.Tag == TEXT("F") ? TEXT("MeshFemale") : TEXT("MeshMale"), ShellPath);
						Notes += FString::Printf(TEXT("%s same shell as %s; "), *B.Tag, *Done->Row);
						continue;
					}
					MakeShell(B, R, Row->Slot, FName(TEXT("Gear")), G, Levels, true);
					// The style's own instance (trims, panels, seams that suit the class), else the class instance.
					UMaterialInterface* MI = LoadAsset<UMaterialInterface>(FString::Printf(TEXT("%s/MI_DL_Gear_%s_%s"), MaterialRoot, *Cls, *Row->Style.ToString()));
					if (!MI) { MI = LoadAsset<UMaterialInterface>(FString::Printf(TEXT("%s/MI_DL_Gear_%s"), MaterialRoot, *Cls)); }
					Mats = { FSkeletalMaterial(MI, FName(TEXT("Gear")), FName(TEXT("Gear"))) };
					How = bOwned ? TEXT("shell (owned source not found)") : TEXT("shell");
					Note += FString::Printf(TEXT("%d verts, offset %.2f cm, flare %.1f, open front %.0f deg"), G.NumVerts(), R.Offset, R.Flare, R.OpenDeg);
					bOk = G.NumVerts() > 0;
				}
				if (!bOk) { Worsen(Status, TEXT("Failed")); continue; }
				HideLevels &= Levels;
				++NumBuilt;
				const float InMax = InsideAtExtreme(B, G, 0.7f, false), InMin = InsideAtExtreme(B, G, 0.7f, true);
				if (Inside > 0.01f || InMax > 0.04f || InMin > 0.04f) { Worsen(Status, TEXT("NeedsReview")); }
				if (bShell && bOwned) { Worsen(Status, TEXT("NeedsReview")); }   // stand-in for a pack garment that was not found
				// Fitted pieces keep the old name; a second owned source on the same name gets the row name added.
				FString Path = FString::Printf(TEXT("%s/SK_Gear_%s_%s_%s_%s%s"), *Folder, *Slot, *Cls, *Row->Style.ToString(), bShell ? TEXT("Shell_") : TEXT(""), *B.Tag);
				if (!bShell)
				{
					const FString* Who = FittedFrom.Find(Path);
					if (Who && *Who != Row->SourceAsset)
					{
						Path = FString::Printf(TEXT("%s/SK_Gear_%s_%s"), *Folder, *It.Key.ToString(), *B.Tag);
					}
					FittedFrom.Add(Path, Row->SourceAsset);
				}
				USkeletalMesh* Out = bDry ? nullptr : WriteSkeletal(B, G, Path, Mats, 2);
				if (!bDry && !Out) { Worsen(Status, TEXT("Failed")); Note += TEXT(", writing the mesh failed"); }
				if (Out)
				{
					Note += TEXT(", ") + LastMorphCheck;
					if (!LastMorphsOk) { Worsen(Status, TEXT("NeedsReview")); }
				}
				if (Out)
				{
					(B.Tag == TEXT("F") ? Row->MeshFemale : Row->MeshMale) = Out;
				}
				if (bShell)
				{
					FBuiltSoft& Done = BuiltSoft.Add(Path);
					Done.Mesh = Out; Done.Levels = Levels; Done.Row = It.Key.ToString();
					Done.bReview = Inside > 0.01f || InMax > 0.04f || InMin > 0.04f;
				}
				else if (Out)
				{
					Built.Add(Out);   // shells stay loaded for the rows that reuse them (a few, small)
				}
				F.Add(B.Tag == TEXT("F") ? TEXT("MeshFemale") : TEXT("MeshMale"), Path);
				Notes += FString::Printf(TEXT("%s %s: %s, %d morphs, covers %s, inside base %.1f%% / sliders max %.1f%% min %.1f%%; "), *B.Tag, *How, *Note,
					G.Morphs.Num(), *LevelNames(Levels), Inside * 100.f, InMax * 100.f, InMin * 100.f);
			}
			if (NumBuilt == 0) { HideLevels = 0; }
			if (!bDry && Status != TEXT("Failed") && NumBuilt > 0)
			{
				if (const FString* RS = RigidStatus.Find(It.Key)) { Worsen(Status, *RS); }
				Row->Status = *Status;
				// With both bodies in the run the row gets exactly what both cover. With one body (-Sex=) bits can only go.
				// Bits that are not painted levels (Scalp: hair under a helmet) are not this step's and stay as they are.
				const int32 Regions = LevelsToRegions(HideLevels), LevelBits = LevelsToRegions(0xFF);
				const int32 Painted = NumWanted >= 2 && NumBuilt == NumWanted ? Regions : (Row->HideBodyRegions & Regions);
				Row->HideBodyRegions = (Row->HideBodyRegions & ~LevelBits) | Painted;
				F.Add(TEXT("HideBodyRegions"), FString::FromInt(Row->HideBodyRegions));
			}
			Notes += FString::Printf(TEXT("hides %s"), *LevelNames(HideLevels));
			AddResult(It.Key, TEXT("soft"), Status, Notes, F);
			Status == TEXT("Failed") ? ++NumBad : ++NumOk;
			ReleaseBuilt(Built);
		}
	}

	if (!bDry)
	{
		SaveAsset(Looks);
	}
	{
		TSharedRef<FJsonObject> JB = MakeShared<FJsonObject>();
		for (const FBody& B : Bodies) { JB->SetStringField(B.Tag, B.Mesh ? B.Mesh->GetPathName() : FString()); }
		Report->SetObjectField(TEXT("bodies"), JB);
	}
	Report->SetArrayField(TEXT("rows"), JRows);
	Report->SetArrayField(TEXT("sockets"), JSockets);
	Report->SetNumberField(TEXT("ok"), NumOk);
	Report->SetNumberField(TEXT("not_ok"), NumBad);
	FString Text;
	FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Text));
	FFileHelper::SaveStringToFile(Text, *ReportPath);
	UE_LOG(LogDLGearBuild, Display, TEXT("[DLGearBuild] RESULT: %s (%d done, %d not done). Report: %s"), NumBad == 0 ? TEXT("OK") : TEXT("PARTIAL"), NumOk, NumBad, *ReportPath);
	return 0;
}
