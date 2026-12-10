// DeathlessLands - geometry helpers for the DLGearBuild commandlet (editor only, used by DLGearBuildCommandlet.cpp only).
// Everything is in namespace DLGearBuild so the unity build never mixes these names with other packs.
#pragma once

#include "CoreMinimal.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "SkeletalMeshAttributes.h"
#include "BoneWeights.h"
#include "ReferenceSkeleton.h"

class USkeletalMesh;

namespace DLGearBuild
{
	using UE::AnimationCore::FBoneWeight;

	/** A mesh as plain arrays: what every step reads and writes. Bone indices refer to the BODY's reference skeleton. */
	struct FGeo
	{
		TArray<FVector3f> Pos;                       // per vertex, component space (cm)
		TArray<TArray<FBoneWeight>> Weights;         // per vertex (may be empty for static sources)
		TArray<int32> CornerVert;                    // 3 per triangle
		TArray<FVector2f> CornerUV;                  // 3 per triangle
		TArray<FVector3f> CornerNormal;              // 3 per triangle
		TArray<int32> TriSlot;                       // per triangle: index into SlotNames
		TArray<FName> SlotNames;
		TMap<FName, TArray<FVector3f>> Morphs;       // name -> per vertex delta
		TArray<FVector4f> Color;                     // per vertex, optional: shell part zones (see PaintShell)
		TArray<FVector2f> UV1, UV2;                  // per vertex, optional: shell pattern coordinates (see PaintShell)

		int32 NumVerts() const { return Pos.Num(); }
		int32 NumTris() const { return TriSlot.Num(); }
	};

	/** Reads a static or skeletal mesh description. Morphs (skeletal only) whose names start with one of MorphPrefixes. */
	bool ReadMeshDescription(const FMeshDescription& MD, bool bSkeletal, FGeo& Out, const TArray<FString>& MorphPrefixes);

	/** Per-vertex normals from the triangles (area weighted). */
	void VertexNormals(const FGeo& G, TArray<FVector3f>& Out);

	/** Writes G as a static mesh description (positions, UV0, normals, one polygon group per slot). */
	void WriteStaticMeshDescription(const FGeo& G, FMeshDescription& MD);

	/** Writes G as a skeletal mesh description: geometry, skin weights, morph attributes, and the bones copied from BodyMD. */
	void WriteSkeletalMeshDescription(const FGeo& G, const FMeshDescription& BodyMD, FMeshDescription& MD);

	/** Component-space reference pose of every bone. */
	void ComponentSpaceRefPose(const FReferenceSkeleton& Ref, TArray<FTransform>& Out);

	/** Closest point on triangle ABC to P (Ericson, Real-Time Collision Detection 5.1.5). */
	FVector ClosestPointOnTriangle(const FVector& P, const FVector& A, const FVector& B, const FVector& C, FVector& OutBary);

	/** Uniform grid over a triangle soup for nearest-surface queries. */
	class FTriGrid
	{
	public:
		void Build(const TArray<FVector3f>& InPos, const TArray<int32>& InCornerVert, float InCell = 4.f);
		/** Nearest surface point within MaxDist. Returns triangle index or INDEX_NONE. */
		int32 Nearest(const FVector& P, float MaxDist, FVector& OutPoint, FVector& OutBary, FVector& OutNormal) const;
		/** Signed distance (positive = outside the skin along the triangle normal). */
		float Signed(const FVector& P, float MaxDist, int32* OutTri = nullptr, FVector* OutBary = nullptr) const;
		const TArray<int32>& Corners() const { return CornerVert; }

	private:
		FIntVector Cell(const FVector& P) const
		{
			return FIntVector(FMath::FloorToInt(P.X / CellSize), FMath::FloorToInt(P.Y / CellSize), FMath::FloorToInt(P.Z / CellSize));
		}
		float CellSize = 4.f;
		TArray<FVector3f> Pos;
		TArray<int32> CornerVert;
		TArray<FVector3f> TriNormal;
		TMap<FIntVector, TArray<int32>> Cells;
	};
}
