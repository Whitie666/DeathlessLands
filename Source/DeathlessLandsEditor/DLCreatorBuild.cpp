#include "DLCreatorBuild.h"
#include "AnimationRuntime.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionUtils.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Async/ParallelFor.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Animation/Skeleton.h"
#include "Engine/SubsurfaceProfile.h"
#include "Engine/Texture2D.h"
#include "ImageCore.h"   // clara_underwear: UDIM textures flattened into one plain texture
#include "ImageUtils.h"   // creator_mesh_hair: PNGs from the dump
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionLocalPosition.h"
#include "UObject/UObjectGlobals.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "MeshDescription.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshModel.h"
#include "SkeletalMeshAttributes.h"
#include "UObject/Package.h"
#include "StaticMeshAttributes.h"
#include "Misc/FileHelper.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceConstant.h"
#include "CharacterCreator/DLAppearanceTypes.h"
#include "Engine/DataTable.h"
#include "Gear/DLGearVisualTypes.h"
#include "Loot/DLLootTypes.h"
#include "DLCreatorGrooms.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Animation/MorphTarget.h"   // v7 MeshHairCheck
#include "Materials/MaterialExpressionTime.h"   // v7 hair sway

DEFINE_LOG_CATEGORY_STATIC(LogDLCreatorBuild, Log, All);

namespace
{
	const TCHAR* BodyFolder = TEXT("/Game/CharacterCreator/Bodies");
	const TCHAR* MaterialFolder = TEXT("/Game/CharacterCreator/Materials");
	const TCHAR* HairFolder = TEXT("/Game/CharacterCreator/Hair");

	float Smooth01(float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}

	// Closest point on segment AB.
	FVector3f ClosestOnSegment(const FVector3f& P, const FVector3f& A, const FVector3f& B)
	{
		const FVector3f AB = B - A;
		const float Len2 = AB.SizeSquared();
		const float T = Len2 > KINDA_SMALL_NUMBER ? FMath::Clamp(FVector3f::DotProduct(P - A, AB) / Len2, 0.f, 1.f) : 0.f;
		return A + AB * T;
	}

	// ======================= body analysis =======================

	struct FBody
	{
		const FReferenceSkeleton* Ref = nullptr;
		TArray<FVector3f> BonePos;          // component space, reference pose
		TArray<uint8> BoneGroup;            // see EGroup
		FVector3f Up = FVector3f(0, 0, 1);
		FVector3f Fwd = FVector3f(0, 1, 0);
		FVector3f Left = FVector3f(1, 0, 0);
		bool bOk = false;

		enum EGroup : uint8 { Torso, ArmL, ArmR, LegL, LegR, Neck, Head };

		int32 Bone(const TCHAR* Name) const { return Ref->FindBoneIndex(FName(Name)); }
		FVector3f Pos(const TCHAR* Name) const
		{
			const int32 I = Bone(Name);
			return BonePos.IsValidIndex(I) ? BonePos[I] : FVector3f::ZeroVector;
		}
		bool IsUnder(int32 Index, int32 Ancestor) const
		{
			for (int32 I = Index; I != INDEX_NONE; I = Ref->GetParentIndex(I))
			{
				if (I == Ancestor)
				{
					return true;
				}
			}
			return false;
		}

		void Init(const FReferenceSkeleton& InRef)
		{
			Ref = &InRef;
			const int32 Num = InRef.GetNum();
			BonePos.SetNum(Num);
			BoneGroup.SetNum(Num);
			for (int32 i = 0; i < Num; ++i)
			{
				BonePos[i] = FVector3f(FAnimationRuntime::GetComponentSpaceTransformRefPose(InRef, i).GetLocation());
			}
			const int32 ArmL = Bone(TEXT("upperarm_l")), ArmR = Bone(TEXT("upperarm_r"));
			const int32 LegL = Bone(TEXT("thigh_l")), LegR = Bone(TEXT("thigh_r"));
			const int32 Neck = Bone(TEXT("neck_01")), Head = Bone(TEXT("head"));
			if (ArmL == INDEX_NONE || ArmR == INDEX_NONE || LegL == INDEX_NONE || LegR == INDEX_NONE || Neck == INDEX_NONE || Head == INDEX_NONE)
			{
				return;
			}
			for (int32 i = 0; i < Num; ++i)
			{
				uint8 G = Torso;
				// EGroup:: on purpose: the locals above (bone indices) have the same names.
				if (IsUnder(i, ArmL)) G = EGroup::ArmL;
				else if (IsUnder(i, ArmR)) G = EGroup::ArmR;
				else if (IsUnder(i, LegL)) G = EGroup::LegL;
				else if (IsUnder(i, LegR)) G = EGroup::LegR;
				else if (IsUnder(i, Head)) G = EGroup::Head;
				else if (IsUnder(i, Neck)) G = EGroup::Neck;
				BoneGroup[i] = G;
			}

			// Frame from the skeleton: the left clavicle is on the left, the toes point (roughly) forward.
			FVector3f L = Pos(TEXT("clavicle_l")) - Pos(TEXT("clavicle_r"));
			L.Z = 0.f;
			Left = L.GetSafeNormal();
			Fwd = FVector3f::CrossProduct(Up, Left).GetSafeNormal();
			const FVector3f Toes = Pos(TEXT("ball_l")) - Pos(TEXT("foot_l"));
			if (FVector3f::DotProduct(Toes, Fwd) < 0.f)
			{
				Fwd = -Fwd;
			}
			bOk = !Fwd.IsNearlyZero() && !Left.IsNearlyZero();
		}
	};

	struct FVert
	{
		FVector3f P;
		float Lat = 0.f;      // + = left
		float Fwd = 0.f;      // + = front, relative to the pelvis
		float Z = 0.f;
		float Group[7] = { 0, 0, 0, 0, 0, 0, 0 };
		float Arm() const { return Group[FBody::ArmL] + Group[FBody::ArmR]; }
		float Leg() const { return Group[FBody::LegL] + Group[FBody::LegR]; }
		float HeadW() const { return Group[FBody::Head]; }
		float NeckW() const { return Group[FBody::Neck]; }
		TArray<TPair<int32, float>, TInlineAllocator<8>> Weights;
		float W(int32 Bone) const
		{
			for (const TPair<int32, float>& Pair : Weights)
			{
				if (Pair.Key == Bone)
				{
					return Pair.Value;
				}
			}
			return 0.f;
		}
	};

	// A soft round area (breast, glute, bulge, belly) found from its most prominent vertex.
	struct FBlob
	{
		FVector3f Apex = FVector3f::ZeroVector;
		float ApexLat = 0.f, ApexFwd = 0.f, ApexZ = 0.f;
		float RLat = 10.f, RUp = 10.f, RDown = 10.f, Depth = 14.f;
		float Facing = 1.f;   // +1 = front blob (breast, bulge, belly), -1 = back blob (glute)
		bool bValid = false;

		// Normalised distance from the apex (1 = edge of the blob). Grow > 1 widens the footprint.
		float Dist(const FVert& V, float Grow = 1.f) const
		{
			const float DL = (V.Lat - ApexLat) / (RLat * Grow);
			const float DZ = (V.Z - ApexZ) / ((V.Z > ApexZ ? RUp : RDown) * Grow);
			const float Behind = FMath::Max(0.f, (ApexFwd - V.Fwd) * Facing); // how far inside the body from the apex
			const float DF = Behind / (Depth * Grow);
			return FMath::Sqrt(DL * DL + DZ * DZ + DF * DF);
		}

		float Falloff(const FVert& V) const
		{
			return bValid ? Smooth01(1.f - Dist(V)) : 0.f;
		}

		// Dome profile: flat-ish top, soft edge. Inflates like a sphere instead of a peak (no cones).
		float Dome(const FVert& V, float Grow) const
		{
			if (!bValid)
			{
				return 0.f;
			}
			const float D = Dist(V, Grow);
			return D < 1.f ? FMath::Pow(1.f - D * D, 1.6f) : 0.f;
		}
	};

	// Centre of the head: middle of the box around the vertices that move only with the head.
	FVector3f HeadEllipsoidCenter(const TArray<FVert>& Verts, const FVector3f& Fallback, FVector3f* OutRadii = nullptr)
	{
		FBox3f Box(ForceInit);
		for (const FVert& V : Verts)
		{
			if (V.HeadW() > 0.95f)
			{
				Box += V.P;
			}
		}
		if (!Box.IsValid)
		{
			return Fallback;
		}
		if (OutRadii)
		{
			*OutRadii = Box.GetExtent();
		}
		return Box.GetCenter();
	}

	struct FMorphSet
	{
		TMap<FName, TArray<FVector3f>> Deltas;
		int32 NumVerts = 0;
		TArray<FVector3f>& Get(FName Name)
		{
			TArray<FVector3f>* Found = Deltas.Find(Name);
			if (!Found)
			{
				Found = &Deltas.Add(Name);
				Found->Init(FVector3f::ZeroVector, NumVerts);
			}
			return *Found;
		}
		// The applying code drives positive slider values into Name and negative ones into Name_Neg.
		void Add(const TCHAR* Name, int32 Index, const FVector3f& Pos, const FVector3f& Neg)
		{
			if (!Pos.IsNearlyZero(1e-4f)) { Get(FName(Name))[Index] += Pos; }
			if (!Neg.IsNearlyZero(1e-4f)) { Get(FName(FString(Name) + TEXT("_Neg")))[Index] += Neg; }
		}
	};

	// ======================= hair pieces =======================
	// Made here from simple maths on the head's shape (no outside tools): each piece is a set of strand clumps
	// (flattened tapered tubes) built in head space, then moved into the piece's own frame
	// (root at the origin, growing along +Z) so the game can lengthen and turn it.

	struct FHeadInfo
	{
		FVector3f HeadBone = FVector3f::ZeroVector;
		FVector3f Center = FVector3f::ZeroVector;   // mesh space
		FVector3f Radii = FVector3f(9.f, 11.f, 12.f); // side, front-back, up (half extents)
		FVector3f Left = FVector3f(1, 0, 0), Fwd = FVector3f(0, 1, 0), Up = FVector3f(0, 0, 1);
		bool bValid = false;
	};
	FHeadInfo GHead[2]; // 0 = female, 1 = male

	struct FHairMesh
	{
		TArray<FVector3f> Pos;
		TArray<FVector2f> UV;
		TArray<int32> Tris;

		// One strand clump: a flattened tube (wide across the head, thin away from it) that tapers to the tip and
		// waves a little, so hair reads as locks with volume instead of flat cards.
		void Ribbon(const TArray<FVector3f>& Path, const TArray<FVector3f>& Normals, TFunctionRef<float(float)> Width, float StrandsPerCm = 1.6f)
		{
			const int32 N = Path.Num();
			if (N < 2)
			{
				return;
			}
			constexpr int32 Sides = 6;
			float Total = 0.f;
			for (int32 i = 1; i < N; ++i) { Total += (Path[i] - Path[i - 1]).Size(); }
			const float Phase = (float)(Pos.Num() % 97) * 0.37f; // varies per clump, deterministic
			float Along = 0.f;
			const int32 Base = Pos.Num();
			for (int32 i = 0; i < N; ++i)
			{
				if (i > 0) { Along += (Path[i] - Path[i - 1]).Size(); }
				const float T = Total > 0.f ? Along / Total : 0.f;
				const FVector3f Tangent = (Path[FMath::Min(i + 1, N - 1)] - Path[FMath::Max(i - 1, 0)]).GetSafeNormal();
				const FVector3f Side = FVector3f::CrossProduct(Normals[i], Tangent).GetSafeNormal();
				const float W = Width(T);
				const float Strands = FMath::Max(1.f, FMath::RoundToFloat(W * StrandsPerCm));
				const float Wave = FMath::Sin(Along * 0.45f + Phase) * FMath::Min(T * 3.f, 1.f) * W * 0.18f;
				const FVector3f Center = Path[i] + Side * Wave + Normals[i] * (W * 0.12f);
				for (int32 s = 0; s <= Sides; ++s)
				{
					const float Ang = 2.f * PI * s / Sides;
					Pos.Add(Center + Side * (FMath::Cos(Ang) * W * 0.5f) + Normals[i] * (FMath::Sin(Ang) * W * 0.2f));
					UV.Add(FVector2f(Strands * (float)s / Sides, T));
				}
			}
			for (int32 i = 0; i < N - 1; ++i)
			{
				for (int32 s = 0; s < Sides; ++s)
				{
					const int32 A = Base + i * (Sides + 1) + s, B = A + 1, C = A + (Sides + 1), D = C + 1;
					Tris.Append({ A, C, B, B, C, D });
				}
			}
		}

		// Squashed sphere (braid bead).
		void Bead(const FVector3f& Center, const FVector3f& Axis, const FVector3f& SideAxis, float Radius, float Length)
		{
			const int32 Rings = 5, Segs = 8;
			const FVector3f A = Axis.GetSafeNormal();
			const FVector3f S = SideAxis.GetSafeNormal();
			const FVector3f T = FVector3f::CrossProduct(A, S);
			const int32 Base = Pos.Num();
			for (int32 r = 0; r <= Rings; ++r)
			{
				const float Phi = PI * r / Rings;
				for (int32 s = 0; s <= Segs; ++s)
				{
					const float Th = 2.f * PI * s / Segs;
					const FVector3f P = Center + A * (FMath::Cos(Phi) * Length * 0.5f)
						+ (S * FMath::Cos(Th) * 1.15f + T * FMath::Sin(Th) * 0.8f) * (FMath::Sin(Phi) * Radius);
					Pos.Add(P);
					UV.Add(FVector2f(s * 1.5f, (float)r / Rings));
				}
			}
			for (int32 r = 0; r < Rings; ++r)
			{
				for (int32 s = 0; s < Segs; ++s)
				{
					const int32 A0 = Base + r * (Segs + 1) + s, B0 = A0 + 1, C0 = A0 + (Segs + 1), D0 = C0 + 1;
					Tris.Append({ A0, B0, C0, B0, D0, C0 });
				}
			}
		}
	};

	struct FHairBuilder
	{
		FHeadInfo H;

		// Point on the head surface. Azimuth 0 = front, +90 = left side. Elevation +90 = top.
		FVector3f Dir(float AzDeg, float ElDeg) const
		{
			const float A = FMath::DegreesToRadians(AzDeg), E = FMath::DegreesToRadians(ElDeg);
			return H.Left * (FMath::Cos(E) * FMath::Sin(A)) + H.Fwd * (FMath::Cos(E) * FMath::Cos(A)) + H.Up * FMath::Sin(E);
		}
		FVector3f ToLocal(const FVector3f& P) const
		{
			const FVector3f D = P - H.Center;
			return FVector3f(FVector3f::DotProduct(D, H.Left), FVector3f::DotProduct(D, H.Fwd), FVector3f::DotProduct(D, H.Up));
		}
		FVector3f FromLocal(const FVector3f& L) const
		{
			return H.Center + H.Left * L.X + H.Fwd * L.Y + H.Up * L.Z;
		}
		float Ellip(const FVector3f& P) const // < 1 inside
		{
			const FVector3f L = ToLocal(P);
			return FMath::Square(L.X / H.Radii.X) + FMath::Square(L.Y / H.Radii.Y) + FMath::Square(L.Z / H.Radii.Z);
		}
		FVector3f SurfaceNormal(const FVector3f& P) const
		{
			const FVector3f L = ToLocal(P);
			const FVector3f G(L.X / FMath::Square(H.Radii.X), L.Y / FMath::Square(H.Radii.Y), L.Z / FMath::Square(H.Radii.Z));
			return (H.Left * G.X + H.Fwd * G.Y + H.Up * G.Z).GetSafeNormal();
		}
		FVector3f Surface(float AzDeg, float ElDeg, float OffsetCm = 0.f) const
		{
			const FVector3f D = Dir(AzDeg, ElDeg);
			const FVector3f L(FVector3f::DotProduct(D, H.Left) * H.Radii.X, FVector3f::DotProduct(D, H.Fwd) * H.Radii.Y, FVector3f::DotProduct(D, H.Up) * H.Radii.Z);
			const FVector3f P = FromLocal(L);
			return P + SurfaceNormal(P) * OffsetCm;
		}
		// Pushes a point out of the (slightly grown) head.
		FVector3f KeepOutside(const FVector3f& P, float OffsetCm) const
		{
			FVector3f Q = P;
			for (int32 i = 0; i < 6; ++i)
			{
				const float Grow = 1.f + OffsetCm / H.Radii.GetMin();
				const float E = Ellip(Q);
				if (E >= Grow * Grow)
				{
					break;
				}
				Q += SurfaceNormal(Q) * (Grow - FMath::Sqrt(FMath::Max(E, 0.f))) * H.Radii.GetMin();
			}
			return Q;
		}
		// Hair that starts at a point and falls with gravity over the head.
		void Fall(FVector3f Start, FVector3f Dir0, float Length, float OffsetCm, TArray<FVector3f>& OutPath, TArray<FVector3f>& OutNormals, float Gravity = 0.18f) const
		{
			const int32 Steps = FMath::Clamp(FMath::CeilToInt(Length / 1.5f), 3, 40);
			const float Step = Length / Steps;
			FVector3f P = Start, D = Dir0.GetSafeNormal();
			OutPath.Add(P);
			OutNormals.Add(SurfaceNormal(P));
			for (int32 i = 0; i < Steps; ++i)
			{
				D = (D + (-H.Up) * Gravity).GetSafeNormal();
				P = KeepOutside(P + D * Step, OffsetCm);
				D = (P - OutPath.Last()).GetSafeNormal();
				OutPath.Add(P);
				// Ribbon faces away from the head while near it, then away from the body's centre line.
				FVector3f Nrm = SurfaceNormal(P);
				Nrm = (Nrm - D * FVector3f::DotProduct(Nrm, D)).GetSafeNormal();
				OutNormals.Add(Nrm.IsNearlyZero() ? OutNormals.Last() : Nrm);
			}
		}
		// Path along the head surface between two directions (great-circle-ish, by interpolating angles).
		void Arc(float Az0, float El0, float Az1, float El1, float Off0, float Off1, int32 Steps, TArray<FVector3f>& OutPath, TArray<FVector3f>& OutNormals) const
		{
			for (int32 i = 0; i <= Steps; ++i)
			{
				const float T = (float)i / Steps;
				const FVector3f P = Surface(FMath::Lerp(Az0, Az1, T), FMath::Lerp(El0, El1, T), FMath::Lerp(Off0, Off1, T));
				OutPath.Add(P);
				OutNormals.Add(SurfaceNormal(P));
			}
		}
	};

	struct FPieceResult
	{
		EDLHairPart Part;
		FVector3f Root;    // mesh space
		FQuat4f Frame;     // piece +Z = growth
		float Length;
		FHairMesh Mesh;
	};

	FQuat4f FrameFromGrowth(const FVector3f& Growth, const FVector3f& Hint)
	{
		const FVector3f Z = Growth.GetSafeNormal();
		FVector3f X = (Hint - Z * FVector3f::DotProduct(Hint, Z)).GetSafeNormal();
		if (X.IsNearlyZero())
		{
			X = FVector3f(1, 0, 0);
		}
		const FVector3f Y = FVector3f::CrossProduct(Z, X);
		return FQuat4f(FMatrix44f(X, Y, Z, FVector3f::ZeroVector));
	}

	TArray<FPieceResult> BuildHairPieces(const FHeadInfo& Head)
	{
		FHairBuilder B;
		B.H = Head;
		const FVector3f Up = Head.Up, Fwd = Head.Fwd, Left = Head.Left;
		TArray<FPieceResult> Out;
		auto Begin = [&](EDLHairPart Part, const FVector3f& Root, const FVector3f& Growth, float Length) -> FPieceResult&
		{
			FPieceResult& R = Out.AddDefaulted_GetRef();
			R.Part = Part;
			R.Root = Root;
			R.Frame = FrameFromGrowth(Growth, Left);
			R.Length = Length;
			return R;
		};
		auto HairlineEl = [](float Az) { return -6.f + 41.f * FMath::Cos(FMath::DegreesToRadians(Az)); };

		// Cap: close cover from the crown down to the hairline.
		{
			FPieceResult& R = Begin(EDLHairPart::Cap, B.Surface(0.f, 90.f), Up, Head.Radii.Z);
			const int32 N = 60;
			for (int32 k = 0; k < N; ++k)
			{
				const float Az = 360.f * k / N - 180.f;
				TArray<FVector3f> P, Nm;
				B.Arc(Az, 89.f, Az, HairlineEl(Az), 0.35f, 0.25f, 12, P, Nm);
				const float Circ = 2.f * PI * Head.Radii.X / N;
				R.Mesh.Ribbon(P, Nm, [Circ](float T) { return Circ * (0.3f + 1.6f * FMath::Sin(T * PI * 0.5f + 0.25f)); });
			}
		}
		// Top: thick volume on the crown.
		{
			FPieceResult& R = Begin(EDLHairPart::Top, B.Surface(0.f, 90.f, 1.f), Up, 4.f);
			const int32 N = 30;
			for (int32 k = 0; k < N; ++k)
			{
				const float Az = 360.f * k / N - 180.f + 4.f;
				const float EndEl = FMath::Max(HairlineEl(Az) + 12.f, 20.f);
				TArray<FVector3f> P, Nm;
				for (int32 i = 0; i <= 10; ++i)
				{
					const float T = i / 10.f;
					const FVector3f Q = B.Surface(Az, FMath::Lerp(88.f, EndEl, T), 0.6f + 1.8f * FMath::Sin(T * PI));
					P.Add(Q);
					Nm.Add(B.SurfaceNormal(Q));
				}
				R.Mesh.Ribbon(P, Nm, [](float T) { return 2.6f + 1.6f * FMath::Sin(T * PI); });
			}
		}
		// Fringe: falls over the forehead.
		{
			const FVector3f Root = B.Surface(0.f, 50.f, 0.8f);
			FPieceResult& R = Begin(EDLHairPart::Fringe, Root, (-Up * 0.75f + Fwd * 0.65f), 11.f);
			for (int32 k = 0; k < 13; ++k)
			{
				const float Az = FMath::Lerp(-48.f, 48.f, k / 12.f);
				TArray<FVector3f> P, Nm;
				B.Fall(B.Surface(Az, 52.f, 0.9f), (-Up * 0.6f + Fwd * 0.8f), 11.f - FMath::Abs(Az) * 0.06f, 0.9f, P, Nm, 0.08f);
				R.Mesh.Ribbon(P, Nm, [](float T) { return 2.4f * (1.f - 0.6f * T); });
			}
		}
		// Side locks and back: long hair falling from the head.
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float Sign = Side == 0 ? 1.f : -1.f;
			FPieceResult& R = Begin(Side == 0 ? EDLHairPart::SideLeft : EDLHairPart::SideRight, B.Surface(90.f * Sign, 30.f, 0.8f), -Up, 24.f);
			for (int32 Layer = 0; Layer < 2; ++Layer)
			{
				const int32 Count = Layer == 0 ? 9 : 7;
				for (int32 k = 0; k < Count; ++k)
				{
					const float Az = Sign * FMath::Lerp(55.f + Layer * 4.f, 118.f - Layer * 4.f, k / (float)(Count - 1));
					const float Off = Layer == 0 ? 0.8f : 1.7f;
					TArray<FVector3f> P, Nm;
					B.Fall(B.Surface(Az, 32.f + Layer * 6.f, Off), -Up + Left * Sign * 0.2f, Layer == 0 ? 24.f : 21.f, Off + 0.1f, P, Nm);
					R.Mesh.Ribbon(P, Nm, [](float T) { return 3.0f * (1.f - 0.55f * T); });
				}
			}
		}
		{
			FPieceResult& R = Begin(EDLHairPart::Back, B.Surface(180.f, 30.f, 0.8f), -Up, 32.f);
			// Two layers: an inner one close to the head and an outer one a little shorter, offset half a lock.
			for (int32 Layer = 0; Layer < 2; ++Layer)
			{
				const int32 Count = Layer == 0 ? 20 : 17;
				for (int32 k = 0; k < Count; ++k)
				{
					const float Az = FMath::Lerp(112.f + Layer * 4.f, 248.f - Layer * 4.f, k / (float)(Count - 1));
					const float Off = Layer == 0 ? 0.9f : 1.9f;
					TArray<FVector3f> P, Nm;
					B.Fall(B.Surface(Az, 36.f + Layer * 6.f, Off), -Up - Fwd * 0.2f, (32.f - FMath::Abs(Az - 180.f) * 0.08f) * (Layer == 0 ? 1.f : 0.88f), Off + 0.1f, P, Nm);
					R.Mesh.Ribbon(P, Nm, [Layer](float T) { return (Layer == 0 ? 3.6f : 3.2f) * (1.f - 0.5f * T); });
				}
			}
		}
		// Ponytail: tied at the back of the head.
		{
			const FVector3f Tie = B.Surface(180.f, 22.f, 1.0f);
			const FVector3f Growth = (-Up * 0.85f - Fwd * 0.5f).GetSafeNormal();
			FPieceResult& R = Begin(EDLHairPart::Ponytail, Tie, Growth, 30.f);
			for (int32 k = 0; k < 14; ++k)
			{
				const float Ang = 2.f * PI * k / 14;
				const FVector3f Off = (Left * FMath::Cos(Ang) + Up * FMath::Sin(Ang) * 0.7f);
				TArray<FVector3f> P, Nm;
				for (int32 i = 0; i <= 18; ++i)
				{
					const float T = i / 18.f;
					const float Spread = (1.4f + 2.4f * FMath::Sin(FMath::Min(T * 1.6f, 1.f) * PI * 0.5f)) * (1.f - 0.65f * T * T);
					const FVector3f Center = Tie - Fwd * (3.5f * FMath::Sin(T * PI * 0.5f)) - Up * (30.f * T) + (-Fwd) * (2.f * T);
					P.Add(Center + Off * Spread);
					Nm.Add(Off.GetSafeNormal());
				}
				R.Mesh.Ribbon(P, Nm, [](float T) { return 2.2f * (1.f - 0.6f * T); });
			}
		}
		// Bun.
		{
			const FVector3f Base = B.Surface(180.f, 48.f, 0.5f);
			const FVector3f OutDir = B.SurfaceNormal(Base);
			const FVector3f Center = Base + OutDir * 3.8f;
			FPieceResult& R = Begin(EDLHairPart::Bun, Base, OutDir, 7.6f);
			for (int32 k = 0; k < 10; ++k)
			{
				const FVector3f Axis = FQuat4f(OutDir, PI * k / 10).RotateVector(FVector3f::CrossProduct(OutDir, Left).GetSafeNormal());
				TArray<FVector3f> P, Nm;
				for (int32 i = 0; i <= 16; ++i)
				{
					const float Ang = 2.f * PI * i / 16;
					const FVector3f D = FQuat4f(Axis, Ang).RotateVector(OutDir);
					P.Add(Center + D * 4.f);
					Nm.Add(D);
				}
				R.Mesh.Ribbon(P, Nm, [](float) { return 2.6f; });
			}
		}
		// Braids: chains of beads.
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const float Sign = Side == 0 ? 1.f : -1.f;
			const FVector3f Start = B.Surface(118.f * Sign, -2.f, 1.2f);
			FPieceResult& R = Begin(Side == 0 ? EDLHairPart::BraidLeft : EDLHairPart::BraidRight, Start, -Up, 34.f);
			TArray<FVector3f> P, Nm;
			B.Fall(Start, -Up + Left * Sign * 0.1f, 34.f, 1.6f, P, Nm, 0.3f);
			float Along = 0.f, Next = 0.f;
			int32 Bead = 0;
			for (int32 i = 1; i < P.Num(); ++i)
			{
				const FVector3f Seg = P[i] - P[i - 1];
				const float Len = Seg.Size();
				while (Next <= Along + Len && Len > 0.f)
				{
					const float T = (Next - Along) / Len;
					const float Total = 34.f;
					const float Radius = FMath::Lerp(1.6f, 0.8f, Next / Total);
					const FVector3f Axis = Seg / Len;
					const FVector3f SideAxis = FQuat4f(Axis, (Bead % 2 == 0 ? 0.45f : -0.45f)).RotateVector(Nm[i]);
					R.Mesh.Bead(P[i - 1] + Seg * T, Axis, SideAxis, Radius, Radius * 2.2f);
					Next += Radius * 1.5f;
					++Bead;
				}
				Along += Len;
			}
		}
		// Mohawk: standing ribbons along the middle of the head.
		{
			FPieceResult& R = Begin(EDLHairPart::Mohawk, B.Surface(0.f, 90.f), Up, 8.f);
			for (int32 k = 0; k < 26; ++k)
			{
				const float T = k / 25.f;
				const float El = FMath::Lerp(40.f, 180.f + 15.f, T); // over the top to the back
				const float Az = El > 90.f ? 180.f : 0.f;
				const float E = El > 90.f ? 180.f - El : El;
				const FVector3f Root = B.Surface(Az, E, 0.2f);
				const FVector3f Normal = B.SurfaceNormal(Root);
				const float Height = 3.f + 6.f * FMath::Sin(T * PI);
				TArray<FVector3f> P = { Root, Root + Normal * Height * 0.5f - Fwd * 0.8f, Root + Normal * Height - Fwd * 2.f };
				TArray<FVector3f> Nm = { Left, Left, Left };
				R.Mesh.Ribbon(P, Nm, [](float U) { return 3.2f * (1.f - 0.8f * U); });
			}
		}
		// Beard and mustache: on the lower front of the head.
		{
			const FVector3f Chin = B.Surface(0.f, -40.f, 0.5f);
			FPieceResult& R = Begin(EDLHairPart::Beard, Chin, -Up, 8.f);
			for (int32 k = 0; k < 15; ++k)
			{
				const float Az = FMath::Lerp(-78.f, 78.f, k / 14.f);
				TArray<FVector3f> P, Nm;
				B.Fall(B.Surface(Az, -18.f - 8.f * FMath::Cos(FMath::DegreesToRadians(Az)), 0.5f), -Up + Fwd * 0.3f, 8.f + 4.f * FMath::Cos(FMath::DegreesToRadians(Az)), 0.6f, P, Nm, 0.1f);
				R.Mesh.Ribbon(P, Nm, [](float T) { return 2.6f * (1.f - 0.5f * T); });
			}
		}
		{
			const FVector3f Lip = B.Surface(0.f, -22.f, 1.0f);
			FPieceResult& R = Begin(EDLHairPart::Mustache, Lip, -Up, 5.f);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const float Sign = Side == 0 ? 1.f : -1.f;
				for (int32 k = 0; k < 2; ++k)
				{
					TArray<FVector3f> P, Nm;
					B.Fall(B.Surface(Sign * (6.f + 12.f * k), -21.f - 2.f * k, 1.0f), Left * Sign + (-Up) * 0.4f, 6.f, 1.0f, P, Nm, 0.2f);
					R.Mesh.Ribbon(P, Nm, [](float T) { return 1.8f * (1.f - 0.6f * T); });
				}
			}
		}
		return Out;
	}

	UStaticMesh* WriteHairMesh(const FPieceResult& Piece, const TCHAR* AssetName, UMaterialInterface* Material)
	{
		const FString PackagePath = FString(HairFolder) / AssetName;
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *(PackagePath + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Mesh = NewObject<UStaticMesh>(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Mesh);
		}
		Mesh->PreEditChange(nullptr);

		// Head space -> piece space.
		const FQuat4f Inv = Piece.Frame.Inverse();
		FMeshDescription MD;
		FStaticMeshAttributes Attr(MD);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		const FPolygonGroupID Group = MD.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Hair");
		TArray<FVertexID> Vids;
		for (const FVector3f& P : Piece.Mesh.Pos)
		{
			const FVertexID V = MD.CreateVertex();
			Positions[V] = Inv.RotateVector(P - Piece.Root);
			Vids.Add(V);
		}
		for (int32 t = 0; t + 2 < Piece.Mesh.Tris.Num(); t += 3)
		{
			TArray<FVertexInstanceID, TInlineAllocator<3>> Inst;
			for (int32 c = 0; c < 3; ++c)
			{
				const int32 Index = Piece.Mesh.Tris[t + c];
				const FVertexInstanceID VI = MD.CreateVertexInstance(Vids[Index]);
				UVs.Set(VI, 0, Piece.Mesh.UV[Index]);
				Inst.Add(VI);
			}
			MD.CreateTriangle(Group, Inst);
		}

		Mesh->GetStaticMaterials().Reset();
		Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, TEXT("Hair"), TEXT("Hair")));
		Mesh->SetNumSourceModels(1);
		FStaticMeshSourceModel& Source = Mesh->GetSourceModel(0);
		Source.BuildSettings.bRecomputeNormals = true;
		Source.BuildSettings.bRecomputeTangents = true;
		Source.BuildSettings.bGenerateLightmapUVs = false;
		Source.BuildSettings.bBuildReversedIndexBuffer = false;
		Mesh->CreateMeshDescription(0, MoveTemp(MD));
		Mesh->CommitMeshDescription(0);
		Mesh->bGenerateMeshDistanceField = false;
		Mesh->SetLightMapResolution(4);
		Mesh->Build(true);
		Mesh->PostEditChange();
		return Mesh;
	}

	// Writes the hair layout the game reads (Source/DeathlessLands/CharacterCreator/DLHairLayout.inl).
	bool WriteHairLayout(const TArray<FPieceResult>& Pieces)
	{
		const FHeadInfo& F = GHead[0];
		const FHeadInfo& M = GHead[1].bValid ? GHead[1] : GHead[0];
		const FVector3f MaleScale(M.Radii.X / F.Radii.X, M.Radii.Y / F.Radii.Y, M.Radii.Z / F.Radii.Z);
		auto V = [](const FVector3f& P) { return FString::Printf(TEXT("FVector(%.3ff, %.3ff, %.3ff)"), P.X, P.Y, P.Z); };

		FString Text;
		Text += TEXT("// GENERATED by the DLCreatorBuild commandlet (-run=DLCreatorBuild -Hair) - do not edit by hand.\n");
		Text += TEXT("// Mesh space of the female body (Z up, face towards +Y), relative to the head bone.\n");
		Text += FString::Printf(TEXT("static const FVector GHeadCenter[2] = { %s, %s };\n"), *V(F.Center - F.HeadBone), *V(M.Center - M.HeadBone));
		Text += FString::Printf(TEXT("static const FVector GHeadScale[2] = { FVector(1.f, 1.f, 1.f), %s };\n"), *V(MaleScale));
		Text += TEXT("static const DLHair::FPartFrame GFrames[] =\n{\n");
		for (const FPieceResult& P : Pieces)
		{
			const FRotator R = FRotator(FQuat(P.Frame));
			const UEnum* Enum = StaticEnum<EDLHairPart>();
			Text += FString::Printf(TEXT("\t{ EDLHairPart::%s, %s, FRotator(%.3ff, %.3ff, %.3ff), %.2ff },\n"),
				*Enum->GetNameStringByValue((int64)P.Part), *V(P.Root - F.HeadBone), R.Pitch, R.Yaw, R.Roll, P.Length);
		}
		Text += TEXT("};\n");
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::GameSourceDir() / TEXT("DeathlessLands/CharacterCreator/DLHairLayout.inl"));
		FString Old;
		FFileHelper::LoadFileToString(Old, *Path);
		if (Old == Text)
		{
			UE_LOG(LogDLCreatorBuild, Display, TEXT("Hair layout unchanged: %s"), *Path);
			return true;
		}
		const bool bOk = FFileHelper::SaveStringToFile(Text, *Path);
		UE_LOG(LogDLCreatorBuild, Display, TEXT("Hair layout written (rebuild the game module): %s ok=%d"), *Path, bOk ? 1 : 0);
		return bOk;
	}

	// ======================= morph generation =======================

	// ======================= MetaHuman baked morphs =======================
	// Tools/creator/mh_export.py exports the MetaHuman body once per slider (+ and -) from MetaHuman Creator's
	// measurement model. Same topology as the base, so a slider morph is simply variant minus base, vertex by vertex.
	const TCHAR* GBakeSex = nullptr; // "Female" / "Male" while building a MetaHuman body, else null
	float GCollarZ = -1.f;           // lowest point of the MetaHuman head mesh (its neck edge), or < 0
	const TCHAR* const GBakedSliders[] = { TEXT("Weight"), TEXT("Muscle"), TEXT("Shoulders"), TEXT("Chest"), TEXT("ChestSpacing"),
		TEXT("Waist"), TEXT("Hips"), TEXT("Butt"), TEXT("Thighs"), TEXT("Neck") };

	FString ExportPath(const TCHAR* Sex, const FString& Variant, const TCHAR* Part)
	{
		const FString Name = FString::Printf(TEXT("MHC_DL_%s_%s"), Sex, Part);
		return FString::Printf(TEXT("/Game/CharacterCreator/MetaHuman/Export/%s/%s/%s.%s"), Sex, *Variant, *Name, *Name);
	}

	int32 InjectBakedMorphs(int32 LOD, const TArray<FVertexID>& Ids, const TVertexAttributesConstRef<FVector3f>& BasePositions, struct FMorphSet& Set, bool bDump);

	bool BuildMorphs(USkeletalMesh* Mesh, bool bFemale, bool bDump)
	{
		FBody Body;
		Body.Init(Mesh->GetRefSkeleton());
		if (!Body.bOk)
		{
			UE_LOG(LogDLCreatorBuild, Error, TEXT("%s: skeleton is not the UE5 mannequin layout"), *Mesh->GetName());
			return false;
		}
		const FVector3f Up = Body.Up, Fwd = Body.Fwd, Left = Body.Left;
		const FVector3f Pelvis = Body.Pos(TEXT("pelvis"));
		auto LatOf = [&](const FVector3f& P) { return FVector3f::DotProduct(P - Pelvis, Left); };
		auto FwdOf = [&](const FVector3f& P) { return FVector3f::DotProduct(P - Pelvis, Fwd); };

		const FVector3f S1 = Body.Pos(TEXT("spine_01")), S2 = Body.Pos(TEXT("spine_02")), S3 = Body.Pos(TEXT("spine_03"));
		const FVector3f S4 = Body.Pos(TEXT("spine_04")), S5 = Body.Pos(TEXT("spine_05"));
		const FVector3f N1 = Body.Pos(TEXT("neck_01")), Head = Body.Pos(TEXT("head"));
		const FVector3f ClavL = Body.Pos(TEXT("clavicle_l")), ClavR = Body.Pos(TEXT("clavicle_r"));
		const FVector3f UpArmL = Body.Pos(TEXT("upperarm_l")), UpArmR = Body.Pos(TEXT("upperarm_r"));
		const FVector3f LoArmL = Body.Pos(TEXT("lowerarm_l")), LoArmR = Body.Pos(TEXT("lowerarm_r"));
		const FVector3f HandL = Body.Pos(TEXT("hand_l")), HandR = Body.Pos(TEXT("hand_r"));
		const FVector3f ThighL = Body.Pos(TEXT("thigh_l")), ThighR = Body.Pos(TEXT("thigh_r"));
		const FVector3f CalfL = Body.Pos(TEXT("calf_l")), CalfR = Body.Pos(TEXT("calf_r"));
		const FVector3f FootL = Body.Pos(TEXT("foot_l")), FootR = Body.Pos(TEXT("foot_r"));
		const float ShoulderLat = FMath::Abs(LatOf(UpArmL));
		const float HipLat = FMath::Abs(LatOf(ThighL)) + 9.f;
		const float FootLatL = LatOf(FootL), FootLatR = LatOf(FootR);

		// Hands and feet: which bones belong to them (the bone and everything under it), for DL_HandSize / DL_FootWidth.
		enum EExtremity : uint8 { NoExtremity, HandLeft, HandRight, FootLeft, FootRight };
		TArray<uint8> Extremity;
		Extremity.Init(NoExtremity, Body.BonePos.Num());
		{
			const TPair<const TCHAR*, uint8> Roots[] = { { TEXT("hand_l"), HandLeft }, { TEXT("hand_r"), HandRight }, { TEXT("foot_l"), FootLeft }, { TEXT("foot_r"), FootRight } };
			for (const TPair<const TCHAR*, uint8>& Root : Roots)
			{
				const int32 RootBone = Body.Bone(Root.Key);
				for (int32 b = 0; RootBone != INDEX_NONE && b < Extremity.Num(); ++b)
				{
					if (Body.IsUnder(b, RootBone))
					{
						Extremity[b] = Root.Value;
					}
				}
			}
		}

		if (bDump)
		{
			UE_LOG(LogDLCreatorBuild, Display, TEXT("%s frame: Fwd=%s Left=%s"), *Mesh->GetName(), *Fwd.ToString(), *Left.ToString());
			for (const TCHAR* Name : { TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05"), TEXT("neck_01"), TEXT("head"), TEXT("clavicle_l"),
				TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l") })
			{
				const FVector3f P = Body.Pos(Name);
				UE_LOG(LogDLCreatorBuild, Display, TEXT("  bone %-12s %s  lat %.1f fwd %.1f"), Name, *P.ToString(), LatOf(P), FwdOf(P));
			}
		}

		FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		const int32 NumLODs = Model ? Model->LODModels.Num() : 0;
		int32 BuiltLODs = 0;
		for (int32 LOD = 0; LOD < NumLODs; ++LOD)
		{
			if (!Mesh->HasMeshDescription(LOD) || Mesh->IsReductionActive(LOD))
			{
				continue;
			}
			FMeshDescription* MD = Mesh->GetMeshDescription(LOD);
			if (!MD)
			{
				continue;
			}
			FSkeletalMeshAttributes Attributes(*MD);
			const TVertexAttributesConstRef<FVector3f> Positions = MD->GetVertexPositions();
			const FSkeletalMeshConstAttributes ConstAttributes(*MD);
			const FSkinWeightsVertexAttributesConstRef SkinWeights = ConstAttributes.GetVertexSkinWeights();

			// Gather vertices.
			TArray<FVertexID> Ids;
			TArray<FVert> Verts;
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				FVert V;
				V.P = Positions[Id];
				V.Lat = LatOf(V.P);
				V.Fwd = FwdOf(V.P);
				V.Z = V.P.Z;
				const FVertexBoneWeightsConst BoneWeights = SkinWeights.Get(Id);
				for (const UE::AnimationCore::FBoneWeight BW : BoneWeights)
				{
					const int32 BoneIndex = BW.GetBoneIndex();
					const float W = BW.GetWeight();
					V.Weights.Add(TPair<int32, float>(BoneIndex, W));
					if (Body.BoneGroup.IsValidIndex(BoneIndex))
					{
						V.Group[Body.BoneGroup[BoneIndex]] += W;
					}
				}
				Ids.Add(Id);
				Verts.Add(V);
			}

			// ---------- find the soft areas ----------
			const float TorsoFwdAtChest = FwdOf(S5);
			auto FindApex = [&](FBlob& Blob, TFunctionRef<bool(const FVert&)> Filter, bool bMax)
			{
				float Best = bMax ? -1e9f : 1e9f;
				for (const FVert& V : Verts)
				{
					if (!Filter(V))
					{
						continue;
					}
					if ((bMax && V.Fwd > Best) || (!bMax && V.Fwd < Best))
					{
						Best = V.Fwd;
						Blob.Apex = V.P;
						Blob.ApexLat = V.Lat;
						Blob.ApexFwd = V.Fwd;
						Blob.ApexZ = V.Z;
						Blob.bValid = true;
					}
				}
			};

			const float ChestLow = S3.Z, ChestHigh = S5.Z + 0.25f * (N1.Z - S5.Z);
			FBlob Breast[2];
			auto FindBreasts = [&]()
			{
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const float Sign = Side == 0 ? 1.f : -1.f;
				FindApex(Breast[Side], [&](const FVert& V)
				{
					const float L = V.Lat * Sign;
					return V.Arm() < 0.25f && V.HeadW() < 0.05f && V.Leg() < 0.2f && L > 4.f && L < ShoulderLat * 0.8f && V.Z > ChestLow && V.Z < ChestHigh;
				}, true);
				FBlob& B = Breast[Side];
				B.RLat = bFemale ? 10.5f : 11.f;
				B.RUp = bFemale ? 11.f : 9.f;
				B.RDown = bFemale ? 10.f : 8.f;
				B.Depth = bFemale ? 13.f : 9.f;
				B.Facing = 1.f;
			}

			// The two sides are mirror images.
			if (Breast[0].bValid && Breast[1].bValid)
			{
				const float Lat = 0.5f * (FMath::Abs(Breast[0].ApexLat) + FMath::Abs(Breast[1].ApexLat));
				const float Fw = 0.5f * (Breast[0].ApexFwd + Breast[1].ApexFwd);
				const float Zz = 0.5f * (Breast[0].ApexZ + Breast[1].ApexZ);
				for (int32 Side = 0; Side < 2; ++Side)
				{
					FBlob& B = Breast[Side];
					B.ApexLat = Side == 0 ? Lat : -Lat;
					B.ApexFwd = Fw;
					B.ApexZ = Zz;
					B.Apex = Pelvis + Left * B.ApexLat + Fwd * Fw + Up * (Zz - Pelvis.Z);
				}
			}
			};
			FindBreasts();
			// The nipple bump below is part of the base shape. A rebuild starts from an already bumped mesh, so put that
			// small area back to the MetaHuman export first: the bump is then added exactly once, however often this runs.
			if (GBakeSex && Breast[0].bValid)
			{
				USkeletalMesh* BaseMesh = LoadObject<USkeletalMesh>(nullptr, *ExportPath(GBakeSex, TEXT("Base"), TEXT("Body")), nullptr, LOAD_NoWarn | LOAD_Quiet);
				const FMeshDescription* BMD = BaseMesh && BaseMesh->HasMeshDescription(LOD) ? BaseMesh->GetMeshDescription(LOD) : nullptr;
				if (BMD && BMD->Vertices().Num() == MD->Vertices().Num())
				{
					const TVertexAttributesConstRef<FVector3f> BP = BMD->GetVertexPositions();
					TVertexAttributesRef<FVector3f> Pos = MD->GetVertexPositions();
					int32 Restored = 0;
					float MaxMove = 0.f;
					for (int32 i = 0; i < Verts.Num(); ++i)
					{
						FVert& V = Verts[i];
						// Around the breast apex (women) and the pectoral nipple spot (men, see the masks below).
						const float PecLat = FMath::Abs(FMath::Abs(V.Lat) - ShoulderLat * 0.52f), PecZ = FMath::Abs(V.Z - (S5.Z - 6.f));
						if (FMath::Min(FVector3f::Dist(V.P, Breast[0].Apex), FVector3f::Dist(V.P, Breast[1].Apex)) < 4.f
							|| (!bFemale && V.Arm() < 0.25f && V.Fwd > 0.f && PecLat * PecLat + PecZ * PecZ < 16.f))
						{
							const FVector3f B = BP[Ids[i]];
							const float Move = FVector3f::Dist(B, V.P);
							if (Move > 1.5f)
							{
								continue; // not the bump: leave it alone
							}
							MaxMove = FMath::Max(MaxMove, Move);
							Restored += Move > 0.001f ? 1 : 0;
							V.P = B;
							V.Lat = LatOf(B);
							V.Fwd = FwdOf(B);
							V.Z = B.Z;
							Pos.Set(Ids[i], B);
						}
					}
					FindBreasts();
					UE_LOG(LogDLCreatorBuild, Display, TEXT("%s LOD%d: %d chest vertices put back to the export (max %.2f cm)"), *Mesh->GetName(), LOD, Restored, MaxMove);
				}
				else
				{
					UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s LOD%d: no matching Base export, the nipple bump may be applied twice"), *Mesh->GetName(), LOD);
				}
			}

			FBlob Glute[2];
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const float Sign = Side == 0 ? 1.f : -1.f;
				FindApex(Glute[Side], [&](const FVert& V)
				{
					const float L = V.Lat * Sign;
					return V.Arm() < 0.1f && L > 3.f && L < HipLat && V.Z > ThighL.Z - 22.f && V.Z < Pelvis.Z + 6.f;
				}, false);
				FBlob& B = Glute[Side];
				B.RLat = 10.5f; B.RUp = 11.f; B.RDown = 11.f; B.Depth = 13.f; B.Facing = -1.f;
			}

			FBlob Bulge;
			FindApex(Bulge, [&](const FVert& V)
			{
				return V.Arm() < 0.1f && FMath::Abs(V.Lat) < 2.5f && V.Z > ThighL.Z - 16.f && V.Z < Pelvis.Z - 1.f;
			}, true);
			Bulge.RLat = 6.5f; Bulge.RUp = 6.5f; Bulge.RDown = 7.5f; Bulge.Depth = 9.f; Bulge.Facing = 1.f;

			FBlob Belly;
			FindApex(Belly, [&](const FVert& V)
			{
				return V.Arm() < 0.1f && V.Leg() < 0.3f && FMath::Abs(V.Lat) < 4.f && V.Z > Pelvis.Z + 2.f && V.Z < S3.Z;
			}, true);
			Belly.RLat = 15.f; Belly.RUp = 13.f; Belly.RDown = 15.f; Belly.Depth = 16.f; Belly.Facing = 1.f;

			if (bDump)
			{
				UE_LOG(LogDLCreatorBuild, Display, TEXT("LOD%d: %d verts. Breast L %s (fwd %.1f)  R %s. Glute L %s (fwd %.1f). Bulge %s (fwd %.1f). Belly %s (fwd %.1f). Chest spine fwd %.1f"),
					LOD, Verts.Num(), *Breast[0].Apex.ToString(), Breast[0].ApexFwd, *Breast[1].Apex.ToString(), *Glute[0].Apex.ToString(), Glute[0].ApexFwd,
					*Bulge.Apex.ToString(), Bulge.ApexFwd, *Belly.Apex.ToString(), Belly.ApexFwd, TorsoFwdAtChest);
			}

			if (!GHead[bFemale ? 0 : 1].bValid)
			{
				FHeadInfo& Info = GHead[bFemale ? 0 : 1];
				Info.HeadBone = Head;
				Info.Center = HeadEllipsoidCenter(Verts, Head, &Info.Radii);
				Info.Left = Left;
				Info.Fwd = Fwd;
				Info.Up = Up;
				Info.bValid = true;
				UE_LOG(LogDLCreatorBuild, Display, TEXT("%s head: bone %s centre %s radii %s"), *Mesh->GetName(), *Head.ToString(), *Info.Center.ToString(), *Info.Radii.ToString());
			}

			// ---------- deltas ----------
			FMorphSet Set;
			Set.NumVerts = Verts.Num();
			const FVector3f HeadCenter = HeadEllipsoidCenter(Verts, Head); // the hair layout uses the same centre
			const FVector3f MeshX(1, 0, 0), MeshY(0, 1, 0), MeshZ(0, 0, 1);

			for (int32 i = 0; i < Verts.Num(); ++i)
			{
				const FVert& V = Verts[i];
				const float NotArm = 1.f - FMath::Clamp(V.Arm(), 0.f, 1.f);
				const float SideSign = V.Lat >= 0.f ? 1.f : -1.f;

				// --- chest ---
				for (int32 Side = 0; Side < 2; ++Side)
				{
					const FBlob& B = Breast[Side];
					const float F = B.Falloff(V) * NotArm;
					if (F <= 0.f && B.Dome(V, 1.35f) * NotArm <= 0.f)
					{
						continue;
					}
					const float Sign = Side == 0 ? 1.f : -1.f;
					const FVector3f Center = B.Apex - Fwd * B.Depth;
					const FVector3f Radial = (V.P - Center).GetSafeNormal();
					const float Soft = FMath::Pow(F, 1.3f);
					// Positive: much bigger, inflated round over a wider base (sphere-like, no cone).
					// Negative: flatter, pulled back towards the chest wall.
					const FVector3f Grow = (Radial * 0.9f + Fwd * 0.5f - Up * (bFemale ? 0.18f : 0.05f)).GetSafeNormal();
					const float Round = B.Dome(V, 1.35f) * NotArm;
					const float Protrude = FMath::Max(0.f, V.Fwd - TorsoFwdAtChest);
					Set.Add(TEXT("DL_Chest"), i, Grow * (bFemale ? 8.5f : 6.f) * Round, -Fwd * FMath::Min(Protrude, bFemale ? 6.f : 2.f) * Soft * 0.85f);
					// creator_chest_lift (Whitie 8 Dec: women's chest "pulled down low"): positive lift on women swings the
					// breast up around the top of its base (the tip rises more than the fold, nothing slides off the ribs),
					// fills the upper slope and raises the whole mound 2 cm. Men and the negative side are unchanged.
					FVector3f LiftPos = (Up * 3.2f + Fwd * 0.6f) * Soft;
					if (bFemale)
					{
						const FVector3f Pivot = B.Apex - Fwd * (B.Depth * 0.75f) + Up * (B.RUp * 0.55f);
						const FVector3f Rel = V.P - Pivot;
						const float RF = FVector3f::DotProduct(Rel, Fwd), RU = FVector3f::DotProduct(Rel, Up);
						const float Th = FMath::DegreesToRadians(12.f) * FMath::Pow(F, 1.1f);
						const float NF = RF * FMath::Cos(Th) - RU * FMath::Sin(Th);
						const float NU = RF * FMath::Sin(Th) + RU * FMath::Cos(Th);
						const float Above = FMath::Clamp((V.Z - (B.ApexZ - 2.f)) / 9.f, 0.f, 1.f) * FMath::Clamp(1.f - (V.Z - B.ApexZ) / 14.f, 0.f, 1.f);
						const float Mound = B.Dome(V, 1.3f) * NotArm;
						LiftPos = Fwd * (NF - RF + 1.4f * F * Above) + Up * (NU - RU + 2.f * Mound);
					}
					Set.Add(TEXT("DL_ChestLift"), i, LiftPos, (-Up * 3.6f + Fwd * 0.4f) * Soft);
					Set.Add(TEXT("DL_ChestSpacing"), i, Left * Sign * 2.6f * Soft, -Left * Sign * 2.2f * Soft);
					// Jiggle: one unit = 4 cm at the tip, nothing at the base.
					const float J = FMath::Pow(F, 1.6f) * 4.f;
					Set.Add(TEXT("DLJ_Chest_Up"), i, MeshZ * J, -MeshZ * J);
					Set.Add(TEXT("DLJ_Chest_Side"), i, MeshX * J, -MeshX * J);
					Set.Add(TEXT("DLJ_Chest_Fwd"), i, MeshY * J, -MeshY * J);
				}

				// --- glutes ---
				for (int32 Side = 0; Side < 2; ++Side)
				{
					const FBlob& B = Glute[Side];
					const float F = B.Falloff(V) * NotArm;
					if (F <= 0.f)
					{
						continue;
					}
					const FVector3f Center = B.Apex + Fwd * (B.Depth * 0.75f);
					const FVector3f Radial = (V.P - Center).GetSafeNormal();
					const FVector3f Grow = (Radial * 0.45f - Fwd * 0.85f + Up * 0.1f).GetSafeNormal();
					const float Soft = FMath::Pow(F, 1.2f);
					Set.Add(TEXT("DL_Butt"), i, Grow * 7.f * Soft, Fwd * 3.f * Soft);
					Set.Add(TEXT("DL_ButtLift"), i, (Up * 3.f - Fwd * 0.5f) * Soft, -Up * 3.f * Soft);
					const float J = FMath::Pow(F, 1.5f) * 4.f;
					Set.Add(TEXT("DLJ_Butt_Up"), i, MeshZ * J, -MeshZ * J);
					Set.Add(TEXT("DLJ_Butt_Side"), i, MeshX * J, -MeshX * J);
				}

				// --- bulge ---
				{
					const float F = Bulge.Falloff(V) * NotArm;
					if (F > 0.f)
					{
						const float Soft = FMath::Pow(F, 1.2f);
						Set.Add(TEXT("DL_Bulge"), i, (Fwd * 0.9f - Up * 0.3f).GetSafeNormal() * 6.f * Soft, -Fwd * 1.5f * Soft);
						const float J = FMath::Pow(F, 1.5f) * 4.f;
						Set.Add(TEXT("DLJ_Bulge_Up"), i, MeshZ * J, -MeshZ * J);
						Set.Add(TEXT("DLJ_Bulge_Side"), i, MeshX * J, -MeshX * J);
					}
				}

				// --- belly ---
				{
					// Dome inflate from a point inside the body: rounds out like a real belly, no crease at the edges.
					const float F = Belly.Dome(V, 1.3f) * NotArm;
					if (F > 0.f)
					{
						FVector3f Out = (V.P - (Belly.Apex - Fwd * Belly.Depth * 0.8f));
						Out.Z *= Out.Z < 0.f ? 0.25f : 0.5f; // keep the lower belly from pushing down into the groin
						Out = Out.GetSafeNormal();
						Set.Add(TEXT("DL_Belly"), i, (Out * 0.75f + Fwd * 0.35f) * 6.5f * F, -(Out * 0.5f + Fwd * 0.5f) * 2.2f * F);
					}
				}

				// --- torso girth (waist, weight) around the spine axis ---
				const bool bTorso = V.Arm() < 0.5f && V.HeadW() < 0.5f;
				FVector3f AxisPoint = ClosestOnSegment(V.P, Pelvis, S5);
				FVector3f Radial = V.P - AxisPoint;
				Radial.Z = 0.f;
				if (bTorso)
				{
					const float WaistZ = 0.5f * (S1.Z + S3.Z);
					const float Band = Smooth01(1.f - FMath::Abs(V.Z - WaistZ) / 15.f) * (1.f - FMath::Clamp(V.Leg(), 0.f, 1.f) * 0.7f);
					Set.Add(TEXT("DL_Waist"), i, Radial * 0.17f * Band, -Radial * 0.15f * Band);

					const float TorsoBand = Smooth01((V.Z - (Pelvis.Z - 12.f)) / 10.f) * Smooth01((S5.Z + 6.f - V.Z) / 10.f);
					Set.Add(TEXT("DL_Weight"), i, Radial * 0.13f * TorsoBand * NotArm, -Radial * 0.09f * TorsoBand * NotArm);

					// Hips: outward at the widest point of the pelvis.
					const float HipBand = Smooth01(1.f - FMath::Abs(V.Z - (Pelvis.Z - 6.f)) / 15.f);
					const float Outer = Smooth01(FMath::Abs(V.Lat) / HipLat);
					Set.Add(TEXT("DL_Hips"), i, Left * SideSign * 4.f * HipBand * Outer, -Left * SideSign * 2.5f * HipBand * Outer);
				}

				// --- limbs ---
				auto Limb = [&](const FVector3f& A, const FVector3f& B, float Weight) -> FVector3f
				{
					if (Weight <= 0.f)
					{
						return FVector3f::ZeroVector;
					}
					return (V.P - ClosestOnSegment(V.P, A, B)) * Weight;
				};
				const float ArmLW = V.Group[FBody::ArmL], ArmRW = V.Group[FBody::ArmR];
				const float LegLW = V.Group[FBody::LegL], LegRW = V.Group[FBody::LegR];
				const FVector3f UpperArm = Limb(UpArmL, LoArmL, ArmLW * Smooth01((V.P - HandL).Size() / 25.f)) + Limb(UpArmR, LoArmR, ArmRW * Smooth01((V.P - HandR).Size() / 25.f));
				const FVector3f Forearm = Limb(LoArmL, HandL, ArmLW * Smooth01((V.P - HandL).Size() / 10.f)) + Limb(LoArmR, HandR, ArmRW * Smooth01((V.P - HandR).Size() / 10.f));
				const bool bUpperLegL = V.Z > CalfL.Z + 6.f, bUpperLegR = V.Z > CalfR.Z + 6.f;
				const FVector3f Thigh = Limb(ThighL, CalfL, bUpperLegL ? LegLW : 0.f) + Limb(ThighR, CalfR, bUpperLegR ? LegRW : 0.f);
				const FVector3f Calf = Limb(CalfL, FootL, (!bUpperLegL && V.Z > FootL.Z + 8.f) ? LegLW : 0.f) + Limb(CalfR, FootR, (!bUpperLegR && V.Z > FootR.Z + 8.f) ? LegRW : 0.f);

				Set.Add(TEXT("DL_Thighs"), i, Thigh * 0.22f, -Thigh * 0.14f);
				Set.Add(TEXT("DL_Muscle"), i, UpperArm * 0.26f + Forearm * 0.16f + Thigh * 0.1f + Calf * 0.18f, -(UpperArm * 0.14f + Forearm * 0.08f + Thigh * 0.06f + Calf * 0.1f));
				Set.Add(TEXT("DL_Weight"), i, UpperArm * 0.14f + Forearm * 0.06f + Thigh * 0.14f + Calf * 0.08f, -(UpperArm * 0.1f + Thigh * 0.08f));
				Set.Add(TEXT("DL_ArmThickness"), i, UpperArm * 0.2f + Forearm * 0.15f, -(UpperArm * 0.12f + Forearm * 0.08f));

				// Calves: the muscle belly, the upper-middle of the lower leg and more at the back than over the shin.
				{
					auto CalfShape = [&](const FVector3f& Knee, const FVector3f& Ankle)
					{
						const FVector3f Axis = Ankle - Knee;
						const float Len2 = Axis.SizeSquared();
						const float T = Len2 > 1.f ? FMath::Clamp(FVector3f::DotProduct(V.P - Knee, Axis) / Len2, 0.f, 1.f) : 0.5f;
						const float Bell = Smooth01(T / 0.2f) * Smooth01((0.9f - T) / 0.4f);
						const FVector3f Out = (V.P - ClosestOnSegment(V.P, Knee, Ankle)).GetSafeNormal();
						const float Backness = FMath::Clamp(0.5f - 0.5f * FVector3f::DotProduct(Out, Fwd), 0.f, 1.f);
						return Bell * FMath::Lerp(0.35f, 1.f, Backness);
					};
					const float CalfW = LegLW >= LegRW ? CalfShape(CalfL, FootL) : CalfShape(CalfR, FootR);
					Set.Add(TEXT("DL_Calves"), i, Calf * 0.22f * CalfW, -Calf * 0.14f * CalfW);
				}

				// Hands (scaled around the wrist) and feet (widened sideways from the foot's own line).
				{
					float HandWL = 0.f, HandWR = 0.f, FootWL = 0.f, FootWR = 0.f;
					for (const TPair<int32, float>& BW : V.Weights)
					{
						switch (Extremity.IsValidIndex(BW.Key) ? Extremity[BW.Key] : (uint8)NoExtremity)
						{
						case HandLeft: HandWL += BW.Value; break;
						case HandRight: HandWR += BW.Value; break;
						case FootLeft: FootWL += BW.Value; break;
						case FootRight: FootWR += BW.Value; break;
						default: break;
						}
					}
					const FVector3f Hand = (V.P - HandL) * FMath::Clamp(HandWL, 0.f, 1.f) + (V.P - HandR) * FMath::Clamp(HandWR, 0.f, 1.f);
					Set.Add(TEXT("DL_HandSize"), i, Hand * 0.14f, -Hand * 0.10f);
					const FVector3f Foot = Left * ((V.Lat - FootLatL) * FMath::Clamp(FootWL, 0.f, 1.f) + (V.Lat - FootLatR) * FMath::Clamp(FootWR, 0.f, 1.f));
					Set.Add(TEXT("DL_FootWidth"), i, Foot * 0.25f, -Foot * 0.15f);
				}

				// --- shoulders (deltoid mass at the joint) ---
				for (int32 Side = 0; Side < 2; ++Side)
				{
					const FVector3f& Joint = Side == 0 ? UpArmL : UpArmR;
					const float Sign = Side == 0 ? 1.f : -1.f;
					const float G = Smooth01(1.f - (V.P - Joint).Size() / 15.f) * (V.Lat * Sign > 0.f ? 1.f : 0.f) * (1.f - V.HeadW());
					if (G > 0.f)
					{
						const FVector3f Out = (V.P - Joint).GetSafeNormal();
						Set.Add(TEXT("DL_Shoulders"), i, (Left * Sign * 2.8f + Out * 1.6f) * G, -(Left * Sign * 1.8f + Out * 0.8f) * G);
						Set.Add(TEXT("DL_Muscle"), i, Out * 1.5f * G, -Out * 0.8f * G);
					}
				}

				// --- neck, head ---
				const float NeckW = V.NeckW() * (1.f - V.HeadW() * 0.5f);
				if (NeckW > 0.f)
				{
					const FVector3f R = V.P - ClosestOnSegment(V.P, N1, Head);
					Set.Add(TEXT("DL_Neck"), i, R * 0.24f * NeckW, -R * 0.14f * NeckW);
					Set.Add(TEXT("DL_Muscle"), i, R * 0.08f * NeckW, -R * 0.04f * NeckW);
				}
				if (V.HeadW() > 0.f)
				{
					// Must match DLHair::HeadSizeRange (0.12) so the hair keeps fitting.
					const FVector3f R = (V.P - HeadCenter) * V.HeadW();
					Set.Add(TEXT("DL_HeadSize"), i, R * 0.12f, -R * 0.12f);
				}
			}

			if (GBakeSex)
			{
				const int32 Baked = InjectBakedMorphs(LOD, Ids, Positions, Set, bDump);
				UE_LOG(LogDLCreatorBuild, Display, TEXT("%s LOD%d: %d MetaHuman slider morphs baked"), *Mesh->GetName(), LOD, Baked);
			}
			if (GCollarZ > 0.f)
			{
				// The separate head mesh covers the body down to its neck edge. Keep the body there as it was,
				// fading every morph out towards that edge, so no slider pushes the body out through the head.
				for (TPair<FName, TArray<FVector3f>>& Pair : Set.Deltas)
				{
					for (int32 i = 0; i < Pair.Value.Num() && i < Verts.Num(); ++i)
					{
						// Zero at the lowest head edge (was still about a quarter there and opened a thin line at the seam).
						const float Keep = FMath::Clamp((GCollarZ - 0.5f - Verts[i].Z) / 12.f, 0.f, 1.f);
						Pair.Value[i] *= Keep * Keep * (3.f - 2.f * Keep);
					}
				}
			}

			// ---------- painted masks (MetaHuman heroes), drawn by M_DL_HumanBody ----------
			// Vertex colour. Red = base underwear, green = areola, blue = body region (armour hides skin by region).
			// Red and green are distance ramps (0.5 = the edge, +-2.5 cm) that the material thresholds: a crisp edge at
			// any vertex density. Painted on the skin, so it follows every slider and never clips.
			// Prototype and pictures: Tools/blender/body_masks.py.
			if (GBakeSex)
			{
				TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
				auto Smooth = [](float A, float B, float X) { const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f); return T * T * (3.f - 2.f * T); };
				// Mesh description colours reach the render mesh as they are (checked by the count logged after the build).
				auto Enc = [](float T) { return FMath::Clamp(T, 0.f, 1.f); };
				const float Edge = 2.5f;
				const float ThighLat = FMath::Abs(LatOf(ThighL));
				const float Crotch = ThighL.Z - 13.f;
				const float BustZ = Breast[0].bValid ? Breast[0].ApexZ : S5.Z - 6.f;
				// Nipple point. Women: the breast apex. Men: on the pectoral, found on the chest surface.
				FVector3f Nipple[2] = { Breast[0].Apex, Breast[1].Apex };
				float NippleFwd = Breast[0].ApexFwd;
				if (!bFemale)
				{
					const float NLat = ShoulderLat * 0.52f, NZ = S5.Z - 6.f;
					NippleFwd = -1e9f;
					for (const FVert& V : Verts)
					{
						if (V.Arm() < 0.25f && FMath::Abs(FMath::Abs(V.Lat) - NLat) < 1.5f && FMath::Abs(V.Z - NZ) < 1.5f)
						{
							NippleFwd = FMath::Max(NippleFwd, V.Fwd);
						}
					}
					for (int32 Side = 0; Side < 2; ++Side)
					{
						Nipple[Side] = Pelvis + Left * (Side == 0 ? NLat : -NLat) + Fwd * NippleFwd + Up * (NZ - Pelvis.Z);
					}
				}
				const bool bNipples = NippleFwd > -1e8f && (bFemale ? Breast[0].bValid : true);
				const float AreolaRadius = bFemale ? 1.9f : 1.2f;

				// Region of each bone, as a level on one chain so neighbours on the body are neighbours in value:
				// 0 hands, 1 forearms, 2 upper arms, 3 torso, 4 hips, 5 thighs, 6 shins, 7 feet (-1 = torso or hips by height).
				TArray<float> BoneLevel;
				BoneLevel.Init(-1.f, Body.BonePos.Num());
				{
					const TCHAR* Roots[] = { TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand"), TEXT("thigh"), TEXT("calf"), TEXT("foot") };
					const float Levels[] = { 2.f, 1.f, 0.f, 5.f, 6.f, 7.f };
					for (int32 r = 0; r < 6; ++r) // parents first, so the deeper bone wins
					{
						for (const TCHAR* SideName : { TEXT("_l"), TEXT("_r") })
						{
							const int32 Root = Body.Bone(*(FString(Roots[r]) + SideName));
							for (int32 b = 0; Root != INDEX_NONE && b < BoneLevel.Num(); ++b)
							{
								if (Body.IsUnder(b, Root))
								{
									BoneLevel[b] = Levels[r];
								}
							}
						}
					}
				}

				int32 Cloth = 0;
				for (int32 i = 0; i < Verts.Num(); ++i)
				{
					const FVert& V = Verts[i];
					const float AbsLat = FMath::Abs(V.Lat);
					// Briefs: signed distance in cm, + inside. Waistband a little above the pelvis, leg openings rising from
					// the crotch to the hip, cut lower over the seat.
					const float Back = 1.f - Smooth(-4.f, 2.f, V.Fwd);
					const float Out = Smooth(2.f, ThighLat + 9.f, AbsLat);
					const float LegLine = Crotch + (Pelvis.Z - 1.f - Crotch) * FMath::Pow(Out, 1.4f) - Back * 5.f * FMath::Sin(PI * Out);
					const float Waist = Pelvis.Z + 6.f + 1.5f * Out;
					float D = FMath::Min(Waist - V.Z, V.Z - LegLine);
					if (bFemale && Breast[0].bValid)
					{
						// Top: a cup over each breast plus a band round the chest.
						const float DL = (AbsLat - FMath::Abs(Breast[0].ApexLat)) / 10.5f;
						const float DZ = (V.Z - BustZ) / (V.Z > BustZ ? 9.5f : 10.5f);
						const float DF = FMath::Max(0.f, Breast[0].ApexFwd - V.Fwd) / 15.f;
						const float Cup = (1.f - FMath::Sqrt(DL * DL + DZ * DZ + DF * DF)) * 10.f;
						const float Front = Smooth(-2.f, 5.f, V.Fwd);
						const float Band = FMath::Min((BustZ - 3.5f + 2.f * Front) - V.Z, V.Z - (BustZ - 9.5f));
						D = FMath::Max(D, FMath::Max(Cup, Band));
					}
					// Never on the arms or hands (they hang beside the hips and chest), never on the head.
					D = FMath::Min(D, (0.3f - V.Arm()) * 12.f);
					if (V.HeadW() > 0.05f)
					{
						D = -Edge;
					}
					const float R = FMath::Clamp(0.5f + D / (2.f * Edge), 0.f, 1.f);
					Cloth += R > 0.5f ? 1 : 0;

					float G = 0.f;
					if (bNipples && V.Fwd > NippleFwd - 4.f)
					{
						const float Dist = FMath::Min(FVector3f::Dist(V.P, Nipple[0]), FVector3f::Dist(V.P, Nipple[1]));
						G = FMath::Clamp(0.5f + (AreolaRadius - Dist) / 5.f, 0.f, 1.f);
					}

					float Level = 0.f, Sum = 0.f;
					const float Trunk = 4.f - Smooth(Pelvis.Z + 4.f, Pelvis.Z + 10.f, V.Z); // hips below the waistband, torso above
					for (const TPair<int32, float>& W : V.Weights)
					{
						const float L = BoneLevel.IsValidIndex(W.Key) && BoneLevel[W.Key] >= 0.f ? BoneLevel[W.Key] : Trunk;
						Level += L * W.Value;
						Sum += W.Value;
					}
					const float B = Sum > 0.f ? Level / Sum / 7.f : 3.f / 7.f;

					const FVector4f C(Enc(R), Enc(G), Enc(B), 1.f);
					for (const FVertexInstanceID VI : MD->GetVertexVertexInstanceIDs(Ids[i]))
					{
						Colors.Set(VI, C);
					}
				}
				// Nipples: a small soft bump (in the base shape, so every morph carries it).
				if (bNipples)
				{
					TVertexAttributesRef<FVector3f> Pos = MD->GetVertexPositions();
					const float Scale = bFemale ? 1.f : 0.45f;
					for (int32 i = 0; i < Verts.Num(); ++i)
					{
						const float Dist = FMath::Min(FVector3f::Dist(Verts[i].P, Nipple[0]), FVector3f::Dist(Verts[i].P, Nipple[1]));
						if (Dist < 2.4f && Verts[i].Fwd > NippleFwd - 2.f)
						{
							const float Bump = 0.45f * (1.f - Smooth(0.f, 1.1f, Dist)) + 0.08f * (1.f - Smooth(1.6f, 2.4f, Dist));
							Pos.Set(Ids[i], Verts[i].P + Fwd * Bump * Scale);
						}
					}
				}
				Mesh->SetHasVertexColors(true);
				UE_LOG(LogDLCreatorBuild, Display, TEXT("%s LOD%d: underwear on %d vertices (bust Z %.1f, crotch Z %.1f, nipple %s)"), *Mesh->GetName(), LOD, Cloth, BustZ, Crotch, *Nipple[0].ToString());
			}

			// ---------- write into the mesh description ----------
			for (const FName& Existing : Attributes.GetMorphTargetNames())
			{
				if (Existing.ToString().StartsWith(TEXT("DL")))
				{
					Attributes.UnregisterMorphTargetAttribute(Existing);
				}
			}
			int32 Written = 0;
			for (TPair<FName, TArray<FVector3f>>& Pair : Set.Deltas)
			{
				if (!Attributes.RegisterMorphTargetAttribute(Pair.Key, false))
				{
					UE_LOG(LogDLCreatorBuild, Warning, TEXT("LOD%d: could not register %s"), LOD, *Pair.Key.ToString());
					continue;
				}
				TVertexAttributesRef<FVector3f> Deltas = Attributes.GetVertexMorphPositionDelta(Pair.Key);
				int32 NonZero = 0;
				for (int32 i = 0; i < Ids.Num(); ++i)
				{
					Deltas.Set(Ids[i], Pair.Value[i]);
					NonZero += Pair.Value[i].IsNearlyZero(1e-4f) ? 0 : 1;
				}
				++Written;
				if (bDump)
				{
					UE_LOG(LogDLCreatorBuild, Display, TEXT("  LOD%d morph %-18s %d verts"), LOD, *Pair.Key.ToString(), NonZero);
				}
			}

			USkeletalMesh::FCommitMeshDescriptionParams CommitParams;
			CommitParams.bMarkPackageDirty = true;
			Mesh->CommitMeshDescription(LOD, CommitParams);
			++BuiltLODs;
			UE_LOG(LogDLCreatorBuild, Display, TEXT("%s LOD%d: %d morph targets on %d vertices"), *Mesh->GetName(), LOD, Written, Verts.Num());
		}

		if (BuiltLODs == 0)
		{
			UE_LOG(LogDLCreatorBuild, Error, TEXT("%s: no LOD with a mesh description"), *Mesh->GetName());
			return false;
		}
		Mesh->Build();
		Mesh->PostEditChange();
		if (GBakeSex && Mesh->GetImportedModel() && Mesh->GetImportedModel()->LODModels.Num() > 0)
		{
			// Check of the colour encoding: the number of render vertices the material will see as cloth (red > 0.5)
			// should be close to the "underwear on N vertices" count logged above for LOD0.
			int32 Over = 0, Total = 0;
			for (const FSkelMeshSection& Section : Mesh->GetImportedModel()->LODModels[0].Sections)
			{
				for (const FSoftSkinVertex& SV : Section.SoftVertices)
				{
					Over += SV.Color.R > 127 ? 1 : 0;
					++Total;
				}
			}
			UE_LOG(LogDLCreatorBuild, Display, TEXT("%s: render mesh LOD0 has %d of %d vertices with stored red > 0.5"), *Mesh->GetName(), Over, Total);
		}
		UE_LOG(LogDLCreatorBuild, Display, TEXT("%s: built, %d morph targets on the render mesh"), *Mesh->GetName(), Mesh->GetMorphTargets().Num());
		return true;
	}

	int32 InjectBakedMorphs(int32 LOD, const TArray<FVertexID>& Ids, const TVertexAttributesConstRef<FVector3f>& BasePositions, FMorphSet& Set, bool bDump)
	{
		int32 Count = 0;
		for (const TCHAR* Slider : GBakedSliders)
		{
			for (const TCHAR* Suffix : { TEXT(""), TEXT("_Neg") })
			{
				const FString Variant = FString(Slider) + Suffix;
				USkeletalMesh* VariantMesh = LoadObject<USkeletalMesh>(nullptr, *ExportPath(GBakeSex, Variant, TEXT("Body")), nullptr, LOAD_NoWarn | LOAD_Quiet);
				if (!VariantMesh || !VariantMesh->HasMeshDescription(LOD))
				{
					UE_LOG(LogDLCreatorBuild, Warning, TEXT("No MetaHuman export for %s %s LOD%d (keeping the generated morph)"), GBakeSex, *Variant, LOD);
					continue;
				}
				const FMeshDescription* VMD = VariantMesh->GetMeshDescription(LOD);
				if (!VMD || VMD->Vertices().Num() != Ids.Num())
				{
					UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s %s LOD%d: vertex count differs, skipped"), GBakeSex, *Variant, LOD);
					continue;
				}
				const TVertexAttributesConstRef<FVector3f> VP = VMD->GetVertexPositions();
				TArray<FVector3f> Deltas;
				Deltas.SetNumZeroed(Ids.Num());
				float MaxMove = 0.f;
				for (int32 i = 0; i < Ids.Num(); ++i)
				{
					const FVector3f D = VP[Ids[i]] - BasePositions[Ids[i]];
					Deltas[i] = D.IsNearlyZero(0.01f) ? FVector3f::ZeroVector : D;
					MaxMove = FMath::Max(MaxMove, D.Size());
				}
				Set.Deltas.Add(FName(TEXT("DL_") + Variant), MoveTemp(Deltas));
				++Count;
				if (bDump)
				{
					UE_LOG(LogDLCreatorBuild, Display, TEXT("  baked DL_%s LOD%d max %.1f cm"), *Variant, LOD, MaxMove);
				}
			}
		}
		return Count;
	}

	// MetaHuman parts get the project's own skeleton copies so the game never needs the MetaHuman plugin.
	// Copies an asset the exported mesh references (MetaHuman plugin content) into /Game once.
	template <typename T>
	T* ProjectCopy(T* Source, const TCHAR* ObjectPath, TArray<UPackage*>& ToSave)
	{
		if (T* Existing = LoadObject<T>(nullptr, ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			return Existing;
		}
		if (!Source)
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("Cannot make %s: no source (run with -EnablePlugins=MetaHumanCharacter)"), ObjectPath);
			return nullptr;
		}
		const FString PackageName = FPackageName::ObjectPathToPackageName(FString(ObjectPath));
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		T* Copy = Cast<T>(AssetTools.DuplicateAsset(FPackageName::GetShortName(PackageName), FPackageName::GetLongPackagePath(PackageName), Source));
		if (Copy)
		{
			ToSave.Add(Copy->GetPackage());
			UE_LOG(LogDLCreatorBuild, Display, TEXT("Copied %s -> %s"), *Source->GetPathName(), *Copy->GetPathName());
		}
		return Copy;
	}

	// MetaHuman parts get the project's own skeleton copies so the game never needs the MetaHuman plugin.
	void UseProjectSkeleton(USkeletalMesh* Mesh, const FString& ExportedPath, const TCHAR* SkeletonPath, const TCHAR* PhysicsPath, TArray<UPackage*>& ToSave)
	{
		// The exported mesh still points at the MetaHuman plugin's skeleton and physics asset.
		USkeletalMesh* Exported = LoadObject<USkeletalMesh>(nullptr, *ExportedPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		USkeleton* SourceSkel = Exported ? Exported->GetSkeleton() : Mesh->GetSkeleton();
		UPhysicsAsset* SourcePA = Exported ? Exported->GetPhysicsAsset() : Mesh->GetPhysicsAsset();
		if (USkeleton* Skel = ProjectCopy<USkeleton>(SourceSkel, SkeletonPath, ToSave))
		{
			if (Mesh->GetSkeleton() != Skel)
			{
				Mesh->SetSkeleton(Skel);
			}
		}
		if (PhysicsPath)
		{
			if (UPhysicsAsset* PA = ProjectCopy<UPhysicsAsset>(SourcePA, PhysicsPath, ToSave))
			{
				Mesh->SetPhysicsAsset(PA);
			}
		}
	}

	USkeletalMesh* MakeBody(const TCHAR* SourcePath, const TCHAR* AssetName)
	{
		const FString PackagePath = FString(BodyFolder) / AssetName;
		const FString ObjectPath = PackagePath + TEXT(".") + AssetName;
		if (USkeletalMesh* Existing = LoadObject<USkeletalMesh>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			return Existing;
		}
		USkeletalMesh* Source = LoadObject<USkeletalMesh>(nullptr, SourcePath);
		if (!Source)
		{
			UE_LOG(LogDLCreatorBuild, Error, TEXT("Missing %s"), SourcePath);
			return nullptr;
		}
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		return Cast<USkeletalMesh>(AssetTools.DuplicateAsset(AssetName, BodyFolder, Source));
	}

	// ======================= materials =======================

	template <typename T>
	T* AddNode(UMaterial* Mat, int32 Column, int32 Row)
	{
		T* Node = NewObject<T>(Mat);
		Node->MaterialExpressionEditorX = -300 * (Column + 1);
		Node->MaterialExpressionEditorY = 140 * Row;
		Mat->GetExpressionCollection().AddExpression(Node);
		return Node;
	}

	UMaterial* BeginMaterial(const TCHAR* AssetName)
	{
		const FString PackagePath = FString(MaterialFolder) / AssetName;
		UMaterial* Mat = LoadObject<UMaterial>(nullptr, *(PackagePath + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mat)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Mat = NewObject<UMaterial>(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Mat);
		}
		Mat->PreEditChange(nullptr);
		Mat->GetExpressionCollection().Empty();
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		Out->BaseColor = FColorMaterialInput();
		Out->Roughness = FScalarMaterialInput();
		Out->Specular = FScalarMaterialInput();
		Out->Normal = FVectorMaterialInput();
		Mat->SetUsageByFlag(MATUSAGE_SkeletalMesh, true);
		Mat->SetUsageByFlag(MATUSAGE_MorphTargets, true);
		return Mat;
	}

	// Porcelain skin look: the defaults of the SkinSmooth / SkinSheen / SkinGlow / SkinRosy material parameters (see
	// "porcelain skin look" below). They are the default hero look and must match the dl.Look.Skin* cvar defaults in
	// DLAppearanceComponent.cpp. 0 on all four gives the skin as it was before.
	constexpr float DefaultSkinSmooth = 0.6f;
	constexpr float DefaultSkinSheen = 0.55f;
	constexpr float DefaultSkinGlow = 0.65f;
	constexpr float DefaultSkinRosy = 0.5f;

	UMaterial* MakeSkinMaterial()
	{
		UMaterial* Mat = BeginMaterial(TEXT("M_DL_Skin"));
		UMaterialExpressionVectorParameter* Color = AddNode<UMaterialExpressionVectorParameter>(Mat, 0, 0);
		Color->ParameterName = TEXT("SkinColor");
		Color->DefaultValue = FLinearColor(0.66f, 0.36f, 0.22f);
		// Plain skin (no subsurface): only the sheen of the porcelain look applies (lower roughness, a little more specular).
		UMaterialExpressionScalarParameter* Sheen = AddNode<UMaterialExpressionScalarParameter>(Mat, 1, 1);
		Sheen->ParameterName = TEXT("SkinSheen");
		Sheen->DefaultValue = DefaultSkinSheen;
		Sheen->Group = TEXT("Skin look");
		UMaterialExpressionLinearInterpolate* Rough = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 0, 1);
		Rough->ConstA = 0.52f;
		Rough->ConstB = 0.52f * 0.78f;
		Rough->Alpha.Connect(0, Sheen);
		UMaterialExpressionLinearInterpolate* Spec = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 0, 2);
		Spec->ConstA = 0.35f;
		Spec->ConstB = 0.45f;
		Spec->Alpha.Connect(0, Sheen);
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		Out->BaseColor.Connect(0, Color);
		Out->Roughness.Connect(0, Rough);
		Out->Specular.Connect(0, Spec);
		Mat->PostEditChange();
		return Mat;
	}

	// ---- realistic skin (MetaHuman bodies) ----
	const TCHAR* GroomMaterials = TEXT("/Game/Grooms/Hair_MyAdvancedGroom/Hair_MyAdvancedGroom/Materials");

	template <typename T>
	T* LoadGroomAsset(const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("%s/%s.%s"), GroomMaterials, Name, Name);
		T* Asset = LoadObject<T>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Asset)
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("Missing %s"), *Path);
		}
		return Asset;
	}

	UMaterialExpressionTextureSample* AddTexture(UMaterial* Mat, UTexture* Tex, UMaterialExpression* Coords, int32 Column, int32 Row)
	{
		UMaterialExpressionTextureSample* Node = AddNode<UMaterialExpressionTextureSample>(Mat, Column, Row);
		Node->Texture = Tex;
		Node->SamplerType = MaterialExpressionUtils::GetSamplerTypeForTexture(Tex);
		if (Coords)
		{
			Node->Coordinates.Connect(0, Coords);
		}
		return Node;
	}

	UMaterialExpression* Tiled(UMaterial* Mat, float Tiling, int32 Column, int32 Row)
	{
		UMaterialExpressionTextureCoordinate* UV = AddNode<UMaterialExpressionTextureCoordinate>(Mat, Column, Row);
		UV->UTiling = Tiling;
		UV->VTiling = Tiling;
		return UV;
	}

	// SSP_DL_Porcelain: the project's own subsurface profile for the human skin, SSP_skin_unified with a wider scatter
	// (softer shadow edges, more light bleeding into the shadows) and a slightly pinker falloff. Rebuilt from
	// SSP_skin_unified on every run, so the tuning never compounds. The materials scale the scatter by SkinGlow
	// (Opacity 0.7..1, see SkinGlowOpacity): at SkinGlow 0 the radius is about SSP_skin_unified's.
	// -KeepSkinProfile: the skin materials keep SSP_skin_unified (the profile is not built).
	const TCHAR* PorcelainProfilePath = TEXT("/Game/CharacterCreator/Materials/SSP_DL_Porcelain.SSP_DL_Porcelain");
	constexpr float PorcelainScatter = 1.45f; // 1 / 0.7, the Opacity at SkinGlow 0
	USubsurfaceProfile* GSkinProfile = nullptr;
	bool GKeepSkinProfile = false;

	USubsurfaceProfile* BuildSkinProfile(TArray<UPackage*>& ToSave)
	{
		if (GKeepSkinProfile)
		{
			return nullptr;
		}
		USubsurfaceProfile* Source = LoadGroomAsset<USubsurfaceProfile>(TEXT("SSP_skin_unified"));
		if (!Source)
		{
			return nullptr;
		}
		USubsurfaceProfile* Profile = LoadObject<USubsurfaceProfile>(nullptr, PorcelainProfilePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Profile)
		{
			const FString PackageName = FPackageName::ObjectPathToPackageName(FString(PorcelainProfilePath));
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			Profile = Cast<USubsurfaceProfile>(AssetTools.DuplicateAsset(FPackageName::GetShortName(PackageName), FPackageName::GetLongPackagePath(PackageName), Source));
			if (!Profile)
			{
				UE_LOG(LogDLCreatorBuild, Warning, TEXT("Cannot make %s, the skin keeps SSP_skin_unified"), PorcelainProfilePath);
				return nullptr;
			}
		}
		auto Clamp01 = [](const FLinearColor& C, float Min)
		{
			return FLinearColor(FMath::Clamp(C.R, Min, 1.f), FMath::Clamp(C.G, Min, 1.f), FMath::Clamp(C.B, Min, 1.f), C.A);
		};
		FSubsurfaceProfileStruct S = Source->Settings;
		// Burley (the default): a longer mean free path, a touch more green and more blue in it (a pink, not orange, falloff).
		S.MeanFreePathDistance = FMath::Clamp(S.MeanFreePathDistance * PorcelainScatter, 0.1f, 50.f);
		S.MeanFreePathColor = Clamp01(S.MeanFreePathColor * FLinearColor(1.f, 1.05f, 1.18f, 1.f), 0.001f);
		// The same for the separable fallback.
		S.ScatterRadius = FMath::Clamp(S.ScatterRadius * PorcelainScatter, 0.1f, 1000.f);
		S.FalloffColor = Clamp01(S.FalloffColor * FLinearColor(1.f, 1.05f, 1.15f, 1.f), 0.f);
		// Light through thin parts (ears, nostrils) a little rosier; a slightly broader second specular lobe (soft sheen).
		S.TransmissionTintColor = Clamp01(S.TransmissionTintColor * FLinearColor(1.f, 0.9f, 0.92f, 1.f), 0.001f);
		S.Roughness1 = FMath::Clamp(S.Roughness1 * 1.08f, 0.5f, 2.f);
		Profile->PreEditChange(nullptr);
		Profile->Settings = S;
		Profile->PostEditChange();
		Profile->MarkPackageDirty();
		ToSave.AddUnique(Profile->GetPackage());
		GSkinProfile = Profile;
		UE_LOG(LogDLCreatorBuild, Display, TEXT("Skin profile %s: mean free path %.2f -> %.2f"), *Profile->GetPathName(), Source->Settings.MeanFreePathDistance, S.MeanFreePathDistance);
		return Profile;
	}

	void UseSkinShading(UMaterial* Mat)
	{
		// The porcelain profile when it is there (built now or by an earlier run), else SSP_skin_unified.
		USubsurfaceProfile* Profile = GKeepSkinProfile ? nullptr : GSkinProfile;
		if (!Profile && !GKeepSkinProfile)
		{
			Profile = LoadObject<USubsurfaceProfile>(nullptr, PorcelainProfilePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		if (!Profile)
		{
			Profile = LoadGroomAsset<USubsurfaceProfile>(TEXT("SSP_skin_unified"));
		}
		if (Profile)
		{
			Mat->SetShadingModel(MSM_SubsurfaceProfile);
			Mat->SubsurfaceProfile = Profile;
		}
	}

	// Average linear colour of the cheek/forehead area of the face texture (centre of the MetaHuman head UVs),
	// so the tint ratio keeps the texture's own detail without brightening or darkening the face.
	FLinearColor AverageColor(UTexture2D* Tex)
	{
		const FLinearColor Fallback(0.45f, 0.30f, 0.24f);
		if (!Tex || !Tex->Source.IsValid() || Tex->Source.GetFormat() != TSF_BGRA8)
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("Face texture: cannot average, using a default"));
			return Fallback;
		}
		int32 Mip = 0;
		while (Mip + 1 < Tex->Source.GetNumMips() && (Tex->Source.GetSizeX() >> Mip) > 512)
		{
			++Mip;
		}
		const int32 W = FMath::Max(1, Tex->Source.GetSizeX() >> Mip), H = FMath::Max(1, Tex->Source.GetSizeY() >> Mip);
		TArray64<uint8> Data;
		if (!Tex->Source.GetMipData(Data, Mip) || Data.Num() < (int64)W * H * 4)
		{
			return Fallback;
		}
		FLinearColor Sum(0, 0, 0, 0);
		int64 N = 0;
		for (int32 Y = H * 30 / 100; Y < H * 50 / 100; ++Y)
		{
			for (int32 X = W * 35 / 100; X < W * 65 / 100; ++X)
			{
				const int64 i = ((int64)Y * W + X) * 4;
				const FColor C(Data[i + 2], Data[i + 1], Data[i], 255);
				if (C.R + C.G + C.B < 60) { continue; }
				Sum += FLinearColor(C);
				++N;
			}
		}
		UE_LOG(LogDLCreatorBuild, Display, TEXT("Face texture %dx%d mip %d, %lld samples"), W, H, Mip, N);
		return N > 0 ? Sum / (float)N : Fallback;
	}

	UMaterialExpressionComponentMask* Channel(UMaterial* Mat, UMaterialExpression* In, int32 Index, int32 Column, int32 Row)
	{
		UMaterialExpressionComponentMask* M = AddNode<UMaterialExpressionComponentMask>(Mat, Column, Row);
		M->R = Index == 0; M->G = Index == 1; M->B = Index == 2; M->A = Index == 3;
		M->Input.Connect(0, In);
		return M;
	}

	UMaterialExpressionCustom* AddCustom(UMaterial* Mat, const TCHAR* Code, const TArray<TPair<FName, UMaterialExpression*>>& Inputs, int32 Column, int32 Row)
	{
		UMaterialExpressionCustom* Node = AddNode<UMaterialExpressionCustom>(Mat, Column, Row);
		Node->Code = Code;
		Node->OutputType = CMOT_Float1;
		Node->Inputs.Reset();
		for (const TPair<FName, UMaterialExpression*>& Pair : Inputs)
		{
			FCustomInput& In = Node->Inputs.AddDefaulted_GetRef();
			In.InputName = Pair.Key;
			In.Input.Connect(0, Pair.Value);
		}
		return Node;
	}

	// ======================= porcelain skin look =======================
	// Four scalar parameters on M_DL_HumanFace(Male) and M_DL_HumanBody, worked the same way on both so the skin
	// matches at the neck (UDLAppearanceComponent::ApplySkinLook sets them from dl.Look.SkinSmooth / SkinSheen /
	// SkinGlow / SkinRosy). 0 = the skin as it was; the defaults (DefaultSkin*) are the porcelain look.
	//   SkinSmooth: less visible pore and micro detail: flatter micro normal and head normal map, softer cavities, and the
	//               face texture's fine light/dark evened out (the lips keep theirs).
	//   SkinSheen:  a gentle even sheen: roughness down to 0.78x, specular +0.1, with a small pore-driven roughness
	//               variation so it never reads as plastic.
	//   SkinGlow:   subsurface strength (Opacity of the profile shading model = scale of the scatter radius, 0.7..1) over
	//               SSP_DL_Porcelain's wider scatter: softer shadow edges, warm light bleeding into the shadows.
	//   SkinRosy:   a faint flush on the cheeks and nose (makeup mask B: apples and nose band) and where the face texture
	//               itself is redder than its average (ears, nose tip; never the lips). A multiply tint: a finish on any
	//               skin colour, not a colour of its own.
	struct FSkinLookParams
	{
		UMaterialExpression* Smooth = nullptr;
		UMaterialExpression* Sheen = nullptr;
		UMaterialExpression* Glow = nullptr;
		UMaterialExpression* Rosy = nullptr;
	};

	FSkinLookParams AddSkinLookParams(UMaterial* Mat, int32 Column, int32 Row)
	{
		auto Param = [Mat, Column](const TCHAR* Name, float Default, int32 AtRow) -> UMaterialExpression*
		{
			UMaterialExpressionScalarParameter* P = AddNode<UMaterialExpressionScalarParameter>(Mat, Column, AtRow);
			P->ParameterName = Name;
			P->DefaultValue = Default;
			P->Group = TEXT("Skin look");
			return P;
		};
		FSkinLookParams Look;
		Look.Smooth = Param(TEXT("SkinSmooth"), DefaultSkinSmooth, Row);
		Look.Sheen = Param(TEXT("SkinSheen"), DefaultSkinSheen, Row + 1);
		Look.Glow = Param(TEXT("SkinGlow"), DefaultSkinGlow, Row + 2);
		Look.Rosy = Param(TEXT("SkinRosy"), DefaultSkinRosy, Row + 3);
		return Look;
	}

	// Body skin cavities (T_skinMicro3_CAV, red): 0.84..1 at SkinSmooth 0, shallower with it.
	UMaterialExpression* SkinCavity(UMaterial* Mat, UMaterialExpression* CavSample, const FSkinLookParams& Look, int32 Column, int32 Row)
	{
		return AddCustom(Mat, TEXT("return lerp(1.0, lerp(0.84, 1.0, C.r), 1.0 - 0.6 * saturate(Sm));"),
			{ { TEXT("C"), CavSample }, { TEXT("Sm"), Look.Smooth } }, Column, Row);
	}

	// Body micro normal (T_SkinMicro3_N at a third at SkinSmooth 0: full strength reads as goosebumps), flatter with SkinSmooth.
	UMaterialExpression* SkinMicroNormal(UMaterial* Mat, UMaterialExpression* NormalSample, const FSkinLookParams& Look, int32 Column, int32 Row)
	{
		UMaterialExpressionCustom* Soft = AddCustom(Mat, TEXT("return normalize(lerp(float3(0, 0, 1), N.rgb, 0.35 * (1.0 - 0.6 * saturate(Sm))));"),
			{ { TEXT("N"), NormalSample }, { TEXT("Sm"), Look.Smooth } }, Column, Row);
		Soft->OutputType = CMOT_Float3;
		return Soft;
	}

	// Body skin roughness: Base at SkinSheen 0, down to 0.78x with it, rougher in the pores (cavity sample, may be null).
	UMaterialExpression* SkinSheenRoughness(UMaterial* Mat, float Base, UMaterialExpression* CavSample, const FSkinLookParams& Look, int32 Column, int32 Row)
	{
		TArray<TPair<FName, UMaterialExpression*>> Inputs;
		Inputs.Add({ TEXT("Sh"), Look.Sheen });
		FString Code = FString::Printf(TEXT("float s = saturate(Sh);\nfloat r = %.4f * lerp(1.0, 0.78, s);\n"), Base);
		if (CavSample)
		{
			Inputs.Add({ TEXT("C"), CavSample });
			Code += TEXT("r *= lerp(1.0, lerp(1.1, 0.97, C.r), s);\n");
		}
		Code += TEXT("return r;");
		return AddCustom(Mat, *Code, Inputs, Column, Row);
	}

	// Skin specular: Base at SkinSheen 0, +0.1 at full sheen.
	UMaterialExpression* SkinSheenSpecular(UMaterial* Mat, float Base, const FSkinLookParams& Look, int32 Column, int32 Row)
	{
		return AddCustom(Mat, *FString::Printf(TEXT("return %.4f + 0.1 * saturate(Sh);"), Base), { { TEXT("Sh"), Look.Sheen } }, Column, Row);
	}

	// Subsurface strength (profile shading reads Opacity as the scatter radius scale): 0.7 at SkinGlow 0, 1 at full glow.
	UMaterialExpression* SkinGlowOpacity(UMaterial* Mat, const FSkinLookParams& Look, int32 Column, int32 Row)
	{
		return AddCustom(Mat, TEXT("return lerp(0.7, 1.0, saturate(Gl));"), { { TEXT("Gl"), Look.Glow } }, Column, Row);
	}

	// ======================= makeup masks =======================
	// Where each makeup layer may go on the MetaHuman head: two RGBA textures in the head's UV0 (the face texture's
	// space), per sex, worked out from the shape of the neutral head export (the one BakeFaceMorphs measures from).
	//   T_DL_MakeupA_<Sex>: R upper eyelid (lash line to crease), G outer wing (past the outer eye corner, rising),
	//                       B upper lash line (thin), A lower lash line (thin).
	//   T_DL_MakeupB_<Sex>: R cheek apples, G cheekbone sweep (towards the temple), B band across the nose and upper
	//                       cheeks, A highlight (top of the cheekbone, nose ridge, under the brow).
	// Weights are set per vertex from distances in cm (head space: +Y forward, +Z up), drawn into UV0 triangle by
	// triangle, grown past the UV island edges and softened a little. M_DL_HumanFace(Male) reads them (MU_* params).
	const TCHAR* MakeupFolder = TEXT("/Game/CharacterCreator/Materials/Makeup");
	constexpr int32 MakeupMaskSize = 1024;

	struct FMakeupMasks
	{
		UTexture2D* A = nullptr;
		UTexture2D* B = nullptr;
		FVector2f MouthUV = FVector2f(0.5f, 0.75f);   // centre of the mouth in UV0 (lipstick styles)
		float MouthRadiusUV = 0.05f;                  // half the mouth's width in UV0
		bool IsValid() const { return A && B; }
	};
	FMakeupMasks GMakeup[2]; // 0 = female, 1 = male (BuildMakeupMasks)

	// A mask texture asset from CPU pixels (BGRA8, Size x Size): linear, mask compression, mips made on build.
	UTexture2D* WriteMaskTexture(const FString& Name, const TArray<uint8>& BGRA, int32 Size, TArray<UPackage*>& ToSave)
	{
		const FString PackagePath = FString(MakeupFolder) / Name;
		UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *(PackagePath + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Tex)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Tex = NewObject<UTexture2D>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Tex);
		}
		Tex->PreEditChange(nullptr);
		Tex->Source.Init(Size, Size, 1, 1, TSF_BGRA8, BGRA.GetData());
		Tex->CompressionSettings = TC_Masks;
		Tex->SRGB = false;
		Tex->MipGenSettings = TMGS_FromTextureGroup;
		Tex->LODGroup = TEXTUREGROUP_Character;
		Tex->PostEditChange();
		Tex->MarkPackageDirty();
		ToSave.AddUnique(Tex->GetPackage());
		return Tex;
	}

	// Separable box blur, edges clamped.
	void BlurMask(TArray<FVector4f>& Img, int32 Size, int32 Radius)
	{
		TArray<FVector4f> Tmp;
		Tmp.SetNumZeroed(Img.Num());
		const float Inv = 1.f / (float)(2 * Radius + 1);
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				FVector4f Sum(0.f, 0.f, 0.f, 0.f);
				for (int32 K = -Radius; K <= Radius; ++K)
				{
					Sum += Img[Y * Size + FMath::Clamp(X + K, 0, Size - 1)];
				}
				Tmp[Y * Size + X] = Sum * Inv;
			}
		}
		for (int32 Y = 0; Y < Size; ++Y)
		{
			for (int32 X = 0; X < Size; ++X)
			{
				FVector4f Sum(0.f, 0.f, 0.f, 0.f);
				for (int32 K = -Radius; K <= Radius; ++K)
				{
					Sum += Tmp[FMath::Clamp(Y + K, 0, Size - 1) * Size + X];
				}
				Img[Y * Size + X] = Sum * Inv;
			}
		}
	}

	// The eye opening of one eye, in cm around the eyeball centre: Dx along the outward side (+ = towards the ear),
	// Dz up. Measured from the open border of the lids when the head has one, else typical values.
	struct FEyeOpening
	{
		FVector3f C = FVector3f::ZeroVector;
		float Radius = 1.2f;
		float Out = 1.f;                       // +1: the ear side is +X
		float Inner = -1.5f, Outer = 1.6f;     // corners (Dx)
		float ZIn = 0.f, ZOut = 0.1f;          // corner heights (Dz)
		float Top = 0.55f, Bottom = -0.45f;    // upper / lower lash line in the middle (Dz)
		bool bFromMesh = false;

		float Half() const { return FMath::Max(0.5f * (Outer - Inner), 0.1f); }
		float T(float Dx) const { return (Dx - 0.5f * (Inner + Outer)) / Half(); } // -1 inner corner, +1 outer corner
		float Corner(float Tc) const { return FMath::Lerp(ZIn, ZOut, 0.5f * (Tc + 1.f)); }
		float UpperZ(float Tc) const { return Corner(Tc) + (Top - 0.5f * (ZIn + ZOut)) * (1.f - Tc * Tc); }
		float LowerZ(float Tc) const { return Corner(Tc) + (Bottom - 0.5f * (ZIn + ZOut)) * (1.f - Tc * Tc); }
	};

	bool BuildMakeupMasks(bool bMale, TArray<UPackage*>& ToSave)
	{
		const TCHAR* Sex = bMale ? TEXT("Male") : TEXT("Female");
		FMakeupMasks& Result = GMakeup[bMale ? 1 : 0];
		Result = FMakeupMasks();
		USkeletalMesh* Neutral = LoadObject<USkeletalMesh>(nullptr, *ExportPath(Sex, TEXT("Base"), TEXT("Head")), nullptr, LOAD_NoWarn | LOAD_Quiet);
		const FMeshDescription* MD = Neutral && Neutral->HasMeshDescription(0) ? Neutral->GetMeshDescription(0) : nullptr;
		if (!MD)
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s makeup masks: no neutral head export %s"), Sex, *ExportPath(Sex, TEXT("Base"), TEXT("Head")));
			return false;
		}
		const FSkeletalMeshConstAttributes Attr(*MD);
		const TVertexAttributesConstRef<FVector3f> P = MD->GetVertexPositions();
		const TVertexInstanceAttributesConstRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		const TPolygonGroupAttributesConstRef<FName> SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
		if (!UVs.IsValid() || UVs.GetNumChannels() < 1)
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s makeup masks: the head has no UVs"), Sex);
			return false;
		}
		const int32 NumIds = MD->Vertices().GetArraySize();

		// Skin triangles (the head slot, the one the face material is on) and the eyeballs.
		TArray<FTriangleID> Skin;
		TArray<uint8> IsSkin;
		IsSkin.Init(0, NumIds);
		FBox3f EyeBox[2] = { FBox3f(ForceInit), FBox3f(ForceInit) };
		for (const FTriangleID T : MD->Triangles().GetElementIDs())
		{
			const FString Slot = SlotNames[MD->GetTrianglePolygonGroup(T)].ToString();
			const int32 Side = Slot.StartsWith(TEXT("eyeLeft")) ? 0 : Slot.StartsWith(TEXT("eyeRight")) ? 1 : -1;
			if (Side >= 0)
			{
				for (const FVertexID V : MD->GetTriangleVertices(T))
				{
					EyeBox[Side] += P[V];
				}
			}
			else if (Slot.ToLower().Contains(TEXT("head")))
			{
				Skin.Add(T);
				for (const FVertexID V : MD->GetTriangleVertices(T))
				{
					IsSkin[V.GetValue()] = 1;
				}
			}
		}
		if (Skin.Num() == 0 || !EyeBox[0].IsValid || !EyeBox[1].IsValid)
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s makeup masks: head slot or eyeballs not found (%d skin triangles)"), Sex, Skin.Num());
			return false;
		}

		// Landmarks: midline, nose tip (most forward midline point, as PaintHeadMasks), eyes, cheek apples, mouth.
		FEyeOpening Eye[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			Eye[Side].C = EyeBox[Side].GetCenter();
			const FVector3f Ext = EyeBox[Side].GetExtent();
			Eye[Side].Radius = FMath::Max(0.5f * (Ext.X + Ext.Z), 0.5f);
		}
		const float MidX = 0.5f * (Eye[0].C.X + Eye[1].C.X);
		Eye[0].Out = Eye[0].C.X >= MidX ? 1.f : -1.f;
		Eye[1].Out = -Eye[0].Out;
		float MinZ = TNumericLimits<float>::Max();
		for (const FVertexID V : MD->Vertices().GetElementIDs())
		{
			if (IsSkin[V.GetValue()])
			{
				MinZ = FMath::Min(MinZ, P[V].Z);
			}
		}
		FVector3f Nose(MidX, -TNumericLimits<float>::Max(), 0.f);
		for (const FVertexID V : MD->Vertices().GetElementIDs())
		{
			if (IsSkin[V.GetValue()] && FMath::Abs(P[V].X - MidX) < 1.5f && P[V].Z > MinZ + 12.f && P[V].Y > Nose.Y)
			{
				Nose = P[V];
			}
		}

		// Eye openings from the lids' open border (edges with one skin triangle) in front of each eyeball.
		{
			TArray<FVector3f> Border;
			for (const FEdgeID E : MD->Edges().GetElementIDs())
			{
				const FVertexID A = MD->GetEdgeVertex(E, 0), B = MD->GetEdgeVertex(E, 1);
				if (MD->GetNumEdgeConnectedTriangles(E) == 1 && IsSkin[A.GetValue()] && IsSkin[B.GetValue()])
				{
					Border.Add(P[A]);
					Border.Add(P[B]);
				}
			}
			for (FEyeOpening& E : Eye)
			{
				TArray<FVector2f> Pts;
				for (const FVector3f& B : Border)
				{
					if (B.Y > E.C.Y + 0.4f * E.Radius && FMath::Abs(B.X - E.C.X) < 2.8f && FMath::Abs(B.Z - E.C.Z) < 1.6f)
					{
						Pts.Add(FVector2f((B.X - E.C.X) * E.Out, B.Z - E.C.Z));
					}
				}
				if (Pts.Num() < 8)
				{
					continue;
				}
				FVector2f In(TNumericLimits<float>::Max(), 0.f), Outer(-TNumericLimits<float>::Max(), 0.f);
				for (const FVector2f& Pt : Pts)
				{
					if (Pt.X < In.X) { In = Pt; }
					if (Pt.X > Outer.X) { Outer = Pt; }
				}
				const float Mid = 0.5f * (In.X + Outer.X), Half = 0.5f * (Outer.X - In.X);
				float Top = -TNumericLimits<float>::Max(), Bottom = TNumericLimits<float>::Max();
				for (const FVector2f& Pt : Pts)
				{
					if (FMath::Abs(Pt.X - Mid) < 0.35f * Half)
					{
						Top = FMath::Max(Top, Pt.Y);
						Bottom = FMath::Min(Bottom, Pt.Y);
					}
				}
				const float Width = Outer.X - In.X;
				if (Width > 2.f && Width < 4.6f && Top - Bottom > 0.3f && Top - Bottom < 2.2f
					&& Top > FMath::Max(In.Y, Outer.Y) + 0.05f && Bottom < FMath::Min(In.Y, Outer.Y) - 0.02f)
				{
					E.Inner = In.X;
					E.Outer = Outer.X;
					E.ZIn = In.Y;
					E.ZOut = Outer.Y;
					E.Top = Top;
					E.Bottom = Bottom;
					E.bFromMesh = true;
				}
			}
		}

		// Cheek apples: the most forward skin about 3.5 cm below and 1 cm outside each eye centre.
		FVector3f Apple[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FEyeOpening& E = Eye[Side];
			const float TX = E.C.X + E.Out * 1.f, TZ = E.C.Z - 3.5f;
			Apple[Side] = FVector3f(TX, E.C.Y - 0.3f, TZ);
			float Best = -TNumericLimits<float>::Max();
			for (const FVertexID V : MD->Vertices().GetElementIDs())
			{
				if (IsSkin[V.GetValue()] && FMath::Abs(P[V].X - TX) < 0.7f && FMath::Abs(P[V].Z - TZ) < 0.7f && P[V].Y > Best)
				{
					Best = P[V].Y;
					Apple[Side] = P[V];
				}
			}
		}

		// Mouth: between the most forward points of the upper and lower lip on the midline.
		FVector3f Mouth(MidX, Nose.Y - 1.5f, Nose.Z - 3.4f);
		{
			FVector3f UpperLip(MidX, -TNumericLimits<float>::Max(), Nose.Z - 2.8f), LowerLip(MidX, -TNumericLimits<float>::Max(), Nose.Z - 4.2f);
			for (const FVertexID V : MD->Vertices().GetElementIDs())
			{
				const FVector3f& Q = P[V];
				if (!IsSkin[V.GetValue()] || FMath::Abs(Q.X - MidX) > 0.5f || Q.Y < Nose.Y - 3.5f)
				{
					continue;
				}
				const float DZ = Q.Z - Nose.Z;
				if (DZ < -1.6f && DZ >= -3.4f && Q.Y > UpperLip.Y) { UpperLip = Q; }
				if (DZ < -3.4f && DZ > -5.5f && Q.Y > LowerLip.Y) { LowerLip = Q; }
			}
			if (UpperLip.Y > -1e30f && LowerLip.Y > -1e30f)
			{
				Mouth = FVector3f(MidX, FMath::Max(UpperLip.Y, LowerLip.Y), 0.5f * (UpperLip.Z + LowerLip.Z));
			}
		}
		{
			// Its place in UV0: the nearest front skin corner. UV per cm from the skin triangles around the mouth.
			float Best = TNumericLimits<float>::Max();
			double AreaUV = 0.0, Area3D = 0.0;
			for (const FTriangleID T : Skin)
			{
				const TArrayView<const FVertexID> Vs = MD->GetTriangleVertices(T);
				const TArrayView<const FVertexInstanceID> VIs = MD->GetTriangleVertexInstances(T);
				for (int32 k = 0; k < 3; ++k)
				{
					const FVector3f& Q = P[Vs[k]];
					const float D = FMath::Square(Q.X - Mouth.X) + FMath::Square(Q.Z - Mouth.Z);
					if (Q.Y > Mouth.Y - 1.5f && D < Best)
					{
						Best = D;
						Result.MouthUV = UVs.Get(VIs[k], 0);
					}
				}
				const FVector3f Centroid = (P[Vs[0]] + P[Vs[1]] + P[Vs[2]]) / 3.f;
				if (FVector3f::Dist(Centroid, Mouth) < 4.f)
				{
					const FVector2f U0 = UVs.Get(VIs[0], 0), U1 = UVs.Get(VIs[1], 0), U2 = UVs.Get(VIs[2], 0);
					AreaUV += 0.5 * FMath::Abs(FVector2f::CrossProduct(U1 - U0, U2 - U0));
					Area3D += 0.5 * FVector3f::CrossProduct(P[Vs[1]] - P[Vs[0]], P[Vs[2]] - P[Vs[0]]).Size();
				}
			}
			const float UVPerCm = Area3D > 1e-6 ? (float)FMath::Sqrt(AreaUV / Area3D) : 0.02f;
			Result.MouthRadiusUV = (bMale ? 2.7f : 2.5f) * UVPerCm;
		}

		// ---------- weights per vertex ----------
		auto Ramp = [](float A, float B, float X) { const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f); return T * T * (3.f - 2.f * T); };
		auto Band = [&Ramp](float X, float Lo, float Hi, float Soft) { return Ramp(Lo - Soft, Lo + Soft, X) * (1.f - Ramp(Hi - Soft, Hi + Soft, X)); };
		// Distance in the X/Z plane (seen from the front) from Q to the segment A-B (given as X/Z).
		auto FrontDist = [](const FVector3f& Q, const FVector2f& A, const FVector2f& B)
		{
			const FVector2f QQ(Q.X, Q.Z), AB = B - A;
			const float L2 = AB.SizeSquared();
			const float U = L2 > 1e-6f ? FMath::Clamp(FVector2f::DotProduct(QQ - A, AB) / L2, 0.f, 1.f) : 0.f;
			return TPair<float, float>(FVector2f::Distance(QQ, A + AB * U), U);
		};
		FVector2f SweepA[2], SweepB[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FEyeOpening& E = Eye[Side];
			SweepA[Side] = FVector2f(Apple[Side].X + E.Out * 0.5f, Apple[Side].Z + 0.4f);
			SweepB[Side] = FVector2f(E.C.X + E.Out * 4.3f, E.C.Z + 0.2f);
		}
		TArray<FVector4f> WA, WB;
		WA.SetNumZeroed(NumIds);
		WB.SetNumZeroed(NumIds);
		for (const FVertexID V : MD->Vertices().GetElementIDs())
		{
			const FVector3f& Q = P[V];
			if (!IsSkin[V.GetValue()] || Q.Y < Nose.Y - 9.f) // only the face, in front of the ears
			{
				continue;
			}
			const int32 Side = FMath::Abs(Q.X - Eye[0].C.X) < FMath::Abs(Q.X - Eye[1].C.X) ? 0 : 1;
			const FEyeOpening& E = Eye[Side];
			const float Dx = (Q.X - E.C.X) * E.Out, Dz = Q.Z - E.C.Z;
			const float T = E.T(Dx), Tc = FMath::Clamp(T, -1.f, 1.f);
			const float Beyond = FMath::Max(0.f, FMath::Abs(T) - 1.f) * E.Half(); // cm past a corner
			const float Up = Dz - E.UpperZ(Tc), Down = E.LowerZ(Tc) - Dz;
			const float EyeFront = Ramp(E.C.Y - 4.f, E.C.Y - 3.f, Q.Y);
			const float Crease = FMath::Lerp(0.45f, 0.9f, 1.f - Tc * Tc);

			// A.r: the upper lid, lash line to crease.
			const float Lid = Ramp(-0.04f, 0.1f, Up) * (1.f - Ramp(Crease * 0.75f, Crease * 1.2f, Up)) * (1.f - Ramp(0.f, 0.45f, Beyond));
			// A.g: the outer wing, from just inside the outer corner out and up (~23 degrees), tapering to a point.
			// 1 along its lower edge (the lash line carried on), fading upwards: a high threshold gives a liner flick.
			float Wing = 0.f;
			const float S = Dx - E.Outer + 0.5f;
			if (S > 0.f)
			{
				const float Along = Ramp(0.f, 0.5f, S) * (1.f - Ramp(1.5f, 2.1f, S));
				const float Past = FMath::Max(0.f, S - 0.5f);
				const float LineZ = S < 0.5f ? E.UpperZ(Tc) : E.ZOut + 0.42f * Past;
				const float Height = FMath::Lerp(0.9f, 0.12f, FMath::Clamp(Past / 1.5f, 0.f, 1.f));
				const float Vz = Dz - LineZ;
				Wing = Along * Ramp(-0.12f, 0.f, Vz) * (1.f - Ramp(0.f, Height, Vz));
			}
			// A.b / A.a: thin bands on the upper (thicker towards the outer corner) and lower lash lines.
			const float LashW = FMath::Lerp(0.09f, 0.16f, Ramp(-0.6f, 1.f, Tc));
			const float UpperLash = Ramp(-0.06f, 0.f, Up) * (1.f - Ramp(LashW, LashW + 0.08f, Up)) * (1.f - Ramp(0.f, 0.2f, Beyond));
			const float LowerLash = Ramp(-0.06f, 0.f, Down) * (1.f - Ramp(0.09f, 0.17f, Down)) * (1.f - Ramp(0.f, 0.15f, Beyond)) * FMath::Lerp(0.6f, 1.f, Ramp(-1.f, 0.f, Tc));

			// B.r: round cheek apples.
			const FVector3f& Ap = Apple[Side];
			const float Apples = (1.f - Ramp(0.6f, 2.4f, FVector3f::Dist(Q, Ap))) * Ramp(Ap.Y - 2.5f, Ap.Y - 1.5f, Q.Y);
			// B.g: sweep along the cheekbone towards the temple, narrowing as it goes.
			const float SideFront = Ramp(Nose.Y - 8.5f, Nose.Y - 7.5f, Q.Y);
			const TPair<float, float> Sw = FrontDist(Q, SweepA[Side], SweepB[Side]);
			const float SweepW = FMath::Lerp(1.1f, 0.55f, Sw.Value);
			const float Sweep = (1.f - Ramp(SweepW * 0.45f, SweepW, Sw.Key)) * SideFront;
			// B.b: band across the nose and the upper cheeks.
			const float Lat = FMath::Abs(Q.X - MidX);
			const float NoseBand = Band(Dz, -2.8f, -1.f, 0.35f) * (1.f - Ramp(3.6f, 4.8f, Lat)) * Ramp(E.C.Y - 3.f, E.C.Y - 2.f, Q.Y);
			// B.a: highlight: top of the cheekbone, the nose ridge, under the brow (outer part).
			const TPair<float, float> Hi = FrontDist(Q, SweepA[Side] + FVector2f(0.f, 0.7f), SweepB[Side] + FVector2f(0.f, 0.7f));
			const float CheekTop = (1.f - Ramp(0.2f, 0.5f, Hi.Key)) * SideFront * 0.9f;
			const float Ridge = (1.f - Ramp(0.25f, 0.7f, Lat)) * Band(Q.Z, Nose.Z + 0.8f, E.C.Z + 0.3f, 0.4f) * Ramp(Nose.Y - 3.5f, Nose.Y - 2.8f, Q.Y);
			const float Brow = Band(Up, Crease * 1.2f + 0.15f, Crease * 1.2f + 0.85f, 0.2f) * Ramp(-0.4f, 0.3f, Tc) * (1.f - Ramp(0.3f, 1.f, Beyond)) * EyeFront;
			const float Highlight = FMath::Max3(CheekTop, Ridge, Brow);

			WA[V.GetValue()] = FVector4f(Lid, Wing, UpperLash, LowerLash) * EyeFront;
			WB[V.GetValue()] = FVector4f(Apples, Sweep, NoseBand, Highlight);
		}

		// ---------- draw into UV0 ----------
		const int32 Size = MakeupMaskSize;
		TArray<FVector4f> ImgA, ImgB;
		ImgA.SetNumZeroed(Size * Size);
		ImgB.SetNumZeroed(Size * Size);
		TArray<uint8> Covered;
		Covered.Init(0, Size * Size);
		auto Edge = [](const FVector2f& A, const FVector2f& B, const FVector2f& C) { return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X); };
		for (const FTriangleID T : Skin)
		{
			const TArrayView<const FVertexID> Vs = MD->GetTriangleVertices(T);
			const TArrayView<const FVertexInstanceID> VIs = MD->GetTriangleVertexInstances(T);
			FVector2f Uv[3];
			for (int32 k = 0; k < 3; ++k)
			{
				Uv[k] = UVs.Get(VIs[k], 0);
			}
			// UVs on another tile (UDIM style) land on the same texture.
			const FVector2f Tile(FMath::FloorToFloat(FMath::Min3(Uv[0].X, Uv[1].X, Uv[2].X)), FMath::FloorToFloat(FMath::Min3(Uv[0].Y, Uv[1].Y, Uv[2].Y)));
			FVector2f Px[3];
			for (int32 k = 0; k < 3; ++k)
			{
				Px[k] = (Uv[k] - Tile) * (float)Size;
			}
			const float Area = Edge(Px[0], Px[1], Px[2]);
			if (FMath::Abs(Area) < 1e-8f)
			{
				continue;
			}
			const int32 X0 = FMath::Max(0, FMath::FloorToInt(FMath::Min3(Px[0].X, Px[1].X, Px[2].X)));
			const int32 X1 = FMath::Min(Size - 1, FMath::CeilToInt(FMath::Max3(Px[0].X, Px[1].X, Px[2].X)));
			const int32 Y0 = FMath::Max(0, FMath::FloorToInt(FMath::Min3(Px[0].Y, Px[1].Y, Px[2].Y)));
			const int32 Y1 = FMath::Min(Size - 1, FMath::CeilToInt(FMath::Max3(Px[0].Y, Px[1].Y, Px[2].Y)));
			const FVector4f* A3[3] = { &WA[Vs[0].GetValue()], &WA[Vs[1].GetValue()], &WA[Vs[2].GetValue()] };
			const FVector4f* B3[3] = { &WB[Vs[0].GetValue()], &WB[Vs[1].GetValue()], &WB[Vs[2].GetValue()] };
			for (int32 Y = Y0; Y <= Y1; ++Y)
			{
				for (int32 X = X0; X <= X1; ++X)
				{
					const FVector2f C((float)X + 0.5f, (float)Y + 0.5f);
					const float W0 = Edge(Px[1], Px[2], C) / Area, W1 = Edge(Px[2], Px[0], C) / Area, W2 = Edge(Px[0], Px[1], C) / Area;
					if (W0 < -0.01f || W1 < -0.01f || W2 < -0.01f)
					{
						continue;
					}
					const int32 I = Y * Size + X;
					const FVector4f VA = *A3[0] * W0 + *A3[1] * W1 + *A3[2] * W2;
					const FVector4f VB = *B3[0] * W0 + *B3[1] * W1 + *B3[2] * W2;
					ImgA[I] = Covered[I] ? FVector4f(FMath::Max(ImgA[I].X, VA.X), FMath::Max(ImgA[I].Y, VA.Y), FMath::Max(ImgA[I].Z, VA.Z), FMath::Max(ImgA[I].W, VA.W)) : VA;
					ImgB[I] = Covered[I] ? FVector4f(FMath::Max(ImgB[I].X, VB.X), FMath::Max(ImgB[I].Y, VB.Y), FMath::Max(ImgB[I].Z, VB.Z), FMath::Max(ImgB[I].W, VB.W)) : VB;
					Covered[I] = 1;
				}
			}
		}
		// Grow past the island edges (so mips and the blur do not pull in black), then soften.
		for (int32 Pass = 0; Pass < 8; ++Pass)
		{
			TArray<uint8> NextCovered = Covered;
			TArray<FVector4f> NextA = ImgA, NextB = ImgB;
			for (int32 Y = 0; Y < Size; ++Y)
			{
				for (int32 X = 0; X < Size; ++X)
				{
					const int32 I = Y * Size + X;
					if (Covered[I])
					{
						continue;
					}
					FVector4f SumA(0.f, 0.f, 0.f, 0.f), SumB(0.f, 0.f, 0.f, 0.f);
					int32 N = 0;
					const int32 Nb[4][2] = { { X - 1, Y }, { X + 1, Y }, { X, Y - 1 }, { X, Y + 1 } };
					for (const int32 (&Q)[2] : Nb)
					{
						if (Q[0] >= 0 && Q[0] < Size && Q[1] >= 0 && Q[1] < Size && Covered[Q[1] * Size + Q[0]])
						{
							SumA += ImgA[Q[1] * Size + Q[0]];
							SumB += ImgB[Q[1] * Size + Q[0]];
							++N;
						}
					}
					if (N > 0)
					{
						NextA[I] = SumA / (float)N;
						NextB[I] = SumB / (float)N;
						NextCovered[I] = 1;
					}
				}
			}
			Covered = MoveTemp(NextCovered);
			ImgA = MoveTemp(NextA);
			ImgB = MoveTemp(NextB);
		}
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			BlurMask(ImgA, Size, 2);
			BlurMask(ImgB, Size, 2);
		}

		auto Pack = [Size](const TArray<FVector4f>& Img, int32 Counts[4])
		{
			TArray<uint8> BGRA;
			BGRA.SetNumUninitialized(Size * Size * 4);
			auto Byte = [](float V) { return (uint8)FMath::Clamp(FMath::RoundToInt(V * 255.f), 0, 255); };
			for (int32 I = 0; I < Size * Size; ++I)
			{
				const FVector4f& C = Img[I];
				BGRA[I * 4 + 0] = Byte(C.Z);
				BGRA[I * 4 + 1] = Byte(C.Y);
				BGRA[I * 4 + 2] = Byte(C.X);
				BGRA[I * 4 + 3] = Byte(C.W);
				Counts[0] += C.X > 0.5f ? 1 : 0;
				Counts[1] += C.Y > 0.5f ? 1 : 0;
				Counts[2] += C.Z > 0.5f ? 1 : 0;
				Counts[3] += C.W > 0.5f ? 1 : 0;
			}
			return BGRA;
		};
		int32 CountA[4] = { 0, 0, 0, 0 }, CountB[4] = { 0, 0, 0, 0 };
		Result.A = WriteMaskTexture(FString::Printf(TEXT("T_DL_MakeupA_%s"), Sex), Pack(ImgA, CountA), Size, ToSave);
		Result.B = WriteMaskTexture(FString::Printf(TEXT("T_DL_MakeupB_%s"), Sex), Pack(ImgB, CountB), Size, ToSave);
		UE_LOG(LogDLCreatorBuild, Display, TEXT("%s makeup masks: %d skin triangles, nose tip %s, eyes %s / %s (lids from %s / %s), mouth UV %s radius %.4f"),
			Sex, Skin.Num(), *Nose.ToString(), *Eye[0].C.ToString(), *Eye[1].C.ToString(), Eye[0].bFromMesh ? TEXT("mesh") : TEXT("defaults"),
			Eye[1].bFromMesh ? TEXT("mesh") : TEXT("defaults"), *Result.MouthUV.ToString(), Result.MouthRadiusUV);
		UE_LOG(LogDLCreatorBuild, Display, TEXT("%s makeup texels over half: lid %d wing %d upper lash %d lower lash %d | apples %d sweep %d nose band %d highlight %d"),
			Sex, CountA[0], CountA[1], CountA[2], CountA[3], CountB[0], CountB[1], CountB[2], CountB[3]);
		return Result.IsValid();
	}

	UMaterial* MakeHumanBodyMaterial()
	{
		UMaterial* Mat = BeginMaterial(TEXT("M_DL_HumanBody"));
		UseSkinShading(Mat);
		const FSkinLookParams Look = AddSkinLookParams(Mat, 6, 0);
		UMaterialExpressionVectorParameter* Color = AddNode<UMaterialExpressionVectorParameter>(Mat, 0, 0);
		Color->ParameterName = TEXT("SkinColor");
		Color->DefaultValue = FLinearColor(0.55f, 0.33f, 0.24f);
		UMaterialExpression* UV = Tiled(Mat, 24.f, 4, 2);
		UMaterialExpression* Cavity = nullptr; // the cloth weave keeps the full cavities; the skin's follow SkinSmooth
		UMaterialExpressionTextureSample* CavS = nullptr;
		if (UTexture* Cav = LoadGroomAsset<UTexture>(TEXT("T_skinMicro3_CAV")))
		{
			CavS = AddTexture(Mat, Cav, UV, 3, 1);
			UMaterialExpressionConstant* Lo = AddNode<UMaterialExpressionConstant>(Mat, 3, 2);
			Lo->R = 0.84f;
			UMaterialExpressionConstant* Hi = AddNode<UMaterialExpressionConstant>(Mat, 3, 3);
			Hi->R = 1.f;
			UMaterialExpressionLinearInterpolate* L = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 2, 1);
			L->A.Connect(0, Lo);
			L->B.Connect(0, Hi);
			L->Alpha.Connect(1, CavS); // red channel
			Cavity = L;
		}
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		UMaterialExpression* SkinBase = Color;
		if (Cavity && CavS)
		{
			UMaterialExpressionMultiply* M = AddNode<UMaterialExpressionMultiply>(Mat, 1, 0);
			M->A.Connect(0, Color);
			M->B.Connect(0, SkinCavity(Mat, CavS, Look, 2, 0));
			SkinBase = M;
		}
		// Vertex colour painted by BuildMorphs: red = base underwear, green = areola (distance ramps, 0.5 = the edge),
		// blue = body region for the armour's DLHide_* switches.
		UMaterialExpressionVertexColor* VC = AddNode<UMaterialExpressionVertexColor>(Mat, 3, 6);
		UMaterialExpressionScalarParameter* Underwear = AddNode<UMaterialExpressionScalarParameter>(Mat, 3, 7);
		Underwear->ParameterName = TEXT("Underwear");
		Underwear->DefaultValue = 1.f;
		UMaterialExpression* ClothMask = AddCustom(Mat, TEXT("return saturate((C.r - 0.5) * 24.0 + 0.5) * U;"), { { TEXT("C"), VC }, { TEXT("U"), Underwear } }, 2, 6);
		UMaterialExpressionVectorParameter* ClothColor = AddNode<UMaterialExpressionVectorParameter>(Mat, 2, 7);
		ClothColor->ParameterName = TEXT("ClothColor");
		ClothColor->DefaultValue = FLinearColor(0.045f, 0.035f, 0.03f);
		UMaterialExpression* ClothBase = ClothColor;
		if (Cavity)
		{
			UMaterialExpressionMultiply* Weave = AddNode<UMaterialExpressionMultiply>(Mat, 1, 7);
			Weave->A.Connect(0, ClothColor);
			Weave->B.Connect(0, Cavity);
			ClothBase = Weave;
		}
		UMaterialExpressionConstant3Vector* AreolaTint = AddNode<UMaterialExpressionConstant3Vector>(Mat, 2, 9);
		AreolaTint->Constant = FLinearColor(0.8f, 0.5f, 0.52f); // soft rosy pink, stylised
		UMaterialExpressionMultiply* AreolaColor = AddNode<UMaterialExpressionMultiply>(Mat, 1, 9);
		AreolaColor->A.Connect(0, SkinBase);
		AreolaColor->B.Connect(0, AreolaTint);
		UMaterialExpressionLinearInterpolate* WithAreola = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 1, 8);
		WithAreola->A.Connect(0, SkinBase);
		WithAreola->B.Connect(0, AreolaColor);
		WithAreola->Alpha.Connect(0, AddCustom(Mat, TEXT("return saturate((C.g - 0.5) * 10.0 + 0.5) * 0.7 + saturate((C.g - 0.82) * 12.0) * 0.3;"), { { TEXT("C"), VC } }, 2, 8));
		UMaterialExpressionLinearInterpolate* Base = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 0, 6);
		Base->A.Connect(0, WithAreola);
		Base->B.Connect(0, ClothBase);
		Base->Alpha.Connect(0, ClothMask);
		Out->BaseColor.Connect(0, Base);
		if (UTexture* Micro = LoadGroomAsset<UTexture>(TEXT("T_SkinMicro3_N")))
		{
			// Softened to a third (full strength reads as goosebumps on smooth stylised skin), and flatter with SkinSmooth.
			Out->Normal.Connect(0, SkinMicroNormal(Mat, AddTexture(Mat, Micro, UV, 2, 3), Look, 1, 3));
		}
		UMaterialExpressionLinearInterpolate* Rough = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 0, 4);
		Rough->ConstA = 0.6f; // soft matte skin at SkinSheen 0 (much lower reads as wet or oily)
		Rough->ConstB = 0.82f;
		Rough->A.Connect(0, SkinSheenRoughness(Mat, 0.6f, CavS, Look, 1, 4));
		Rough->Alpha.Connect(0, ClothMask);
		UMaterialExpressionLinearInterpolate* Spec = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 0, 5);
		Spec->ConstA = 0.3f;
		Spec->ConstB = 0.25f;
		Spec->A.Connect(0, SkinSheenSpecular(Mat, 0.3f, Look, 1, 5));
		Spec->Alpha.Connect(0, ClothMask);
		Out->Roughness.Connect(0, Rough);
		Out->Specular.Connect(0, Spec);
		Out->Opacity.Connect(0, SkinGlowOpacity(Mat, Look, 0, 10));
		// Armour hides the skin it covers: DLHide_<Region> = 1 cuts that region out.
		{
			const TCHAR* Regions[] = { TEXT("Hands"), TEXT("Forearms"), TEXT("UpperArms"), TEXT("Torso"), TEXT("Hips"), TEXT("Thighs"), TEXT("Shins"), TEXT("Feet") };
			TArray<TPair<FName, UMaterialExpression*>> Inputs;
			Inputs.Add({ TEXT("C"), VC });
			for (int32 i = 0; i < 8; ++i)
			{
				UMaterialExpressionScalarParameter* Hide = AddNode<UMaterialExpressionScalarParameter>(Mat, 3, 12 + i);
				Hide->ParameterName = FName(*(FString(TEXT("DLHide_")) + Regions[i]));
				Hide->DefaultValue = 0.f;
				Inputs.Add({ FName(*FString::Printf(TEXT("H%d"), i)), Hide });
			}
			Mat->BlendMode = BLEND_Masked;
			Mat->OpacityMaskClipValue = 0.5f;
			Out->OpacityMask.Connect(0, AddCustom(Mat, TEXT("float i = floor(C.b * 7.0 + 0.5);\nfloat h = i < 0.5 ? H0 : i < 1.5 ? H1 : i < 2.5 ? H2 : i < 3.5 ? H3 : i < 4.5 ? H4 : i < 5.5 ? H5 : i < 6.5 ? H6 : H7;\nreturn 1.0 - h;"), Inputs, 1, 12));
		}
		Mat->PostEditChange();
		return Mat;
	}

	// bMale: M_DL_HumanFaceMale, the same skin plus a shaved-beard shadow. Where the shadow goes is painted into the
	// male head's vertex colour (red) by PaintBeardMask; the lips are kept clear by their colour in the face texture.
	UMaterial* MakeHumanFaceMaterial(bool bMale)
	{
		UMaterial* Mat = BeginMaterial(bMale ? TEXT("M_DL_HumanFaceMale") : TEXT("M_DL_HumanFace"));
		UseSkinShading(Mat);
		const FSkinLookParams Look = AddSkinLookParams(Mat, 8, 0);
		UTexture2D* BC = LoadGroomAsset<UTexture2D>(TEXT("T_Head_BC_VT"));
		const FLinearColor Ref = AverageColor(BC);
		UE_LOG(LogDLCreatorBuild, Display, TEXT("Face texture average colour %s"), *Ref.ToString());
		UMaterialExpressionVectorParameter* Color = AddNode<UMaterialExpressionVectorParameter>(Mat, 0, 0);
		Color->ParameterName = TEXT("SkinColor");
		Color->DefaultValue = Ref;
		UMaterialExpressionVectorParameter* RefNode = AddNode<UMaterialExpressionVectorParameter>(Mat, 0, 1);
		RefNode->ParameterName = TEXT("TextureAverage");
		RefNode->DefaultValue = Ref;
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		UMaterialExpressionTextureSample* FaceTex = nullptr;
		if (BC)
		{
			// Base colour = the chosen skin colour shaded by the face texture: the texture's light and dark in full
			// (pores, folds), but only a third of its colour shifts, except on the lips. The texture is redder on the
			// cheeks, where its average is taken, than anywhere else: taken in full, that left the rest of the face
			// greenish against the body, most of all on pale and grey skin colours.
			UMaterialExpressionTextureSample* Tex = AddTexture(Mat, BC, nullptr, 3, 0);
			FaceTex = Tex;
			UMaterialExpressionCustom* M = AddCustom(Mat,
				TEXT("float3 w = float3(0.3, 0.59, 0.11);\n")
				TEXT("float3 ratio = T.rgb / max(R.rgb, 0.001);\n")
				TEXT("float lum = dot(T.rgb, w) / max(dot(R.rgb, w), 0.001);\n")
				TEXT("float lip = saturate((T.r / (T.g + 0.01) - 1.12 * R.r / max(R.g, 0.01)) * 5.0);\n")
				TEXT("float3 detail = lerp(float3(lum, lum, lum), ratio, lerp(0.35, 1.0, lip));\n")
				TEXT("return S.rgb * detail;"),
				{ { TEXT("T"), Tex }, { TEXT("R"), RefNode }, { TEXT("S"), Color } }, 1, 0);
			M->OutputType = CMOT_Float3;
			// Where the baked texture is empty (black, e.g. the lower neck) fall back to the plain skin colour,
			// so there is no dark ring where the head meets the body.
			UMaterialExpressionConstant* Gain = AddNode<UMaterialExpressionConstant>(Mat, 3, 2);
			Gain->R = 12.f;
			UMaterialExpressionMultiply* Lit = AddNode<UMaterialExpressionMultiply>(Mat, 2, 2);
			Lit->A.Connect(1, Tex); // red channel
			Lit->B.Connect(0, Gain);
			UMaterialExpressionSaturate* Has = AddNode<UMaterialExpressionSaturate>(Mat, 2, 3);
			Has->Input.Connect(0, Lit);
			UMaterialExpressionLinearInterpolate* L = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 0, 2);
			L->A.Connect(0, Color);
			L->B.Connect(0, M);
			L->Alpha.Connect(0, Has);
			if (!bMale)
			{
				Out->BaseColor.Connect(0, L);
			}
			else
			{
				// Lip-ness: how much redder than the average skin this texel is (red / green).
				UMaterialExpressionDivide* RG = AddNode<UMaterialExpressionDivide>(Mat, 5, 6);
				RG->A.Connect(0, Channel(Mat, Tex, 0, 6, 6));
				UMaterialExpressionAdd* G = AddNode<UMaterialExpressionAdd>(Mat, 6, 7);
				G->A.Connect(0, Channel(Mat, Tex, 1, 7, 7));
				G->ConstB = 0.01f;
				RG->B.Connect(0, G);
				UMaterialExpressionAdd* Off = AddNode<UMaterialExpressionAdd>(Mat, 4, 6);
				Off->A.Connect(0, RG);
				Off->ConstB = -1.12f * Ref.R / FMath::Max(Ref.G, 0.01f);
				UMaterialExpressionMultiply* Steep = AddNode<UMaterialExpressionMultiply>(Mat, 3, 6);
				Steep->A.Connect(0, Off);
				Steep->ConstB = 5.f;
				UMaterialExpressionSaturate* Lip = AddNode<UMaterialExpressionSaturate>(Mat, 2, 6);
				Lip->Input.Connect(0, Steep);
				UMaterialExpressionLinearInterpolate* NotLip = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 1, 6);
				NotLip->ConstA = 1.f;
				NotLip->ConstB = 0.f;
				NotLip->Alpha.Connect(0, Lip);
				UMaterialExpressionVertexColor* VC = AddNode<UMaterialExpressionVertexColor>(Mat, 2, 5);
				UMaterialExpressionScalarParameter* Amount = AddNode<UMaterialExpressionScalarParameter>(Mat, 2, 4);
				Amount->ParameterName = TEXT("Stubble");
				Amount->DefaultValue = 0.6f;
				UMaterialExpressionMultiply* A1 = AddNode<UMaterialExpressionMultiply>(Mat, 1, 5);
				A1->A.Connect(0, Channel(Mat, VC, 0, 1, 7));
				A1->B.Connect(0, Amount);
				UMaterialExpressionMultiply* Stubble = AddNode<UMaterialExpressionMultiply>(Mat, 0, 6);
				Stubble->A.Connect(0, A1);
				Stubble->B.Connect(0, NotLip);
				// Shadow: the skin darkened and pulled slightly towards blue-grey, like hair just under the skin.
				UMaterialExpressionConstant3Vector* Tint = AddNode<UMaterialExpressionConstant3Vector>(Mat, 1, 4);
				Tint->Constant = FLinearColor(0.38f, 0.40f, 0.43f);
				UMaterialExpressionMultiply* Shadow = AddNode<UMaterialExpressionMultiply>(Mat, 0, 4);
				Shadow->A.Connect(0, L);
				Shadow->B.Connect(0, Tint);
				UMaterialExpressionLinearInterpolate* Final = AddNode<UMaterialExpressionLinearInterpolate>(Mat, -1, 3);
				Final->A.Connect(0, L);
				Final->B.Connect(0, Shadow);
				Final->Alpha.Connect(0, Stubble);
				Out->BaseColor.Connect(0, Final);
				UMaterialExpressionLinearInterpolate* R = AddNode<UMaterialExpressionLinearInterpolate>(Mat, -1, 5);
				R->ConstA = 0.46f;
				R->ConstB = 0.6f;
				R->Alpha.Connect(0, Stubble);
				Out->Roughness.Connect(0, R);
			}
		}
		else
		{
			Out->BaseColor.Connect(0, Color);
		}

		// Porcelain finish over the skin (before the makeup, which goes on top of it). SkinSmooth evens out the face
		// texture's fine light and dark: the shading factor it put on the skin colour (the same detail as above) is
		// compressed towards 1, so pores and blotches fade while the skin colour stays. SkinRosy: a faint flush (see
		// "porcelain skin look"). Alpha = SkinSheen's roughness factor, with a little more roughness in the darker pores.
		UMaterialExpression* SheenFactor = nullptr;
		const FMakeupMasks& LookMasks = GMakeup[bMale ? 1 : 0];
		if (FaceTex && Out->BaseColor.Expression)
		{
			TArray<TPair<FName, UMaterialExpression*>> Inputs;
			Inputs.Add({ TEXT("Base"), Out->BaseColor.Expression });
			Inputs.Add({ TEXT("T"), FaceTex });
			Inputs.Add({ TEXT("R"), RefNode });
			Inputs.Add({ TEXT("Sm"), Look.Smooth });
			Inputs.Add({ TEXT("Sh"), Look.Sheen });
			Inputs.Add({ TEXT("Ro"), Look.Rosy });
			FString Code = TEXT("float3 w = float3(0.3, 0.59, 0.11);\n")
				TEXT("float has = saturate(T.r * 12.0);\n")
				TEXT("float3 ratio = T.rgb / max(R.rgb, 0.001);\n")
				TEXT("float lum = dot(T.rgb, w) / max(dot(R.rgb, w), 0.001);\n")
				TEXT("float redness = T.r / (T.g + 0.01);\n")
				TEXT("float refRed = R.r / max(R.g, 0.01);\n")
				TEXT("float lip = saturate((redness - 1.12 * refRed) * 5.0);\n")
				TEXT("float3 detail = max(lerp(float3(lum, lum, lum), ratio, lerp(0.35, 1.0, lip)), 0.02);\n")
				TEXT("float k = 0.45 * saturate(Sm) * (1.0 - lip);\n")
				TEXT("float3 even = clamp(pow(detail, float3(-k, -k, -k)), 0.5, 2.0);\n")
				TEXT("float3 c = Base.rgb * lerp(float3(1.0, 1.0, 1.0), even, has);\n")
				TEXT("float flush = saturate((redness - 1.03 * refRed) * 3.0) * (1.0 - lip) * has;\n");
			if (LookMasks.IsValid())
			{
				UMaterialExpressionTextureSample* LookMaskB = AddTexture(Mat, LookMasks.B, nullptr, 3, 22);
				Inputs.Add({ TEXT("MB"), LookMaskB });
				Inputs.Add({ TEXT("UV"), AddNode<UMaterialExpressionTextureCoordinate>(Mat, 3, 23) });
				Code += FString::Printf(TEXT("float2 mouth = float2(%.5f, %.5f);\nfloat mouthR = max(%.5f, 0.0001);\n"), LookMasks.MouthUV.X, LookMasks.MouthUV.Y, LookMasks.MouthRadiusUV);
				Code += TEXT("flush *= smoothstep(1.3, 2.0, length(UV.xy - mouth) / mouthR);\n")
					TEXT("float area = saturate(MB.r * 0.85 + MB.b * 0.45);\n");
			}
			else
			{
				Code += TEXT("float area = 0.0;\n");
			}
			Code += TEXT("float rosy = saturate(area + flush * 0.6) * saturate(Ro);\n")
				TEXT("c = lerp(c, c * float3(1.08, 0.82, 0.85), rosy * 0.55);\n")
				TEXT("float s = saturate(Sh);\n")
				TEXT("float rv = lerp(1.0, clamp(1.0 + (1.0 - lum) * 0.3, 0.9, 1.12), s * has);\n")
				TEXT("return float4(c, lerp(1.0, 0.78, s) * rv);");
			UMaterialExpressionCustom* Porcelain = AddCustom(Mat, *Code, Inputs, 1, 22);
			Porcelain->Inputs[0].Input.Connect(Out->BaseColor.OutputIndex, Out->BaseColor.Expression);
			Porcelain->OutputType = CMOT_Float4;
			UMaterialExpressionComponentMask* PorcelainRGB = AddNode<UMaterialExpressionComponentMask>(Mat, 0, 22);
			PorcelainRGB->R = true; PorcelainRGB->G = true; PorcelainRGB->B = true; PorcelainRGB->A = false;
			PorcelainRGB->Input.Connect(0, Porcelain);
			Out->BaseColor.Expression = nullptr;
			Out->BaseColor.Connect(0, PorcelainRGB);
			SheenFactor = Channel(Mat, Porcelain, 3, 0, 23);
		}
		else
		{
			SheenFactor = AddCustom(Mat, TEXT("return lerp(1.0, 0.78, saturate(Sh));"), { { TEXT("Sh"), Look.Sheen } }, 0, 23);
		}

		if (UTexture* N = LoadGroomAsset<UTexture>(TEXT("T_Head_N_VT")))
		{
			// SkinSmooth flattens the head's normal map (pores, fine lines) by up to half; the face's forms stay.
			UMaterialExpressionCustom* Flat = AddCustom(Mat, TEXT("return normalize(lerp(N.rgb, float3(0, 0, 1), 0.5 * saturate(Sm)));"),
				{ { TEXT("N"), AddTexture(Mat, N, nullptr, 2, 3) }, { TEXT("Sm"), Look.Smooth } }, 1, 3);
			Flat->OutputType = CMOT_Float3;
			Out->Normal.Connect(0, Flat);
		}
		UMaterialExpressionConstant* Rough = AddNode<UMaterialExpressionConstant>(Mat, 0, 4);
		Rough->R = 0.46f;
		if (!Out->Roughness.IsConnected())
		{
			Out->Roughness.Connect(0, Rough);
		}
		Out->Specular.Connect(0, SkinSheenSpecular(Mat, 0.4f, Look, 0, 5));

		// Makeup (FDLAppearance::Makeup, set as MU_<Layer>Color / Amount / Gloss / Style): six layers over the skin, in
		// this order: freckles, blush, highlighter, eyeshadow, eyeliner, lipstick. Each is lerp(skin, colour, mask *
		// Amount), and Gloss makes it shinier (lower roughness). The masks come from BuildMakeupMasks; lipstick uses the
		// lips' own colour in the face texture, near the mouth. Amount 0 (the default) leaves the face as it was.
		const FMakeupMasks& Masks = GMakeup[bMale ? 1 : 0];
		if (FaceTex && Masks.IsValid() && Out->BaseColor.Expression && Out->Roughness.Expression)
		{
			struct FLayerParams { const TCHAR* Name; const TCHAR* Short; FColor Default; };
			static const FLayerParams Layers[] =
			{
				{ TEXT("Lipstick"), TEXT("Li"), FColor(150, 40, 60) },
				{ TEXT("Blush"), TEXT("Bl"), FColor(200, 95, 95) },
				{ TEXT("Eyeshadow"), TEXT("Es"), FColor(110, 70, 95) },
				{ TEXT("Eyeliner"), TEXT("El"), FColor(22, 16, 16) },
				{ TEXT("Highlighter"), TEXT("Hi"), FColor(255, 240, 220) },
				{ TEXT("Freckles"), TEXT("Fr"), FColor(120, 72, 48) },
			};
			// The mask samples are kept so their RGBA output (index 5) can be wired after AddCustom, which connects
			// output 0 (RGB only); the shader reads MA.a (lower lash line) and MB.a (highlight).
			UMaterialExpressionTextureSample* MaskA = AddTexture(Mat, Masks.A, nullptr, 3, 24);
			UMaterialExpressionTextureSample* MaskB = AddTexture(Mat, Masks.B, nullptr, 3, 25);
			TArray<TPair<FName, UMaterialExpression*>> Inputs;
			Inputs.Add({ TEXT("Base"), Out->BaseColor.Expression });
			Inputs.Add({ TEXT("T"), FaceTex });
			Inputs.Add({ TEXT("R"), RefNode });
			Inputs.Add({ TEXT("MA"), MaskA });
			Inputs.Add({ TEXT("MB"), MaskB });
			Inputs.Add({ TEXT("UV"), AddNode<UMaterialExpressionTextureCoordinate>(Mat, 3, 26) });
			int32 Row = 27;
			for (const FLayerParams& L : Layers)
			{
				UMaterialExpressionVectorParameter* LayerColor = AddNode<UMaterialExpressionVectorParameter>(Mat, 3, Row++);
				LayerColor->ParameterName = FName(*FString::Printf(TEXT("MU_%sColor"), L.Name));
				LayerColor->DefaultValue = FLinearColor::FromSRGBColor(L.Default);
				Inputs.Add({ FName(*FString::Printf(TEXT("%sC"), L.Short)), LayerColor });
				// <Short>A = Amount, <Short>G = Gloss, <Short>S = Style.
				for (const TCHAR* What : { TEXT("Amount"), TEXT("Gloss"), TEXT("Style") })
				{
					UMaterialExpressionScalarParameter* Param = AddNode<UMaterialExpressionScalarParameter>(Mat, 3, Row++);
					Param->ParameterName = FName(*FString::Printf(TEXT("MU_%s%s"), L.Name, What));
					Param->DefaultValue = 0.f;
					Inputs.Add({ FName(*FString::Printf(TEXT("%s%c"), L.Short, What[0])), Param });
				}
			}
			FString Code = FString::Printf(TEXT("float2 mouth = float2(%.5f, %.5f);\nfloat mouthR = max(%.5f, 0.0001);\n"), Masks.MouthUV.X, Masks.MouthUV.Y, Masks.MouthRadiusUV);
			Code += TEXT("float3 c = Base.rgb;\n")
				TEXT("float g = 0.0;\n")
				TEXT("float2 uv = UV.xy;\n")
				// Freckles: small dots on a fine grid, a dot in a share of the cells (style: light / nose band / dense).
				TEXT("float2 cell = floor(uv * 190.0);\n")
				TEXT("float2 inCell = frac(uv * 190.0) - 0.5;\n")
				TEXT("float h1 = frac(sin(dot(cell, float2(12.9898, 78.233))) * 43758.5453);\n")
				TEXT("float h2 = frac(sin(dot(cell, float2(39.3468, 11.135))) * 24634.6345);\n")
				TEXT("float h3 = frac(sin(dot(cell, float2(73.156, 52.235))) * 15731.743);\n")
				TEXT("float dotR = lerp(0.16, 0.32, h3);\n")
				TEXT("float frDense = FrS < 0.5 ? 0.42 : (FrS < 1.5 ? 0.5 : 0.75);\n")
				TEXT("float spot = h1 < frDense ? 1.0 - smoothstep(dotR * 0.55, dotR, length(inCell - (float2(h2, h3) - 0.5) * 0.45)) : 0.0;\n")
				TEXT("float frArea = FrS < 0.5 ? saturate(MB.r + MB.b) : (FrS < 1.5 ? MB.b : saturate((MB.r + MB.g + MB.b) * 1.4));\n")
				TEXT("c = lerp(c, FrC.rgb, saturate(spot * frArea * FrA * lerp(0.55, 0.9, h2)));\n")
				// Blush: apples / sweep / across the nose.
				TEXT("float blM = BlS < 0.5 ? MB.r : (BlS < 1.5 ? MB.g : MB.b);\n")
				TEXT("c = lerp(c, BlC.rgb, saturate(blM * BlA) * 0.65);\n")
				TEXT("g = max(g, blM * BlA * BlG);\n")
				// Highlighter: cheekbones / glow; lightens (screen) and shines.
				TEXT("float hiM = HiS < 0.5 ? MB.g * 0.6 : saturate(MB.a + MB.g * 0.5);\n")
				TEXT("float hiW = saturate(hiM * HiA);\n")
				TEXT("c = lerp(c, 1.0 - (1.0 - c) * (1.0 - HiC.rgb), hiW * 0.8);\n")
				TEXT("g = max(g, hiW * lerp(0.45, 1.0, HiG));\n")
				// Eyeshadow: lid / smoky (wider, multiplied darker) / wing.
				TEXT("float esM = EsS < 0.5 ? MA.r : (EsS < 1.5 ? saturate(MA.r + MA.g * 0.5) : saturate(MA.r * 0.6 + MA.g));\n")
				TEXT("float smoky = (EsS > 0.5 && EsS < 1.5) ? 1.0 : 0.0;\n")
				TEXT("float3 esCol = lerp(EsC.rgb, c * EsC.rgb * 0.55, smoky);\n")
				TEXT("c = lerp(c, esCol, saturate(esM * EsA) * 0.9);\n")
				TEXT("g = max(g, esM * EsA * EsG);\n")
				// Eyeliner: thin / winged (a flick along the wing's lower edge) / bold (upper and lower lash lines).
				TEXT("float wingTip = saturate((MA.g - 0.72) * 5.0);\n")
				TEXT("float elM = ElS < 0.5 ? MA.b : (ElS < 1.5 ? saturate(MA.b + wingTip) : saturate((MA.b + MA.a) * 1.3));\n")
				TEXT("c = lerp(c, ElC.rgb, saturate(elM * ElA));\n")
				TEXT("g = max(g, elM * ElA * ElG);\n")
				// Lipstick: full / centre stain / ombre (darker towards the edge of the lips).
				TEXT("float lipT = saturate((T.r / (T.g + 0.01) - 1.12 * R.r / max(R.g, 0.01)) * 5.0);\n")
				TEXT("float md = length(uv - mouth) / mouthR;\n")
				TEXT("float lip = lipT * (1.0 - smoothstep(1.0, 1.35, md));\n")
				TEXT("float liM = (LiS > 0.5 && LiS < 1.5) ? lip * (1.0 - smoothstep(0.2, 0.75, md)) : lip;\n")
				TEXT("float ombre = LiS > 1.5 ? 1.0 : 0.0;\n")
				TEXT("float3 liCol = lerp(LiC.rgb, LiC.rgb * lerp(0.4, 1.0, 1.0 - smoothstep(0.3, 0.95, md)), ombre);\n")
				TEXT("c = lerp(c, liCol, saturate(liM * LiA) * 0.92);\n")
				TEXT("g = max(g, liM * LiA * LiG);\n")
				TEXT("return float4(c, saturate(g));");
			UMaterialExpressionCustom* Makeup = AddCustom(Mat, *Code, Inputs, 2, 24);
			Makeup->Inputs[0].Input.Connect(Out->BaseColor.OutputIndex, Out->BaseColor.Expression);
			Makeup->Inputs[3].Input.Connect(5, MaskA); // RGBA
			Makeup->Inputs[4].Input.Connect(5, MaskB); // RGBA
			Makeup->OutputType = CMOT_Float4;
			UMaterialExpressionComponentMask* MakeupRGB = AddNode<UMaterialExpressionComponentMask>(Mat, 1, 24);
			MakeupRGB->R = true; MakeupRGB->G = true; MakeupRGB->B = true; MakeupRGB->A = false;
			MakeupRGB->Input.Connect(0, Makeup);
			Out->BaseColor.Expression = nullptr;
			Out->BaseColor.Connect(0, MakeupRGB);
			UMaterialExpressionCustom* Glossy = AddCustom(Mat, TEXT("return lerp(Rg, 0.1, saturate(G));"),
				{ { TEXT("Rg"), Out->Roughness.Expression }, { TEXT("G"), Channel(Mat, Makeup, 3, 1, 25) } }, 0, 25);
			Glossy->Inputs[0].Input.Connect(Out->Roughness.OutputIndex, Out->Roughness.Expression);
			Out->Roughness.Expression = nullptr;
			Out->Roughness.Connect(0, Glossy);
		}
		else
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s: no makeup layers (face texture or makeup masks missing; run -Makeup or -MetaHuman)"), *Mat->GetName());
		}

		// SkinSheen: the face's roughness (skin, lips and makeup gloss alike) times the porcelain factor.
		if (Out->Roughness.Expression && SheenFactor)
		{
			UMaterialExpressionMultiply* Sheen = AddNode<UMaterialExpressionMultiply>(Mat, -1, 25);
			Sheen->A.Connect(Out->Roughness.OutputIndex, Out->Roughness.Expression);
			Sheen->B.Connect(0, SheenFactor);
			Out->Roughness.Expression = nullptr;
			Out->Roughness.Connect(0, Sheen);
		}

		// Scalp under strand hair: where hair grows (vertex colour alpha = 1 - shade, PaintHeadMasks) the skin is
		// shaded with the hair colour, so no bare skin shows between the strands. The shade is gone at the hairline.
		// ScalpHair = 0 for a bald head.
		{
			UMaterialExpressionVertexColor* HairVC = AddNode<UMaterialExpressionVertexColor>(Mat, -2, 18);
			UMaterialExpressionScalarParameter* ScalpHair = AddNode<UMaterialExpressionScalarParameter>(Mat, -2, 19);
			ScalpHair->ParameterName = TEXT("ScalpHair");
			ScalpHair->DefaultValue = 0.f;
			UMaterialExpressionVectorParameter* ScalpColor = AddNode<UMaterialExpressionVectorParameter>(Mat, -2, 20);
			ScalpColor->ParameterName = TEXT("ScalpColor");
			ScalpColor->DefaultValue = FLinearColor(0.02f, 0.012f, 0.008f);
			UMaterialExpressionCustom* Mask = AddCustom(Mat, TEXT("return saturate(1.0 - A) * H;"), { { TEXT("A"), HairVC }, { TEXT("H"), ScalpHair } }, -3, 18);
			Mask->Inputs[0].Input.Connect(4, HairVC); // alpha
			// Hair at the roots lies in its own shadow: darker than the lit strands.
			UMaterialExpressionMultiply* Dark = AddNode<UMaterialExpressionMultiply>(Mat, -3, 20);
			Dark->A.Connect(0, ScalpColor);
			Dark->ConstB = 0.6f;
			auto Shade = [&](FExpressionInput& In, UMaterialExpression* To, float ConstTo, int32 Row)
			{
				UMaterialExpressionLinearInterpolate* B = AddNode<UMaterialExpressionLinearInterpolate>(Mat, -4, Row);
				if (In.Expression)
				{
					B->A.Connect(In.OutputIndex, In.Expression);
				}
				if (To)
				{
					B->B.Connect(0, To);
				}
				else
				{
					B->ConstB = ConstTo;
				}
				B->Alpha.Connect(0, Mask);
				In.Expression = nullptr;
				In.Connect(0, B);
			};
			Shade(Out->BaseColor, Dark, 0.f, 19);
			Shade(Out->Roughness, nullptr, 0.85f, 21);
		}

		// Neck: vertex colour green (PaintHeadMasks) fades the face skin into exactly what M_DL_HumanBody draws,
		// so where the head mesh overlaps the body at the collar there is no visible edge.
		UMaterialExpressionVertexColor* NeckVC = AddNode<UMaterialExpressionVertexColor>(Mat, -2, 8);
		UMaterialExpressionComponentMask* Neck = Channel(Mat, NeckVC, 1, -2, 9);
		auto BlendToBody = [&](FExpressionInput& In, UMaterialExpression* Body, int32 Row)
		{
			UMaterialExpressionLinearInterpolate* B = AddNode<UMaterialExpressionLinearInterpolate>(Mat, -3, Row);
			if (In.Expression)
			{
				B->A.Connect(In.OutputIndex, In.Expression);
			}
			else
			{
				UMaterialExpressionConstant3Vector* Flat = AddNode<UMaterialExpressionConstant3Vector>(Mat, -2, Row);
				Flat->Constant = FLinearColor(0.f, 0.f, 1.f);
				B->A.Connect(0, Flat);
			}
			B->B.Connect(0, Body);
			B->Alpha.Connect(0, Neck);
			In.Expression = nullptr;
			In.Connect(0, B);
		};
		UMaterialExpression* BodyUV = Tiled(Mat, 9.f, -1, 10);
		UMaterialExpression* BodyColor = Color;
		UMaterialExpressionTextureSample* NeckCav = nullptr;
		if (UTexture* Cav = LoadGroomAsset<UTexture>(TEXT("T_skinMicro3_CAV")))
		{
			// The same cavities, micro normal, roughness and specular as M_DL_HumanBody, porcelain look included.
			NeckCav = AddTexture(Mat, Cav, BodyUV, -1, 11);
			UMaterialExpressionMultiply* BM = AddNode<UMaterialExpressionMultiply>(Mat, -2, 12);
			BM->A.Connect(0, Color);
			BM->B.Connect(0, SkinCavity(Mat, NeckCav, Look, -2, 11));
			BodyColor = BM;
		}
		BlendToBody(Out->BaseColor, BodyColor, 8);
		if (UTexture* Micro = LoadGroomAsset<UTexture>(TEXT("T_SkinMicro3_N")))
		{
			// Same softened micro normal as M_DL_HumanBody, so the neck matches the chest below the seam.
			BlendToBody(Out->Normal, SkinMicroNormal(Mat, AddTexture(Mat, Micro, BodyUV, -2, 13), Look, -1, 13), 13);
		}
		BlendToBody(Out->Roughness, SkinSheenRoughness(Mat, 0.6f, NeckCav, Look, -2, 14), 14); // matches the body skin
		BlendToBody(Out->Specular, SkinSheenSpecular(Mat, 0.3f, Look, -2, 15), 15);
		// Subsurface strength: the same on the whole head and on the body, so there is no seam in the scatter.
		Out->Opacity.Connect(0, SkinGlowOpacity(Mat, Look, -2, 17));
		// Helmets: DLHide_Scalp = 1 cuts the scalp out (vertex colour blue, PaintHeadMasks), so it cannot poke through.
		UMaterialExpressionScalarParameter* HideScalp = AddNode<UMaterialExpressionScalarParameter>(Mat, -2, 16);
		HideScalp->ParameterName = TEXT("DLHide_Scalp");
		HideScalp->DefaultValue = 0.f;
		Mat->BlendMode = BLEND_Masked;
		Mat->OpacityMaskClipValue = 0.5f;
		Out->OpacityMask.Connect(0, AddCustom(Mat, TEXT("return 1.0 - saturate((C.b - 0.5) * 24.0 + 0.5) * H;"), { { TEXT("C"), NeckVC }, { TEXT("H"), HideScalp } }, -3, 16));
		Mat->PostEditChange();
		return Mat;
	}

	// Eyes. The MetaHuman eye shader goes nearly black on low graphics settings (its eye shading model and refraction
	// are not there), and its iris is a picture in the eye's texture space. This one is plainly lit, the same on every
	// quality level: white of the eye, an iris in the colour the creator sets (EyeColor, FDLAppearance::EyeColor) with
	// fibres, a darker rim and a pupil, drawn from the eyeball's vertex colour (PaintEyeballs).
	UMaterial* MakeEyeBaseMaterial()
	{
		UMaterial* Mat = BeginMaterial(TEXT("M_DL_Eye"));
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		UMaterialExpressionVertexColor* VC = AddNode<UMaterialExpressionVertexColor>(Mat, 3, 0);
		UMaterialExpressionVectorParameter* Color = AddNode<UMaterialExpressionVectorParameter>(Mat, 3, 1);
		Color->ParameterName = TEXT("EyeColor");
		Color->DefaultValue = FLinearColor(0.12f, 0.07f, 0.04f);
		UMaterialExpressionScalarParameter* Size = AddNode<UMaterialExpressionScalarParameter>(Mat, 3, 2);
		Size->ParameterName = TEXT("IrisSize");
		Size->DefaultValue = 0.92f;
		// The creator's eye options (FDLAppearance, UDLAppearanceComponent::ApplyEyeColor). At these defaults the eye
		// looks exactly as before: one iris colour, natural fibres, round pupil, plain white.
		auto Scalar = [Mat](const TCHAR* Name, float Default, int32 Row)
		{
			UMaterialExpressionScalarParameter* Node = AddNode<UMaterialExpressionScalarParameter>(Mat, 3, Row);
			Node->ParameterName = Name;
			Node->DefaultValue = Default;
			return Node;
		};
		auto Vector = [Mat](const TCHAR* Name, const FLinearColor& Default, int32 Row)
		{
			UMaterialExpressionVectorParameter* Node = AddNode<UMaterialExpressionVectorParameter>(Mat, 3, Row);
			Node->ParameterName = Name;
			Node->DefaultValue = Default;
			return Node;
		};
		UMaterialExpressionVectorParameter* Color2 = Vector(TEXT("EyeColor2"), FLinearColor::FromSRGBColor(FColor(60, 40, 24)), 3);
		UMaterialExpressionScalarParameter* IrisBlend = Scalar(TEXT("IrisBlend"), 0.f, 4);
		UMaterialExpressionScalarParameter* PupilSize = Scalar(TEXT("PupilSize"), 0.335f, 5);
		UMaterialExpressionScalarParameter* PupilShape = Scalar(TEXT("PupilShape"), 0.f, 6);
		UMaterialExpressionScalarParameter* IrisPattern = Scalar(TEXT("IrisPattern"), 0.f, 7);
		UMaterialExpressionVectorParameter* PupilColor = Vector(TEXT("PupilColor"), FLinearColor::FromSRGBColor(FColor(8, 6, 6)), 8);
		// Linear, as the game sets it (FromSRGBColor); the shader turns it back into the old 0.80 / 0.78 / 0.76 white.
		UMaterialExpressionVectorParameter* ScleraColor = Vector(TEXT("ScleraColor"), FLinearColor::FromSRGBColor(FColor(204, 199, 194)), 9);
		UMaterialExpressionScalarParameter* ScleraVeins = Scalar(TEXT("ScleraVeins"), 0.16f, 10);
		UMaterialExpressionScalarParameter* EyeGlow = Scalar(TEXT("EyeGlow"), 0.f, 11);
		// p: across the line of sight in iris radii (x across, y up, see PaintEyeballs E1/E2), divided by IrisSize.
		// Pupil shapes in EDLPupilShape order, iris patterns in EDLIrisPattern order (index = round(parameter)).
		// d is a signed distance (roughly in iris radii) to the pupil's edge: round = r - PupilSize, as before.
		UMaterialExpressionCustom* Eye = AddCustom(Mat,
			TEXT("float2 p = (C.rg - 0.5) * 4.0 / max(S, 0.01);\n")
			TEXT("float r = length(p);\n")
			TEXT("float front = saturate((C.b - 0.5) * 8.0);\n")
			TEXT("float a = atan2(p.y, p.x);\n")
			TEXT("float f1 = sin(a * 37.0 + sin(a * 5.0) * 2.0) * 0.5 + 0.5;\n")
			TEXT("float f2 = sin(a * 91.0 + r * 9.0) * 0.5 + 0.5;\n")
			TEXT("int pat = (int)round(IP);\n")
			TEXT("float fibre = lerp(0.72, 1.2, f1 * 0.6 + f2 * 0.4);\n")
			TEXT("if (pat == 1) { fibre = lerp(0.94, 1.08, f1 * 0.5 + 0.25); }\n")
			TEXT("else if (pat == 2) { fibre = lerp(0.7, 1.25, sin(r * 26.0) * 0.5 + 0.5) * lerp(0.92, 1.08, f2); }\n")
			TEXT("else if (pat == 3) { float ray = pow(abs(sin(a * 12.0)), 8.0); fibre = lerp(0.82, 1.55, ray * (1.0 - smoothstep(0.45, 0.95, r))) * lerp(0.9, 1.1, f2); }\n")
			TEXT("else if (pat == 4) { float tongue = sin(a * 9.0 + r * 6.0 + sin(a * 4.0) * 2.0) * 0.5 + 0.5; float flameEdge = tongue * 0.35 + 0.45; fibre = lerp(1.65, 0.7, smoothstep(flameEdge - 0.08, flameEdge + 0.08, r)) * lerp(0.9, 1.1, f1); }\n")
			TEXT("else if (pat == 5) { float facet = (a + PI) / (PI / 4.0); float k = frac(sin(floor(facet) * 12.9898 + floor(r * 4.0) * 78.233) * 43758.5453); float fx = frac(facet); float seam = 1.0 - smoothstep(0.0, 0.06, min(fx, 1.0 - fx)); fibre = lerp(0.72, 1.4, k) * (1.0 - 0.3 * seam); }\n")
			TEXT("float3 tint = lerp(E.rgb, E2.rgb, saturate(IB) * smoothstep(0.38, 0.95, r));\n")
			TEXT("float3 iris = tint * fibre * lerp(1.3, 0.8, smoothstep(0.3, 1.0, r));\n")
			TEXT("iris = lerp(iris, iris * 0.22, smoothstep(0.8, 1.0, r));\n")
			TEXT("float P = max(PS, 0.02);\n")
			TEXT("float2 q = abs(p);\n")
			TEXT("int shape = (int)round(PSh);\n")
			TEXT("float d = r - P;\n")
			TEXT("if (shape == 1) { d = (length(p / float2(0.3, 1.2)) - P) * 0.3; }\n")
			TEXT("else if (shape == 2) { float rr = P * 0.3; float2 e = q - (float2(P * 1.2, P * 0.4) - rr); d = length(max(e, 0.0)) + min(max(e.x, e.y), 0.0) - rr; }\n")
			TEXT("else if (shape == 3) { d = (r - P * lerp(0.45, 1.4, pow(abs(cos(a * 2.0)), 6.0))) * 0.55; }\n")
			TEXT("else if (shape == 4) { d = (r - P * lerp(0.48, 1.35, pow(cos(a * 5.0 - PI * 2.5) * 0.5 + 0.5, 4.0))) * 0.55; }\n")
			TEXT("else if (shape == 5) { d = abs(r - P * 0.95) - P * 0.24; }\n")
			TEXT("else if (shape == 6) { d = max(r - P * 1.05, P * 0.82 - length(p - float2(P * 0.55, P * 0.3))); }\n")
			TEXT("else if (shape == 7) { float d1 = length(p - float2(-0.42 * P, 0.2 * P)) - 0.55 * P; float d2 = length(p - float2(0.42 * P, 0.2 * P)) - 0.55 * P; float d3 = max(q.x * 0.8 - (p.y + 1.05 * P) * 0.6, p.y - 0.3 * P); d = min(min(d1, d2), d3); }\n")
			TEXT("else if (shape == 8) { d = (q.x * 1.25 + q.y * 0.85 - P * 1.05) * 0.6; }\n")
			TEXT("else if (shape == 9) { float2 e1 = q - float2(P * 1.1, P * 0.3); float2 e2 = q - float2(P * 0.3, P * 1.1); d = min(length(max(e1, 0.0)) + min(max(e1.x, e1.y), 0.0), length(max(e2, 0.0)) + min(max(e2.x, e2.y), 0.0)); }\n")
			TEXT("else if (shape == 10) { d = (r - P * (0.82 + 0.3 * cos(a * 6.0))) * 0.75; }\n")
			TEXT("else if (shape == 11) { d = (r - P * lerp(0.6, 1.45, pow(abs(cos(a * 6.0)), 14.0))) * 0.5; }\n")
			TEXT("else if (shape == 12) { d = min(length(p - float2(P * 0.6, 0.0)), length(p + float2(P * 0.6, 0.0))) - P * 0.52; }\n")
			TEXT("else if (shape == 13) { d = max(q.x - (P * 0.1 + q.y * 0.75), q.y - P * 1.15) * 0.8; }\n")
			TEXT("float pupil = 1.0 - smoothstep(-0.035, 0.035, d);\n")
			TEXT("iris = lerp(iris, PC.rgb, pupil);\n")
			TEXT("float3 sc = saturate(SC.rgb * float3(1.325, 1.366, 1.409));\n")
			TEXT("float3 white = lerp(sc, sc * float3(0.875, 0.718, 0.684), saturate((r - 1.5) / 1.5) * 0.5);\n")
			TEXT("float v1 = 1.0 - smoothstep(0.0, 0.1, abs(sin(a * 7.0 + sin(r * 3.1 + a * 2.0) * 0.9)));\n")
			TEXT("float v2 = 1.0 - smoothstep(0.0, 0.08, abs(sin(a * 13.0 + 1.7 + sin(r * 5.3) * 0.7)));\n")
			TEXT("float vein = saturate(v1 + v2 * 0.6) * smoothstep(1.25, 2.0, r) * saturate((SV - 0.16) * 1.2);\n")
			TEXT("white = lerp(white, float3(0.42, 0.05, 0.04), vein * 0.75);\n")
			TEXT("float inside = (1.0 - smoothstep(0.96, 1.04, r)) * front;\n")
			TEXT("return float4(lerp(white, iris, inside), inside);"),
			{ { TEXT("C"), VC }, { TEXT("E"), Color }, { TEXT("E2"), Color2 }, { TEXT("S"), Size }, { TEXT("IB"), IrisBlend }, { TEXT("PS"), PupilSize },
			  { TEXT("PSh"), PupilShape }, { TEXT("IP"), IrisPattern }, { TEXT("PC"), PupilColor }, { TEXT("SC"), ScleraColor }, { TEXT("SV"), ScleraVeins } }, 2, 0);
		Eye->OutputType = CMOT_Float4;
		UMaterialExpressionComponentMask* RGB = AddNode<UMaterialExpressionComponentMask>(Mat, 1, 0);
		RGB->R = true; RGB->G = true; RGB->B = true; RGB->A = false;
		RGB->Input.Connect(0, Eye);
		UMaterialExpressionComponentMask* Inside = AddNode<UMaterialExpressionComponentMask>(Mat, 1, 1);
		Inside->R = false; Inside->G = false; Inside->B = false; Inside->A = true;
		Inside->Input.Connect(0, Eye);
		Out->BaseColor.Connect(0, RGB);
		// A little of its own light: eyes in the shadow of the brow stay readable without a light of their own.
		// EyeGlow (0..1) adds up to 6x the iris colour as light, on the iris only.
		UMaterialExpressionCustom* Glow = AddCustom(Mat, TEXT("return Col.rgb * (0.08 + In * G * 6.0);"),
			{ { TEXT("Col"), RGB }, { TEXT("In"), Inside }, { TEXT("G"), EyeGlow } }, 0, 1);
		Glow->OutputType = CMOT_Float3;
		Out->EmissiveColor.Connect(0, Glow);
		// Wet: a sharper highlight over the cornea than on the white.
		UMaterialExpressionLinearInterpolate* Rough = AddNode<UMaterialExpressionLinearInterpolate>(Mat, 0, 2);
		Rough->ConstA = 0.35f;
		Rough->ConstB = 0.12f;
		Rough->Alpha.Connect(0, Inside);
		Out->Roughness.Connect(0, Rough);
		Mat->PostEditChange();
		return Mat;
	}

	// One instance per eye (the names the head's slots and the game look for).
	UMaterialInterface* MakeEyeMaterial(UMaterial* Parent, bool bRight)
	{
		if (!Parent)
		{
			return nullptr;
		}
		const TCHAR* AssetName = bRight ? TEXT("MI_DL_EyeR") : TEXT("MI_DL_EyeL");
		const FString PackagePath = FString(MaterialFolder) / AssetName;
		UMaterialInstanceConstant* Eye = LoadObject<UMaterialInstanceConstant>(nullptr, *(PackagePath + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Eye)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Eye = NewObject<UMaterialInstanceConstant>(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Eye);
		}
		Eye->PreEditChange(nullptr);
		// Earlier builds made these from the MetaHuman eye shader: drop what was set for that one.
		Eye->ClearParameterValuesEditorOnly();
		Eye->SetParentEditorOnly(Parent);
		Eye->PostEditChange();
		Eye->MarkPackageDirty();
		return Eye;
	}

	// Invisible: for MetaHuman head sections we do not use (eye shells, cartilage, hidden helpers).
	UMaterial* MakeHideMaterial()
	{
		UMaterial* Mat = BeginMaterial(TEXT("M_DL_Hide"));
		Mat->BlendMode = BLEND_Masked;
		UMaterialExpressionConstant* Zero = AddNode<UMaterialExpressionConstant>(Mat, 0, 0);
		Zero->R = 0.f;
		Mat->GetEditorOnlyData()->OpacityMask.Connect(0, Zero);
		Mat->PostEditChange();
		return Mat;
	}

	UMaterial* MakeHairMaterial()
	{
		UMaterial* Mat = BeginMaterial(TEXT("M_DL_Hair"));
		Mat->TwoSided = true;
		Mat->SetUsageByFlag(MATUSAGE_StaticLighting, false);
		// Fine strand stripes along the piece (U runs across the strands in the Blender pieces).
		UMaterialExpressionVectorParameter* Color = AddNode<UMaterialExpressionVectorParameter>(Mat, 0, 0);
		Color->ParameterName = TEXT("HairColor");
		Color->DefaultValue = FLinearColor(0.02f, 0.012f, 0.008f);
		UMaterialExpressionTextureCoordinate* UV = AddNode<UMaterialExpressionTextureCoordinate>(Mat, 4, 1);
		UMaterialExpressionComponentMask* U = AddNode<UMaterialExpressionComponentMask>(Mat, 3, 1);
		U->R = true; U->G = false; U->B = false; U->A = false;
		U->Input.Connect(0, UV);
		UMaterialExpressionConstant* Freq = AddNode<UMaterialExpressionConstant>(Mat, 3, 2);
		Freq->R = 140.f;
		UMaterialExpressionMultiply* Scaled = AddNode<UMaterialExpressionMultiply>(Mat, 2, 1);
		Scaled->A.Connect(0, U);
		Scaled->B.Connect(0, Freq);
		UMaterialExpressionSine* Wave = AddNode<UMaterialExpressionSine>(Mat, 2, 2);
		Wave->Input.Connect(0, Scaled);
		UMaterialExpressionConstant* Amp = AddNode<UMaterialExpressionConstant>(Mat, 2, 3);
		Amp->R = 0.14f;
		UMaterialExpressionMultiply* Stripe = AddNode<UMaterialExpressionMultiply>(Mat, 1, 2);
		Stripe->A.Connect(0, Wave);
		Stripe->B.Connect(0, Amp);
		UMaterialExpressionConstant* Base = AddNode<UMaterialExpressionConstant>(Mat, 1, 3);
		Base->R = 0.86f;
		UMaterialExpressionAdd* Shade = AddNode<UMaterialExpressionAdd>(Mat, 1, 1);
		Shade->A.Connect(0, Stripe);
		Shade->B.Connect(0, Base);
		UMaterialExpressionMultiply* Final = AddNode<UMaterialExpressionMultiply>(Mat, 0, 1);
		Final->A.Connect(0, Color);
		Final->B.Connect(0, Shade);
		UMaterialExpressionConstant* Rough = AddNode<UMaterialExpressionConstant>(Mat, 0, 3);
		Rough->R = 0.42f;
		UMaterialExpressionConstant* Spec = AddNode<UMaterialExpressionConstant>(Mat, 0, 4);
		Spec->R = 0.45f;
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		Out->BaseColor.Connect(0, Final);
		Out->Roughness.Connect(0, Rough);
		Out->Specular.Connect(0, Spec);
		Mat->SetUsageByFlag(MATUSAGE_SkeletalMesh, false);
		Mat->SetUsageByFlag(MATUSAGE_MorphTargets, false);
		Mat->PostEditChange();
		return Mat;
	}

}

namespace
{
	UMaterialInterface* HeadSlotMaterial(const FString& SlotName, UMaterialInterface* Face)
	{
		const FString S = SlotName.ToLower();
		if (S.Contains(TEXT("head"))) { return Face; }
		if (S.Contains(TEXT("teeth"))) { return LoadGroomAsset<UMaterialInterface>(TEXT("MI_Teeth_Baked")); }
		// Eyes: the instances whose iris colour can be set (MakeEyeMaterial), or the baked ones the head came with.
		if (S.Contains(TEXT("eyeleft")) || S.Contains(TEXT("eye_l")) || S.Contains(TEXT("lefteye")))
		{
			UMaterialInterface* Eye = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/CharacterCreator/Materials/MI_DL_EyeL.MI_DL_EyeL"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			return Eye ? Eye : LoadGroomAsset<UMaterialInterface>(TEXT("MI_EyeL_Baked"));
		}
		if (S.Contains(TEXT("eyeright")) || S.Contains(TEXT("eye_r")) || S.Contains(TEXT("righteye")))
		{
			UMaterialInterface* Eye = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/CharacterCreator/Materials/MI_DL_EyeR.MI_DL_EyeR"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			return Eye ? Eye : LoadGroomAsset<UMaterialInterface>(TEXT("MI_EyeR_Baked"));
		}
		if (S.Contains(TEXT("eyeshell"))) { return LoadGroomAsset<UMaterialInterface>(TEXT("MI_Face_EyeShell")); }
		// creator_aaa_eyes: the wet tear line along the lower lid (was hidden).
		if (S.Contains(TEXT("eyeedge"))) { return LoadGroomAsset<UMaterialInterface>(TEXT("MI_Face_LacrimalFluid")); }
		if (S.Contains(TEXT("eyelash"))) { return LoadGroomAsset<UMaterialInterface>(TEXT("MI_Face_Eyelashes")); }
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/CharacterCreator/Materials/M_DL_Hide.M_DL_Hide"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	// Eyeballs: vertex colour for M_DL_Eye, which draws the iris from it. Red and green: where the point lies across
	// the eye's line of sight (0.5 = on it, 0.25 per iris radius). Blue: above 0.5 on the front half. So the iris is
	// part of the eyeball itself: it sits where the cornea is and goes wherever the face sliders move the eye.
	void PaintEyeballs(FMeshDescription* MD, FSkeletalMeshAttributes& Attributes, TVertexInstanceAttributesRef<FVector4f> Colors, int32 LOD, const TCHAR* Sex)
	{
		const TVertexAttributesConstRef<FVector3f> P = MD->GetVertexPositions();
		const TPolygonGroupAttributesConstRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
		const TVertexInstanceAttributesConstRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const TCHAR* Prefix = Side == 0 ? TEXT("eyeLeft") : TEXT("eyeRight");
			TSet<FVertexID> Ball;
			TArray<TPair<FVertexID, FVertexInstanceID>> Corners;
			FBox3f Box(ForceInit);
			for (const FTriangleID T : MD->Triangles().GetElementIDs())
			{
				if (!SlotNames[MD->GetTrianglePolygonGroup(T)].ToString().StartsWith(Prefix))
				{
					continue;
				}
				TArrayView<const FVertexID> V = MD->GetTriangleVertices(T);
				TArrayView<const FVertexInstanceID> VI = MD->GetTriangleVertexInstances(T);
				for (int32 k = 0; k < 3; ++k)
				{
					Ball.Add(V[k]);
					Corners.Emplace(V[k], VI[k]);
					Box += P[V[k]];
				}
			}
			if (Ball.Num() < 8)
			{
				continue;
			}
			const FVector3f Center = Box.GetCenter();
			TArray<float> Dist;
			for (const FVertexID V : Ball) { Dist.Add(FVector3f::Dist(P[V], Center)); }
			Dist.Sort();
			const float Radius = FMath::Max(Dist[Dist.Num() / 2], 0.1f);

			// Line of sight: through the middle of the eye texture, or through the top of the cornea, or straight ahead.
			FVector3f UVAxis = FVector3f::ZeroVector;
			if (UVs.IsValid())
			{
				float Best = TNumericLimits<float>::Max();
				for (const TPair<FVertexID, FVertexInstanceID>& Corner : Corners)
				{
					const float D = FVector2f::DistSquared(UVs.Get(Corner.Value, 0), FVector2f(0.5f, 0.5f));
					if (D < Best) { Best = D; UVAxis = (P[Corner.Key] - Center).GetSafeNormal(); }
				}
			}
			FVector3f Top = FVector3f::ZeroVector;
			for (const FVertexID V : Ball)
			{
				const FVector3f D = P[V] - Center;
				if (D.Y > 0.8f * D.Size() && D.SizeSquared() > Top.SizeSquared()) { Top = D; }
			}
			FVector3f Axis(0.f, 1.f, 0.f);
			const TCHAR* How = TEXT("straight ahead");
			if (UVAxis.Y > 0.85f) { Axis = UVAxis; How = TEXT("texture centre"); }
			else if (Top.Size() > Radius * 1.02f) { Axis = Top.GetSafeNormal(); How = TEXT("cornea top"); }
			const FVector3f E1 = FVector3f::CrossProduct(FVector3f(0.f, 0.f, 1.f), Axis).GetSafeNormal();
			const FVector3f E2 = FVector3f::CrossProduct(Axis, E1);
			auto Across = [&](const FVector3f& D) { return FVector2f(FVector3f::DotProduct(D, E1), FVector3f::DotProduct(D, E2)); };

			// Iris radius: where the cornea rises off the ball, or 0.165 of the eye texture (the MetaHuman iris), or
			// the usual share of the eyeball.
			TArray<float> Back;
			for (const FVertexID V : Ball)
			{
				const FVector3f D = P[V] - Center;
				if (FVector3f::DotProduct(D, Axis) < 0.f) { Back.Add(D.Size()); }
			}
			Back.Sort();
			const float BackRadius = Back.Num() > 0 ? Back[Back.Num() / 2] : Radius;
			float Bulge = 0.f;
			for (const FVertexID V : Ball)
			{
				const FVector3f D = P[V] - Center;
				if (FVector3f::DotProduct(D, Axis) > 0.f && D.Size() > BackRadius * 1.012f) { Bulge = FMath::Max(Bulge, Across(D).Size()); }
			}
			float ByTexture = 0.f;
			if (UVs.IsValid())
			{
				double SumUV = 0.0, SumP = 0.0;
				for (const TPair<FVertexID, FVertexInstanceID>& Corner : Corners)
				{
					const FVector3f D = P[Corner.Key] - Center;
					if (FVector3f::DotProduct(D, Axis) > 0.6f * Radius)
					{
						SumUV += FVector2f::DistSquared(UVs.Get(Corner.Value, 0), FVector2f(0.5f, 0.5f));
						SumP += Across(D).SizeSquared();
					}
				}
				ByTexture = SumUV > 1.e-9 && SumP > 1.e-9 ? 0.165f / (float)FMath::Sqrt(SumUV / SumP) : 0.f;
			}
			auto Sane = [Radius](float V) { return V > 0.36f * Radius && V < 0.62f * Radius; };
			const float Iris = Sane(Bulge) ? Bulge : Sane(ByTexture) ? ByTexture : 0.47f * Radius;

			for (const FVertexID V : Ball)
			{
				const FVector3f D = P[V] - Center;
				const FVector2f A = Across(D) * (0.25f / Iris);
				const FVector4f C(FMath::Clamp(0.5f + A.X, 0.f, 1.f), FMath::Clamp(0.5f + A.Y, 0.f, 1.f), FMath::Clamp(0.5f + 0.5f * FVector3f::DotProduct(D, Axis) / Radius, 0.f, 1.f), 1.f);
				for (const FVertexInstanceID VI : MD->GetVertexVertexInstanceIDs(V))
				{
					Colors.Set(VI, C);
				}
			}
			if (LOD == 0)
			{
				UE_LOG(LogDLCreatorBuild, Display, TEXT("%s %s: %d points, centre %s, radius %.2f cm, looks along %s (%s), iris radius %.2f cm (cornea %.2f, texture %.2f)"),
					Sex, Prefix, Ball.Num(), *Center.ToString(), Radius, *Axis.ToString(), How, Iris, Bulge, ByTexture);
			}
		}
	}

	// Male head: vertex colour red = where a shaved beard shows (upper lip, chin, jaw, lower cheeks, under the jaw),
	// laid out around the nose tip (head faces +Y, Z up, cm). Faded before the neck edge so the seam stays clean.
	void PaintHeadMasks(USkeletalMesh* Head, const USkeletalMesh* Source, bool bMale, bool bDump)
	{
		// Alpha = 1 - the scalp shade: where scalp hair grows by the hairline of the MetaHuman reference groom on this
		// head, fading out towards the hairline (for the hair-coloured scalp in the face material). Without the
		// reference groom: everything above the helmet line.
		const DLCreatorGrooms::FScalp ScalpMap = DLCreatorGrooms::MakeScalp(Head);
		if (!ScalpMap.IsValid())
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s head: no reference hairline, the scalp shade uses the helmet line"), bMale ? TEXT("Male") : TEXT("Female"));
		}
		Head->PreEditChange(nullptr);
		for (int32 LOD = 0; LOD < Head->GetLODNum(); ++LOD)
		{
			if (!Head->HasMeshDescription(LOD) || Head->IsReductionActive(LOD))
			{
				continue;
			}
			FMeshDescription* MD = Head->GetMeshDescription(LOD);
			if (!MD)
			{
				continue;
			}
			FSkeletalMeshAttributes Attributes(*MD);
			const TVertexAttributesConstRef<FVector3f> P = MD->GetVertexPositions();
			TVertexInstanceAttributesRef<FVector4f> Colors = Attributes.GetVertexInstanceColors();
			if (!Colors.IsValid())
			{
				UE_LOG(LogDLCreatorBuild, Warning, TEXT("Male head LOD%d: no vertex colour attribute"), LOD);
				continue;
			}
			float MinZ = TNumericLimits<float>::Max();
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				MinZ = FMath::Min(MinZ, P[Id].Z);
			}
			FVector3f Nose(0.f, -TNumericLimits<float>::Max(), 0.f);
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				if (FMath::Abs(P[Id].X) < 1.5f && P[Id].Z > MinZ + 12.f && P[Id].Y > Nose.Y)
				{
					Nose = P[Id];
				}
			}
			auto Smooth = [](float A, float B, float V) { const float T = FMath::Clamp((V - A) / (B - A), 0.f, 1.f); return T * T * (3.f - 2.f * T); };
			int32 Painted = 0;
			// Vertices on the open border of the neck: the border loop (edges with one triangle) that holds the lowest
			// border vertex, so eye and mouth openings are never touched.
			TSet<FVertexID> NeckEdge;
			{
				TMap<FVertexID, TArray<FVertexID>> Links;
				FVertexID Lowest = INDEX_NONE;
				for (const FEdgeID E : MD->Edges().GetElementIDs())
				{
					if (MD->GetNumEdgeConnectedTriangles(E) == 1)
					{
						const FVertexID A = MD->GetEdgeVertex(E, 0), B = MD->GetEdgeVertex(E, 1);
						Links.FindOrAdd(A).Add(B);
						Links.FindOrAdd(B).Add(A);
						for (const FVertexID V : { A, B })
						{
							if (Lowest == INDEX_NONE || P[V].Z < P[Lowest].Z)
							{
								Lowest = V;
							}
						}
					}
				}
				TArray<FVertexID> Stack;
				if (Lowest != INDEX_NONE)
				{
					Stack.Add(Lowest);
					NeckEdge.Add(Lowest);
				}
				while (Stack.Num() > 0)
				{
					const FVertexID V = Stack.Pop();
					for (const FVertexID N : Links.FindChecked(V))
					{
						if (!NeckEdge.Contains(N))
						{
							NeckEdge.Add(N);
							Stack.Add(N);
						}
					}
				}
			}
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				const FVector3f& V = P[Id];
				const float X = FMath::Abs(V.X);
				const float DZ = V.Z - Nose.Z;
				const float DY = V.Y - Nose.Y;
				const float Top = FMath::Lerp(-2.1f, 0.8f, Smooth(2.2f, 7.2f, X));
				float M = 1.f - Smooth(Top - 1.0f, Top + 0.4f, DZ);  // beard line
				M *= Smooth(-15.f, -11.5f, DZ);                       // fades down the throat
				M *= Smooth(-10.f, -7.8f, DY);                        // stops in front of the ears
				M *= Smooth(MinZ + 3.f, MinZ + 6.f, V.Z);             // never at the neck seam
				if (!bMale)
				{
					M = 0.f;
				}
				if (M > 0.01f)
				{
					++Painted;
				}
				// Green: 1 at the neck edge, gone by the upper neck (the face skin takes over there).
				const float NeckBlend = 1.f - Smooth(MinZ + 2.f, MinZ + 10.f, V.Z);
				// Blue: scalp (above the hairline, behind and above the ears), a distance ramp with 0.5 at the edge.
				const float Hairline = FMath::Lerp(-3.f, 7.f, Smooth(-17.f, -8.f, DY));
				const float Scalp = FMath::Clamp(0.5f + (DZ - Hairline) / 5.f, 0.f, 1.f);
				const float ScalpShade = ScalpMap.IsValid() ? ScalpMap.Shade(V) : Smooth(0.5f, 0.75f, Scalp);
				const FVector4f C(M, NeckBlend, Scalp, 1.f - FMath::Clamp(ScalpShade, 0.f, 1.f));
				for (const FVertexInstanceID VI : MD->GetVertexVertexInstanceIDs(Id))
				{
					Colors.Set(VI, C);
				}
			}
			PaintEyeballs(MD, Attributes, Colors, LOD, bMale ? TEXT("Male") : TEXT("Female"));
			// The neck flap lies on the body; its bare edge showed the shadowed body under it as a thin dark line
			// across the chest. Sink the last 1.5 cm of the flap a little under the body skin, so the body covers the edge.
			{
				TArray<FVector3f> EdgePts;
				for (const FVertexID EV : NeckEdge)
				{
					EdgePts.Add(P[EV]);
				}
				TVertexAttributesRef<FVector3f> WP = MD->GetVertexPositions();
				// The head asset is reused between runs: sink from the source head's positions, never twice.
				const FMeshDescription* SMD = Source && Source->HasMeshDescription(LOD) ? const_cast<USkeletalMesh*>(Source)->GetMeshDescription(LOD) : nullptr;
				const bool bSourceMatches = SMD && SMD->Vertices().Num() == MD->Vertices().Num();
				if (!bSourceMatches && LOD == 0)
				{
					UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s head: no matching source head, neck edge left as it is"), bMale ? TEXT("Male") : TEXT("Female"));
				}
				TVertexInstanceAttributesConstRef<FVector3f> Normals = MD->VertexInstanceAttributes().GetAttributesRef<FVector3f>(MeshAttribute::VertexInstance::Normal);
				int32 Sunk = 0;
				for (const FVertexID Id : MD->Vertices().GetElementIDs())
				{
					if (!bSourceMatches)
					{
						break;
					}
					const FVector3f V = SMD->GetVertexPositions()[Id];
					if (EdgePts.Num() == 0 || V.Z > MinZ + 30.f)
					{
						continue;
					}
					float Best = TNumericLimits<float>::Max();
					for (const FVector3f& E : EdgePts)
					{
						Best = FMath::Min(Best, FVector3f::DistSquared(E, V));
					}
					const float D = FMath::Sqrt(Best);
					if (D > 1.5f)
					{
						continue;
					}
					FVector3f N = FVector3f::ZeroVector;
					for (const FVertexInstanceID VI : MD->GetVertexVertexInstanceIDs(Id))
					{
						N += Normals[VI];
					}
					const float Ramp = 1.f - D / 1.5f;
					WP[Id] = V - N.GetSafeNormal() * (0.12f * Ramp * Ramp);
					++Sunk;
				}
				if (LOD == 0)
				{
					UE_LOG(LogDLCreatorBuild, Display, TEXT("%s head: neck flap edge sunk under the body on %d vertices"), bMale ? TEXT("Male") : TEXT("Female"), Sunk);
				}
			}
			USkeletalMesh::FCommitMeshDescriptionParams CommitParams;
			CommitParams.bMarkPackageDirty = true;
			Head->CommitMeshDescription(LOD, CommitParams);
			if (bDump || LOD == 0)
			{
				UE_LOG(LogDLCreatorBuild, Display, TEXT("%s head LOD%d: beard mask on %d vertices, nose tip %s, neck edge Z=%.1f, %d open neck edge vertices"), bMale ? TEXT("Male") : TEXT("Female"), LOD, Painted, *Nose.ToString(), MinZ, NeckEdge.Num());
			}
		}
		Head->SetHasVertexColors(true);
		Head->PostEditChange();
	}

	// Sockets DL_<Piece> on the head for the creator's accessories (DLCreator::GetAccessories()), worked out from this
	// head's shape. Pieces are authored for a 15 cm head (Tools/blender/prep_accessories.py); the socket scale fits them.
	// Head mesh space: +Y forward, +Z up, cm.
	void AddAccessorySockets(USkeletalMesh* Head)
	{
		const FMeshDescription* MD = Head->HasMeshDescription(0) ? Head->GetMeshDescription(0) : nullptr;
		const FReferenceSkeleton& Ref = Head->GetRefSkeleton();
		const int32 HeadBone = Ref.FindBoneIndex(TEXT("head"));
		if (!MD || HeadBone == INDEX_NONE)
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s: no accessory sockets (no mesh or head bone)"), *Head->GetName());
			return;
		}
		FTransform BoneCS = FTransform::Identity;
		for (int32 Bone = HeadBone; Bone != INDEX_NONE; Bone = Ref.GetParentIndex(Bone))
		{
			BoneCS = BoneCS * Ref.GetRefBonePose()[Bone];
		}
		const TVertexAttributesConstRef<FVector3f> P = MD->GetVertexPositions();
		float MinZ = TNumericLimits<float>::Max(), TopZ = -TNumericLimits<float>::Max();
		for (const FVertexID Id : MD->Vertices().GetElementIDs())
		{
			MinZ = FMath::Min(MinZ, P[Id].Z);
			TopZ = FMath::Max(TopZ, P[Id].Z);
		}
		FVector3f Nose(0.f, -TNumericLimits<float>::Max(), 0.f);
		for (const FVertexID Id : MD->Vertices().GetElementIDs())
		{
			if (FMath::Abs(P[Id].X) < 1.5f && P[Id].Z > MinZ + 12.f && P[Id].Y > Nose.Y)
			{
				Nose = P[Id];
			}
		}
		auto Band = [&](float Z0, float Z1)
		{
			FBox3f B(ForceInit);
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				if (P[Id].Z >= Z0 && P[Id].Z <= Z1)
				{
					B += P[Id];
				}
			}
			return B;
		};
		TArray<TObjectPtr<USkeletalMeshSocket>>& Sockets = Head->GetMeshOnlySocketList();
		Sockets.RemoveAll([](const TObjectPtr<USkeletalMeshSocket>& S) { return !S || S->SocketName.ToString().StartsWith(TEXT("DL_")); });
		auto Add = [&](const TCHAR* Name, const FVector& Pos, const FQuat& Rot, const FVector& Scale)
		{
			USkeletalMeshSocket* S = NewObject<USkeletalMeshSocket>(Head);
			S->SocketName = FName(Name);
			S->BoneName = Ref.GetBoneName(HeadBone);
			const FTransform Rel = FTransform(Rot, Pos, Scale).GetRelativeTransform(BoneCS);
			S->RelativeLocation = Rel.GetLocation();
			S->RelativeRotation = Rel.Rotator();
			S->RelativeScale = Rel.GetScale3D();
			Sockets.Add(S);
			UE_LOG(LogDLCreatorBuild, Display, TEXT("%s socket %s at %s scale %s"), *Head->GetName(), Name, *Pos.ToString(), *Scale.ToString());
		};
		// Fitted places from Blender (Tools/blender/fit_accessories.py, checked against this head's real shape).
		{
			FString Text;
			TSharedPtr<FJsonObject> Root;
			const FString Path = FPaths::ProjectDir() / TEXT("Tools/creator/accessory_fit.json");
			const TSharedPtr<FJsonObject>* Sex = nullptr;
			if (FFileHelper::LoadFileToString(Text, *Path) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()
				&& Root->TryGetObjectField(Head->GetName().Contains(TEXT("Female")) ? TEXT("Female") : TEXT("Male"), Sex) && Sex && (*Sex)->Values.Num() > 0)
			{
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Sex)->Values)
				{
					const TSharedPtr<FJsonObject>* Fit = nullptr;
					const TArray<TSharedPtr<FJsonValue>>* Pos = nullptr;
					const TArray<TSharedPtr<FJsonValue>>* Quat = nullptr;
					const TArray<TSharedPtr<FJsonValue>>* Scale = nullptr;
					if (Pair.Value->TryGetObject(Fit) && (*Fit)->TryGetArrayField(TEXT("pos"), Pos) && (*Fit)->TryGetArrayField(TEXT("quat"), Quat)
						&& (*Fit)->TryGetArrayField(TEXT("scale"), Scale) && Pos->Num() == 3 && Quat->Num() == 4 && Scale->Num() == 3)
					{
						Add(*(TEXT("DL_") + Pair.Key), FVector((*Pos)[0]->AsNumber(), (*Pos)[1]->AsNumber(), (*Pos)[2]->AsNumber()),
							FQuat((*Quat)[0]->AsNumber(), (*Quat)[1]->AsNumber(), (*Quat)[2]->AsNumber(), (*Quat)[3]->AsNumber()).GetNormalized(),
							FVector((*Scale)[0]->AsNumber(), (*Scale)[1]->AsNumber(), (*Scale)[2]->AsNumber()));
					}
				}
				return;
			}
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s: no %s, accessory sockets estimated from the head shape"), *Head->GetName(), *Path);
		}
		const float Hair = 2.5f; // room for the strand hair under a band

		// Circlet round the brow, front a little lower than the back.
		const FBox3f Brow = Band(Nose.Z + 6.5f, Nose.Z + 8.5f);
		const FVector3f BrowSize = Brow.GetSize();
		const float BrowY = 0.5f * (Brow.Min.Y + Brow.Max.Y);
		Add(TEXT("DL_Circlet"), FVector(0.f, BrowY, Nose.Z + 8.f), FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-9.f)),
			FVector((BrowSize.X + Hair) / 17.f, (BrowSize.Y + Hair) / 16.5f, 1.f));

		// Crown on the skull.
		const FBox3f Skull = Band(TopZ - 6.f, TopZ - 4.f);
		const FVector3f SkullSize = Skull.GetSize();
		const float CrownXY = 0.5f * ((SkullSize.X + Hair) / 18.f + (SkullSize.Y + Hair) / 18.5f);
		Add(TEXT("DL_BoneCrown"), FVector(0.f, 0.5f * (Skull.Min.Y + Skull.Max.Y), TopZ - 6.f), FQuat(FVector::XAxisVector, FMath::DegreesToRadians(-8.f)),
			FVector((SkullSize.X + Hair) / 18.f, (SkullSize.Y + Hair) / 18.5f, CrownXY * 0.6f));

		// Horns from the upper temples, swept back.
		const FBox3f Temple = Band(Nose.Z + 9.f, Nose.Z + 11.f);
		const float HornY = BrowY + 0.15f * Temple.GetSize().Y;
		const FQuat Back(FVector::XAxisVector, FMath::DegreesToRadians(18.f));
		Add(TEXT("DL_Horns"), FVector(0.f, HornY, Nose.Z + 10.f), Back, FVector(1.f));

		// Earrings hang from the ear lobes: the outermost ear point, then the lowest ear vertex near it.
		for (const int32 Side : { 1, -1 })
		{
			FVector3f Ear(0.f);
			float Best = -1.f;
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				const FVector3f& V = P[Id];
				if (V.Z > Nose.Z - 3.f && V.Z < Nose.Z + 2.f && V.X * Side > Best)
				{
					Best = V.X * Side;
					Ear = V;
				}
			}
			FVector3f Lobe = Ear;
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				const FVector3f& V = P[Id];
				if (V.X * Side > Best - 1.8f && FMath::Abs(V.Y - Ear.Y) < 3.f && V.Z < Lobe.Z && V.Z > Ear.Z - 6.f)
				{
					Lobe = V;
				}
			}
			Add(Side > 0 ? TEXT("DL_EarringR") : TEXT("DL_EarringL"), FVector(Lobe.X + 0.2f * Side, Lobe.Y, Lobe.Z + 0.2f), FQuat::Identity, FVector(1.f));
		}

		// Hair pin at the back, on the right side, lying on the hair.
		{
			const FBox3f Back2 = Band(Nose.Z + 4.f, Nose.Z + 7.f);
			const float A = 0.5f * Back2.GetSize().X + Hair, B = 0.5f * Back2.GetSize().Y + Hair;
			const float Ang = FMath::DegreesToRadians(-55.f);
			const FVector Out(FMath::Cos(Ang), FMath::Sin(Ang), 0.f);
			const FVector Pos(A * FMath::Cos(Ang), 0.5f * (Back2.Min.Y + Back2.Max.Y) + B * FMath::Sin(Ang), Nose.Z + 6.f);
			Add(TEXT("DL_HairPin"), Pos, FQuat::FindBetweenNormals(FVector::YAxisVector, Out), FVector(1.f));
		}

		// Masquerade over the eyes. The piece's origin is the back of its side wings, ~10 cm behind its face.
		{
			const FBox3f Eyes = Band(Nose.Z + 2.f, Nose.Z + 5.f);
			const float Sc = (Eyes.GetSize().X + 1.f) / 16.5f;
			Add(TEXT("DL_Masquerade"), FVector(0.f, Nose.Y - 1.2f - 10.f * Sc, Nose.Z + 3.8f), FQuat::Identity, FVector(Sc));
		}
	}

	// The head mesh's neck flap lies on the body's neck and collar. Copy every body morph onto it (delta of the nearest
	// body vertex, full strength on the neck, gone by the jaw) so it moves with the body sliders and never leaves a ridge.
	void TransferBodyMorphs(USkeletalMesh* Body, USkeletalMesh* Head, const USkeletalMesh* Source, bool bDump)
	{
		FMeshDescription* BMD = Body->HasMeshDescription(0) ? Body->GetMeshDescription(0) : nullptr;
		if (!BMD)
		{
			return;
		}
		FSkeletalMeshAttributes BodyAttr(*BMD);
		TArray<FName> Names;
		for (const FName& N : BodyAttr.GetMorphTargetNames())
		{
			if (N.ToString().StartsWith(TEXT("DL")) && !N.ToString().StartsWith(TEXT("DL_F_")))
			{
				Names.Add(N);
			}
		}
		const TVertexAttributesConstRef<FVector3f> BP = BMD->GetVertexPositions();
		TArray<FVertexID> BodyIds;
		for (const FVertexID Id : BMD->Vertices().GetElementIDs())
		{
			BodyIds.Add(Id);
		}
		TArray<TVertexAttributesConstRef<FVector3f>> BodyDeltas;
		for (const FName& N : Names)
		{
			BodyDeltas.Add(BodyAttr.GetVertexMorphPositionDelta(N));
		}
		Head->PreEditChange(nullptr);
		for (int32 LOD = 0; LOD < Head->GetLODNum(); ++LOD)
		{
			if (!Head->HasMeshDescription(LOD) || Head->IsReductionActive(LOD))
			{
				continue;
			}
			FMeshDescription* MD = Head->GetMeshDescription(LOD);
			FSkeletalMeshAttributes Attributes(*MD);
			const TVertexAttributesConstRef<FVector3f> P = MD->GetVertexPositions();
			float MinZ = TNumericLimits<float>::Max();
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				MinZ = FMath::Min(MinZ, P[Id].Z);
			}
			// Head vertices on the neck, their weight and nearest body vertex.
			TArray<FVertexID> Ids;
			TArray<float> W;
			TArray<int32> Near;
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				const float T = FMath::Clamp((P[Id].Z - (MinZ + 9.f)) / 6.f, 0.f, 1.f);
				const float Wt = 1.f - T * T * (3.f - 2.f * T);
				if (Wt <= 0.f)
				{
					continue;
				}
				Ids.Add(Id);
				W.Add(Wt);
				Near.Add(INDEX_NONE);
			}
			ParallelFor(Ids.Num(), [&](int32 i)
			{
				const FVector3f V = P[Ids[i]];
				float Best = TNumericLimits<float>::Max();
				for (int32 b = 0; b < BodyIds.Num(); ++b)
				{
					const FVector3f& Q = BP[BodyIds[b]];
					if (FMath::Abs(Q.Z - V.Z) > 6.f)
					{
						continue;
					}
					const float D = FVector3f::DistSquared(Q, V);
					if (D < Best)
					{
						Best = D;
						Near[i] = b;
					}
				}
			});
			// Skin weights: where the neck flap lies on the body (shoulders, collar), it takes the body's own weights,
			// so it moves with the clavicles and chest in every pose. With the head's weights it slid off the body when
			// the shoulders moved and showed a dark line along them. Blended from the source head's weights (the head
			// asset is reused between runs, so blending its current weights would creep further every build).
			{
				const FMeshDescription* SMD = Source && Source->HasMeshDescription(LOD) ? const_cast<USkeletalMesh*>(Source)->GetMeshDescription(LOD) : nullptr;
				if (SMD && SMD->Vertices().Num() == MD->Vertices().Num())
				{
					FSkeletalMeshConstAttributes SourceAttr(*SMD);
					const FSkinWeightsVertexAttributesConstRef SourceWeights = SourceAttr.GetVertexSkinWeights();
					const FSkinWeightsVertexAttributesRef BodyWeights = BodyAttr.GetVertexSkinWeights();
					FSkinWeightsVertexAttributesRef HeadWeights = Attributes.GetVertexSkinWeights();
					const FReferenceSkeleton& BodyRef = Body->GetRefSkeleton();
					const FReferenceSkeleton& HeadRef = Head->GetRefSkeleton();
					TArray<int32> BodyToHead;
					BodyToHead.SetNum(BodyRef.GetNum());
					for (int32 b = 0; b < BodyRef.GetNum(); ++b)
					{
						BodyToHead[b] = HeadRef.FindBoneIndex(BodyRef.GetBoneName(b));
					}
					const bool bHasClavicle = HeadRef.FindBoneIndex(TEXT("clavicle_l")) != INDEX_NONE;
					int32 Rewired = 0;
					for (int32 i = 0; i < Ids.Num(); ++i)
					{
						const FVertexID Id = Ids[i];
						float A = 0.f;
						if (Near[i] != INDEX_NONE)
						{
							const float D = FVector3f::Dist(BP[BodyIds[Near[i]]], P[Id]);
							A = (1.f - FMath::Clamp((D - 1.f) / 1.5f, 0.f, 1.f)) * W[i];
						}
						TMap<int32, float> ByBone;
						for (const UE::AnimationCore::FBoneWeight BW : SourceWeights.Get(Id))
						{
							ByBone.FindOrAdd(BW.GetBoneIndex()) += BW.GetWeight() * (1.f - A);
						}
						if (A > 0.f)
						{
							float Mapped = 0.f;
							TMap<int32, float> FromBody;
							for (const UE::AnimationCore::FBoneWeight BW : BodyWeights.Get(BodyIds[Near[i]]))
							{
								const int32 H = BodyToHead.IsValidIndex(BW.GetBoneIndex()) ? BodyToHead[BW.GetBoneIndex()] : INDEX_NONE;
								if (H != INDEX_NONE)
								{
									FromBody.FindOrAdd(H) += BW.GetWeight();
									Mapped += BW.GetWeight();
								}
							}
							for (const TPair<int32, float>& Pair : FromBody)
							{
								ByBone.FindOrAdd(Pair.Key) += Pair.Value / FMath::Max(Mapped, 1e-4f) * A;
							}
							++Rewired;
						}
						ByBone.ValueSort([](float X, float Y) { return X > Y; });
						TArray<UE::AnimationCore::FBoneWeight> BWs;
						for (const TPair<int32, float>& Pair : ByBone)
						{
							if (BWs.Num() < 8 && Pair.Value > 0.002f)
							{
								BWs.Add(UE::AnimationCore::FBoneWeight((FBoneIndexType)Pair.Key, Pair.Value));
							}
						}
						HeadWeights.Set(Id, BWs);
					}
					if (LOD == 0)
					{
						UE_LOG(LogDLCreatorBuild, Display, TEXT("%s: neck flap takes the body's skin weights on %d vertices (head skeleton %d bones, clavicles %s)"), *Head->GetName(), Rewired, HeadRef.GetNum(), bHasClavicle ? TEXT("yes") : TEXT("NO"));
					}
				}
			}
			for (const FName& Existing : Attributes.GetMorphTargetNames())
			{
				if (Existing.ToString().StartsWith(TEXT("DL")) && !Existing.ToString().StartsWith(TEXT("DL_F_")))
				{
					Attributes.UnregisterMorphTargetAttribute(Existing);
				}
			}
			int32 Written = 0;
			for (int32 m = 0; m < Names.Num(); ++m)
			{
				float MaxMove = 0.f;
				for (int32 i = 0; i < Ids.Num(); ++i)
				{
					if (Near[i] != INDEX_NONE)
					{
						MaxMove = FMath::Max(MaxMove, BodyDeltas[m][BodyIds[Near[i]]].Size() * W[i]);
					}
				}
				if (MaxMove < 0.01f || !Attributes.RegisterMorphTargetAttribute(Names[m], false))
				{
					continue;
				}
				TVertexAttributesRef<FVector3f> Deltas = Attributes.GetVertexMorphPositionDelta(Names[m]);
				for (const FVertexID Id : MD->Vertices().GetElementIDs())
				{
					Deltas.Set(Id, FVector3f::ZeroVector);
				}
				for (int32 i = 0; i < Ids.Num(); ++i)
				{
					if (Near[i] != INDEX_NONE)
					{
						Deltas.Set(Ids[i], BodyDeltas[m][BodyIds[Near[i]]] * W[i]);
					}
				}
				++Written;
				if (bDump && LOD == 0)
				{
					UE_LOG(LogDLCreatorBuild, Display, TEXT("  head neck follows %s (max %.2f cm)"), *Names[m].ToString(), MaxMove);
				}
			}
			USkeletalMesh::FCommitMeshDescriptionParams CommitParams;
			CommitParams.bMarkPackageDirty = true;
			Head->CommitMeshDescription(LOD, CommitParams);
			UE_LOG(LogDLCreatorBuild, Display, TEXT("%s LOD%d: neck follows %d body morphs (%d neck vertices)"), *Head->GetName(), LOD, Written, Ids.Num());
		}
		Head->PostEditChange();
	}

	// ======================= garments (base underwear as real meshes) =======================
	// Tools/blender/fit_garment.py fits a downloaded mesh onto the body and writes it to Saved/CreatorDump/Garments/.
	// Here it becomes a skeletal mesh on the body's skeleton: skin weights and every DL body morph come from the
	// nearest body vertices, so it follows animation and every creator slider like the skin under it.
	template <typename T>
	bool ReadArray(const FString& Path, TArray<T>& Out)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() % sizeof(T) != 0)
		{
			return false;
		}
		Out.SetNumUninitialized(Bytes.Num() / sizeof(T));
		FMemory::Memcpy(Out.GetData(), Bytes.GetData(), Bytes.Num());
		return true;
	}

	UMaterialInterface* MakeGarmentMaterial(const FString& Garment, const FLinearColor& Color)
	{
		UMaterial* Mat = BeginMaterial(*FString::Printf(TEXT("M_DL_%s"), *Garment));
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		UMaterialExpressionVectorParameter* Tint = AddNode<UMaterialExpressionVectorParameter>(Mat, 1, 0);
		Tint->ParameterName = TEXT("Color");
		Tint->DefaultValue = Color;
		Out->BaseColor.Connect(0, Tint);
		const FString NormalPath = FString::Printf(TEXT("/Game/CharacterCreator/Garments/T_%s_N.T_%s_N"), *Garment, *Garment);
		if (UTexture* Normal = LoadObject<UTexture>(nullptr, *NormalPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			UMaterialExpressionTextureSample* N = AddNode<UMaterialExpressionTextureSample>(Mat, 1, 2);
			N->Texture = Normal;
			N->SamplerType = SAMPLERTYPE_Normal;
			Out->Normal.Connect(0, N);
		}
		UMaterialExpressionConstant* Rough = AddNode<UMaterialExpressionConstant>(Mat, 1, 3);
		Rough->R = 0.85f; // cotton
		Out->Roughness.Connect(0, Rough);
		UMaterialExpressionConstant* Spec = AddNode<UMaterialExpressionConstant>(Mat, 1, 4);
		Spec->R = 0.2f;
		Out->Specular.Connect(0, Spec);
		Mat->PostEditChange();
		return Mat;
	}

	// ---- Textured garments (clara_underwear, 7 Dec): a garment whose fit JSON names source textures ----
	// Tools/blender/fit_bodysuit.py writes "textures" (BaseColor / Normal / SRMD content paths) and "color" into
	// <Garment>.json. Those textures are UDIM virtual textures (the Clara Bodysuit: 2 tiles side by side) and this
	// project has no virtual texturing, so each one is flattened here into a plain texture T_DL_<Garment>_<Key>
	// (tiles side by side, TileSize each), and the garment UVs are squeezed by the same grid.
	const TCHAR* GarmentTexFolder = TEXT("/Game/CharacterCreator/Garments");

	struct FGarmentTextures
	{
		UTexture2D* BaseColor = nullptr;
		UTexture2D* Normal = nullptr;
		UTexture2D* SRMD = nullptr;   // specular, roughness, metallic, displacement (guess from the source's name)
		FLinearColor Color = FLinearColor::White;
		int32 Cols = 1;
		int32 Rows = 1;
		bool IsValid() const { return BaseColor != nullptr; }
	};

	UTexture2D* FlattenUdim(const FString& SourcePath, const FString& Name, int32 TileSize, int32& OutCols, int32& OutRows, TArray<UPackage*>& ToSave)
	{
		UTexture2D* Src = LoadObject<UTexture2D>(nullptr, *SourcePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Src || !Src->Source.IsValid())
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("Garment texture %s: source %s not found or has no source data"), *Name, *SourcePath);
			return nullptr;
		}
		const int32 NumBlocks = FMath::Max(1, Src->Source.GetNumBlocks());
		int32 MinX = MAX_int32, MinY = MAX_int32, MaxX = MIN_int32, MaxY = MIN_int32;
		for (int32 b = 0; b < NumBlocks; ++b)
		{
			FTextureSourceBlock Block;
			Src->Source.GetBlock(b, Block);
			MinX = FMath::Min(MinX, Block.BlockX); MaxX = FMath::Max(MaxX, Block.BlockX);
			MinY = FMath::Min(MinY, Block.BlockY); MaxY = FMath::Max(MaxY, Block.BlockY);
		}
		OutCols = MaxX - MinX + 1;
		OutRows = MaxY - MinY + 1;
		const EGammaSpace Gamma = Src->SRGB ? EGammaSpace::sRGB : EGammaSpace::Linear;
		FImage Atlas(OutCols * TileSize, OutRows * TileSize, ERawImageFormat::BGRA8, Gamma);
		FMemory::Memzero(Atlas.RawData.GetData(), Atlas.RawData.Num());
		for (int32 b = 0; b < NumBlocks; ++b)
		{
			FTextureSourceBlock Block;
			Src->Source.GetBlock(b, Block);
			FImage Mip;
			if (!Src->Source.GetMipImage(Mip, b, 0, 0))
			{
				UE_LOG(LogDLCreatorBuild, Warning, TEXT("Garment texture %s: block %d of %s unreadable"), *Name, b, *SourcePath);
				continue;
			}
			if (ERawImageFormat::GetFormatNeedsGammaSpace(Mip.Format))
			{
				Mip.GammaSpace = Gamma;
			}
			FImage Tile;
			Mip.ResizeTo(Tile, TileSize, TileSize, ERawImageFormat::BGRA8, Gamma);
			// UDIM rows: tile 1011 sits above 1001 in UV space, i.e. at the top of the atlas image.
			const int32 X0 = (Block.BlockX - MinX) * TileSize;
			const int32 Y0 = (MaxY - Block.BlockY) * TileSize;
			for (int32 y = 0; y < TileSize; ++y)
			{
				FMemory::Memcpy(&Atlas.RawData[((Y0 + y) * Atlas.SizeX + X0) * 4], &Tile.RawData[y * TileSize * 4], TileSize * 4);
			}
		}
		const FString PackagePath = FString(GarmentTexFolder) / Name;
		UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *(PackagePath + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Tex)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Tex = NewObject<UTexture2D>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Tex);
		}
		Tex->PreEditChange(nullptr);
		Tex->Source.Init(Atlas.SizeX, Atlas.SizeY, 1, 1, TSF_BGRA8, Atlas.RawData.GetData());
		Tex->CompressionSettings = Src->CompressionSettings;
		Tex->SRGB = Src->SRGB;
		Tex->VirtualTextureStreaming = false;
		Tex->MipGenSettings = TMGS_FromTextureGroup;
		Tex->LODGroup = TEXTUREGROUP_Character;
		Tex->PostEditChange();
		Tex->MarkPackageDirty();
		ToSave.AddUnique(Tex->GetPackage());
		UE_LOG(LogDLCreatorBuild, Display, TEXT("Garment texture %s: %d UDIM tile(s) of %s -> %dx%d (%d x %d grid)"), *Name, NumBlocks, *SourcePath, Atlas.SizeX, Atlas.SizeY, OutCols, OutRows);
		return Tex;
	}

	// Reads "textures" / "color" / "tile_size" from the garment's fit JSON (none = the plain tinted garment as before).
	FGarmentTextures LoadGarmentTextures(const FString& Garment, const FString& JsonPath, TArray<UPackage*>& ToSave)
	{
		FGarmentTextures Out;
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *JsonPath) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			return Out;
		}
		const TSharedPtr<FJsonObject>* Textures = nullptr;
		if (!Root->TryGetObjectField(TEXT("textures"), Textures) || !Textures)
		{
			return Out;
		}
		const TArray<TSharedPtr<FJsonValue>>* Color = nullptr;
		if (Root->TryGetArrayField(TEXT("color"), Color) && Color && Color->Num() >= 3)
		{
			Out.Color = FLinearColor((float)(*Color)[0]->AsNumber(), (float)(*Color)[1]->AsNumber(), (float)(*Color)[2]->AsNumber());
		}
		int32 TileSize = 2048;
		Root->TryGetNumberField(TEXT("tile_size"), TileSize);
		TileSize = FMath::Clamp(TileSize, 256, 4096);
		auto Make = [&](const TCHAR* Key) -> UTexture2D*
		{
			FString Path;
			if (!(*Textures)->TryGetStringField(Key, Path) || Path.IsEmpty())
			{
				return nullptr;
			}
			int32 C = 1, R = 1;
			UTexture2D* T = FlattenUdim(Path, FString::Printf(TEXT("T_DL_%s_%s"), *Garment, Key), TileSize, C, R, ToSave);
			if (T && FCString::Strcmp(Key, TEXT("BaseColor")) == 0)
			{
				Out.Cols = C;
				Out.Rows = R;
			}
			return T;
		};
		Out.BaseColor = Make(TEXT("BaseColor"));
		Out.Normal = Make(TEXT("Normal"));
		Out.SRMD = Make(TEXT("SRMD"));
		return Out;
	}

	// The textured garment material: BaseColor x Color (the Clara base colour is white, made to be tinted), the fabric
	// normal map, specular / roughness from SRMD (R / G; roughness never below RoughnessMin so a wrong channel guess
	// cannot turn the cloth into a mirror). No metallic, no AO: cheap enough for every townsfolk.
	UMaterialInterface* MakeTexturedGarmentMaterial(const FString& Garment, const FGarmentTextures& T)
	{
		UMaterial* Mat = BeginMaterial(*FString::Printf(TEXT("M_DL_%s"), *Garment));
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		Out->Metallic = FScalarMaterialInput();
		UMaterialExpressionVectorParameter* Tint = AddNode<UMaterialExpressionVectorParameter>(Mat, 1, 0);
		Tint->ParameterName = TEXT("Color");
		Tint->DefaultValue = T.Color;
		UMaterialExpressionTextureSample* BC = AddTexture(Mat, T.BaseColor, nullptr, 2, 0);
		UMaterialExpressionMultiply* Mul = AddNode<UMaterialExpressionMultiply>(Mat, 0, 0);
		Mul->A.Connect(0, BC);
		Mul->B.Connect(0, Tint);
		Out->BaseColor.Connect(0, Mul);
		if (T.Normal)
		{
			UMaterialExpressionTextureSample* N = AddTexture(Mat, T.Normal, nullptr, 1, 2);
			N->SamplerType = SAMPLERTYPE_Normal;
			Out->Normal.Connect(0, N);
		}
		UMaterialExpressionScalarParameter* RMin = AddNode<UMaterialExpressionScalarParameter>(Mat, 2, 4);
		RMin->ParameterName = TEXT("RoughnessMin");
		RMin->DefaultValue = 0.45f;
		if (T.SRMD)
		{
			UMaterialExpressionTextureSample* S = AddTexture(Mat, T.SRMD, nullptr, 2, 3);
			Out->Roughness.Connect(0, AddCustom(Mat, TEXT("return max(S.g, M);"), { { TEXT("S"), S }, { TEXT("M"), RMin } }, 1, 3));
			Out->Specular.Connect(0, AddCustom(Mat, TEXT("return saturate(S.r) * 0.5;"), { { TEXT("S"), S } }, 1, 4));
		}
		else
		{
			UMaterialExpressionConstant* Rough = AddNode<UMaterialExpressionConstant>(Mat, 1, 3);
			Rough->R = 0.8f;
			Out->Roughness.Connect(0, Rough);
		}
		Mat->PostEditChange();
		return Mat;
	}

	// ---- base_clothes (8 Dec): Meshy base clothes + townsfolk outfits (Tools/base_clothes/bc_fit.py) ----
	// The fit JSON may also carry "color" for a plain (untextured) garment, and the fit may ship its own skin weights
	// (<Garment>.bwi8.i32 / .bww8.f32: 8 body bone indices + weights per vertex) so loose skirts hang from hips and legs
	// together instead of tearing between the legs. Without them the nearest-vertex weights below are used as before.
	TSharedPtr<FJsonObject> ReadGarmentJson(const FString& JsonPath)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *JsonPath) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root))
		{
			return nullptr;
		}
		return Root;
	}

	bool BuildGarment(USkeletalMesh* Body, const FString& Garment, const FLinearColor& InColor, TArray<UPackage*>& ToSave)
	{
		FLinearColor Color = InColor;
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("CreatorDump/Garments");
		TArray<float> Pos, CornerUV, CornerNormal;
		TArray<int32> Tri, Mat;
		if (!ReadArray(Dir / (Garment + TEXT(".pos.f32")), Pos) || !ReadArray(Dir / (Garment + TEXT(".tri.i32")), Tri)
			|| !ReadArray(Dir / (Garment + TEXT(".cuv.f32")), CornerUV) || !ReadArray(Dir / (Garment + TEXT(".cnm.f32")), CornerNormal)
			|| Tri.Num() % 3 != 0 || CornerUV.Num() != Tri.Num() * 2 || CornerNormal.Num() != Tri.Num() * 3)
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("Garment %s: no fitted mesh in %s (run Tools/blender/fit_garment.py)"), *Garment, *Dir);
			return false;
		}
		ReadArray(Dir / (Garment + TEXT(".mat.i32")), Mat);
		if (const TSharedPtr<FJsonObject> Json = ReadGarmentJson(Dir / (Garment + TEXT(".json"))))
		{
			const TArray<TSharedPtr<FJsonValue>>* JsonColor = nullptr;
			if (Json->TryGetArrayField(TEXT("color"), JsonColor) && JsonColor && JsonColor->Num() >= 3)
			{
				Color = FLinearColor((float)(*JsonColor)[0]->AsNumber(), (float)(*JsonColor)[1]->AsNumber(), (float)(*JsonColor)[2]->AsNumber());
			}
		}
		// Shipped skin weights (base_clothes): 8 per vertex, body reference-skeleton bone indices.
		TArray<int32> FitBoneIdx;
		TArray<float> FitBoneW;
		const int32 NumFitV = Pos.Num() / 3;
		const bool bFitWeights = ReadArray(Dir / (Garment + TEXT(".bwi8.i32")), FitBoneIdx) && ReadArray(Dir / (Garment + TEXT(".bww8.f32")), FitBoneW)
			&& FitBoneIdx.Num() == NumFitV * 8 && FitBoneW.Num() == NumFitV * 8;
		if (bFitWeights)
		{
			UE_LOG(LogDLCreatorBuild, Display, TEXT("Garment %s: using the fit's own skin weights (skirt-safe)"), *Garment);
		}
		// Textured garment (clara_underwear): flatten its UDIM textures and squeeze the UVs into the same grid.
		// CornerUV is Blender-style (V up, UDIM row r at V in [r, r + 1]); BuildGarment uses Unreal V = 1 - V.
		const FGarmentTextures GarmentTex = LoadGarmentTextures(Garment, Dir / (Garment + TEXT(".json")), ToSave);
		if (GarmentTex.IsValid() && (GarmentTex.Cols > 1 || GarmentTex.Rows > 1))
		{
			for (int32 i = 0; i + 1 < CornerUV.Num(); i += 2)
			{
				const float U = CornerUV[i];
				const float V = 1.f - CornerUV[i + 1];   // Unreal V
				CornerUV[i] = U / (float)GarmentTex.Cols;
				CornerUV[i + 1] = 1.f - (V + (float)(GarmentTex.Rows - 1)) / (float)GarmentTex.Rows;   // top atlas row = highest UDIM row
			}
			if (GarmentTex.Rows > 1)
			{
				UE_LOG(LogDLCreatorBuild, Warning, TEXT("Garment %s: %d UDIM rows: check the texture placement in the viewer"), *Garment, GarmentTex.Rows);
			}
		}
		FMeshDescription* BMD = Body->HasMeshDescription(0) ? Body->GetMeshDescription(0) : nullptr;
		if (!BMD)
		{
			return false;
		}
		const FSkeletalMeshConstAttributes BodyAttr(*BMD);
		const TVertexAttributesConstRef<FVector3f> BP = BMD->GetVertexPositions();
		const FSkinWeightsVertexAttributesConstRef BodyWeights = BodyAttr.GetVertexSkinWeights();
		TArray<FVertexID> BodyIds;
		for (const FVertexID Id : BMD->Vertices().GetElementIDs())
		{
			BodyIds.Add(Id);
		}
		TArray<FName> MorphNames;
		TArray<TVertexAttributesConstRef<FVector3f>> BodyDeltas;
		for (const FName& N : BodyAttr.GetMorphTargetNames())
		{
			if (N.ToString().StartsWith(TEXT("DL")))
			{
				MorphNames.Add(N);
				BodyDeltas.Add(BodyAttr.GetVertexMorphPositionDelta(N));
			}
		}

		// Nearest body vertices (4, by inverse distance) for every garment vertex.
		constexpr int32 K = 4;
		const int32 NumV = Pos.Num() / 3;
		TArray<int32> NearIdx;
		TArray<float> NearW;
		NearIdx.Init(INDEX_NONE, NumV * K);
		NearW.Init(0.f, NumV * K);
		ParallelFor(NumV, [&](int32 v)
		{
			const FVector3f P(Pos[v * 3], Pos[v * 3 + 1], Pos[v * 3 + 2]);
			float BestD[K];
			int32 Best[K];
			for (int32 k = 0; k < K; ++k)
			{
				BestD[k] = TNumericLimits<float>::Max();
				Best[k] = INDEX_NONE;
			}
			for (int32 b = 0; b < BodyIds.Num(); ++b)
			{
				const float D = FVector3f::DistSquared(BP[BodyIds[b]], P);
				if (D < BestD[K - 1])
				{
					int32 k = K - 1;
					while (k > 0 && BestD[k - 1] > D)
					{
						BestD[k] = BestD[k - 1];
						Best[k] = Best[k - 1];
						--k;
					}
					BestD[k] = D;
					Best[k] = b;
				}
			}
			float Sum = 0.f;
			for (int32 k = 0; k < K; ++k)
			{
				const float W = Best[k] == INDEX_NONE ? 0.f : 1.f / (FMath::Sqrt(BestD[k]) + 0.05f);
				NearIdx[v * K + k] = Best[k];
				NearW[v * K + k] = W;
				Sum += W;
			}
			for (int32 k = 0; k < K; ++k)
			{
				NearW[v * K + k] /= FMath::Max(Sum, 1.e-6f);
			}
		});

		// The mesh description.
		FMeshDescription MD;
		FSkeletalMeshAttributes Attr(MD);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		FSkinWeightsVertexAttributesRef Weights = Attr.GetVertexSkinWeights();
		const FName Slot(*Garment);
		const FPolygonGroupID Group = MD.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
		TArray<FVertexID> Verts;
		for (int32 v = 0; v < NumV; ++v)
		{
			const FVertexID V = MD.CreateVertex();
			Positions[V] = FVector3f(Pos[v * 3], Pos[v * 3 + 1], Pos[v * 3 + 2]);
			Verts.Add(V);
			TMap<int32, float> ByBone;
			if (bFitWeights)
			{
				const int32 NumBones = Body->GetRefSkeleton().GetNum();
				for (int32 k = 0; k < 8; ++k)
				{
					const int32 B = FitBoneIdx[v * 8 + k];
					const float W = FitBoneW[v * 8 + k];
					if (B >= 0 && B < NumBones && W > 0.f)
					{
						ByBone.FindOrAdd(B) += W;
					}
				}
			}
			const bool bHasFitWeights = ByBone.Num() > 0;
			for (int32 k = 0; k < K && !bHasFitWeights; ++k)
			{
				if (NearIdx[v * K + k] == INDEX_NONE)
				{
					continue;
				}
				for (const UE::AnimationCore::FBoneWeight BW : BodyWeights.Get(BodyIds[NearIdx[v * K + k]]))
				{
					ByBone.FindOrAdd(BW.GetBoneIndex()) += BW.GetWeight() * NearW[v * K + k];
				}
			}
			ByBone.ValueSort([](float A, float B) { return A > B; });
			TArray<UE::AnimationCore::FBoneWeight> BWs;
			for (const TPair<int32, float>& Pair : ByBone)
			{
				if (BWs.Num() < 8 && Pair.Value > 0.002f)
				{
					BWs.Add(UE::AnimationCore::FBoneWeight((FBoneIndexType)Pair.Key, Pair.Value));
				}
			}
			Weights.Set(V, BWs);
		}
		for (int32 t = 0; t < Tri.Num() / 3; ++t)
		{
			FVertexInstanceID Corner[3];
			for (int32 c = 0; c < 3; ++c)
			{
				const int32 i = t * 3 + c;
				Corner[c] = MD.CreateVertexInstance(Verts[Tri[i]]);
				// fit_garment.py writes V the Blender way (0 at the bottom); Unreal's is 0 at the top.
				UVs.Set(Corner[c], 0, FVector2f(CornerUV[i * 2], 1.f - CornerUV[i * 2 + 1]));
				Normals[Corner[c]] = FVector3f(CornerNormal[i * 3], CornerNormal[i * 3 + 1], CornerNormal[i * 3 + 2]);
			}
			MD.CreateTriangle(Group, { Corner[0], Corner[1], Corner[2] });
		}
		int32 Morphs = 0;
		for (int32 m = 0; m < MorphNames.Num(); ++m)
		{
			if (!Attr.RegisterMorphTargetAttribute(MorphNames[m], false))
			{
				continue;
			}
			TVertexAttributesRef<FVector3f> Deltas = Attr.GetVertexMorphPositionDelta(MorphNames[m]);
			for (int32 v = 0; v < NumV; ++v)
			{
				FVector3f D = FVector3f::ZeroVector;
				for (int32 k = 0; k < K; ++k)
				{
					if (NearIdx[v * K + k] != INDEX_NONE)
					{
						D += BodyDeltas[m][BodyIds[NearIdx[v * K + k]]] * NearW[v * K + k];
					}
				}
				Deltas.Set(Verts[v], D);
			}
			++Morphs;
		}

		// The asset: a copy of the body (skeleton, physics, LOD setup) with the garment in every LOD.
		const FString AssetName = FString::Printf(TEXT("SKM_DL_%s"), *Garment);
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *(FString(BodyFolder) / AssetName + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			Mesh = Cast<USkeletalMesh>(AssetTools.DuplicateAsset(AssetName, BodyFolder, Body));
		}
		if (!Mesh)
		{
			return false;
		}
		Mesh->PreEditChange(nullptr);
		Mesh->GetMaterials().Reset();
		UMaterialInterface* GarmentMat = GarmentTex.IsValid() ? MakeTexturedGarmentMaterial(Garment, GarmentTex) : MakeGarmentMaterial(Garment, Color);
		Mesh->GetMaterials().Add(FSkeletalMaterial(GarmentMat, Slot, Slot));
		for (int32 LOD = 0; LOD < Mesh->GetLODNum(); ++LOD)
		{
			if (FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(LOD))
			{
				Info->LODMaterialMap.Reset();
			}
			if (LOD > 0 && Mesh->IsReductionActive(LOD))
			{
				continue;
			}
			FMeshDescription Copy = MD;
			Mesh->CreateMeshDescription(LOD, MoveTemp(Copy));
			USkeletalMesh::FCommitMeshDescriptionParams Params;
			Params.bMarkPackageDirty = true;
			Mesh->CommitMeshDescription(LOD, Params);
		}
		Mesh->PostEditChange();
		ToSave.Add(Mesh->GetPackage());
		UE_LOG(LogDLCreatorBuild, Display, TEXT("Garment %s: %d vertices, %d triangles, %d body morphs, skinned from %s"), *AssetName, NumV, Tri.Num() / 3, Morphs, *Body->GetName());
		return true;
	}

	// base_clothes: a townsfolk outfit garment (fit JSON with a "look" object) gets its own DT_GearLooks row. The row is a
	// Chest look of a townsfolk-only set (TownsfolkOutfitF / TownsfolkOutfitM), so hero items never pick it; CoversSlots
	// tells the townsfolk roll which other slots the outfit already dresses. Garments without "look" are left alone.
	int32 UpsertOutfitLookRow(const FString& Garment, bool bFemale, TArray<UPackage*>& ToSave)
	{
		const TSharedPtr<FJsonObject> Json = ReadGarmentJson(FPaths::ProjectSavedDir() / TEXT("CreatorDump/Garments") / (Garment + TEXT(".json")));
		const TSharedPtr<FJsonObject>* LookObj = nullptr;
		if (!Json || !Json->TryGetObjectField(TEXT("look"), LookObj) || !LookObj)
		{
			return 0;
		}
		UDataTable* Looks = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/Gear/DT_GearLooks.DT_GearLooks"));
		if (!Looks || Looks->GetRowStruct() != FDLGearLookRow::StaticStruct())
		{
			UE_LOG(LogDLCreatorBuild, Error, TEXT("DT_GearLooks missing or wrong row struct: outfit row for %s not written"), *Garment);
			return 1;
		}
		const TSharedPtr<FJsonObject>& L = *LookObj;
		FString RowName = FString::Printf(TEXT("GL_Chest_Cloth_%s"), *Garment);
		L->TryGetStringField(TEXT("row"), RowName);
		FDLGearLookRow Row;
		Row.Slot = EDLGearSlot::Chest;
		Row.ArmorClass = EDLArmorClass::Cloth;
		Row.Style = TEXT("Outfit");
		FString SetId = bFemale ? TEXT("TownsfolkOutfitF") : TEXT("TownsfolkOutfitM");
		L->TryGetStringField(TEXT("set_id"), SetId);
		Row.SetId = FName(*SetId);
		Row.MinRarity = EDLGearRarity::Common;
		Row.MaxRarity = EDLGearRarity::Rare;
		double Weight = 100.0;
		L->TryGetNumberField(TEXT("weight"), Weight);
		Row.Weight = (float)Weight;
		Row.DeformKind = EDLGearDeformKind::Fitted;
		const TSoftObjectPtr<USkeletalMesh> Mesh(FSoftObjectPath(FString(BodyFolder) / FString::Printf(TEXT("SKM_DL_%s.SKM_DL_%s"), *Garment, *Garment)));
		(bFemale ? Row.MeshFemale : Row.MeshMale) = Mesh;
		int32 Hide = 0;
		L->TryGetNumberField(TEXT("hide"), Hide);
		Row.HideBodyRegions = Hide;
		double Jiggle = 0.8;
		L->TryGetNumberField(TEXT("jiggle"), Jiggle);
		Row.JiggleFollow = (float)Jiggle;
		Row.Layer = 1;
		const TArray<TSharedPtr<FJsonValue>>* Covers = nullptr;
		if (L->TryGetArrayField(TEXT("covers"), Covers) && Covers)
		{
			const UEnum* SlotEnum = StaticEnum<EDLGearSlot>();
			for (const TSharedPtr<FJsonValue>& V : *Covers)
			{
				const int64 Value = SlotEnum->GetValueByNameString(V->AsString());
				if (Value != INDEX_NONE && Value < (int64)EDLGearSlot::Count)
				{
					Row.CoversSlots.AddUnique((EDLGearSlot)Value);
				}
			}
		}
		Row.Source = TEXT("Meshy");
		Json->TryGetStringField(TEXT("source"), Row.SourceAsset);
		Row.Status = TEXT("Ready");
		Row.Note = TEXT("Townsfolk outfit (base_clothes, 8 Dec): whole outfit, Tools/base_clothes");
		if (Looks->FindRow<FDLGearLookRow>(FName(*RowName), TEXT(""), false))
		{
			Looks->RemoveRow(FName(*RowName));
		}
		Looks->AddRow(FName(*RowName), Row);
		Looks->MarkPackageDirty();
		ToSave.AddUnique(Looks->GetPackage());
		UE_LOG(LogDLCreatorBuild, Display, TEXT("DT_GearLooks: outfit row %s (set %s, hide %d, covers %d slots)"), *RowName, *SetId, Hide, Row.CoversSlots.Num());
		return 0;
	}

	// Face sculpt morphs on the head: Tools/creator/mh_face_export.py exported the head once per face slider (+ and -),
	// so each morph is variant minus base. Faded out at the neck edge so the seam with the body never opens.
	int32 BakeFaceMorphs(USkeletalMesh* Head, const TCHAR* Sex, bool bDump)
	{
		int32 Total = 0;
		Head->PreEditChange(nullptr);
		for (int32 LOD = 0; LOD < Head->GetLODNum(); ++LOD)
		{
			if (!Head->HasMeshDescription(LOD) || Head->IsReductionActive(LOD))
			{
				continue;
			}
			FMeshDescription* MD = Head->GetMeshDescription(LOD);
			if (!MD)
			{
				continue;
			}
			FSkeletalMeshAttributes Attributes(*MD);
			const TVertexAttributesConstRef<FVector3f> Base = MD->GetVertexPositions();
			TArray<FVertexID> Ids;
			float MinZ = TNumericLimits<float>::Max();
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				Ids.Add(Id);
				MinZ = FMath::Min(MinZ, Base[Id].Z);
			}
			for (const FName& Existing : Attributes.GetMorphTargetNames())
			{
				if (Existing.ToString().StartsWith(TEXT("DL_F_")))
				{
					Attributes.UnregisterMorphTargetAttribute(Existing);
				}
			}
			// The head's own neck edge was sunk under the body (PaintHeadMasks): measured from it, every morph would
			// carry that edge back out. The exported neutral head is what the variants were made from.
			USkeletalMesh* Neutral = LoadObject<USkeletalMesh>(nullptr, *ExportPath(Sex, TEXT("Base"), TEXT("Head")), nullptr, LOAD_NoWarn | LOAD_Quiet);
			const FMeshDescription* NMD = Neutral && Neutral->HasMeshDescription(LOD) ? Neutral->GetMeshDescription(LOD) : nullptr;
			const bool bNeutral = NMD && NMD->Vertices().Num() == Ids.Num();
			if (!bNeutral && LOD == 0)
			{
				UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s head: no neutral export to measure the face morphs from"), Sex);
			}
			// Eyeballs: the exported variants move the lids but leave the eyeballs (nearly) where they were, so the eye
			// sliders opened gaps and the eyes looked stuck. Each eyeball follows the ring of lid skin around it:
			// the ring's mean move, plus (eye size) its growth around the eyeball centre.
			struct FEyeRig { TArray<FVertexID> Ball; TArray<FVertexID> Ring; FVector3f Center = FVector3f::ZeroVector; };
			FEyeRig Eyes[2];
			{
				const TPolygonGroupAttributesConstRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
				TSet<FVertexID> Seen[2];
				for (const FTriangleID T : MD->Triangles().GetElementIDs())
				{
					const FString Slot = SlotNames[MD->GetTrianglePolygonGroup(T)].ToString();
					const int32 Side = Slot.StartsWith(TEXT("eyeLeft")) ? 0 : Slot.StartsWith(TEXT("eyeRight")) ? 1 : -1;
					if (Side >= 0)
					{
						for (const FVertexID V : MD->GetTriangleVertices(T))
						{
							if (!Seen[Side].Contains(V))
							{
								Seen[Side].Add(V);
								Eyes[Side].Ball.Add(V);
								Eyes[Side].Center += Base[V];
							}
						}
					}
				}
				for (int32 Side = 0; Side < 2; ++Side)
				{
					FEyeRig& E = Eyes[Side];
					if (E.Ball.Num() == 0)
					{
						continue;
					}
					E.Center /= (float)E.Ball.Num();
					float Radius = 0.f;
					for (const FVertexID V : E.Ball)
					{
						Radius = FMath::Max(Radius, FVector3f::Dist(Base[V], E.Center));
					}
					for (const FVertexID V : Ids)
					{
						const float D = FVector3f::Dist(Base[V], E.Center);
						if (!Seen[0].Contains(V) && !Seen[1].Contains(V) && D > Radius + 0.05f && D < Radius + 0.9f && Base[V].Y > E.Center.Y - 0.2f)
						{
							E.Ring.Add(V);
						}
					}
					if (LOD == 0)
					{
						UE_LOG(LogDLCreatorBuild, Display, TEXT("%s eye %d: %d eyeball vertices, radius %.2f cm, %d lid ring vertices"), Sex, Side, E.Ball.Num(), Radius, E.Ring.Num());
					}
				}
			}
			// Sliders the exported variants barely move (measured with -MorphReport): made stronger here.
			static const TMap<FString, float> Gain = {
				{ TEXT("CheekboneHeight"), 2.5f }, { TEXT("ChinWidth"), 2.f }, { TEXT("ForeheadHeight"), 2.2f }, { TEXT("JawSquare"), 2.f },
				{ TEXT("EyeSize"), 1.6f }, { TEXT("EyeTilt"), 1.6f }, { TEXT("NoseLift"), 1.5f }, { TEXT("MouthCorners"), 1.5f },
				{ TEXT("UpperLip"), 1.4f }, { TEXT("LowerLip"), 1.4f }, { TEXT("CheekboneWidth"), 1.4f }, { TEXT("BrowAngle"), 1.3f } };
			int32 Count = 0;
			for (const DLCreator::FFaceSliderInfo& Info : DLCreator::GetFaceSliders())
			{
				if (!Info.Name)
				{
					continue; // a mixer: no morph of its own
				}
				const float* G = Gain.Find(Info.Name);
				const float SliderGain = G ? *G : 1.f;
				const bool bEyeSize = FCString::Strcmp(Info.Name, TEXT("EyeSize")) == 0;
				for (const TCHAR* Suffix : { TEXT(""), TEXT("_Neg") })
				{
					const FString Variant = FString(TEXT("Face_")) + Info.Name + Suffix;
					USkeletalMesh* VariantMesh = LoadObject<USkeletalMesh>(nullptr, *ExportPath(Sex, Variant, TEXT("Head")), nullptr, LOAD_NoWarn | LOAD_Quiet);
					const FMeshDescription* VMD = VariantMesh && VariantMesh->HasMeshDescription(LOD) ? VariantMesh->GetMeshDescription(LOD) : nullptr;
					if (!VMD || VMD->Vertices().Num() != Ids.Num())
					{
						if (LOD == 0)
						{
							UE_LOG(LogDLCreatorBuild, Warning, TEXT("%s %s LOD%d: no matching export"), Sex, *Variant, LOD);
						}
						continue;
					}
					const FName MorphName(FString(TEXT("DL_F_")) + Info.Name + Suffix);
					if (!Attributes.RegisterMorphTargetAttribute(MorphName, false))
					{
						continue;
					}
					TVertexAttributesRef<FVector3f> Deltas = Attributes.GetVertexMorphPositionDelta(MorphName);
					const TVertexAttributesConstRef<FVector3f> VP = VMD->GetVertexPositions();
					float MaxMove = 0.f;
					TMap<FVertexID, FVector3f> Moved;
					for (const FVertexID Id : Ids)
					{
						FVector3f D = (VP[Id] - (bNeutral ? NMD->GetVertexPositions()[Id] : Base[Id])) * SliderGain;
						const float Keep = FMath::Clamp((Base[Id].Z - MinZ - 1.f) / 6.f, 0.f, 1.f);
						D *= Keep * Keep * (3.f - 2.f * Keep);
						Moved.Add(Id, D);
					}
					for (const FEyeRig& E : Eyes)
					{
						if (E.Ball.Num() == 0 || E.Ring.Num() == 0)
						{
							continue;
						}
						FVector3f Mean = FVector3f::ZeroVector;
						float Grow = 0.f;
						for (const FVertexID V : E.Ring)
						{
							const FVector3f D = Moved.FindChecked(V);
							Mean += D;
							const FVector3f R = Base[V] - E.Center;
							Grow += FVector3f::DotProduct(D, R.GetSafeNormal()) / FMath::Max(R.Size(), 0.1f);
						}
						Mean /= (float)E.Ring.Num();
						Grow = bEyeSize ? FMath::Clamp(Grow / (float)E.Ring.Num(), -0.3f, 0.3f) : 0.f;
						for (const FVertexID V : E.Ball)
						{
							Moved.FindChecked(V) = Mean + (Base[V] - E.Center) * Grow;
						}
					}
					for (const FVertexID Id : Ids)
					{
						const FVector3f D = Moved.FindChecked(Id);
						Deltas.Set(Id, D.IsNearlyZero(0.002f) ? FVector3f::ZeroVector : D);
						MaxMove = FMath::Max(MaxMove, D.Size());
					}
					++Count;
					if (bDump && LOD == 0)
					{
						UE_LOG(LogDLCreatorBuild, Display, TEXT("  %s %s max %.2f cm"), Sex, *MorphName.ToString(), MaxMove);
					}
				}
			}
			USkeletalMesh::FCommitMeshDescriptionParams CommitParams;
			CommitParams.bMarkPackageDirty = true;
			Head->CommitMeshDescription(LOD, CommitParams);
			UE_LOG(LogDLCreatorBuild, Display, TEXT("%s head LOD%d: %d face morphs"), Sex, LOD, Count);
			Total += Count;
		}
		Head->Build();
		Head->PostEditChange();
		return Total;
	}

	// One MetaHuman hero body (+ its head) built from the mh_export.py output.
	bool BuildHuman(bool bFemale, bool bDump, TArray<UPackage*>& ToSave)
	{
		const TCHAR* Sex = bFemale ? TEXT("Female") : TEXT("Male");
		const FString BodyName = FString::Printf(TEXT("SKM_DL_Human%s"), Sex);
		const FString HeadName = BodyName + TEXT("_Head");
		const FString BodySource = ExportPath(Sex, TEXT("Base"), TEXT("Body"));
		const FString HeadSource = ExportPath(Sex, TEXT("Base"), TEXT("Head"));
		UMaterialInterface* BodyMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/CharacterCreator/Materials/M_DL_HumanBody.M_DL_HumanBody"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UMaterialInterface* FaceMat = LoadObject<UMaterialInterface>(nullptr, bFemale ? TEXT("/Game/CharacterCreator/Materials/M_DL_HumanFace.M_DL_HumanFace") : TEXT("/Game/CharacterCreator/Materials/M_DL_HumanFaceMale.M_DL_HumanFaceMale"), nullptr, LOAD_NoWarn | LOAD_Quiet);

		USkeletalMesh* Body = MakeBody(*BodySource, *BodyName);
		if (!Body)
		{
			return false;
		}
		UseProjectSkeleton(Body, BodySource, TEXT("/Game/CharacterCreator/Bodies/SK_DL_Body.SK_DL_Body"), TEXT("/Game/CharacterCreator/Bodies/PA_DL_Body.PA_DL_Body"), ToSave);
		for (FSkeletalMaterial& Slot : Body->GetMaterials())
		{
			Slot.MaterialInterface = BodyMat;
		}
		GCollarZ = -1.f;
		if (USkeletalMesh* ExportedHead = LoadObject<USkeletalMesh>(nullptr, *HeadSource, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			if (const FMeshDescription* HMD = ExportedHead->HasMeshDescription(0) ? ExportedHead->GetMeshDescription(0) : nullptr)
			{
				float MinZ = TNumericLimits<float>::Max();
				const TVertexAttributesConstRef<FVector3f> HP = HMD->GetVertexPositions();
				for (const FVertexID Id : HMD->Vertices().GetElementIDs())
				{
					MinZ = FMath::Min(MinZ, HP[Id].Z);
				}
				GCollarZ = MinZ;
				UE_LOG(LogDLCreatorBuild, Display, TEXT("%s head neck edge at Z=%.1f"), Sex, MinZ);
			}
		}
		GBakeSex = Sex;
		const bool bMorphs = BuildMorphs(Body, bFemale, bDump);
		GBakeSex = nullptr;
		GCollarZ = -1.f;
		if (!bMorphs)
		{
			return false;
		}
		ToSave.Add(Body->GetPackage());
		// Base underwear as real, removable meshes (Saved/CreatorDump/Garments, Tools/blender/fit_garment.py).
		BuildGarment(Body, bFemale ? TEXT("Underwear_Female") : TEXT("Boxers_Male"), bFemale ? FLinearColor(0.03f, 0.025f, 0.025f) : FLinearColor(0.02f, 0.025f, 0.04f), ToSave);

		if (USkeletalMesh* Head = MakeBody(*HeadSource, *HeadName))
		{
			Head->PreEditChange(nullptr);
			UseProjectSkeleton(Head, HeadSource, TEXT("/Game/CharacterCreator/Bodies/SK_DL_Face.SK_DL_Face"), nullptr, ToSave);
			for (FSkeletalMaterial& Slot : Head->GetMaterials())
			{
				Slot.MaterialInterface = HeadSlotMaterial(Slot.MaterialSlotName.ToString(), FaceMat);
				UE_LOG(LogDLCreatorBuild, Display, TEXT("%s slot %s -> %s"), *HeadName, *Slot.MaterialSlotName.ToString(), *GetNameSafe(Slot.MaterialInterface));
			}
			Head->PostEditChange();
			PaintHeadMasks(Head, LoadObject<USkeletalMesh>(nullptr, *HeadSource), !bFemale, bDump);
			TransferBodyMorphs(Body, Head, LoadObject<USkeletalMesh>(nullptr, *HeadSource), bDump);
			AddAccessorySockets(Head);
			BakeFaceMorphs(Head, Sex, bDump);
			ToSave.Add(Head->GetPackage());

			// Hair is laid out from the head mesh: box around the skull and face (above the jaw line).
			const FReferenceSkeleton& Ref = Body->GetRefSkeleton();
			const int32 HeadBone = Ref.FindBoneIndex(TEXT("head"));
			const FMeshDescription* HMD = Head->HasMeshDescription(0) ? Head->GetMeshDescription(0) : nullptr;
			if (HeadBone != INDEX_NONE && HMD)
			{
				FTransform CS = FTransform::Identity;
				for (int32 Bone = HeadBone; Bone != INDEX_NONE; Bone = Ref.GetParentIndex(Bone))
				{
					CS = CS * Ref.GetRefBonePose()[Bone];
				}
				const FVector3f HeadPos(CS.GetLocation());
				FBox3f Box(ForceInit);
				const TVertexAttributesConstRef<FVector3f> HP = HMD->GetVertexPositions();
				for (const FVertexID Id : HMD->Vertices().GetElementIDs())
				{
					if (HP[Id].Z > HeadPos.Z - 9.f)
					{
						Box += HP[Id];
					}
				}
				if (Box.IsValid)
				{
					FHeadInfo& Info = GHead[bFemale ? 0 : 1];
					Info.HeadBone = HeadPos;
					Info.Center = Box.GetCenter();
					Info.Radii = Box.GetExtent();
					Info.bValid = true;
					UE_LOG(LogDLCreatorBuild, Display, TEXT("%s head (from MetaHuman head): bone %s centre %s radii %s"), Sex, *HeadPos.ToString(), *Info.Center.ToString(), *Info.Radii.ToString());
				}
			}
		}
		else
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("No MetaHuman head export for %s"), Sex);
		}
		return true;
	}

	// Lets the mannequin animations play on the MetaHuman skeleton (same bone names).
	void LinkSkeletons(TArray<UPackage*>& ToSave)
	{
		USkeleton* Human = LoadObject<USkeleton>(nullptr, TEXT("/Game/CharacterCreator/Bodies/SK_DL_Body.SK_DL_Body"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		USkeleton* Mannequin = LoadObject<USkeleton>(nullptr, TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Human && Mannequin)
		{
			Human->AddCompatibleSkeleton(Mannequin);
			Mannequin->AddCompatibleSkeleton(Human);
			Human->MarkPackageDirty();
			ToSave.Add(Human->GetPackage());
			UE_LOG(LogDLCreatorBuild, Display, TEXT("SK_DL_Body <-> SK_Mannequin marked compatible"));
		}
	}
}

UDLCreatorBuildCommandlet::UDLCreatorBuildCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

namespace
{
	// -MorphReport: how far each DL morph moves the built hero meshes (LOD0), and how far it moves the eyeballs,
	// so sliders that do nothing (or leave the eyes behind) show up without screenshots.
	void MorphReport()
	{
		for (const TCHAR* Path : { TEXT("/Game/CharacterCreator/Bodies/SKM_DL_HumanFemale.SKM_DL_HumanFemale"), TEXT("/Game/CharacterCreator/Bodies/SKM_DL_HumanFemale_Head.SKM_DL_HumanFemale_Head"),
			TEXT("/Game/CharacterCreator/Bodies/SKM_DL_HumanMale.SKM_DL_HumanMale"), TEXT("/Game/CharacterCreator/Bodies/SKM_DL_HumanMale_Head.SKM_DL_HumanMale_Head") })
		{
			USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, Path);
			FMeshDescription* MD = Mesh && Mesh->HasMeshDescription(0) ? Mesh->GetMeshDescription(0) : nullptr;
			if (!MD)
			{
				UE_LOG(LogDLCreatorBuild, Warning, TEXT("MorphReport: %s missing"), Path);
				continue;
			}
			FSkeletalMeshAttributes Attr(*MD);
			const TPolygonGroupAttributesConstRef<FName> SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
			TSet<FVertexID> Eye;
			for (const FTriangleID T : MD->Triangles().GetElementIDs())
			{
				const FString Slot = SlotNames[MD->GetTrianglePolygonGroup(T)].ToString();
				if (Slot.StartsWith(TEXT("eyeLeft")) || Slot.StartsWith(TEXT("eyeRight")))
				{
					for (const FVertexID V : MD->GetTriangleVertices(T))
					{
						Eye.Add(V);
					}
				}
			}
			UE_LOG(LogDLCreatorBuild, Display, TEXT("MorphReport %s: %d vertices, %d eyeball vertices"), *Mesh->GetName(), MD->Vertices().Num(), Eye.Num());
			for (const FName& Name : Attr.GetMorphTargetNames())
			{
				if (!Name.ToString().StartsWith(TEXT("DL")))
				{
					continue;
				}
				const TVertexAttributesConstRef<FVector3f> D = Attr.GetVertexMorphPositionDelta(Name);
				float Max = 0.f, EyeMax = 0.f;
				int32 Moved = 0;
				for (const FVertexID V : MD->Vertices().GetElementIDs())
				{
					const float L = D[V].Size();
					Max = FMath::Max(Max, L);
					Moved += L > 0.05f ? 1 : 0;
					if (Eye.Contains(V))
					{
						EyeMax = FMath::Max(EyeMax, L);
					}
				}
				UE_LOG(LogDLCreatorBuild, Display, TEXT("MorphReport %s %-22s max %6.2f cm  moved %6d  eyeball max %5.2f cm"), *Mesh->GetName(), *Name.ToString(), Max, Moved, EyeMax);
			}
		}
	}
}

namespace
{
	// Base underwear as real gear (Whitie 6 Dec): the item base and its look. Rows are added when missing; the tables
	// belong to the loot and gear packs and are never replaced.
	int32 AddUnderwearRows(TArray<UPackage*>& ToSave)
	{
		int32 Errors = 0;
		const FName BaseId(TEXT("Base_Underwear_Cloth"));
		if (UDataTable* Bases = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/Loot/DT_ItemBases.DT_ItemBases")))
		{
			if (Bases->GetRowStruct() != FDLItemBaseRow::StaticStruct())
			{
				UE_LOG(LogDLCreatorBuild, Error, TEXT("DT_ItemBases has row struct %s"), *GetNameSafe(Bases->GetRowStruct()));
				++Errors;
			}
			else if (!Bases->GetRowMap().Contains(BaseId))
			{
				FDLItemBaseRow Row;
				Row.Category = TEXT("Underwear");
				Row.Slot = TEXT("Underwear");
				Row.ArmorClass = TEXT("Cloth");
				Row.MinILvl = 1;
				Row.MaxSockets = 0;
				Row.DropWeight = 0.f;
				Row.Note = TEXT("Base underwear: every hero wears one; never looted, sold, dropped or taken off");
				Bases->AddRow(BaseId, Row);
				Bases->MarkPackageDirty();
				ToSave.AddUnique(Bases->GetPackage());
				UE_LOG(LogDLCreatorBuild, Display, TEXT("DT_ItemBases: added %s"), *BaseId.ToString());
			}
		}
		else
		{
			UE_LOG(LogDLCreatorBuild, Error, TEXT("DT_ItemBases not found"));
			++Errors;
		}
		const FName LookId(TEXT("GL_Underwear_Cloth_Base"));
		if (UDataTable* Looks = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/Gear/DT_GearLooks.DT_GearLooks")))
		{
			if (Looks->GetRowStruct() != FDLGearLookRow::StaticStruct())
			{
				UE_LOG(LogDLCreatorBuild, Error, TEXT("DT_GearLooks has row struct %s"), *GetNameSafe(Looks->GetRowStruct()));
				++Errors;
			}
			else
			{
				// Kept up to date on every run (only this row): the mesh paths follow the creator bodies.
				FDLGearLookRow Row;
				Row.Slot = EDLGearSlot::Underwear;
				Row.ArmorClass = EDLArmorClass::Cloth;
				Row.Style = TEXT("Base");
				Row.Weight = 100.f;
				Row.DeformKind = EDLGearDeformKind::Fitted;
				Row.MeshFemale = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(FString(BodyFolder) / TEXT("SKM_DL_Underwear_Female.SKM_DL_Underwear_Female")));
				Row.MeshMale = TSoftObjectPtr<USkeletalMesh>(FSoftObjectPath(FString(BodyFolder) / TEXT("SKM_DL_Boxers_Male.SKM_DL_Boxers_Male")));
				Row.HideBodyRegions = 0;
				Row.JiggleFollow = 1.f;
				Row.Layer = 0;
				Row.Source = TEXT("Owned");
				Row.SourceAsset = TEXT("DLCreatorBuild BuildGarment");
				Row.Status = TEXT("Ready");
				Row.Note = TEXT("Base underwear (creator): female Clara bodysuit (QuingKhaos, Fab), male boxers");
				const FDLGearLookRow* Old = Looks->FindRow<FDLGearLookRow>(LookId, TEXT(""), false);
				if (!Old || Old->MeshFemale != Row.MeshFemale || Old->MeshMale != Row.MeshMale || Old->Slot != Row.Slot)
				{
					if (Old) { Looks->RemoveRow(LookId); }
					Looks->AddRow(LookId, Row);
					Looks->MarkPackageDirty();
					ToSave.AddUnique(Looks->GetPackage());
					UE_LOG(LogDLCreatorBuild, Display, TEXT("DT_GearLooks: %s %s"), Old ? TEXT("updated") : TEXT("added"), *LookId.ToString());
				}
			}
		}
		else
		{
			UE_LOG(LogDLCreatorBuild, Error, TEXT("DT_GearLooks not found"));
			++Errors;
		}
		return Errors;
	}
}

namespace
{
	// The creator's head accessories as special Helmet items (Whitie 6 Dec): Rare or better, a light Cloth helmet with a
	// themed implicit, drawn with the accessory meshes (DLGear::SyncFromInventory). Rows are added, or updated when this
	// code changes them; other rows and the table itself are never touched.
	int32 AddAccessoryHelmetRows(TArray<UPackage*>& ToSave)
	{
		UDataTable* Bases = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/Loot/DT_ItemBases.DT_ItemBases"));
		if (!Bases || Bases->GetRowStruct() != FDLItemBaseRow::StaticStruct())
		{
			UE_LOG(LogDLCreatorBuild, Error, TEXT("DT_ItemBases not found or has another row struct"));
			return 1;
		}
		struct FHeadgear { const TCHAR* Implicit; float ImplicitBase; float Weight; const TCHAR* Note; };
		// Same order as DLCreator::GetAccessories().
		static const FHeadgear Info[] =
		{
			{ TEXT("SpellPower"),       8.f, 10.f, TEXT("Circlet: a thin band of metal on the brow") },
			{ TEXT("Tenacity"),         4.f,  8.f, TEXT("Bone crown") },
			{ TEXT("SpellDamagePct"),   6.f,  6.f, TEXT("Demon horns") },
			{ TEXT("CooldownRecovery"), 4.f, 10.f, TEXT("Earrings (a pair)") },
			{ TEXT("MaxMana"),          8.f, 10.f, TEXT("Hair pin") },
			{ TEXT("XPGain"),           3.f,  6.f, TEXT("Masquerade mask") },
		};
		// Icons: the cloth helmet's until accessory icons exist.
		const FDLItemBaseRow* ClothHelmet = Bases->FindRow<FDLItemBaseRow>(TEXT("Base_Helmet_Cloth"), TEXT(""), false);
		const TArray<DLCreator::FAccessory>& Accessories = DLCreator::GetAccessories();
		bool bChanged = false;
		for (int32 i = 0; i < Accessories.Num() && i < UE_ARRAY_COUNT(Info); ++i)
		{
			const FName BaseId = DLCreator::GetAccessoryBaseId(i);
			if (BaseId.IsNone())
			{
				continue;
			}
			FDLItemBaseRow Row;
			Row.Category = TEXT("Armor");
			Row.Slot = TEXT("Helmet");
			Row.ArmorClass = TEXT("Cloth");
			Row.MinILvl = 1;
			Row.BaseDefense = 4.f;
			Row.ImplicitStat = FName(Info[i].Implicit);
			Row.ImplicitBase = Info[i].ImplicitBase;
			Row.MaxSockets = 3;
			Row.DropWeight = Info[i].Weight;
			Row.IconPath = ClothHelmet ? ClothHelmet->IconPath : FString();
			Row.Note = FString(Info[i].Note) + TEXT(" (headgear accessory: creator mesh on the head, Rare or better)");
			Row.MinRarity = EDLRarity::Rare;
			Row.DisplayName = Accessories[i].Label;
			const FDLItemBaseRow* Old = Bases->FindRow<FDLItemBaseRow>(BaseId, TEXT(""), false);
			const bool bSame = Old && Old->Slot == Row.Slot && Old->ImplicitStat == Row.ImplicitStat && Old->ImplicitBase == Row.ImplicitBase
				&& Old->DropWeight == Row.DropWeight && Old->MinRarity == Row.MinRarity && Old->DisplayName == Row.DisplayName
				&& Old->BaseDefense == Row.BaseDefense && Old->MaxSockets == Row.MaxSockets && Old->IconPath == Row.IconPath;
			if (bSame)
			{
				continue;
			}
			if (Old)
			{
				Bases->RemoveRow(BaseId);
			}
			Bases->AddRow(BaseId, Row);
			bChanged = true;
			UE_LOG(LogDLCreatorBuild, Display, TEXT("DT_ItemBases: %s %s (%s)"), Old ? TEXT("updated") : TEXT("added"), *BaseId.ToString(), *Row.DisplayName);
		}
		if (bChanged)
		{
			Bases->MarkPackageDirty();
			ToSave.AddUnique(Bases->GetPackage());
		}
		return 0;
	}
}

namespace
{
	// M_DL_Eye and its two instances MI_DL_EyeL / MI_DL_EyeR.
	void BuildEyeMaterials(TArray<UPackage*>& ToSave)
	{
		if (UMaterial* EyeBase = MakeEyeBaseMaterial())
		{
			ToSave.Add(EyeBase->GetPackage());
			for (const bool bRight : { false, true })
			{
				if (UMaterialInterface* Eye = MakeEyeMaterial(EyeBase, bRight)) { ToSave.Add(Eye->GetPackage()); }
			}
		}
	}

	// The makeup masks of both sexes, then M_DL_HumanFace / M_DL_HumanFaceMale (which use them). Returns how many
	// sexes have no masks (their face material is built without makeup).
	int32 BuildFaceMaterials(TArray<UPackage*>& ToSave)
	{
		int32 Missing = 0;
		for (const bool bMale : { false, true })
		{
			Missing += BuildMakeupMasks(bMale, ToSave) ? 0 : 1;
			if (UMaterial* M = MakeHumanFaceMaterial(bMale)) { ToSave.Add(M->GetPackage()); }
		}
		return Missing;
	}

	// The porcelain skin look: SSP_DL_Porcelain, then every human skin material that uses it or its parameters:
	// M_DL_Skin, M_DL_HumanBody, and the makeup masks + both face materials (the face materials need the masks).
	// Returns how many sexes have no makeup masks.
	int32 BuildSkinLook(TArray<UPackage*>& ToSave)
	{
		BuildSkinProfile(ToSave);
		if (UMaterial* Skin = MakeSkinMaterial()) { ToSave.Add(Skin->GetPackage()); }
		if (UMaterial* Body = MakeHumanBodyMaterial()) { ToSave.Add(Body->GetPackage()); }
		return BuildFaceMaterials(ToSave);
	}
}

// ======================= creator_mesh_hair (8 Dec): -MeshHair =======================
// Whitie's hair models (Downloads\Hair, Meshy AI) fitted to both hero heads in Blender by
// Tools/creator/mesh_hair/fit_mesh_hair.py (skull fit, face/mannequin cut, push-out, parts, morphs, weights, 3 LODs) and
// copied to Saved/CreatorDump/MeshHair/. Here each one becomes a skinned mesh on the hero body's skeleton:
//   /Game/CharacterCreator/Hair/Mesh/SKM_DLH_<Name>_<Female|Male>   (a slot per part, named by the part label)
//   /Game/CharacterCreator/Hair/Mesh/MI_DLH_<Name>                  (M_DL_MeshHair + the hair's own textures)
//   /Game/CharacterCreator/Hair/Mesh/Textures/T_DLH_<Name>_BC|N|R
//   /Game/CharacterCreator/Hair/Thumbs/T_HairThumb_<Name>            (the creator's hair preview pane)
//   /Game/CharacterCreator/Stage/T_DL_CreatorBackdrop + M_DL_CreatorBackdrop (the creator's mystical backdrop)
// Morphs: the fit's own DLH_Len<i> (renamed DLH_Len_<PartLabel>) and DLH_Volume, plus a copy of every DL* morph of the
// head (face sculpt, the neck flap's body copies) and of the body (sliders, jiggle), blended by how much the vertex
// follows the head bone: hair moves with every face and body slider like the skin under it.
namespace
{
	const TCHAR* MeshHairFolder = TEXT("/Game/CharacterCreator/Hair/Mesh");
	const TCHAR* MeshHairTexFolder = TEXT("/Game/CharacterCreator/Hair/Mesh/Textures");
	const TCHAR* HairThumbFolder = TEXT("/Game/CharacterCreator/Hair/Thumbs");
	const TCHAR* StageFolder = TEXT("/Game/CharacterCreator/Stage");

	FString MeshHairDumpDir()
	{
		return FPaths::ProjectSavedDir() / TEXT("CreatorDump/MeshHair");
	}

	// A texture asset from raw BGRA8 pixels (made or replaced).
	UTexture2D* MakeTextureAsset(const FString& Folder, const FString& Name, int32 W, int32 H, const TArray64<uint8>& BGRA, bool bSRGB,
		TextureCompressionSettings Compression, TextureGroup Group, bool bMips, TArray<UPackage*>& ToSave)
	{
		const FString PackagePath = Folder / Name;
		UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *(PackagePath + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Tex)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Tex = NewObject<UTexture2D>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Tex);
		}
		Tex->PreEditChange(nullptr);
		Tex->Source.Init(W, H, 1, 1, TSF_BGRA8, BGRA.GetData());
		Tex->CompressionSettings = Compression;
		Tex->SRGB = bSRGB;
		Tex->VirtualTextureStreaming = false;
		Tex->MipGenSettings = bMips ? TMGS_FromTextureGroup : TMGS_NoMipmaps;
		Tex->LODGroup = Group;
		if (!bMips)
		{
			Tex->NeverStream = true;
		}
		Tex->PostEditChange();
		Tex->MarkPackageDirty();
		ToSave.AddUnique(Tex->GetPackage());
		return Tex;
	}

	// A PNG from the dump as a texture asset (null when the file is missing).
	UTexture2D* ImportPng(const FString& File, const FString& Folder, const FString& Name, bool bSRGB, TextureCompressionSettings Compression,
		TextureGroup Group, bool bMips, TArray<UPackage*>& ToSave)
	{
		if (!FPaths::FileExists(File))
		{
			return nullptr;
		}
		FImage Image;
		if (!FImageUtils::LoadImage(*File, Image))
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("MeshHair: %s unreadable"), *File);
			return nullptr;
		}
		FImage BGRA;
		Image.CopyTo(BGRA, ERawImageFormat::BGRA8, bSRGB ? EGammaSpace::sRGB : EGammaSpace::Linear);
		return MakeTextureAsset(Folder, Name, BGRA.SizeX, BGRA.SizeY, BGRA.RawData, bSRGB, Compression, Group, bMips, ToSave);
	}

	// 4x4 flat textures the master material's parameters default to (same compression / colour space as the hairs'
	// own, so every instance can swap them without a sampler mismatch).
	UTexture2D* MakeFlatTexture(const FString& Name, FColor Pixel, bool bSRGB, TextureCompressionSettings Compression, TArray<UPackage*>& ToSave)
	{
		TArray64<uint8> Data;
		Data.SetNum(4 * 4 * 4);
		for (int32 i = 0; i < 16; ++i)
		{
			Data[i * 4 + 0] = Pixel.B; Data[i * 4 + 1] = Pixel.G; Data[i * 4 + 2] = Pixel.R; Data[i * 4 + 3] = Pixel.A;
		}
		return MakeTextureAsset(MeshHairTexFolder, Name, 4, 4, Data, bSRGB, Compression, TEXTUREGROUP_Character, true, ToSave);
	}

	UMaterialExpressionTextureSampleParameter2D* AddTextureParam(UMaterial* Mat, const TCHAR* Param, UTexture* Default, int32 Column, int32 Row)
	{
		UMaterialExpressionTextureSampleParameter2D* Node = AddNode<UMaterialExpressionTextureSampleParameter2D>(Mat, Column, Row);
		Node->ParameterName = Param;
		Node->Texture = Default;
		Node->SamplerType = MaterialExpressionUtils::GetSamplerTypeForTexture(Default);
		return Node;
	}

	UMaterialExpressionScalarParameter* AddScalarParam(UMaterial* Mat, const TCHAR* Param, float Default, int32 Column, int32 Row)
	{
		UMaterialExpressionScalarParameter* Node = AddNode<UMaterialExpressionScalarParameter>(Mat, Column, Row);
		Node->ParameterName = Param;
		Node->DefaultValue = Default;
		return Node;
	}

	// M_DL_MeshHair: the hair's own strand texture turned into the player's colour.
	//   Shine = (luminance(Strands) x ShineScale) ^ ShineGamma: 1 on average (the chosen colour as picked), the strands'
	//   light and dark kept; Strands.a = 1 where the hair takes the colour, 0 on ribbons, gold, gems (their own colour).
	//   Textured = 0 (models without textures): the flat colour. Vertex colour R = baked ambient occlusion.
	struct FMeshHairDefaults { UTexture2D* BC = nullptr; UTexture2D* N = nullptr; UTexture2D* R = nullptr; };

	UMaterial* MakeMeshHairMaterial(const FMeshHairDefaults& D)
	{
		UMaterial* Mat = BeginMaterial(TEXT("M_DL_MeshHair"));
		Mat->TwoSided = true;   // Meshy strands are often single sheets
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		Out->Metallic = FScalarMaterialInput();
		UMaterialExpressionVectorParameter* Color = AddNode<UMaterialExpressionVectorParameter>(Mat, 2, 0);
		Color->ParameterName = TEXT("HairColor");
		Color->DefaultValue = FLinearColor(0.05f, 0.03f, 0.02f);
		UMaterialExpressionTextureSampleParameter2D* BC = AddTextureParam(Mat, TEXT("Strands"), D.BC, 2, 1);
		UMaterialExpressionTextureSampleParameter2D* N = AddTextureParam(Mat, TEXT("StrandNormal"), D.N, 2, 3);
		UMaterialExpressionTextureSampleParameter2D* R = AddTextureParam(Mat, TEXT("StrandRoughness"), D.R, 2, 5);
		UMaterialExpressionScalarParameter* Scale = AddScalarParam(Mat, TEXT("ShineScale"), 1.f, 2, 7);
		UMaterialExpressionScalarParameter* Gamma = AddScalarParam(Mat, TEXT("ShineGamma"), 1.f, 2, 8);
		UMaterialExpressionScalarParameter* Textured = AddScalarParam(Mat, TEXT("Textured"), 0.f, 2, 9);
		UMaterialExpressionScalarParameter* AOAmount = AddScalarParam(Mat, TEXT("AOAmount"), 0.85f, 2, 10);
		UMaterialExpressionScalarParameter* RMin = AddScalarParam(Mat, TEXT("RoughnessMin"), 0.55f, 2, 11);   // v5: 0.35 read as foil in game
		UMaterialExpressionVertexColor* VC = AddNode<UMaterialExpressionVertexColor>(Mat, 2, 12);

		UMaterialExpressionCustom* Base = AddNode<UMaterialExpressionCustom>(Mat, 1, 0);
		Base->Code = TEXT("float l = dot(B, float3(0.2126, 0.7152, 0.0722));\n")
			TEXT("float s = clamp(pow(max(l * S, 0.001), G), 0.4, 1.7);\n")   // v7: never black, never blown
			TEXT("float3 t = lerp(B, C * s, M);\n")
			TEXT("float3 c = lerp(C, t, T);\n")
			TEXT("return c * lerp(1.0, A, K);");
		Base->OutputType = CMOT_Float3;
		Base->Inputs.Reset();
		auto In = [](UMaterialExpressionCustom* Node, const TCHAR* Name, UMaterialExpression* Expr, int32 Output)
		{
			FCustomInput& I = Node->Inputs.AddDefaulted_GetRef();
			I.InputName = Name;
			I.Input.Connect(Output, Expr);
		};
		In(Base, TEXT("B"), BC, 0);       // RGB
		In(Base, TEXT("M"), BC, 4);       // A: hair mask
		In(Base, TEXT("C"), Color, 0);
		In(Base, TEXT("S"), Scale, 0);
		In(Base, TEXT("G"), Gamma, 0);
		In(Base, TEXT("T"), Textured, 0);
		In(Base, TEXT("A"), VC, 1);       // R: ambient occlusion
		In(Base, TEXT("K"), AOAmount, 0);
		Out->BaseColor.Connect(0, Base);

		UMaterialExpressionCustom* Rough = AddNode<UMaterialExpressionCustom>(Mat, 1, 5);
		Rough->Code = TEXT("return lerp(0.55, max(R, Mn), T);");
		Rough->OutputType = CMOT_Float1;
		Rough->Inputs.Reset();
		In(Rough, TEXT("R"), R, 1);
		In(Rough, TEXT("Mn"), RMin, 0);
		In(Rough, TEXT("T"), Textured, 0);
		Out->Roughness.Connect(0, Rough);

		UMaterialExpressionCustom* Nrm = AddNode<UMaterialExpressionCustom>(Mat, 1, 3);
		Nrm->Code = TEXT("return normalize(lerp(float3(0, 0, 1), N, saturate(T) * 0.45));");   // v7: 0.8 read as wood grain
		Nrm->OutputType = CMOT_Float3;
		Nrm->Inputs.Reset();
		In(Nrm, TEXT("N"), N, 0);
		In(Nrm, TEXT("T"), Textured, 0);
		Out->Normal.Connect(0, Nrm);

		UMaterialExpressionConstant* Spec = AddNode<UMaterialExpressionConstant>(Mat, 1, 7);
		Spec->R = 0.3f;
		Out->Specular.Connect(0, Spec);

		// v7 sway (Whitie 8 Dec: hair should move, not hang frozen): vertex colour G = how freely the vertex hangs (0 at
		// the scalp, 1 at lock tips), B = phase. SwayOffset (cm, world) comes from the head spring every frame
		// (UDLAppearanceComponent::SetMeshHairSway), SwayIdle = gentle drift at rest. Both 0 = no movement.
		UMaterialExpressionVectorParameter* SwayOffset = AddNode<UMaterialExpressionVectorParameter>(Mat, 2, 14);
		SwayOffset->ParameterName = TEXT("SwayOffset");
		SwayOffset->DefaultValue = FLinearColor(0.f, 0.f, 0.f, 0.f);
		UMaterialExpressionScalarParameter* SwayIdle = AddScalarParam(Mat, TEXT("SwayIdle"), 0.f, 2, 15);
		UMaterialExpressionTime* Time = AddNode<UMaterialExpressionTime>(Mat, 2, 16);
		UMaterialExpressionCustom* Wpo = AddNode<UMaterialExpressionCustom>(Mat, 1, 14);
		Wpo->Code = TEXT("float w = saturate(V.g);\n")
			TEXT("float w2 = w * w;\n")
			TEXT("float ph = V.b * 6.2831;\n")
			TEXT("float3 idle = float3(sin(Tm * 1.3 + ph), cos(Tm * 1.05 + ph * 1.7) * 0.7, 0.0) * (I * w);\n")
			TEXT("return O.xyz * w2 + idle;");
		Wpo->OutputType = CMOT_Float3;
		Wpo->Inputs.Reset();
		In(Wpo, TEXT("V"), VC, 0);
		In(Wpo, TEXT("O"), SwayOffset, 0);
		In(Wpo, TEXT("I"), SwayIdle, 0);
		In(Wpo, TEXT("Tm"), Time, 0);
		Out->WorldPositionOffset.Connect(0, Wpo);
		Mat->PostEditChange();
		return Mat;
	}

	UMaterialInstanceConstant* MakeMeshHairInstance(UMaterial* Parent, const FString& Name, const TSharedPtr<FJsonObject>& Tex, TArray<UPackage*>& ToSave)
	{
		const FString AssetName = FString::Printf(TEXT("MI_DLH_%s"), *Name);
		const FString PackagePath = FString(MeshHairFolder) / AssetName;
		UMaterialInstanceConstant* MI = LoadObject<UMaterialInstanceConstant>(nullptr, *(PackagePath + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!MI)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			MI = NewObject<UMaterialInstanceConstant>(Package, FName(*AssetName), RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(MI);
		}
		MI->PreEditChange(nullptr);
		MI->SetParentEditorOnly(Parent);
		MI->ClearParameterValuesEditorOnly();
		bool bTextured = false;
		Tex->TryGetBoolField(TEXT("textured"), bTextured);
		const FString Dir = MeshHairDumpDir() / TEXT("Textures");
		if (bTextured)
		{
			UTexture2D* BC = ImportPng(Dir / (Name + TEXT("_BC.png")), MeshHairTexFolder, FString::Printf(TEXT("T_DLH_%s_BC"), *Name), true, TC_BC7, TEXTUREGROUP_Character, true, ToSave);   // v7: BC7, DXT blocks showed as patches
			UTexture2D* N = ImportPng(Dir / (Name + TEXT("_N.png")), MeshHairTexFolder, FString::Printf(TEXT("T_DLH_%s_N"), *Name), false, TC_Normalmap, TEXTUREGROUP_CharacterNormalMap, true, ToSave);
			UTexture2D* R = ImportPng(Dir / (Name + TEXT("_R.png")), MeshHairTexFolder, FString::Printf(TEXT("T_DLH_%s_R"), *Name), false, TC_Default, TEXTUREGROUP_CharacterSpecular, true, ToSave);
			bTextured = BC != nullptr;
			if (BC) { MI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Strands")), BC); }
			if (N) { MI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("StrandNormal")), N); }
			if (R) { MI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(TEXT("StrandRoughness")), R); }
			double Scale = 1.0, Gamma = 1.0;
			Tex->TryGetNumberField(TEXT("shine_scale"), Scale);
			Tex->TryGetNumberField(TEXT("shine_gamma"), Gamma);
			MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("ShineScale")), (float)FMath::Clamp(Scale, 0.1, 200.0));
			MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("ShineGamma")), (float)FMath::Clamp(Gamma, 0.2, 2.0));
		}
		MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Textured")), bTextured ? 1.f : 0.f);
		MI->PostEditChange();
		MI->MarkPackageDirty();
		ToSave.AddUnique(MI->GetPackage());
		return MI;
	}

	// Nearest points by a uniform grid (head and body have tens of thousands of vertices).
	struct FNearGrid
	{
		float Cell = 2.f;
		const TArray<FVector3f>* Points = nullptr;
		TMap<FIntVector, TArray<int32>> Cells;

		FIntVector Key(const FVector3f& P) const { return FIntVector(FMath::FloorToInt(P.X / Cell), FMath::FloorToInt(P.Y / Cell), FMath::FloorToInt(P.Z / Cell)); }

		void Build(const TArray<FVector3f>& InPoints, float InCell)
		{
			Points = &InPoints;
			Cell = InCell;
			Cells.Reset();
			for (int32 i = 0; i < InPoints.Num(); ++i)
			{
				Cells.FindOrAdd(Key(InPoints[i])).Add(i);
			}
		}

		// K nearest (fewer if none within MaxRings cells), by inverse-distance weight (sum 1).
		int32 Nearest(const FVector3f& P, int32 K, int32* OutIdx, float* OutW, float* OutDist = nullptr, int32 MaxRings = 4) const
		{
			TArray<TPair<float, int32>, TInlineAllocator<64>> Found;
			const FIntVector C = Key(P);
			for (int32 Ring = 0; Ring <= MaxRings; ++Ring)
			{
				for (int32 x = -Ring; x <= Ring; ++x)
				for (int32 y = -Ring; y <= Ring; ++y)
				for (int32 z = -Ring; z <= Ring; ++z)
				{
					if (FMath::Max3(FMath::Abs(x), FMath::Abs(y), FMath::Abs(z)) != Ring)
					{
						continue;
					}
					if (const TArray<int32>* In = Cells.Find(C + FIntVector(x, y, z)))
					{
						for (int32 i : *In)
						{
							Found.Add(TPair<float, int32>(FVector3f::DistSquared((*Points)[i], P), i));
						}
					}
				}
				// Everything closer than Ring cells has been seen once K are found inside that radius.
				if (Found.Num() >= K)
				{
					Found.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
					if (Found[K - 1].Key <= FMath::Square(Ring * Cell))
					{
						break;
					}
				}
			}
			if (Found.Num() < K || Found[K - 1].Key > FMath::Square(MaxRings * Cell))
			{
				// Far from every point (long hair down the back is far from the head): all points.
				Found.Reset();
				for (int32 i = 0; i < Points->Num(); ++i)
				{
					const float D = FVector3f::DistSquared((*Points)[i], P);
					if (Found.Num() < K)
					{
						Found.Add(TPair<float, int32>(D, i));
						Found.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
					}
					else if (D < Found[K - 1].Key)
					{
						Found[K - 1] = TPair<float, int32>(D, i);
						Found.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
					}
				}
			}
			Found.Sort([](const TPair<float, int32>& A, const TPair<float, int32>& B) { return A.Key < B.Key; });
			const int32 N = FMath::Min(K, Found.Num());
			float Sum = 0.f;
			for (int32 k = 0; k < N; ++k)
			{
				OutIdx[k] = Found[k].Value;
				OutW[k] = 1.f / (FMath::Sqrt(Found[k].Key) + 0.05f);
				Sum += OutW[k];
			}
			for (int32 k = 0; k < N; ++k)
			{
				OutW[k] /= FMath::Max(Sum, 1.e-6f);
			}
			if (OutDist)
			{
				*OutDist = N > 0 ? FMath::Sqrt(Found[0].Key) : TNumericLimits<float>::Max();
			}
			return N;
		}
	};

	// LOD0 positions and DL* morph deltas of a mesh (the hero body or head), for the morph copy.
	struct FMorphSource
	{
		TArray<FVector3f> P;
		TMap<FName, TArray<FVector3f>> Deltas;
		FNearGrid Grid;

		bool Load(USkeletalMesh* Mesh)
		{
			const FMeshDescription* MD = Mesh && Mesh->HasMeshDescription(0) ? Mesh->GetMeshDescription(0) : nullptr;
			if (!MD)
			{
				return false;
			}
			const FSkeletalMeshConstAttributes Attr(*MD);
			const TVertexAttributesConstRef<FVector3f> Pos = MD->GetVertexPositions();
			TArray<FVertexID> Ids;
			for (const FVertexID Id : MD->Vertices().GetElementIDs())
			{
				Ids.Add(Id);
				P.Add(Pos[Id]);
			}
			for (const FName& N : Attr.GetMorphTargetNames())
			{
				if (!N.ToString().StartsWith(TEXT("DL")) || N.ToString().StartsWith(TEXT("DLH_")))
				{
					continue;
				}
				const TVertexAttributesConstRef<FVector3f> D = Attr.GetVertexMorphPositionDelta(N);
				TArray<FVector3f>& Out = Deltas.Add(N);
				Out.SetNumUninitialized(Ids.Num());
				for (int32 i = 0; i < Ids.Num(); ++i)
				{
					Out[i] = D[Ids[i]];
				}
			}
			Grid.Build(P, 3.f);
			return true;
		}
	};

	struct FHairLOD
	{
		TArray<float> Pos, CornerUV, CornerNormal, Weights;
		TArray<int32> Tri, Mat;
		TArray<uint8> BoneIdx, AO;
		TMap<FName, TArray<TPair<int32, FVector3f>>> Morphs;   // sparse
	};

	bool ReadHairLOD(const FString& Base, FHairLOD& L)
	{
		if (!ReadArray(Base + TEXT(".pos.f32"), L.Pos) || !ReadArray(Base + TEXT(".tri.i32"), L.Tri) || !ReadArray(Base + TEXT(".cuv.f32"), L.CornerUV)
			|| !ReadArray(Base + TEXT(".cnm.f32"), L.CornerNormal) || !ReadArray(Base + TEXT(".mat.i32"), L.Mat)
			|| !ReadArray(Base + TEXT(".bwi.u8"), L.BoneIdx) || !ReadArray(Base + TEXT(".bww.f32"), L.Weights))
		{
			return false;
		}
		const int32 NumV = L.Pos.Num() / 3;
		if (L.Tri.Num() % 3 != 0 || L.CornerUV.Num() != L.Tri.Num() * 2 || L.CornerNormal.Num() != L.Tri.Num() * 3 || L.Mat.Num() != L.Tri.Num() / 3
			|| L.BoneIdx.Num() != NumV * 4 || L.Weights.Num() != NumV * 4)
		{
			return false;
		}
		if (!ReadArray(Base + TEXT(".ao.u8"), L.AO) || L.AO.Num() != NumV)
		{
			L.AO.Init(255, NumV);
		}
		TArray<uint8> Bytes;
		if (FFileHelper::LoadFileToArray(Bytes, *(Base + TEXT(".morphs.bin"))) && Bytes.Num() >= 4)
		{
			int64 At = 0;
			auto Int = [&]() { int32 V = 0; if (At + 4 <= Bytes.Num()) { FMemory::Memcpy(&V, &Bytes[At], 4); } At += 4; return V; };
			const int32 Count = Int();
			for (int32 m = 0; m < Count && At < Bytes.Num(); ++m)
			{
				const int32 Len = Int();
				if (Len <= 0 || At + Len > Bytes.Num())
				{
					break;
				}
				const FString Name = FString::ConstructFromPtrSize(reinterpret_cast<const ANSICHAR*>(&Bytes[At]), Len);
				At += Len;
				const int32 N = Int();
				if (N < 0 || At + (int64)N * 16 > Bytes.Num())
				{
					break;
				}
				TArray<TPair<int32, FVector3f>>& Out = L.Morphs.Add(FName(*Name));
				Out.Reserve(N);
				for (int32 i = 0; i < N; ++i)
				{
					int32 Idx; FVector3f D;
					FMemory::Memcpy(&Idx, &Bytes[At], 4);
					FMemory::Memcpy(&D, &Bytes[At + 4], 12);
					At += 16;
					if (Idx >= 0 && Idx < NumV)
					{
						Out.Add(TPair<int32, FVector3f>(Idx, D));
					}
				}
			}
		}
		return true;
	}

	// One LOD of the hair as a mesh description (slots = parts), with weights, AO, its own morphs and the copied ones.
	FMeshDescription MakeHairDescription(const FHairLOD& L, const TArray<FString>& Parts, const TArray<int32>& BoneMap, int32 HeadSlot,
		const FMorphSource& Head, const FMorphSource& Body, const TArray<FName>& CopyNames, int32& OutMorphs)
	{
		const int32 NumV = L.Pos.Num() / 3;
		FMeshDescription MD;
		FSkeletalMeshAttributes Attr(MD);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Positions = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector4f> Colors = Attr.GetVertexInstanceColors();
		FSkinWeightsVertexAttributesRef SkinW = Attr.GetVertexSkinWeights();
		TArray<FPolygonGroupID> Groups;
		for (const FString& Part : Parts)
		{
			const FPolygonGroupID G = MD.CreatePolygonGroup();
			Attr.GetPolygonGroupMaterialSlotNames()[G] = FName(*Part);
			Groups.Add(G);
		}
		TArray<FVertexID> Verts;
		Verts.Reserve(NumV);
		TArray<float> HeadShare;
		HeadShare.Init(0.f, NumV);
		for (int32 v = 0; v < NumV; ++v)
		{
			const FVertexID V = MD.CreateVertex();
			Positions[V] = FVector3f(L.Pos[v * 3], L.Pos[v * 3 + 1], L.Pos[v * 3 + 2]);
			Verts.Add(V);
			TArray<UE::AnimationCore::FBoneWeight> BWs;
			for (int32 k = 0; k < 4; ++k)
			{
				const int32 Local = L.BoneIdx[v * 4 + k];
				const float W = L.Weights[v * 4 + k];
				if (W > 0.002f && BoneMap.IsValidIndex(Local) && BoneMap[Local] != INDEX_NONE)
				{
					BWs.Add(UE::AnimationCore::FBoneWeight((FBoneIndexType)BoneMap[Local], W));
					if (Local == HeadSlot)
					{
						HeadShare[v] += W;
					}
				}
			}
			SkinW.Set(V, BWs);
		}
		for (int32 t = 0; t < L.Tri.Num() / 3; ++t)
		{
			FVertexInstanceID Corner[3];
			for (int32 c = 0; c < 3; ++c)
			{
				const int32 i = t * 3 + c;
				const int32 v = L.Tri[i];
				Corner[c] = MD.CreateVertexInstance(Verts[v]);
				UVs.Set(Corner[c], 0, FVector2f(L.CornerUV[i * 2], 1.f - L.CornerUV[i * 2 + 1]));   // Blender V up -> Unreal V down
				Normals[Corner[c]] = FVector3f(L.CornerNormal[i * 3], L.CornerNormal[i * 3 + 1], L.CornerNormal[i * 3 + 2]);
				const float AO = L.AO[v] / 255.f;
				Colors[Corner[c]] = FVector4f(AO, AO, AO, 1.f);
			}
			MD.CreateTriangle(Groups[FMath::Clamp(L.Mat[t], 0, Groups.Num() - 1)], { Corner[0], Corner[1], Corner[2] });
		}

		OutMorphs = 0;
		// The fit's own morphs: length per part (renamed by label) and volume.
		for (const TPair<FName, TArray<TPair<int32, FVector3f>>>& M : L.Morphs)
		{
			FString Name = M.Key.ToString();
			if (Name.StartsWith(TEXT("DLH_Len")) && !Name.StartsWith(TEXT("DLH_Len_")))
			{
				const int32 Part = FCString::Atoi(*Name.RightChop(7));
				if (!Parts.IsValidIndex(Part))
				{
					continue;
				}
				Name = DLCreator::GetMeshHairLengthMorph(*Parts[Part]).ToString();
			}
			const FName MorphName(*Name);
			if (!Attr.RegisterMorphTargetAttribute(MorphName, false))
			{
				continue;
			}
			TVertexAttributesRef<FVector3f> Deltas = Attr.GetVertexMorphPositionDelta(MorphName);
			for (int32 v = 0; v < NumV; ++v)
			{
				Deltas.Set(Verts[v], FVector3f::ZeroVector);
			}
			for (const TPair<int32, FVector3f>& D : M.Value)
			{
				Deltas.Set(Verts[D.Key], D.Value);
			}
			++OutMorphs;
		}

		// Copies of the head's and the body's DL morphs: 3 nearest vertices of each, blended by the head bone's share.
		constexpr int32 K = 3;
		TArray<int32> HIdx, BIdx;
		TArray<float> HW, BW, HDist, BDist;
		HIdx.Init(INDEX_NONE, NumV * K); BIdx.Init(INDEX_NONE, NumV * K);
		HW.Init(0.f, NumV * K); BW.Init(0.f, NumV * K);
		HDist.Init(TNumericLimits<float>::Max(), NumV); BDist.Init(TNumericLimits<float>::Max(), NumV);
		ParallelFor(NumV, [&](int32 v)
		{
			const FVector3f P(L.Pos[v * 3], L.Pos[v * 3 + 1], L.Pos[v * 3 + 2]);
			if (Head.P.Num())
			{
				Head.Grid.Nearest(P, K, &HIdx[v * K], &HW[v * K], &HDist[v]);
			}
			if (Body.P.Num())
			{
				Body.Grid.Nearest(P, K, &BIdx[v * K], &BW[v * K], &BDist[v]);
			}
		});
		// v7 sway weights in vertex colour G (0 at the scalp and where the hair rests on the body, 1 on locks hanging
		// free 20 cm from the head) and a per-lock phase in B (6 cm cells), for M_DL_MeshHair's world position offset.
		{
			auto Smooth = [](float A, float Bv, float X) { const float T = FMath::Clamp((X - A) / (Bv - A), 0.f, 1.f); return T * T * (3.f - 2.f * T); };
			for (int32 v = 0; v < NumV; ++v)
			{
				const float FromHead = Head.P.Num() ? HDist[v] : 0.f;
				const float FromBody = Body.P.Num() ? BDist[v] : 10.f;
				const float Sway = Smooth(2.f, 20.f, FromHead) * Smooth(1.f, 5.f, FromBody);
				const FIntVector Cell(FMath::FloorToInt(L.Pos[v * 3] / 6.f), FMath::FloorToInt(L.Pos[v * 3 + 1] / 6.f), FMath::FloorToInt(L.Pos[v * 3 + 2] / 6.f));
				const float Phase = FMath::Frac(FMath::Sin(Cell.X * 12.9898f + Cell.Y * 78.233f + Cell.Z * 37.719f) * 43758.5453f);
				const float AO = L.AO[v] / 255.f;
				for (const FVertexInstanceID VI : MD.GetVertexVertexInstanceIDs(Verts[v]))
				{
					Colors[VI] = FVector4f(AO, Sway, Phase, 1.f);
				}
			}
		}
		// v7 (Whitie 8 Dec: big styles sat high over a bald forehead on the in-game male): the v5 distance fade also cut
		// the skull's own shape keys off the outer layers of thick hair, so when a face/head slider moved the scalp the
		// hair shell stayed behind. Head morphs whose nearest head vertex is on the skull (above the brows) now move
		// the hair fully at any distance; only face-zone sources (brows down) fade with distance.
		float HeadMinZ = TNumericLimits<float>::Max(), HeadMaxZ = -TNumericLimits<float>::Max();
		for (const FVector3f& HP : Head.P) { HeadMinZ = FMath::Min(HeadMinZ, HP.Z); HeadMaxZ = FMath::Max(HeadMaxZ, HP.Z); }
		const float SkullZ = HeadMinZ + 0.66f * (HeadMaxZ - HeadMinZ);
		for (const FName& Name : CopyNames)
		{
			const TArray<FVector3f>* HD = Head.Deltas.Find(Name);
			const TArray<FVector3f>* BD = Body.Deltas.Find(Name);
			TArray<FVector3f> Out;
			Out.Init(FVector3f::ZeroVector, NumV);
			float MaxLen = 0.f;
			for (int32 v = 0; v < NumV; ++v)
			{
				FVector3f H = FVector3f::ZeroVector, B = FVector3f::ZeroVector;
				for (int32 k = 0; k < K; ++k)
				{
					if (HD && HIdx[v * K + k] != INDEX_NONE) { H += (*HD)[HIdx[v * K + k]] * HW[v * K + k]; }
					if (BD && BIdx[v * K + k] != INDEX_NONE) { B += (*BD)[BIdx[v * K + k]] * BW[v * K + k]; }
				}
				// Head-only morphs (face sculpt) stay whole on hair that follows the neck a little; body-only ones (jiggle,
				// body sliders) likewise on hair resting on the head's neck flap.
				const float Hs = !BD ? 1.f : !HD ? 0.f : FMath::Clamp(HeadShare[v], 0.f, 1.f);
				// v5 (8 Dec): a morph only moves hair that lies on its skin. Full within 3 cm (head) / 4 cm (body), gone
				// at 10 / 14 cm, so a long lock never takes the chin's, lips' or arm's shape keys from afar.
				const bool bOnSkull = HIdx[v * K] != INDEX_NONE && Head.P.IsValidIndex(HIdx[v * K]) && Head.P[HIdx[v * K]].Z >= SkullZ;
				const float Hf = bOnSkull ? 1.f : FMath::Clamp(1.f - (HDist[v] - 3.f) / 7.f, 0.f, 1.f);
				const float Bf = FMath::Clamp(1.f - (BDist[v] - 4.f) / 10.f, 0.f, 1.f);
				Out[v] = H * (Hs * Hf) + B * ((1.f - Hs) * Bf);
				MaxLen = FMath::Max(MaxLen, Out[v].Size());
			}
			if (MaxLen < 0.01f || !Attr.RegisterMorphTargetAttribute(Name, false))
			{
				continue;   // a morph that does not reach the hair
			}
			TVertexAttributesRef<FVector3f> Deltas = Attr.GetVertexMorphPositionDelta(Name);
			for (int32 v = 0; v < NumV; ++v)
			{
				Deltas.Set(Verts[v], Out[v]);
			}
			++OutMorphs;
		}
		return MD;
	}

	bool BuildMeshHair(const FString& Name, bool bFemale, UMaterialInterface* Material, TArray<UPackage*>& ToSave)
	{
		const FString Dir = MeshHairDumpDir();
		const FString Base = Dir / FString::Printf(TEXT("%s_%s"), *Name, bFemale ? TEXT("F") : TEXT("M"));
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (!FFileHelper::LoadFileToString(Text, *(Base + TEXT(".json"))) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) || !Json.IsValid())
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("MeshHair %s %s: no fit in %s"), *Name, bFemale ? TEXT("female") : TEXT("male"), *Dir);
			return false;
		}
		TArray<FString> Parts, Bones;
		Json->TryGetStringArrayField(TEXT("parts"), Parts);
		Json->TryGetStringArrayField(TEXT("bones"), Bones);
		if (Parts.Num() == 0)
		{
			Parts.Add(TEXT("Hair"));
		}
		USkeletalMesh* Body = LoadObject<USkeletalMesh>(nullptr, DLCreator::GetHumanBodyMeshPath(bFemale), nullptr, LOAD_NoWarn | LOAD_Quiet);
		USkeletalMesh* HeadMesh = LoadObject<USkeletalMesh>(nullptr, DLCreator::GetHumanHeadMeshPath(bFemale), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Body)
		{
			UE_LOG(LogDLCreatorBuild, Error, TEXT("MeshHair %s: hero body missing (run -MetaHuman first)"), *Name);
			return false;
		}
		const FReferenceSkeleton& Ref = Body->GetRefSkeleton();
		TArray<int32> BoneMap;
		int32 HeadSlot = INDEX_NONE;
		for (int32 i = 0; i < Bones.Num(); ++i)
		{
			BoneMap.Add(Ref.FindBoneIndex(FName(*Bones[i])));
			if (Bones[i] == TEXT("head"))
			{
				HeadSlot = i;
			}
			if (BoneMap.Last() == INDEX_NONE)
			{
				UE_LOG(LogDLCreatorBuild, Warning, TEXT("MeshHair %s: bone %s not on the body"), *Name, *Bones[i]);
			}
		}
		// Morph sources are loaded once per sex.
		static FMorphSource Sources[2][2];   // [female][head / body]
		static bool bLoaded[2] = { false, false };
		const int32 S = bFemale ? 1 : 0;
		if (!bLoaded[S])
		{
			Sources[S][0] = FMorphSource();
			Sources[S][1] = FMorphSource();
			if (!HeadMesh || !Sources[S][0].Load(HeadMesh))
			{
				UE_LOG(LogDLCreatorBuild, Warning, TEXT("MeshHair: %s head has no mesh description: no face morphs on the hair"), bFemale ? TEXT("female") : TEXT("male"));
			}
			Sources[S][1].Load(Body);
			bLoaded[S] = true;
		}
		const FMorphSource& HeadSrc = Sources[S][0];
		const FMorphSource& BodySrc = Sources[S][1];
		TArray<FName> CopyNames;
		for (const TPair<FName, TArray<FVector3f>>& M : HeadSrc.Deltas) { CopyNames.AddUnique(M.Key); }
		for (const TPair<FName, TArray<FVector3f>>& M : BodySrc.Deltas) { CopyNames.AddUnique(M.Key); }

		TArray<FHairLOD> LODs;
		for (int32 l = 0; l < 3; ++l)
		{
			FHairLOD L;
			if (!ReadHairLOD(l == 0 ? Base : FString::Printf(TEXT("%s_LOD%d"), *Base, l), L))
			{
				if (l == 0)
				{
					UE_LOG(LogDLCreatorBuild, Warning, TEXT("MeshHair %s: LOD0 files missing or broken (%s.*)"), *Name, *Base);
					return false;
				}
				break;
			}
			LODs.Add(MoveTemp(L));
		}

		const FString AssetName = FString::Printf(TEXT("SKM_DLH_%s_%s"), *Name, bFemale ? TEXT("Female") : TEXT("Male"));
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *(FString(MeshHairFolder) / AssetName + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mesh)
		{
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			Mesh = Cast<USkeletalMesh>(AssetTools.DuplicateAsset(AssetName, MeshHairFolder, Body));
		}
		if (!Mesh)
		{
			return false;
		}
		Mesh->PreEditChange(nullptr);
		Mesh->SetPhysicsAsset(nullptr);               // no bodies: the hair never collides
		Mesh->SetPostProcessAnimBlueprint(nullptr);
		Mesh->GetMaterials().Reset();
		for (const FString& Part : Parts)
		{
			Mesh->GetMaterials().Add(FSkeletalMaterial(Material, FName(*Part), FName(*Part)));
		}
		int32 Morphs0 = 0;
		for (int32 LOD = 0; LOD < Mesh->GetLODNum(); ++LOD)
		{
			if (FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(LOD))
			{
				Info->LODMaterialMap.Reset();
				// v5 (8 Dec): no automatic reduction of the hair. The body's LOD settings came along with the duplicate,
				// and a simplified strand mesh tears into shards (that is what showed in game, because the hair
				// follows the body's LOD in leader pose). Every LOD is given the hair's own mesh instead.
				Info->ReductionSettings = FSkeletalMeshOptimizationSettings();
				Info->bHasBeenSimplified = false;
				// v7 (8 Dec, Whitie's in-game shots: faceted shards, black patches, "wood grain"): the duplicate also took
				// the body's build settings, which RECOMPUTE normals and tangents. That threw away the fit's smooth corner
				// normals (low-poly styles came out as flat facets) and rebuilt the normal-map basis per facet. Keep ours.
				Info->BuildSettings.bRecomputeNormals = false;
				Info->BuildSettings.bRecomputeTangents = true;     // tangents from our normals (MikkTSpace)
				Info->BuildSettings.bUseMikkTSpace = true;
				Info->BuildSettings.bUseFullPrecisionUVs = true;   // 2K atlases with thin strand islands
				Info->BuildSettings.bUseHighPrecisionTangentBasis = true;
				Info->BuildSettings.bRemoveDegenerates = false;     // thin strand sheets have tiny triangles
			}
			int32 Morphs = 0;
			FMeshDescription MD = MakeHairDescription(LODs[FMath::Min(LOD, LODs.Num() - 1)], Parts, BoneMap, HeadSlot, HeadSrc, BodySrc, CopyNames, Morphs);
			if (LOD == 0)
			{
				Morphs0 = Morphs;
			}
			Mesh->CreateMeshDescription(LOD, MoveTemp(MD));
			USkeletalMesh::FCommitMeshDescriptionParams Params;
			Params.bMarkPackageDirty = true;
			Mesh->CommitMeshDescription(LOD, Params);
		}
		Mesh->SetHasVertexColors(true);
		Mesh->PostEditChange();
		{
			// v7: say what the creator's hair options can use (length / thickness morphs, part slots).
			int32 NumLen = 0;
			bool bVolume = false;
			for (const UMorphTarget* MT : Mesh->GetMorphTargets())
			{
				const FString MN = MT ? MT->GetName() : FString();
				NumLen += MN.StartsWith(TEXT("DLH_Len_")) ? 1 : 0;
				bVolume |= MN == TEXT("DLH_Volume");
			}
			UE_LOG(LogDLCreatorBuild, Display, TEXT("MeshHairCheck %s: %d morph targets, %d length, volume %s, %d part slots"),
				*AssetName, Mesh->GetMorphTargets().Num(), NumLen, bVolume ? TEXT("yes") : TEXT("NO"), Mesh->GetMaterials().Num());
			if (!bVolume || NumLen == 0)
			{
				UE_LOG(LogDLCreatorBuild, Warning, TEXT("MeshHairCheck %s: no length/volume morph targets: the creator's Length/Thickness do nothing"), *AssetName);
			}
		}
		ToSave.AddUnique(Mesh->GetPackage());
		UE_LOG(LogDLCreatorBuild, Display, TEXT("MeshHair %s: %d vertices, %d triangles, %d parts, %d morphs, %d LODs from the fit"),
			*AssetName, LODs[0].Pos.Num() / 3, LODs[0].Tri.Num() / 3, Parts.Num(), Morphs0, LODs.Num());
		return true;
	}

	// The creator's backdrop: an unlit painted panorama on the stage's curved screen (DLCreatorStage).
	void BuildCreatorBackdrop(TArray<UPackage*>& ToSave)
	{
		UTexture2D* Tex = ImportPng(MeshHairDumpDir() / TEXT("Backdrop.png"), StageFolder, TEXT("T_DL_CreatorBackdrop"), true, TC_Default, TEXTUREGROUP_World, true, ToSave);
		if (!Tex)
		{
			UE_LOG(LogDLCreatorBuild, Warning, TEXT("MeshHair: no Backdrop.png in the dump: the creator keeps its plain stage"));
			return;
		}
		const FString AssetName = TEXT("M_DL_CreatorBackdrop");
		const FString PackagePath = FString(StageFolder) / AssetName;
		UMaterial* Mat = LoadObject<UMaterial>(nullptr, *(PackagePath + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Mat)
		{
			UPackage* Package = CreatePackage(*PackagePath);
			Mat = NewObject<UMaterial>(Package, *AssetName, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Mat);
		}
		Mat->PreEditChange(nullptr);
		Mat->GetExpressionCollection().Empty();
		Mat->SetShadingModel(MSM_Unlit);
		Mat->TwoSided = true;
		UMaterialEditorOnlyData* Out = Mat->GetEditorOnlyData();
		Out->EmissiveColor = FColorMaterialInput();
		UMaterialExpressionTextureSampleParameter2D* T = AddTextureParam(Mat, TEXT("Backdrop"), Tex, 2, 0);
		// The stage's screen is the engine plane pitched up (ADLCreatorStage): local +X is up on screen, local -Y is right.
		UMaterialExpressionLocalPosition* LP = AddNode<UMaterialExpressionLocalPosition>(Mat, 4, 0);
		UMaterialExpressionCustom* UV = AddNode<UMaterialExpressionCustom>(Mat, 3, 0);
		UV->Code = TEXT("return float2(0.5 - P.y / 100.0, 0.5 - P.x / 100.0);");
		UV->OutputType = CMOT_Float2;
		UV->Inputs.Reset();
		{
			FCustomInput& I = UV->Inputs.AddDefaulted_GetRef();
			I.InputName = TEXT("P");
			I.Input.Connect(0, LP);
		}
		T->Coordinates.Connect(0, UV);
		UMaterialExpressionScalarParameter* Bright = AddScalarParam(Mat, TEXT("Brightness"), 0.55f, 2, 2);   // the hero stays the brightest thing
		UMaterialExpressionMultiply* Mul = AddNode<UMaterialExpressionMultiply>(Mat, 1, 0);
		Mul->A.Connect(0, T);
		Mul->B.Connect(0, Bright);
		Out->EmissiveColor.Connect(0, Mul);
		Mat->PostEditChange();
		Mat->MarkPackageDirty();
		ToSave.AddUnique(Mat->GetPackage());
	}

	// -MeshHair[=Name,Name]: every mesh hair style of DLCreator::GetGroomStyles() (or the named ones), both sexes, plus
	// thumbnails for every style that has one in the dump, and the creator backdrop.
	int32 BuildMeshHairs(const FString& Only, TArray<UPackage*>& ToSave)
	{
		int32 Errors = 0;
		TArray<FString> Filter;
		Only.ParseIntoArray(Filter, TEXT(","));
		FMeshHairDefaults D;
		D.BC = MakeFlatTexture(TEXT("T_DLH_Default_BC"), FColor(255, 255, 255, 255), true, TC_Default, ToSave);
		D.N = MakeFlatTexture(TEXT("T_DLH_Default_N"), FColor(128, 128, 255, 255), false, TC_Normalmap, ToSave);
		D.R = MakeFlatTexture(TEXT("T_DLH_Default_R"), FColor(110, 110, 110, 255), false, TC_Default, ToSave);
		UMaterial* Master = MakeMeshHairMaterial(D);
		if (!Master)
		{
			return 1;
		}
		ToSave.AddUnique(Master->GetPackage());
		// Per-hair texture facts (tex_mesh_hair.py): textured, shine_scale, shine_gamma.
		TSharedPtr<FJsonObject> TexReport;
		{
			FString Text;
			if (FFileHelper::LoadFileToString(Text, *(MeshHairDumpDir() / TEXT("Textures/_tex_report.json"))))
			{
				FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), TexReport);
			}
		}
		int32 Built = 0;
		for (const DLCreator::FGroomStyle& Style : DLCreator::GetGroomStyles())
		{
			const FString Name = Style.Name ? FString(Style.Name) : FString(TEXT("Bald"));
			if (Filter.Num() && !Filter.Contains(Name))
			{
				continue;
			}
			// Preview picture for the creator (any style that has one rendered).
			ImportPng(MeshHairDumpDir() / TEXT("Thumbs") / (Name + TEXT(".png")), HairThumbFolder, FString::Printf(TEXT("T_HairThumb_%s"), *Name), true,
				TC_Default, TEXTUREGROUP_UI, false, ToSave);
			if (!Style.IsMeshHair())
			{
				continue;
			}
			const TSharedPtr<FJsonObject>* Tex = nullptr;
			TSharedPtr<FJsonObject> NoTex = MakeShared<FJsonObject>();
			if (!TexReport.IsValid() || !TexReport->TryGetObjectField(Name, Tex) || !Tex)
			{
				Tex = &NoTex;
			}
			UMaterialInstanceConstant* MI = MakeMeshHairInstance(Master, Name, *Tex, ToSave);
			for (const bool bFemale : { true, false })
			{
				if (BuildMeshHair(Name, bFemale, MI, ToSave))
				{
					++Built;
				}
				else
				{
					++Errors;
				}
			}
			// Saving as we go keeps the memory of a full run (40 hairs x 2 sexes x 3 LODs) in check.
			if (ToSave.Num() > 40)
			{
				UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
				ToSave.Reset();
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			}
		}
		if (Filter.Num() == 0)
		{
			BuildCreatorBackdrop(ToSave);
		}
		UE_LOG(LogDLCreatorBuild, Display, TEXT("MeshHair: %d meshes built, %d errors"), Built, Errors);
		return Errors;
	}
}

int32 UDLCreatorBuildCommandlet::Main(const FString& Params)
{
	if (FParse::Param(*Params, TEXT("MorphReport")))
	{
		MorphReport();
		return 0;
	}

	GKeepSkinProfile = FParse::Param(*Params, TEXT("KeepSkinProfile"));

	// -EyeMaterial: only the eye material and its instances. -Makeup / -SkinLook: only the skin look (BuildSkinLook:
	// porcelain profile, M_DL_Skin, M_DL_HumanBody, makeup masks, both human face materials; -Makeup includes the
	// body and profile so face and body always match at the neck). Any of them runs alone and exits.
	{
		const bool bEyeOnly = FParse::Param(*Params, TEXT("EyeMaterial"));
		const bool bMakeupOnly = FParse::Param(*Params, TEXT("Makeup")) || FParse::Param(*Params, TEXT("SkinLook"));
		if (bEyeOnly || bMakeupOnly)
		{
			TArray<UPackage*> ToSave;
			int32 Errors = 0;
			if (bEyeOnly)
			{
				BuildEyeMaterials(ToSave);
				Errors += ToSave.Num() == 0 ? 1 : 0;
			}
			if (bMakeupOnly)
			{
				Errors += BuildSkinLook(ToSave);
			}
			const bool bSaved = ToSave.Num() == 0 || UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
			UE_LOG(LogDLCreatorBuild, Display, TEXT("DLCreatorBuild result: %s (%d packages, %d errors, saved %d)"),
				(Errors == 0 && bSaved) ? TEXT("OK") : TEXT("FAILED"), ToSave.Num(), Errors, bSaved ? 1 : 0);
			return (Errors == 0 && bSaved) ? 0 : 1;
		}
	}

	// -Garment=Underwear_Female[,Boxers_Male]: only rebuild those garment meshes on the existing hero bodies, from
	// Saved/CreatorDump/Garments (clara_underwear). Bodies, heads, materials and morphs stay as they are.
	{
		FString GarmentList;
		if (FParse::Value(*Params, TEXT("Garment="), GarmentList, false))
		{
			TArray<UPackage*> ToSave;
			int32 Errors = 0;
			TArray<FString> Names;
			GarmentList.ParseIntoArray(Names, TEXT(","));
			for (const FString& Name : Names)
			{
				const bool bFemale = Name.Contains(TEXT("Female"));
				const FString BodyName = bFemale ? TEXT("SKM_DL_HumanFemale") : TEXT("SKM_DL_HumanMale");
				USkeletalMesh* Body = LoadObject<USkeletalMesh>(nullptr, *(FString(BodyFolder) / BodyName + TEXT(".") + BodyName));
				const FLinearColor Color = bFemale ? FLinearColor(0.03f, 0.025f, 0.025f) : FLinearColor(0.02f, 0.025f, 0.04f);
				if (!Body || !BuildGarment(Body, Name, Color, ToSave))
				{
					UE_LOG(LogDLCreatorBuild, Error, TEXT("Garment %s: build failed (body %s)"), *Name, Body ? *Body->GetName() : TEXT("missing"));
					++Errors;
				}
				else
				{
					Errors += UpsertOutfitLookRow(Name, bFemale, ToSave);
				}
			}
			const bool bSaved = ToSave.Num() == 0 || UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
			UE_LOG(LogDLCreatorBuild, Display, TEXT("DLCreatorBuild result: %s (%d packages, %d errors, saved %d)"),
				(Errors == 0 && bSaved) ? TEXT("OK") : TEXT("FAILED"), ToSave.Num(), Errors, bSaved ? 1 : 0);
			return (Errors == 0 && bSaved) ? 0 : 1;
		}
	}

	// -MeshHair[=Name,Name] (creator_mesh_hair, 8 Dec): only the mesh hairs (+ thumbnails and the creator backdrop) from
	// Saved/CreatorDump/MeshHair. Needs the hero bodies and heads (-MetaHuman, already in live).
	{
		FString MeshHairList;
		const bool bList = FParse::Value(*Params, TEXT("MeshHair="), MeshHairList, false);
		if (bList || FParse::Param(*Params, TEXT("MeshHair")))
		{
			TArray<UPackage*> ToSave;
			const int32 Errors = BuildMeshHairs(MeshHairList, ToSave);
			const bool bSaved = ToSave.Num() == 0 || UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
			UE_LOG(LogDLCreatorBuild, Display, TEXT("DLCreatorBuild result: %s (%d packages, %d errors, saved %d)"),
				(Errors == 0 && bSaved) ? TEXT("OK") : TEXT("FAILED"), ToSave.Num(), Errors, bSaved ? 1 : 0);
			return (Errors == 0 && bSaved) ? 0 : 1;
		}
	}

	const bool bDump = FParse::Param(*Params, TEXT("Dump"));
	const bool bSkipBodies = FParse::Param(*Params, TEXT("SkipBodies"));
	const bool bSkipMaterials = FParse::Param(*Params, TEXT("SkipMaterials"));
	const bool bHair = FParse::Param(*Params, TEXT("Hair"));

	TArray<UPackage*> ToSave;
	int32 Errors = 0;

	const bool bMetaHuman = FParse::Param(*Params, TEXT("MetaHuman"));

	if (!bSkipMaterials)
	{
		if (UMaterial* Skin = MakeSkinMaterial()) { ToSave.Add(Skin->GetPackage()); }
		if (UMaterial* Hair = MakeHairMaterial()) { ToSave.Add(Hair->GetPackage()); }
		if (bMetaHuman)
		{
			// The porcelain subsurface profile first: the body and face materials below use it.
			BuildSkinProfile(ToSave);
			if (UMaterial* M = MakeHumanBodyMaterial()) { ToSave.Add(M->GetPackage()); }
			// Makeup masks + the two face materials (missing masks only leave the makeup out: warned, not an error).
			BuildFaceMaterials(ToSave);
			if (UMaterial* M = MakeHideMaterial()) { ToSave.Add(M->GetPackage()); }
			BuildEyeMaterials(ToSave);
		}
	}

	// MetaHuman heroes (needs Tools/creator/mh_export.py to have run). The hair layout then comes from these heads.
	if (bMetaHuman && !bSkipBodies)
	{
		for (const bool bFemale : { true, false })
		{
			if (!BuildHuman(bFemale, bDump, ToSave))
			{
				++Errors;
			}
		}
		LinkSkeletons(ToSave);
	}

	if (!bSkipBodies && !bMetaHuman)
	{
		struct FBodyJob { const TCHAR* Source; const TCHAR* Name; bool bFemale; };
		const FBodyJob Jobs[] =
		{
			{ TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn"), TEXT("SKM_DL_Female"), true },
			{ TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Meshes/SKM_Manny.SKM_Manny"), TEXT("SKM_DL_Male"), false },
		};
		for (const FBodyJob& Job : Jobs)
		{
			USkeletalMesh* Mesh = MakeBody(Job.Source, Job.Name);
			if (!Mesh || !BuildMorphs(Mesh, Job.bFemale, bDump))
			{
				++Errors;
				continue;
			}
			ToSave.Add(Mesh->GetPackage());
		}
	}

	if (bHair)
	{
		if (!GHead[0].bValid)
		{
			UE_LOG(LogDLCreatorBuild, Error, TEXT("-Hair needs the bodies step (the head shape comes from the female body)"));
			++Errors;
		}
		else
		{
			UMaterialInterface* HairMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/CharacterCreator/Materials/M_DL_Hair.M_DL_Hair"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			const TArray<FPieceResult> Pieces = BuildHairPieces(GHead[0]);
			for (const FPieceResult& Piece : Pieces)
			{
				const DLCreator::FHairPartInfo& Info = DLCreator::GetHairPart(Piece.Part);
				if (UStaticMesh* HairMesh = WriteHairMesh(Piece, Info.MeshName, HairMat))
				{
					ToSave.Add(HairMesh->GetPackage());
					UE_LOG(LogDLCreatorBuild, Display, TEXT("Hair %s: %d triangles"), Info.MeshName, Piece.Mesh.Tris.Num() / 3);
				}
				else
				{
					++Errors;
				}
			}
			if (!WriteHairLayout(Pieces))
			{
				++Errors;
			}
		}
	}

	// The base underwear item and its look (-MetaHuman builds the meshes; -GearRows adds only the rows).
	if (bMetaHuman || FParse::Param(*Params, TEXT("GearRows")))
	{
		Errors += AddUnderwearRows(ToSave);
		Errors += AddAccessoryHelmetRows(ToSave);
	}

	// Strand hair fitted to the hero heads (needs the heads: -MetaHuman now or from an earlier run).
	if (FParse::Param(*Params, TEXT("Grooms")))
	{
		// -GroomOnly=Name,Name builds just those styles.
		FString Only;
		FParse::Value(*Params, TEXT("GroomOnly="), Only, false); // false: the list has commas
		Errors += DLCreatorGrooms::Build(ToSave, bDump, Only);
	}

	const bool bSaved = ToSave.Num() == 0 || UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
	UE_LOG(LogDLCreatorBuild, Display, TEXT("DLCreatorBuild result: %s (%d packages, %d errors, saved %d)"),
		(Errors == 0 && bSaved) ? TEXT("OK") : TEXT("FAILED"), ToSave.Num(), Errors, bSaved ? 1 : 0);
	return (Errors == 0 && bSaved) ? 0 : 1;
}
