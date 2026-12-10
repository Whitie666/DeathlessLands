// Which 3D model each weapon type uses, and how to place it in a hand.
// First choice: rows of DT_WeaponModels (/Game/Data/Weapons/DT_WeaponModels, row struct FDLWeaponModelRow).
// A type with no rows there falls back to the built-in table (GanzSe, PurePoly, Longsword, Sword, Dualblades,
// /Game/Weapons/Blender), whose models point along +Z and are held at their origin.
#pragma once

#include "CoreMinimal.h"
#include "Core/DLTypes.h"
#include "Loot/DLWeaponModelRow.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class USkinnedMeshComponent;

namespace DLWeaponModels
{
	struct FModel
	{
		UStaticMesh* Mesh = nullptr;
		UMaterialInterface* Material = nullptr; // optional override for slot 0
		float Scale = 0.f;                      // 0 = fit the type's target length
		EDLWeaponUpAxis UpAxis = EDLWeaponUpAxis::PosZ;
		float GripFrac = -1.f;                  // -1 = pivot, -2 = type default
		float RollDeg = 0.f;
	};

	// Target length (cm) and grip position (fraction from the butt end) of each weapon type.
	float TargetLength(EDLWeaponType Type);
	float DefaultGripFrac(EDLWeaponType Type);

	// Picks a model for the weapon type; Seed (the item's look seed) chooses between look-alikes.
	// Returns false when no model for that type is in the project.
	bool Find(EDLWeaponType Type, int32 Seed, FModel& OutModel);

	// Name of the DT_WeaponModels row that Find() uses for this type and seed (NAME_None when the model comes from the
	// built-in table or there is none). UI icons rendered from the models are named after it: T_Icon_WM_<RowName>.
	FName FindRowName(EDLWeaponType Type, int32 Seed);

	// Test aids for DL.Arena.GripShots.
	void SetDebugRow(FName Row);
	TArray<FName> RowNamesFor(EDLWeaponType Type);

	// Shows the model on Comp (attached to a hand bone), oriented tip-up along the thumb and gripped at its grip point.
	// rebuild grips: closed-fist frame of a hand, in that hand bone space (grip hollow, knuckle line, palm normal).
	bool FistFrame(const USkinnedMeshComponent* Body, bool bLeftHand, FVector& OutGrip, FVector& OutBlade, FVector& OutPalm);

	bool ApplyHeld(UStaticMeshComponent* Comp, EDLWeaponType Type, int32 Seed, bool bLeftHand);

	// Shows the model stowed on the body (back or hip). Basis turns the weapon's +Z to the blade direction and its flat
	// side to Basis Y; GripPos and Basis are in the body mesh's component space, BoneRefCS is the reference-pose
	// component-space transform of the bone Comp is attached to. Returns false if there is no model.
	bool ApplyStowed(UStaticMeshComponent* Comp, EDLWeaponType Type, int32 Seed, const FQuat& Basis, const FVector& GripPos, const FTransform& BoneRefCS);
}
