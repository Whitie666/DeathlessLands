// DeathlessLands - see header.

#include "Input/DLInputSettings.h"
#include "Misc/ConfigCacheIni.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLInputSettings, Log, All);

UDLInputSettings* UDLInputSettings::Get()
{
	return GetMutableDefault<UDLInputSettings>();
}

FString UDLInputSettings::GetIniFilename()
{
	static FString Filename;
	if (Filename.IsEmpty())
	{
		// Custom config branch: layers Config/DefaultDeathlessInput.ini under Saved/Config/<Platform>/DeathlessInput.ini.
		FConfigCacheIni::LoadGlobalIniFile(Filename, TEXT("DeathlessInput"));
	}
	return Filename;
}

void UDLInputSettings::ReloadFromDisk()
{
	FString Filename;
	FConfigCacheIni::LoadGlobalIniFile(Filename, TEXT("DeathlessInput"), nullptr, /*bForceReload*/ true);
	LoadConfig(GetClass(), *Filename);
	Sanitize();
	UE_LOG(LogDLInputSettings, Log, TEXT("Loaded %d keyboard and %d controller keybind overrides from %s"), Bindings.Num(), GamepadBindings.Num(), *Filename);
}

void UDLInputSettings::Save()
{
	Sanitize();
	const FString Filename = GetIniFilename();
	SaveConfig(CPF_Config, *Filename);
	GConfig->Flush(false, Filename);
}

void UDLInputSettings::Sanitize()
{
	MouseSensitivity = FMath::Clamp(MouseSensitivity, 0.1f, 5.f);
	GamepadLookSensitivityX = FMath::Clamp(GamepadLookSensitivityX, 0.1f, 3.f);
	GamepadLookSensitivityY = FMath::Clamp(GamepadLookSensitivityY, 0.1f, 3.f);
	LeftStickDeadZone = FMath::Clamp(LeftStickDeadZone, 0.05f, 0.4f);
	RightStickDeadZone = FMath::Clamp(RightStickDeadZone, 0.05f, 0.4f);
	TriggerThreshold = FMath::Clamp(TriggerThreshold, 0.1f, 0.9f);
	VibrationStrength = FMath::Clamp(VibrationStrength, 0.f, 1.f);

	// Drop broken lines (empty mapping name, bad slot, duplicate mapping+slot: last one wins). Per device list.
	auto DropBroken = [](TArray<FDLKeybindOverride>& List)
	{
		TSet<TPair<FName, int32>> Seen;
		for (int32 i = List.Num() - 1; i >= 0; --i)
		{
			const FDLKeybindOverride& B = List[i];
			const TPair<FName, int32> Id(B.MappingName, B.Slot);
			if (B.MappingName.IsNone() || B.Slot < 0 || B.Slot > 1 || Seen.Contains(Id))
			{
				List.RemoveAt(i);
				continue;
			}
			Seen.Add(Id);
		}
	};
	DropBroken(Bindings);
	DropBroken(GamepadBindings);
}

void UDLInputSettings::ResetAllToDefaults()
{
	Bindings.Empty();
	GamepadBindings.Empty();
	MouseSensitivity = 1.0f;
	bInvertMouseY = false;
	PromptStyle = EDLPromptStyle::Auto;
	GamepadLookSensitivityX = 1.0f;
	GamepadLookSensitivityY = 0.8f;
	bInvertGamepadY = false;
	LeftStickDeadZone = 0.15f;
	RightStickDeadZone = 0.12f;
	TriggerThreshold = 0.35f;
	bVibration = true;
	VibrationStrength = 1.0f;
	bSwapConfirmBack = false;
	bToggleSkillLayers = false;
	bToggleSprint = true;
	bDoubleTapDodge = false;
	// MappableContexts / GameplayContexts come from DefaultDeathlessInput.ini and are not a player setting.
}
