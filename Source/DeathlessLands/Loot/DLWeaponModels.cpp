#include "Loot/DLWeaponModels.h"
#include "Combat/DLRangedSettings.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Engine/DataTable.h"
#include "Engine/SkinnedAsset.h"
#include "Components/SkinnedMeshComponent.h"
#include "AnimationRuntime.h"
#include "Animation/DLHeroAnimSettings.h"

namespace
{
	struct FEntry
	{
		FString MeshPath;
		FString MaterialPath;
		float Scale = 1.f;
	};

	FString GZ(const TCHAR* Kind, int32 Type, int32 Color)
	{
		const FString Name = FString::Printf(TEXT("SM_Free_%s_Type%d_Color_%d"), Kind, Type, Color);
		return FString::Printf(TEXT("/Game/GanzSe_Weapons_Pack/Static_Meshes/%s.%s"), *Name, *Name);
	}

	FString PP(const TCHAR* Name)
	{
		return FString::Printf(TEXT("/Game/PurePoly/FreeLowPolyFantasyRPGWeapons/Meshes/SM_PP_Theme_%s.SM_PP_Theme_%s"), Name, Name);
	}

	FString BL(const TCHAR* Name)
	{
		return FString::Printf(TEXT("/Game/Weapons/Blender/SM_%s.SM_%s"), Name, Name);
	}

	struct FTable
	{
		TMap<EDLWeaponType, TArray<FEntry>> Entries;

		void Add(EDLWeaponType Type, const FString& Mesh, float Scale = 1.f, const TCHAR* Material = nullptr)
		{
			FEntry E;
			E.MeshPath = Mesh;
			E.Scale = Scale;
			if (Material)
			{
				E.MaterialPath = Material;
			}
			Entries.FindOrAdd(Type).Add(E);
		}

		void AddGanzSe(EDLWeaponType Type, const TCHAR* Kind, float Scale = 1.f)
		{
			for (int32 T = 1; T <= 3; ++T)
			{
				for (int32 C = 1; C <= 3; ++C)
				{
					Add(Type, GZ(Kind, T, C), Scale);
				}
			}
		}

		FTable()
		{
			using W = EDLWeaponType;
			// ---- one-handed ----
			AddGanzSe(W::Sword, TEXT("Sword"));
			Add(W::Sword, PP(TEXT("11_Sword_One-Handed_003")));
			Add(W::Axe, PP(TEXT("11_Axe_One_Handed_002")));
			Add(W::Mace, BL(TEXT("Mace")));
			Add(W::Dagger, PP(TEXT("10_Dagger_002")));
			Add(W::Dagger, PP(TEXT("09_Throwing_Knife_003")), 1.7f);
			AddGanzSe(W::Shield, TEXT("Shield"), 0.85f);
			Add(W::Shield, PP(TEXT("01_Shield_005")), 0.85f);
			Add(W::Rapier, BL(TEXT("Rapier")));
			Add(W::Scimitar, BL(TEXT("Scimitar")));
			Add(W::Scimitar, TEXT("/Game/Dualblades/Dualblades/SM_Dualblades.SM_Dualblades"), 0.9f);
			Add(W::Hatchet, PP(TEXT("11_Axe_One_Handed_002")), 0.78f);
			Add(W::WarPick, BL(TEXT("WarPick")));
			Add(W::Flail, BL(TEXT("Flail")));
			Add(W::Whip, BL(TEXT("Whip")));
			Add(W::Claws, PP(TEXT("02_Fist_Weapon_001")), 1.1f);
			Add(W::Gauntlets, PP(TEXT("02_Fist_Weapon_001")), 1.35f);
			Add(W::Sickle, BL(TEXT("Sickle")));
			Add(W::ShortSpear, PP(TEXT("09_Spear_005")), 0.8f);
			Add(W::Chakram, PP(TEXT("05_Chakram_001")), 1.3f);
			Add(W::Wand, PP(TEXT("08_Wand_001")), 0.8f);
			Add(W::Torch, PP(TEXT("10_Torch_001")));
			Add(W::Buckler, PP(TEXT("06_Shield_002")), 0.55f);
			// ---- two-handed ----
			AddGanzSe(W::Greatsword, TEXT("GreatSword"));
			Add(W::Greatsword, PP(TEXT("06_Sword_Two-Handed_001")), 1.15f);
			Add(W::Greatsword, TEXT("/Game/Longsword/Longsword/SM_Longsword.SM_Longsword"), 1.1f, TEXT("/Game/Longsword/Materials/MI_LongswordCustomized.MI_LongswordCustomized"));
			Add(W::Greatsword, TEXT("/Game/Sword/Sword/SM_Sword.SM_Sword"), 1.05f);
			AddGanzSe(W::GreatHammer, TEXT("Hammer"));
			Add(W::Polearm, PP(TEXT("07_Spear_002")), 1.3f);
			Add(W::BattleStaff, BL(TEXT("BattleStaff")));
			Add(W::MagicStaff, BL(TEXT("BattleStaff")));   // rebuild: placeholder mesh until the caster staff art lands
			Add(W::Greataxe, PP(TEXT("01_Axe_Two_Handed_002")), 1.1f);
			Add(W::Katana, BL(TEXT("Katana")));
			Add(W::Scythe, PP(TEXT("04_Scythe_001")), 1.1f);
			Add(W::Halberd, BL(TEXT("Halberd")));
			Add(W::Twinblade, BL(TEXT("Twinblade")));
			Add(W::Lance, BL(TEXT("Lance")), 0.9f);
			Add(W::Greatclub, BL(TEXT("Greatclub")));
			Add(W::Chainblade, BL(TEXT("Chainblade")));
			Add(W::WarScepter, PP(TEXT("07_Scepter_001")));
			Add(W::Anchor, BL(TEXT("Anchor")));
		}
	};

