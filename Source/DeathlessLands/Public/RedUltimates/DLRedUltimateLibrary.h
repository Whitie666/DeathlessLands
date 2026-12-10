// DeathlessLands - red ultimates: Blueprint helpers for the HUD and the Red Omen panel (owning client or server).
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "RedUltimates/DLRedUltimateTypes.h"
#include "DLRedUltimateLibrary.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLRedUltimateLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Red omen levels: 24 (the ultimate) then the five upgrade tiers. */
	static const TArray<int32>& OmenLevels();

	/** Everything the HUD and the Red Omen panel show for this hero (PlayerState, pawn or controller). */
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") static FDLRedUltimateView GetRedUltimateView(const AActor* Hero);
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") static bool IsRedUltimateSkill(FName Skill);
	/** The designer note of a ULT_ / UPG_ effect row (what this pack adds to the generic delivery). */
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") static FText GetEffectText(FName Row);
	/** Display name of a ULT_ skill or UPG_ upgrade. */
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") static FText GetRowDisplayName(const UObject* WorldContext, FName Row);
	/** Description of a ULT_ skill or UPG_ upgrade (skill tables, else the effect note). */
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") static FText GetRowDescription(const UObject* WorldContext, FName Row);
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") static FLinearColor GetRedUltimateColor();
	/** Multi-line tooltip for the red ultimate slot. */
	UFUNCTION(BlueprintPure, Category = "Red Ultimate") static FText BuildSlotTooltip(const AActor* Hero);
};
