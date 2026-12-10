// DeathlessLands - paired ultimate helpers: scene choice, combo lookup, ground checks, body info.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "PairedUltimate/DLPairedTypes.h"
#include "DLPairedLibrary.generated.h"

class UAnimMontage;

UCLASS()
class DEATHLESSLANDS_API UDLPairedLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** "Ember" / "Tide" / "Iron" / "Mirror" from the hero's slot-12 ultimate (ULT_<Theme>_<Name>), or None. */
	UFUNCTION(BlueprintPure, Category = "Paired") static FName GetUltimateTheme(const APlayerState* PS);

	/** Combo row for two themes (order doesn't matter). Missing / None themes -> FallbackCombo (Heartbound). */
	static const FDLPairedComboRow* FindCombo(const UObject* WorldContext, FName ThemeA, FName ThemeB, FName* OutRow = nullptr);
	static const FDLPairedSceneRow* FindScene(FName Row);
	static const FDLPairedCameraShotRow* FindCameraShot(FName Row);

	/** Body info from IDLPairedBody, or a safe default (frame Any, height from the capsule). */
	UFUNCTION(BlueprintPure, Category = "Paired") static FDLPairedBodyInfo GetBodyInfo(const APawn* Pawn);

	/**
	 * Server. Picks a scene for these two heroes:
	 *   frames match (swapping roles if only the swap matches), touch <= MaxTouch, height ratio fits,
	 *   footprint fits the free ground, weighted random, never the same scene twice in a row for this pair.
	 * bOutSwapRoles = the partner leads. Always returns a row (FallbackScene) unless the table is empty.
	 */
	static FName PickScene(const UObject* WorldContext, const APawn* Initiator, const APawn* Partner, EDLTouchLevel MaxTouch,
		FName AvoidRow, FRandomStream& Rng, bool& bOutSwapRoles);

	/** Montage for one role, preferring the frame-specific version. */
	static UAnimMontage* LoadMontage(const FDLPairedSceneRow& Row, bool bLead, EDLBodyFrame Frame);

	/** Where the follow root stands for this scene, from the origin (lead root at frame 0). */
	static FTransform FollowTransform(const FDLPairedSceneRow& Row, const FTransform& Origin);

	/** Downward trace at Location: true if there is ground, slope in degrees. */
	static bool MeasureGround(const UObject* WorldContext, const FVector& Location, const TArray<const AActor*>& Ignore, float& OutSlopeDeg);

	/** True if a vertical capsule of this radius at Location (pawn height) hits no world geometry. */
	static bool HasClearance(const UObject* WorldContext, const FVector& Location, float Radius, const TArray<const AActor*>& Ignore);

	/** Scene origin: midpoint between the two, nudged onto the ground, facing from initiator to partner. */
	static FTransform ComputeOrigin(const APawn* Lead, const APawn* Follow, const FDLPairedSceneRow& Row);
};