	const FTable& GetTable()
	{
		static FTable Table;
		return Table;
	}

	template <typename T>
	T* LoadCached(const FString& Path)
	{
		static TMap<FString, TWeakObjectPtr<UObject>> Found;
		static TSet<FString> Missing;
		if (Path.IsEmpty() || Missing.Contains(Path))
		{
			return nullptr;
		}
		if (const TWeakObjectPtr<UObject>* Existing = Found.Find(Path))
		{
			if (Existing->IsValid())
			{
				return Cast<T>(Existing->Get());
			}
		}
		T* Loaded = Cast<T>(StaticLoadObject(T::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
		if (Loaded)
		{
			Found.Add(Path, Loaded);
		}
		else
		{
			Missing.Add(Path);
		}
		return Loaded;
	}
}

namespace
{
	const TCHAR* GWeaponTablePath = TEXT("/Game/Data/Weapons/DT_WeaponModels.DT_WeaponModels");

	// Rows of DT_WeaponModels grouped by type (built once; the table is a cooked asset, it does not change at runtime).
	const TMap<EDLWeaponType, TArray<const FDLWeaponModelRow*>>& GetDataRows()
	{
		static TMap<EDLWeaponType, TArray<const FDLWeaponModelRow*>> Rows;
		static bool bBuilt = false;
		if (!bBuilt)
		{
			bBuilt = true;
			if (UDataTable* Table = LoadCached<UDataTable>(GWeaponTablePath))
			{
				Table->AddToRoot(); // row pointers below stay valid for the whole session
				Table->ForeachRow<FDLWeaponModelRow>(TEXT("DLWeaponModels"), [](const FName&, const FDLWeaponModelRow& Row)
				{
					if (Row.WeaponType != EDLWeaponType::None && !Row.Mesh.IsNull() && Row.Weight > 0.f)
					{
						Rows.FindOrAdd(Row.WeaponType).Add(&Row);
					}
				});
			}
		}
		return Rows;
	}

	// Row names of the rows in GetDataRows() (the table keeps names only in its row map).
	const TMap<const FDLWeaponModelRow*, FName>& GetDataRowNames()
	{
		static TMap<const FDLWeaponModelRow*, FName> Names;
		static bool bBuilt = false;
		if (!bBuilt)
		{
			bBuilt = true;
			GetDataRows(); // loads and roots the table
			if (UDataTable* Table = LoadCached<UDataTable>(GWeaponTablePath))
			{
				for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
				{
					Names.Add(reinterpret_cast<const FDLWeaponModelRow*>(Pair.Value), Pair.Key);
				}
			}
		}
		return Names;
	}

	FVector AxisVector(EDLWeaponUpAxis Axis)
	{
		switch (Axis)
		{
		case EDLWeaponUpAxis::PosX: return FVector(1, 0, 0);
		case EDLWeaponUpAxis::NegX: return FVector(-1, 0, 0);
		case EDLWeaponUpAxis::PosY: return FVector(0, 1, 0);
		case EDLWeaponUpAxis::NegY: return FVector(0, -1, 0);
		case EDLWeaponUpAxis::NegZ: return FVector(0, 0, -1);
		default: return FVector(0, 0, 1);
		}
	}

	// hip_fit_spawn: bows and crossbows keep the placement their ini turns were picked on.
	bool IsBowOrCrossbow(EDLWeaponType Type)
	{
		return Type == EDLWeaponType::Shortbow || Type == EDLWeaponType::Longbow
			|| Type == EDLWeaponType::Crossbow || Type == EDLWeaponType::HandCrossbow;
	}

	// Longest axis of the box, pointing to the end farther from the pivot (models are usually pivoted at grip or pommel).
	FVector AutoAxis(const FBox& Box)
	{
		const FVector E = Box.GetExtent();
		int32 A = 2;
		if (E.X >= E.Y && E.X >= E.Z) A = 0;
		else if (E.Y >= E.X && E.Y >= E.Z) A = 1;
		FVector V(0, 0, 0);
		V[A] = FMath::Abs(Box.Max[A]) >= FMath::Abs(Box.Min[A]) ? 1.f : -1.f;
		return V;
	}
}

namespace DLWeaponModels
{
	static FName GDebugRow;
	void SetDebugRow(FName Row) { GDebugRow = Row; }
	TArray<FName> RowNamesFor(EDLWeaponType Type)
	{
		TArray<FName> Out;
		if (const TArray<const FDLWeaponModelRow*>* Rows = GetDataRows().Find(Type))
		{
			for (const FDLWeaponModelRow* R : *Rows) { if (const FName* N = GetDataRowNames().Find(R)) { Out.Add(*N); } }
		}
		return Out;
	}

	float TargetLength(EDLWeaponType Type)
	{
		using W = EDLWeaponType;
		switch (Type)
		{
		case W::Sword: return 95.f;       case W::Axe: return 70.f;         case W::Mace: return 70.f;
		case W::Dagger: return 35.f;      case W::Shield: return 75.f;      case W::Rapier: return 105.f;
		case W::Scimitar: return 90.f;    case W::Hatchet: return 50.f;     case W::WarPick: return 70.f;
		case W::Flail: return 80.f;       case W::Whip: return 60.f;        case W::Claws: return 40.f;
		case W::Gauntlets: return 35.f;   case W::Sickle: return 50.f;      case W::ShortSpear: return 140.f;
		case W::Chakram: return 40.f;     case W::Wand: return 35.f;        case W::Torch: return 55.f;
		case W::Buckler: return 45.f;     case W::Greatsword: return 150.f; case W::GreatHammer: return 140.f;
		case W::Polearm: return 220.f;    case W::BattleStaff: return 180.f; case W::Greataxe: return 140.f;
		case W::Katana: return 105.f;     case W::Scythe: return 190.f;     case W::Halberd: return 220.f;
		case W::Twinblade: return 180.f;  case W::Lance: return 260.f;      case W::Greatclub: return 120.f;
		case W::Chainblade: return 130.f; case W::WarScepter: return 110.f; case W::Anchor: return 140.f;
		case W::Shortbow: return 110.f;   case W::Longbow: return 165.f;    case W::Crossbow: return 85.f;
		case W::HandCrossbow: return 45.f;
		default: return 90.f;
		}
	}

	float DefaultGripFrac(EDLWeaponType Type)
	{
		using W = EDLWeaponType;
		switch (Type)
		{
		case W::Shield: case W::Buckler: case W::Claws: case W::Gauntlets: case W::Chakram: case W::Twinblade: return 0.5f;
		case W::Shortbow: case W::Longbow: return 0.5f;      // a bow is held at the middle of the stave
		case W::Crossbow: return 0.3f;                       // by the stock, behind the prod
		case W::HandCrossbow: return 0.2f;
		case W::ShortSpear: case W::Polearm: case W::Halberd: return 0.4f;
		case W::BattleStaff: return 0.45f;
		case W::Scythe: return 0.35f;
		case W::GreatHammer: case W::Greataxe: return 0.3f;
		case W::Torch: case W::Lance: return 0.25f;
		case W::WarScepter: case W::Anchor: return 0.2f;
		case W::Axe: case W::Hatchet: case W::WarPick: case W::Sickle: case W::Wand: case W::Greatclub: return 0.15f;
		case W::Mace: case W::Dagger: case W::Greatsword: case W::Katana: case W::Chainblade: return 0.12f;
		case W::Flail: case W::Whip: return 0.1f;
		default: return 0.08f; // swords, rapiers, scimitars: just above the pommel
		}
	}

	namespace
	{
		// How a model sits relative to its grip, shared by ApplyHeld and ApplyStowed.
		struct FDLWeaponPlacement
		{
			FQuat ToZ = FQuat::Identity;   // turns the mesh's grip-to-tip axis to +Z
			FQuat Twist = FQuat::Identity; // after ToZ: makes Y the thin axis (blades, shields, axe heads)
			FQuat Roll = FQuat::Identity;  // the row's RollDeg about +Z
			float Scale = 1.f;             // fixed scale, or fit to the type's target length
			FVector Grip = FVector::ZeroVector; // grip point in mesh space (unscaled)
			FBox BoxZ = FBox(ForceInit);   // mesh bounds turned tip-up
		};

		FDLWeaponPlacement DLWeaponModelsResolvePlacement(const FModel& Model, EDLWeaponType Type)
		{
			FDLWeaponPlacement P;
			const FBox Box = Model.Mesh->GetBoundingBox();

			const FVector Up = Model.UpAxis == EDLWeaponUpAxis::Auto ? AutoAxis(Box) : AxisVector(Model.UpAxis);
			P.ToZ = FQuat::FindBetweenNormals(Up, FVector::UpVector);
			P.BoxZ = Box.TransformBy(FTransform(P.ToZ));

			const FVector RotExt = P.ToZ.RotateVector(Box.GetExtent()).GetAbs();
			P.Twist = RotExt.X < RotExt.Y ? FQuat(FVector::UpVector, UE_HALF_PI) : FQuat::Identity;
			P.Roll = FQuat(FVector::UpVector, FMath::DegreesToRadians(Model.RollDeg));

			const float Length = FMath::Max(1.f, FMath::Abs(FVector::DotProduct(Box.GetSize(), Up)));
			P.Scale = Model.Scale > 0.f ? Model.Scale : TargetLength(Type) / Length;

			const float Frac = Model.GripFrac <= -1.5f ? DefaultGripFrac(Type) : Model.GripFrac;
			if (Frac >= 0.f)
			{
				// Along the length from the butt end, centred on the other two axes.
				const float Lo = FMath::Min(FVector::DotProduct(Box.Min, Up), FVector::DotProduct(Box.Max, Up));
				const FVector Centre = Box.GetCenter();
				P.Grip = Centre - Up * FVector::DotProduct(Centre, Up) + Up * (Lo + Frac * Length);
			}
			else if (Model.UpAxis == EDLWeaponUpAxis::PosZ && Box.Min.Z > -5.f)
			{
				// Old packs pivoted at the pommel instead of the grip: slide the grip into the hand.
				P.Grip = FVector(0.f, 0.f, 12.f);
			}

			// hip_fit_spawn: one-sided heads (axes, picks, hammers, sickles) face -X of the placed frame, which the hand
			// and hip placements turn to the striking side. Rows with their own RollDeg keep it as it is.
			if (FMath::IsNearlyZero(Model.RollDeg) && !IsBowOrCrossbow(Type))
			{
				const FQuat Turn = P.Twist * P.ToZ;
				const FBox BoxT = Box.TransformBy(FTransform(Turn));
				const float GripX = Turn.RotateVector(P.Grip).X;
				const float PosSide = BoxT.Max.X - GripX;
				const float NegSide = GripX - BoxT.Min.X;
				if (PosSide > NegSide * 1.25f && PosSide * P.Scale > 3.f)
				{
					P.Roll = FQuat(FVector::UpVector, UE_PI);
				}
			}
			return P;
		}
	}

	FName FindRowName(EDLWeaponType Type, int32 Seed)
	{
		// Same pick as Find() below: weighted start row, then the first row whose mesh is in the project.
		if (const TArray<const FDLWeaponModelRow*>* Rows = GetDataRows().Find(Type))
		{
			float Total = 0.f;
			for (const FDLWeaponModelRow* R : *Rows) Total += R->Weight;
			const float Pick = Total * (float)(((uint32)Seed * 2654435761u) % 10000u) / 10000.f;
			int32 Start = 0;
			for (float Acc = 0.f; Start < Rows->Num(); ++Start)
			{
				Acc += (*Rows)[Start]->Weight;
				if (Pick < Acc) break;
			}
			if (!GDebugRow.IsNone())
			{
				// Test aid (DL.Arena.GripShots): force one named row of this type.
				for (int32 j = 0; j < Rows->Num(); ++j)
				{
					const FName* N = GetDataRowNames().Find((*Rows)[j]);
					if (N && *N == GDebugRow) { Start = j; break; }
				}
			}
			for (int32 i = 0; i < Rows->Num(); ++i)
			{
				const FDLWeaponModelRow* R = (*Rows)[(Start + i) % Rows->Num()];
				if (LoadCached<UStaticMesh>(R->Mesh.ToSoftObjectPath().ToString()))
				{
					const FName* Name = GetDataRowNames().Find(R);
					return Name ? *Name : NAME_None;
				}
			}
		}
		return NAME_None;
	}

	bool Find(EDLWeaponType Type, int32 Seed, FModel& OutModel)
	{
		// 1) DT_WeaponModels rows, weighted by Row.Weight; walk on if a row's pack is not in the project.
		if (const TArray<const FDLWeaponModelRow*>* Rows = GetDataRows().Find(Type))
		{
			float Total = 0.f;
			for (const FDLWeaponModelRow* R : *Rows) Total += R->Weight;
			const float Pick = Total * (float)(((uint32)Seed * 2654435761u) % 10000u) / 10000.f;
			int32 Start = 0;
			for (float Acc = 0.f; Start < Rows->Num(); ++Start)
			{
				Acc += (*Rows)[Start]->Weight;
				if (Pick < Acc) break;
			}
			if (!GDebugRow.IsNone())
			{
				// Test aid (DL.Arena.GripShots): force one named row of this type.
				for (int32 j = 0; j < Rows->Num(); ++j)
				{
					const FName* N = GetDataRowNames().Find((*Rows)[j]);
					if (N && *N == GDebugRow) { Start = j; break; }
				}
			}
			for (int32 i = 0; i < Rows->Num(); ++i)
			{
				const FDLWeaponModelRow* R = (*Rows)[(Start + i) % Rows->Num()];
				if (UStaticMesh* Mesh = LoadCached<UStaticMesh>(R->Mesh.ToSoftObjectPath().ToString()))
				{
					OutModel.Mesh = Mesh;
					OutModel.Material = R->Material.IsNull() ? nullptr : LoadCached<UMaterialInterface>(R->Material.ToSoftObjectPath().ToString());
					OutModel.Scale = R->Scale;
					OutModel.UpAxis = R->UpAxis;
					OutModel.GripFrac = R->GripFrac;
					OutModel.RollDeg = R->RollDeg;
					return true;
				}
			}
		}

		// 2) Built-in table (old packs): +Z up, held at the origin, hand-tuned scale.
		const TArray<FEntry>* List = GetTable().Entries.Find(Type);
		if (!List || List->Num() == 0)
		{
			return false;
		}
		const int32 Start = FMath::Abs(Seed) % List->Num();
		for (int32 i = 0; i < List->Num(); ++i)
		{
			const FEntry& E = (*List)[(Start + i) % List->Num()];
			if (UStaticMesh* Mesh = LoadCached<UStaticMesh>(E.MeshPath))
			{
				OutModel.Mesh = Mesh;
				OutModel.Scale = E.Scale;
				OutModel.Material = LoadCached<UMaterialInterface>(E.MaterialPath);
				OutModel.UpAxis = EDLWeaponUpAxis::PosZ;
				OutModel.GripFrac = -1.f;
				OutModel.RollDeg = 0.f;
				return true;
			}
		}
		return false;
	}

	namespace
	{
		/** hip_fit_spawn: the fist of the hand bone Comp rides on, read from the body's own reference skeleton, in that
		 *  bone's space: grip point, blade direction (knuckle line out of the thumb side) and palm normal. False when the
		 *  skeleton has no finger bones (then the old fixed placement is used). */
		bool ResolveFistBody(const USkinnedMeshComponent* Body, bool bLeftHand, FVector& OutGrip, FVector& OutBlade, FVector& OutPalm, FVector& OutFingers);
		bool ResolveFist(const UStaticMeshComponent* Comp, bool bLeftHand, FVector& OutGrip, FVector& OutBlade, FVector& OutPalm, FVector& OutFingers)
		{
			return ResolveFistBody(Cast<USkinnedMeshComponent>(Comp->GetAttachParent()), bLeftHand, OutGrip, OutBlade, OutPalm, OutFingers);
		}
		bool ResolveFistBody(const USkinnedMeshComponent* Body, bool bLeftHand, FVector& OutGrip, FVector& OutBlade, FVector& OutPalm, FVector& OutFingers)
		{
			const USkinnedAsset* Asset = Body ? Body->GetSkinnedAsset() : nullptr;
			if (!Asset)
			{
				return false;
			}
			const FReferenceSkeleton& Ref = Asset->GetRefSkeleton();
			const TCHAR* Side = bLeftHand ? TEXT("_l") : TEXT("_r");
			auto RefCS = [&Ref, Side](const TCHAR* Base, FTransform& Out)
			{
				const int32 BoneIndex = Ref.FindBoneIndex(FName(*FString::Printf(TEXT("%s%s"), Base, Side)));
				if (BoneIndex == INDEX_NONE)
				{
					return false;
				}
				Out = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, BoneIndex);
				return true;
			};
			FTransform Hand, Middle, IndexK, Pinky, Thumb;
			if (!RefCS(TEXT("hand"), Hand) || !RefCS(TEXT("middle_01"), Middle) || !RefCS(TEXT("index_01"), IndexK) || !RefCS(TEXT("pinky_01"), Pinky))
			{
				return false;
			}
			if (!RefCS(TEXT("thumb_03"), Thumb) && !RefCS(TEXT("thumb_02"), Thumb))
			{
				return false;
			}
			const FVector M = Hand.InverseTransformPosition(Middle.GetLocation());
			const FVector I = Hand.InverseTransformPosition(IndexK.GetLocation());
			const FVector Pk = Hand.InverseTransformPosition(Pinky.GetLocation());
			const FVector T = Hand.InverseTransformPosition(Thumb.GetLocation());
			const float Len = M.Size();
			if (Len < 2.f)
			{
				return false;
			}
			const FVector Fingers = M / Len;
			FVector Knuckles = I - Pk;
			Knuckles -= Fingers * FVector::DotProduct(Knuckles, Fingers);
			if (!Knuckles.Normalize())
			{
				return false;
			}
			FVector Palm = FVector::CrossProduct(Fingers, Knuckles).GetSafeNormal();
			if (FVector::DotProduct(Palm, T) < 0.f)
			{
				Palm = -Palm;   // the thumb closes over the palm side
			}
			const UDLHeroAnimSettings* Set = UDLHeroAnimSettings::Get();
			const float Tilt = FMath::DegreesToRadians(Set->HeldTiltDeg);
			OutBlade = (Knuckles * FMath::Cos(Tilt) + Fingers * FMath::Sin(Tilt)).GetSafeNormal();
			OutPalm = Palm;
			OutFingers = Fingers;
			OutGrip = Fingers * (Len * Set->HeldGripAlong) + Palm * (Len * Set->HeldGripPalm)
				+ Fingers * Set->HeldOffset.X + Palm * Set->HeldOffset.Y + Knuckles * Set->HeldOffset.Z;
			// rebuild grips: the hollow of the closed fist. Curl the middle finger the way the anim proxy does (axis from the
			// rig, GripDegrees) and take the centre of knuckle, both curled joints and the palm: the grip goes through there.
			{
				const UDLRangedSettings* RS = UDLRangedSettings::Get();
				FTransform Chain[3];
				bool bChain = true;
				for (int32 j = 0; j < 3 && bChain; ++j)
				{
					bChain = RefCS(*FString::Printf(TEXT("middle_0%d"), j + 1), Chain[j]);
				}
				if (bChain)
				{
					// Local transforms of the chain, then re-run FK with each joint curled toward the palm.
					FVector Pts[3];
					Pts[0] = Chain[0].GetLocation();
					FTransform Cur = Chain[0];
					for (int32 j = 0; j < 3; ++j)
					{
						const FTransform Local = j == 0 ? FTransform::Identity : Chain[j].GetRelativeTransform(Chain[j - 1]);
						if (j > 0) { Cur = Local * Cur; }
						FVector Dir = (j < 2 ? Chain[j + 1].GetLocation() - Chain[j].GetLocation() : Chain[j].GetLocation() - Chain[j - 1].GetLocation()).GetSafeNormal();
						const FVector PalmCS = Hand.TransformVectorNoScale(Palm);
						const FVector AxisCS = FVector::CrossProduct(Dir, PalmCS).GetSafeNormal();
						const float Deg = RS ? RS->GripDegrees[j] : 60.f;
						Cur.SetRotation(FQuat(AxisCS, FMath::DegreesToRadians(Deg)) * Cur.GetRotation());
						if (j < 2)
						{
							const FTransform NextLocal = Chain[j + 1].GetRelativeTransform(Chain[j]);
							Pts[j + 1] = (NextLocal * Cur).GetLocation();
						}
					}
					const FVector Tip = Cur.TransformPosition(Chain[2].GetRelativeTransform(Chain[1]).GetLocation());
					const FVector PalmPt = Hand.GetLocation() + Hand.TransformVectorNoScale(Fingers) * (Len * 0.55f);
					const FVector HoleCS = (Pts[0] + Pts[1] + Pts[2] + Tip + PalmPt) / 5.f;
					OutGrip = Hand.InverseTransformPosition(HoleCS) + Fingers * Set->HeldOffset.X + Palm * Set->HeldOffset.Y + Knuckles * Set->HeldOffset.Z;
				}
			}
			return true;
		}
	}

	bool FistFrame(const USkinnedMeshComponent* Body, bool bLeftHand, FVector& OutGrip, FVector& OutBlade, FVector& OutPalm)
	{
		FVector Fingers;
		return ResolveFistBody(Body, bLeftHand, OutGrip, OutBlade, OutPalm, Fingers);
	}

	bool ApplyHeld(UStaticMeshComponent* Comp, EDLWeaponType Type, int32 Seed, bool bLeftHand)
	{
		FModel Model;
		if (!Comp || !Find(Type, Seed, Model))
		{
			return false;
		}
		Comp->SetStaticMesh(Model.Mesh);
		Comp->EmptyOverrideMaterials();
		if (Model.Material)
		{
			Comp->SetMaterial(0, Model.Material);
		}

		const FDLWeaponPlacement P = DLWeaponModelsResolvePlacement(Model, Type);

		// hip_fit_spawn: melee weapons sit in the closed fist of the hero's own hand bones, blade out of the thumb side,
		// flat toward the palm (edges along the fingers). Bows and crossbows keep the placement their ini turns were
		// picked on (DLRangedSettings Bow/CrossbowHeldRotation).
		FVector FistGrip, FistBlade, FistPalm, FistFingers;
		if (!IsBowOrCrossbow(Type) && ResolveFist(Comp, bLeftHand, FistGrip, FistBlade, FistPalm, FistFingers))
		{
			// Claws and gauntlets point along the fingers (strapped over the fist), everything else out of the thumb side.
			const bool bFistWeapon = Type == EDLWeaponType::Claws || Type == EDLWeaponType::Gauntlets;
			const FQuat Basis = FRotationMatrix::MakeFromZY(bFistWeapon ? FistFingers : FistBlade, FistPalm).ToQuat();
			const FQuat FistRotation = Basis * P.Roll * P.Twist * P.ToZ;
			Comp->SetRelativeScale3D(FVector(P.Scale));
			Comp->SetRelativeRotation(FistRotation);
			Comp->SetRelativeLocation(FistGrip - FistRotation.RotateVector(P.Grip * P.Scale));
			Comp->SetVisibility(true);
			return true;
		}

		// +Z goes along the thumb side of the fist. Hand bones are mirrored left to right.
		const float Side = bLeftHand ? -1.f : 1.f;
		const FQuat Align = FQuat::FindBetweenNormals(FVector::UpVector, FVector(0.f, -Side, 0.f));
		const FQuat Rotation = Align * P.Roll * P.Twist * P.ToZ;

		const FVector PalmOffset(9.f, 0.f, 0.f);
		Comp->SetRelativeScale3D(FVector(P.Scale));
		Comp->SetRelativeRotation(Rotation);
		Comp->SetRelativeLocation(PalmOffset - Rotation.RotateVector(P.Grip * P.Scale));
		Comp->SetVisibility(true);
		return true;
	}

	bool ApplyStowed(UStaticMeshComponent* Comp, EDLWeaponType Type, int32 Seed, const FQuat& Basis, const FVector& GripPos, const FTransform& BoneRefCS)
	{
		FModel Model;
		if (!Comp || !Find(Type, Seed, Model))
		{
			return false;
		}
		Comp->SetStaticMesh(Model.Mesh);
		Comp->EmptyOverrideMaterials();
		if (Model.Material)
		{
			Comp->SetMaterial(0, Model.Material);
		}
		// Same conventions as ApplyHeld (shared helper): mesh turned tip-up (+Z), thin axis turned to Y, RollDeg,
		// size from Scale or the type's target length, and the same grip point, which is put at GripPos.
		const FDLWeaponPlacement P = DLWeaponModelsResolvePlacement(Model, Type);
		const FQuat Rotation = Basis * P.Roll * P.Twist * P.ToZ;
		FTransform DesiredCS(Rotation, GripPos - Rotation.RotateVector(P.Grip * P.Scale), FVector(P.Scale));
		// hip_fit_spawn: long weapons (lance 2.6 m) would reach into the ground; slide them up along themselves.
		{
			const FBox BoxCS = Model.Mesh->GetBoundingBox().TransformBy(DesiredCS);
			const FVector Axis = Rotation.GetAxisZ();
			const float MinZ = UDLHeroAnimSettings::Get()->StowMinHeight;
			if (BoxCS.Min.Z < MinZ && Axis.Z < -0.2f)
			{
				DesiredCS.AddToTranslation(-Axis * ((MinZ - BoxCS.Min.Z) / -Axis.Z));
			}
		}
		Comp->SetRelativeTransform(DesiredCS.GetRelativeTransform(BoneRefCS));
		Comp->SetVisibility(true);
		return true;
	}
}
