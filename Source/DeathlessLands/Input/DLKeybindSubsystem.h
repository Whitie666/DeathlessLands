// DeathlessLands - keybind menu backend on top of Enhanced Input User Settings (UE 5.3+).
// Every rebindable key mapping in the IMCs has Player Mappable Key Settings with a unique name
// (see Data/DT_InputActions.csv and Tools/make_input_assets.py). This subsystem:
//   - registers the mapping contexts with UEnhancedInputUserSettings,
//   - applies the player's overrides from DeathlessInput.ini at startup,
//   - gives the menu a flat list of rows, detects conflicts, swaps, unbinds and resets,
//   - writes changes back to DeathlessInput.ini (never the Enhanced Input .sav), keyboard and controller lists apart,
//   - adds the gameplay mapping contexts for the hero (so the remapped keys are the ones that drive it),
//   - answers "which key / prompt is this action on the device the player uses right now" for HUD and menus.
// It is the single API the settings UI (keybind pages) and the HUD call; nothing else edits keys.
// Project Settings > Engine > Enhanced Input > "Enable User Settings" must be ON
// (Config/DefaultInput.ini [/Script/EnhancedInput.EnhancedInputDeveloperSettings] bEnableUserSettings=True).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Engine/DataTable.h"
#include "InputCoreTypes.h"
#include "DLKeybindSubsystem.generated.h"

class UEnhancedInputUserSettings;
class UEnhancedInputLocalPlayerSubsystem;
class UInputMappingContext;
class UInputAction;

/** Which held modifier a mapping sits under. Conflicts only count inside the same layer. */
UENUM(BlueprintType)
enum class EDLInputLayer : uint8
{
	None,			// plain key
	RelicModifier,	// keyboard: held relic modifier (default Left Shift) + key
	PadLayerL,		// gamepad: hold LB + button  -> skills 1-8
	PadLayerR,		// gamepad: hold LT + button  -> skills 9-12
	PadLayerRelic	// gamepad: hold LB + LT + button -> relic 1-8
};

/** When a mapping is live. Two mappings only conflict if their groups overlap. */
UENUM(BlueprintType)
enum class EDLInputContextGroup : uint8
{
	Gameplay,	// IMC_Default, IMC_Skills, IMC_Relics (all active together in the world)
	Menu,		// CommonUI / menus only
	Always,		// both (game menu, screenshot)
	Glider,		// only while gliding (may reuse gameplay keys)
	Swim		// only while swimming / diving (may reuse gameplay keys)
};

/** One row of DT_InputActions: metadata the IMC itself does not hold. Row name = mapping name. */
USTRUCT(BlueprintType)
struct FDLInputActionRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Category;		// "Movement", "Combat", "Skill bar", "Relic bar", "Interface"...
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 SortOrder = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bGamepad = false;	// row belongs to the Controller page
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLInputLayer Layer = EDLInputLayer::None;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) EDLInputContextGroup ContextGroup = EDLInputContextGroup::Gameplay;
	/** Shown but not rebindable (Escape, mouse look, sticks). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bLocked = false;
	/** Row is a layer modifier (relic modifier, LB, LT): rebinding it moves every key in that layer. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bIsLayerModifier = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FKey DefaultKey;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FKey DefaultKey2;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Tooltip;
};

/** What the menu draws for one row. */
USTRUCT(BlueprintType)
struct FDLKeybindRowView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) FName MappingName;
	UPROPERTY(BlueprintReadOnly) FText DisplayName;
	UPROPERTY(BlueprintReadOnly) FText Category;
	UPROPERTY(BlueprintReadOnly) FText Tooltip;
	UPROPERTY(BlueprintReadOnly) bool bGamepad = false;
	UPROPERTY(BlueprintReadOnly) bool bLocked = false;
	UPROPERTY(BlueprintReadOnly) EDLInputLayer Layer = EDLInputLayer::None;
	/** Text shown before the key, e.g. "Shift +" or "LB +" (follows the current modifier key). */
	UPROPERTY(BlueprintReadOnly) FText LayerPrefix;
	// Slot 0 = primary column, slot 1 = secondary column (keyboard page only; controller rows use slot 0).
	UPROPERTY(BlueprintReadOnly) FKey PrimaryKey;
	UPROPERTY(BlueprintReadOnly) FKey SecondaryKey;
	UPROPERTY(BlueprintReadOnly) FKey DefaultPrimary;
	UPROPERTY(BlueprintReadOnly) FKey DefaultSecondary;
	UPROPERTY(BlueprintReadOnly) bool bConflictPrimary = false;
	UPROPERTY(BlueprintReadOnly) bool bConflictSecondary = false;
	UPROPERTY(BlueprintReadOnly) bool bCustomized = false;
};

