// DeathlessLands - player input settings saved as readable text in DeathlessInput.ini
// (UMG_spec.md §7d: keybinds next to GameUserSettings.ini and DeathlessHUD.ini, not a .sav).
//   packaged: %LOCALAPPDATA%\DeathlessLands\Saved\Config\Windows\DeathlessInput.ini
//   editor:   D:\Data\DeathlessLands\Saved\Config\WindowsEditor\DeathlessInput.ini
// Project defaults (which mapping contexts are rebindable) go in Config/DefaultDeathlessInput.ini.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPtr.h"
#include "Settings/DLSettingsTypes.h"
#include "DLInputSettings.generated.h"

class UInputMappingContext;

/** One player override: "mapping name X, slot N is now key K". Only changed keys are stored. */
USTRUCT(BlueprintType)
struct FDLKeybindOverride
{
	GENERATED_BODY()

	/** Player Mappable Key Settings name on the IMC key mapping, e.g. "Skill.01" or "Skill.01.Pad". */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite) FName MappingName;
	/** 0 = primary, 1 = secondary (keyboard and mouse have two columns, gamepad one). */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite) int32 Slot = 0;
	/** FKey name, e.g. "One", "LeftMouseButton", "Gamepad_FaceButton_Bottom". "None" = unbound on purpose. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite) FName Key;
};

/** One mapping context the hero adds while playing, with its Enhanced Input priority (higher wins on a shared key). */
USTRUCT(BlueprintType)
struct FDLGameplayInputContext
{
	GENERATED_BODY()

	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly) TSoftObjectPtr<UInputMappingContext> Context;
	/** make_input_assets.py: Default 0, Skills 1, Relics 2 (the Shift chord beats the plain number), Gamepad 0. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly) int32 Priority = 0;
};

UCLASS(config = DeathlessInput)
class DEATHLESSLANDS_API UDLInputSettings : public UObject
{
	GENERATED_BODY()

public:
	/** The single settings object (class default object). */
	UFUNCTION(BlueprintPure, Category = "DL|Input", meta = (DisplayName = "Get DL Input Settings"))
	static UDLInputSettings* Get();

	/** Load DeathlessInput.ini (also picks up hand edits). Falls back to defaults on a broken file. */
	void ReloadFromDisk();
	/** Write DeathlessInput.ini now. */
	UFUNCTION(BlueprintCallable, Category = "DL|Input")
	void Save();

	// ----------------------------------------------------------- keybinds
	/** Keyboard and mouse overrides (Keybinds > Keyboard & mouse page). Saved per device: controller rows go to GamepadBindings. */
	UPROPERTY(Config, BlueprintReadOnly, Category = "Keybinds")
	TArray<FDLKeybindOverride> Bindings;

	/** Controller overrides (Keybinds > Controller page, mapping names ending in ".Pad"). Same pad layout for every pad family;
	 *  only the prompts change with the device (Xbox / PlayStation / Switch Pro / generic). */
	UPROPERTY(Config, BlueprintReadOnly, Category = "Keybinds")
	TArray<FDLKeybindOverride> GamepadBindings;

	/** Mapping contexts whose keys appear in the keybind menu (set in DefaultDeathlessInput.ini). */
	UPROPERTY(Config, EditAnywhere, Category = "Keybinds")
	TArray<TSoftObjectPtr<UInputMappingContext>> MappableContexts;

	/** Contexts the hero adds while playing (UDLKeybindSubsystem::AddGameplayContexts). Glider, Swim and UI are NOT here:
	 *  they would consume Space / face buttons / shoulders over the gameplay actions while they are not needed. */
	UPROPERTY(Config, EditAnywhere, Category = "Keybinds")
	TArray<FDLGameplayInputContext> GameplayContexts;

	/** DT_InputActions (row struct FDLInputActionRow): display order, layer, conflict group, locked rows. */
	UPROPERTY(Config, EditAnywhere, Category = "Keybinds")
	TSoftObjectPtr<class UDataTable> ActionTable;

	// ----------------------------------------------------------- mouse
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Mouse") float MouseSensitivity = 1.0f;		// 0.1 .. 5
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Mouse") bool bInvertMouseY = false;

	// ----------------------------------------------------------- controller
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") EDLPromptStyle PromptStyle = EDLPromptStyle::Auto;
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") float GamepadLookSensitivityX = 1.0f;	// 0.1 .. 3
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") float GamepadLookSensitivityY = 0.8f;
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") bool bInvertGamepadY = false;
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") float LeftStickDeadZone = 0.15f;		// 0.05 .. 0.4
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") float RightStickDeadZone = 0.12f;
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") float TriggerThreshold = 0.35f;		// how far LT/RT must go to count as held
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") bool bVibration = true;
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") float VibrationStrength = 1.0f;
	/** Nintendo style: right face button confirms in menus. The menu suggests it the first time a Switch Pro pad is used. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") bool bSwapConfirmBack = false;
	/** Accessibility: tap LB/LT to switch skill layers instead of holding them. */
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Controller") bool bToggleSkillLayers = false;

	// ----------------------------------------------------------- gameplay input
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Gameplay") bool bToggleSprint = true;
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category = "Gameplay") bool bDoubleTapDodge = false;

	/** Version of the file layout; bump when defaults change in a way old files must be migrated.
	 *  2 = controller overrides moved from Bindings to GamepadBindings (version 1 files are still read; the next save splits them). */
	UPROPERTY(Config) int32 FileVersion = 2;

	/** Restore every keybind (keyboard and controller) and every option on this page to defaults. */
	UFUNCTION(BlueprintCallable, Category = "DL|Input")
	void ResetAllToDefaults();

	/** Clamp hand-edited values. */
	void Sanitize();

	static FString GetIniFilename();
};
