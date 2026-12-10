// One row of DT_WeaponModels (/Game/Data/Weapons/DT_WeaponModels): a model a weapon type can use and how it sits in the hand.
// Rows are made from Data/DT_WeaponModels.csv (generator: _generator/make_weapon_models.py).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Core/DLTypes.h"
#include "DLWeaponModelRow.generated.h"

class UStaticMesh;
class UMaterialInterface;

// Which mesh axis points from the grip to the tip. Auto = the longest axis, toward the end farther from the pivot.
UENUM(BlueprintType)
enum class EDLWeaponUpAxis : uint8
{
	Auto, PosX, NegX, PosY, NegY, PosZ, NegZ
};

USTRUCT(BlueprintType)
struct FDLWeaponModelRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EDLWeaponType WeaponType = EDLWeaponType::None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TSoftObjectPtr<UStaticMesh> Mesh;

	// Optional override for material slot 0 (empty = the mesh's own materials).
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TSoftObjectPtr<UMaterialInterface> Material;

	// 0 = scale the model so its length matches the weapon type's target length.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float Scale = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EDLWeaponUpAxis UpAxis = EDLWeaponUpAxis::Auto;

	// Where the hand closes, as a fraction of the length from the butt end. -1 = at the mesh pivot. -2 = the type's default.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float GripFrac = -2.f;

	// Extra roll around the weapon's length, in degrees (edge direction fix-ups).
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float RollDeg = 0.f;

	// How often the look seed picks this row compared with the others of the same type.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float Weight = 1.f;

	// Author and license for the credits screen (CC-BY needs it).
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FString Credit;
};