UENUM(BlueprintType)
enum class EDLBindResult : uint8
{
	Ok,
	Conflict,		// another action uses this key: ask "Swap / Replace / Cancel"
	WrongDevice,	// mouse/keyboard key on a controller row or the other way round
	Reserved,		// Escape, Start/Options, sticks, mouse axes
	Locked			// row can't be rebound
};

USTRUCT(BlueprintType)
struct FDLKeybindConflict
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName OtherMappingName;
	UPROPERTY(BlueprintReadOnly) FText OtherDisplayName;
	UPROPERTY(BlueprintReadOnly) int32 OtherSlot = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnKeybindsChanged);

UCLASS()
class DEATHLESSLANDS_API UDLKeybindSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** All rows for one page, sorted by category then SortOrder. */
	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	TArray<FDLKeybindRowView> GetRows(bool bGamepad) const;

	/** Try to put NewKey on (MappingName, Slot). On Conflict nothing changes; call ForceBind with the player's choice. */
	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	EDLBindResult TryBind(FName MappingName, int32 Slot, FKey NewKey, FDLKeybindConflict& OutConflict);

	/** Conflict answer. bSwap = the other action gets this row's old key; otherwise the other action is unbound. */
	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	void ForceBind(FName MappingName, int32 Slot, FKey NewKey, bool bSwap);

	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	void Unbind(FName MappingName, int32 Slot);

	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	void ResetRow(FName MappingName);

	/** "Reset to defaults" button on the Keyboard page (bGamepad false) or Controller page (true). */
	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	void ResetPage(bool bGamepad);

	/** Number of rows that currently conflict (menu shows a warning badge on the tab and blocks nothing). */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	int32 CountConflicts(bool bGamepad) const;

	/** Write every customized key to DeathlessInput.ini. The menu calls this on Apply / leaving the tab. */
	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	void SaveToIni();

	/** Re-read DeathlessInput.ini and apply (also used for "/keys reload" after hand edits). */
	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	void ReloadFromIni();

	/** Current key for an action, for HUD labels and button prompts ("Shift+3", "LB + X"). */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	FKey GetKey(FName MappingName, int32 Slot = 0) const;

	// ------------------------------------------------------------------ per device
	/** "Skill.01" + gamepad -> "Skill.01.Pad"; a name that already ends in ".Pad" is returned unchanged for the pad. */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	static FName GetDeviceMappingName(FName BaseMappingName, bool bGamepad);

	/** Controller row? (DT_InputActions bGamepad, or the ".Pad" suffix when the row has no metadata). */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	bool IsGamepadRow(FName MappingName) const;

	/** Key of an action on one device: GetKeyForDevice("Dodge", true) = the controller key of Dodge.Pad.
	 *  Falls back to the secondary slot when the primary is unbound. */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	FKey GetKeyForDevice(FName BaseMappingName, bool bGamepad) const;

	/** Last used input device is a controller (CommonInput, through UDLInputDeviceSubsystem). */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	bool IsUsingGamepad() const;

	/** Key of an action on the device the player used last. */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	FKey GetKeyForCurrentDevice(FName BaseMappingName) const;

	/** Button prompt for the device the player used last, in that device's names: "Shift + 3", "LB + A", "L1 + Cross",
	 *  "L + B" (Switch Pro), "Button 1" (generic). Empty when unbound. bWithLayerPrefix false = only the key ("3", "Cross"). */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	FText GetPromptText(FName BaseMappingName, bool bWithLayerPrefix = true) const;

	/** "Shift +", "L1 +", "LB + LT +" for a layer, following the current modifier keys and the device family. */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	FText GetLayerPrefix(EDLInputLayer Layer) const;

	/** Layer prefix of one row (empty when the row sits in no layer or has no metadata). */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	FText GetLayerPrefixForMapping(FName MappingName) const;

	/** Every other row that uses the key of (MappingName, Slot) in an overlapping context: the "Also used by ..." line. */
	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	TArray<FDLKeybindConflict> GetConflicts(FName MappingName, int32 Slot) const;

	/** Both pages back to the defaults (keyboard and controller). Call SaveToIni after it to keep the result. */
	UFUNCTION(BlueprintCallable, Category = "DL|Keybinds")
	void ResetAll();

	/** False until the IMC assets (make_input_assets.py) exist and Enhanced Input user settings are on: the menu then
	 *  shows "Input assets missing" instead of empty pages, and the hero runs on its built-in (non-rebindable) keys. */
	UFUNCTION(BlueprintPure, Category = "DL|Keybinds")
	bool HasMappableRows() const;

	// ------------------------------------------------------------------ gameplay contexts (hero input)
	/** Load and add UDLInputSettings::GameplayContexts to Enhanced Input with their priorities (never twice).
	 *  Returns how many are active. The player's remapped keys apply to them through Enhanced Input user settings. */
	int32 AddGameplayContexts();

	/** Remove the gameplay contexts (main menu, or when they are unusable and the hero falls back to its own keys). */
	void RemoveGameplayContexts();

	/** An input action used by the active gameplay contexts, by asset name ("IA_Move", "IA_Skill01"). Null if none. */
	const UInputAction* FindGameplayAction(FName ActionAssetName) const;

	/** The hero's code-built context (fallback keys, or extras the pack has no row for). Replaces the previous pawn's
	 *  context so a new life does not leave the old body's mappings behind. Null removes it. */
	void SetRuntimeContext(UInputMappingContext* Context, int32 Priority);

	UPROPERTY(BlueprintAssignable, Category = "DL|Keybinds")
	FDLOnKeybindsChanged OnKeybindsChanged;

