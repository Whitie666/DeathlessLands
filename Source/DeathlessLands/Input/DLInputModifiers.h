// DeathlessLands - Enhanced Input modifiers/triggers that read the player's options live from
// DeathlessInput.ini (UDLInputSettings), so sliders apply instantly with no IMC rebuild.
// Add them in the IMC assets (make_input_assets.py does it):
//   IA_Look (mouse)        -> UDLInputModifierLook (bGamepad = false)
//   IA_Look (right stick)  -> UDLInputModifierStickDeadZone (bRightStick = true), then UDLInputModifierLook (bGamepad = true)
//   IA_Move (left stick)   -> UDLInputModifierStickDeadZone (bRightStick = false)
//   IA_PadLayerL / IA_PadLayerR (LB, LT) -> UDLInputTriggerLayer (hold or toggle, trigger threshold)

#pragma once

#include "CoreMinimal.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "DLInputModifiers.generated.h"

UCLASS(NotBlueprintable, meta = (DisplayName = "DL Look Sensitivity + Invert"))
class DEATHLESSLANDS_API UDLInputModifierLook : public UInputModifier
{
	GENERATED_BODY()
public:
	/** Gamepad stick (true) or mouse (false): picks which sliders apply. */
	UPROPERTY(EditAnywhere, Category = "Settings") bool bGamepad = false;
	/** Base scale for the stick so 1.0 on the slider feels right (degrees/s at full tilt / 100). */
	UPROPERTY(EditInstanceOnly, Category = "Settings") float GamepadBaseRate = 2.5f;
protected:
	virtual FInputActionValue ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime) override;
};

UCLASS(NotBlueprintable, meta = (DisplayName = "DL Stick Dead Zone (radial, from settings)"))
class DEATHLESSLANDS_API UDLInputModifierStickDeadZone : public UInputModifier
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = "Settings") bool bRightStick = false;
protected:
	virtual FInputActionValue ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime) override;
};

/**
 * Skill layer trigger for LB / LT (and the relic layer chord). Hold by default; with
 * "Toggle skill layers" on, a press latches the layer until pressed again. Uses the player's
 * trigger threshold so a light LT touch does not open the layer by accident.
 */
UCLASS(NotBlueprintable, meta = (DisplayName = "DL Layer (hold or toggle)"))
class DEATHLESSLANDS_API UDLInputTriggerLayer : public UInputTrigger
{
	GENERATED_BODY()
protected:
	virtual ETriggerType GetTriggerType_Implementation() const override { return ETriggerType::Explicit; }
	virtual ETriggerState UpdateState_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue ModifiedValue, float DeltaTime) override;
private:
	bool bLatched = false;
	bool bWasDown = false;
};
