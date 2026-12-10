// DeathlessLands - see header.

#include "Input/DLInputModifiers.h"
#include "Input/DLInputSettings.h"

FInputActionValue UDLInputModifierLook::ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime)
{
	const UDLInputSettings* S = UDLInputSettings::Get();
	FVector V = CurrentValue.Get<FVector>();
	if (bGamepad)
	{
		// Stick is a rate: scale by DeltaTime so turning speed does not depend on frame rate.
		V.X *= S->GamepadLookSensitivityX * GamepadBaseRate * 100.f * DeltaTime;
		V.Y *= S->GamepadLookSensitivityY * GamepadBaseRate * 100.f * DeltaTime;
		if (S->bInvertGamepadY) { V.Y = -V.Y; }
	}
	else
	{
		V.X *= S->MouseSensitivity;
		V.Y *= S->MouseSensitivity;
		if (S->bInvertMouseY) { V.Y = -V.Y; }
	}
	return FInputActionValue(CurrentValue.GetValueType(), V);
}

FInputActionValue UDLInputModifierStickDeadZone::ModifyRaw_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue CurrentValue, float DeltaTime)
{
	const UDLInputSettings* S = UDLInputSettings::Get();
	const float Lower = bRightStick ? S->RightStickDeadZone : S->LeftStickDeadZone;
	const float Upper = 0.98f;	// worn sticks rarely reach 1.0

	FVector V = CurrentValue.Get<FVector>();
	const FVector2D XY(V.X, V.Y);
	const float Len = XY.Size();
	if (Len <= Lower)
	{
		return FInputActionValue(CurrentValue.GetValueType(), FVector::ZeroVector);
	}
	// Radial: rescale so movement starts smoothly from 0 just past the dead zone.
	const float Scaled = FMath::Clamp((Len - Lower) / (Upper - Lower), 0.f, 1.f);
	const FVector2D Out = XY / Len * Scaled;
	return FInputActionValue(CurrentValue.GetValueType(), FVector(Out.X, Out.Y, V.Z));
}

ETriggerState UDLInputTriggerLayer::UpdateState_Implementation(const UEnhancedPlayerInput* PlayerInput, FInputActionValue ModifiedValue, float DeltaTime)
{
	const UDLInputSettings* S = UDLInputSettings::Get();
	// Same threshold for the digital LB (value 0/1) and the analog LT.
	const bool bDown = ModifiedValue.GetMagnitude() >= S->TriggerThreshold;

	if (!S->bToggleSkillLayers)
	{
		bLatched = false;
		bWasDown = bDown;
		return bDown ? ETriggerState::Triggered : ETriggerState::None;
	}

	if (bDown && !bWasDown)
	{
		bLatched = !bLatched;	// press flips the layer on/off
	}
	bWasDown = bDown;
	return bLatched ? ETriggerState::Triggered : ETriggerState::None;
}