private:
	// Enhanced Input creates its user settings only when the local player gets a PlayerController,
	// which is after this subsystem's Initialize. Register the mapping contexts then (leftovers_r6).
	void RegisterMappableContexts(UEnhancedInputUserSettings* UserSettings);
	void HandlePlayerControllerChanged(class APlayerController* NewController);
	FDelegateHandle PlayerControllerChangedHandle;
	bool bContextsRegistered = false;

	UEnhancedInputLocalPlayerSubsystem* GetEnhancedInput() const;
	/** Device twin of a row if the profile has it ("Dodge" -> "Dodge.Pad"), else the row itself. */
	FName ResolveDeviceRow(FName BaseMappingName, bool bGamepad) const;
	FText KeyLabel(const FKey& Key) const;
	UEnhancedInputUserSettings* GetUserSettings() const;
	const FDLInputActionRow* FindMeta(FName MappingName) const;
	void SetKeyInternal(FName MappingName, int32 Slot, const FKey& Key);
	bool IsReserved(const FKey& Key) const;
	FText MakeLayerPrefix(EDLInputLayer Layer) const;
	void FindConflicts(FName MappingName, int32 Slot, const FKey& Key, TArray<FDLKeybindConflict>& Out) const;
	static bool GroupsOverlap(EDLInputContextGroup A, EDLInputContextGroup B);
	void BroadcastChanged();

	UPROPERTY(Transient) TObjectPtr<UDataTable> ActionTable;

	/** Gameplay contexts currently added by AddGameplayContexts. */
	UPROPERTY(Transient) TArray<TObjectPtr<UInputMappingContext>> ActiveGameplayContexts;

	/** The current hero's code-built context (see SetRuntimeContext). */
	TWeakObjectPtr<UInputMappingContext> RuntimeContext;
};
