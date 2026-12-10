// DeathlessLands - what the paired ultimate needs from the hero pawn.
// Implement on the hero character (BP or C++). Every function has a safe default, so the system works before the
// character creator is wired: frame Any (only Any/Any scenes play), height from the capsule, weapons stay visible.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "PairedUltimate/DLPairedTypes.h"
#include "DLPairedBodyInterface.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class UDLPairedBody : public UInterface { GENERATED_BODY() };

class DEATHLESSLANDS_API IDLPairedBody
{
	GENERATED_BODY()

public:
	/** Frame + height + creator sliders. Must be the same on server and clients (it comes from replicated creator data). */
	UFUNCTION(BlueprintNativeEvent, Category = "Paired") FDLPairedBodyInfo GetPairedBodyInfo() const;

	/** Hide / sheathe weapons and shield for the scene (cosmetic, every machine). */
	UFUNCTION(BlueprintNativeEvent, Category = "Paired") void SetPairedWeaponsHidden(bool bHidden);

	/** The scene tells the AnimBP who the partner is so Control Rig can aim hands/head (see anim/ANIM_CAMERA_SPEC.md §4). */
	UFUNCTION(BlueprintNativeEvent, Category = "Paired") void SetPairedPartner(APawn* Partner, bool bIsLead);

	/** Face: blush / smile / eyes-closed curves for the MetaHuman face AnimBP. Weight 0..1. */
	UFUNCTION(BlueprintNativeEvent, Category = "Paired") void SetPairedExpression(FName Expression, float Weight);
};
