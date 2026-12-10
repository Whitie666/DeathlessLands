// DeathlessLands - row structs for the two design tables that no pack had a struct for (integration review, 4 Dec 2026).
// skills/DT_Skills.csv       -> FDLSkillListRow   (loot-gear reads Category / Weapon / Pool by reflection)
// skills/DT_RelicSpells.csv  -> FDLRelicSpellListRow (inventory reads row names)
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "DLSourceTableRows.generated.h"

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSkillListRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Category;    // Weapon, General, Named, Core
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Weapon;      // weapon type, empty for general
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Element;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Pool;        // Starting, Weapon, General, ...
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Status;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString IconPainted;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString IconPath;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Summary;
};

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLRelicSpellListRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Element;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float CooldownSec = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DurationSec = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString DropSource;  // '|'-separated
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString IconPainted;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString IconPath;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Effect;
};
