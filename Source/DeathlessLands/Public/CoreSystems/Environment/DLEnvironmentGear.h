// Optional bridge so the hazard checks can ask the equipment system directly.
// If the hero does not implement it, the checks fall back to gameplay tags on the ASC
// (Equipment.Hand.Torch, Equipment.Slot.Chest, Equipment.Slot.Coat, Trait.Warm).
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "DLEnvironmentGear.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UDLEnvironmentGear : public UInterface
{
	GENERATED_BODY()
};

class DEATHLESSLANDS_API IDLEnvironmentGear
{
	GENERATED_BODY()

public:
	/** A Torch weapon or any item tagged Item.Torch is in the main or off hand. */
	virtual bool HasTorchInHand() const = 0;
	/** Sum of the Warm (cold) trait on worn gear. >= 1 protects from Deep Frost. */
	virtual float GetWarmTraitTotal() const = 0;
	/** Chest armor equipped. Coat counts too (guess in DT_ExtremeEvents: "coat counts as chest cover"). */
	virtual bool HasChestCover() const = 0;
};
