// DeathlessLands - which device the player is using right now and which button glyphs to show.
// Built on CommonInput (already required by UMG_spec.md §2):
//   - CommonInput switches between Mouse&Keyboard and Gamepad on the last input.
//   - One UCommonInputBaseControllerData per pad family (Xbox, PS5, PS4, Switch Pro, Generic) holds
//     the glyph brushes. Their Activation Conditions (InputDeviceName / HardwareDeviceId) pick
//     the right one automatically; the player can force a style in Settings > Controller.
// Every widget that shows a key (skill bar labels, keybind menu, tooltips, "Press X to loot")
// asks this subsystem instead of hard-coding text.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "InputCoreTypes.h"
#include "Styling/SlateBrush.h"
#include "Settings/DLSettingsTypes.h"
#include "CommonInputTypeEnum.h"
#include "DLInputDeviceSubsystem.generated.h"

class APlayerController;

UENUM(BlueprintType)
enum class EDLDeviceFamily : uint8
{
	KeyboardMouse,
	Xbox,
	PlayStation5,
	PlayStation4,
	Nintendo,
	Generic
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnDeviceFamilyChanged, EDLDeviceFamily, NewFamily);

UCLASS()
class DEATHLESSLANDS_API UDLInputDeviceSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintPure, Category = "DL|Input")
	EDLDeviceFamily GetDeviceFamily() const { return Family; }

	UFUNCTION(BlueprintPure, Category = "DL|Input")
	bool IsUsingGamepad() const { return Family != EDLDeviceFamily::KeyboardMouse; }

	/** Glyph for a key in the current family (or the forced style). False if there is no icon: show text. */
	UFUNCTION(BlueprintCallable, Category = "DL|Input")
	bool GetKeyBrush(const FKey& Key, FSlateBrush& OutBrush) const;

	/** Short text label, e.g. "Shift", "LMB", "Cross", "ZR". Used when there is no glyph. */
	UFUNCTION(BlueprintPure, Category = "DL|Input")
	FText GetKeyLabel(const FKey& Key) const;

	/** Re-apply the forced prompt style and the confirm/back swap after Settings > Controller changes. */
	UFUNCTION(BlueprintCallable, Category = "DL|Input")
	void ApplyControllerOptions();

	/** Rumble on/off and strength. Call from ADLPlayerController::BeginPlay and after settings change. */
	UFUNCTION(BlueprintCallable, Category = "DL|Input")
	void ApplyToController(APlayerController* PC) const;

	UPROPERTY(BlueprintAssignable, Category = "DL|Input")
	FDLOnDeviceFamilyChanged OnDeviceFamilyChanged;

	/** CommonInput gamepad names used by the controller data assets (must match exactly). */
	static const FName GamepadName_Xbox;
	static const FName GamepadName_PS5;
	static const FName GamepadName_PS4;
	static const FName GamepadName_Switch;
	static const FName GamepadName_Generic;

private:
	void HandleInputMethodChanged(ECommonInputType NewType);
	EDLDeviceFamily ResolveFamily() const;
	void SetFamily(EDLDeviceFamily NewFamily);

	EDLDeviceFamily Family = EDLDeviceFamily::KeyboardMouse;
	FDelegateHandle InputMethodHandle;
	bool bAutoSwapOffered = false;
};
