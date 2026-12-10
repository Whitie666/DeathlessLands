#include "Audio/DLAudioUserSettings.h"
#include "Audio/DLAudioSubsystem.h"
#include "AudioMixerBlueprintLibrary.h"
#include "AudioDevice.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Modules/ModuleManager.h"

namespace DLDolby
{
	// Display name of Dolby's spatialization factory (FDolbySpatializationPluginFactory::GetDisplayName).
	static const TCHAR* PluginName = TEXT("Dolby Atmos");
	static const TCHAR* ModuleName = TEXT("DolbyAtmos");
	// Same section the engine reads SpatializationPlugin from (Project Settings > Platforms > Windows > Audio).
	static const TCHAR* WindowsSection = TEXT("/Script/WindowsTargetPlatform.WindowsTargetSettings");
}

UDLAudioUserSettings* UDLAudioUserSettings::GetAudioUserSettings()
{
	// The CDO holds the config values; it is loaded from GameUserSettings.ini at startup.
	return GetMutableDefault<UDLAudioUserSettings>();
}

void UDLAudioUserSettings::Apply(const UObject* WorldContext)
{
	if (UDLAudioSubsystem* Audio = UDLAudioSubsystem::Get(WorldContext))
	{
		Audio->ApplyUserVolumes(WorldContext);
	}
}

void UDLAudioUserSettings::ApplyAndSave(const UObject* WorldContext)
{
	Apply(WorldContext);
	SaveConfig();
}

void UDLAudioUserSettings::SetOutputDevice(const UObject* WorldContext, const FString& DeviceId)
{
	OutputDeviceId = DeviceId;
	// Empty id = system default. The completion delegate is optional.
	UAudioMixerBlueprintLibrary::SwapAudioOutputDevice(const_cast<UObject*>(WorldContext), DeviceId, FOnCompletedDeviceSwap());
	SaveConfig();
}

// ---- Dolby Atmos -----------------------------------------------------------------------------------------------

bool UDLAudioUserSettings::IsDolbyAtmosAvailable()
{
#if PLATFORM_WINDOWS
	return FModuleManager::Get().IsModuleLoaded(DLDolby::ModuleName);
#else
	return false;
#endif
}

bool UDLAudioUserSettings::IsDolbyAtmosActive(const UObject* WorldContext)
{
	const UWorld* World = (GEngine && WorldContext) ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	FAudioDeviceHandle Device = World ? World->GetAudioDevice() : (GEngine ? GEngine->GetMainAudioDevice() : FAudioDeviceHandle());
	if (!Device.IsValid())
	{
		return false;
	}
	const FAudioDevice::FAudioSpatializationInterfaceInfo Info = Device->GetCurrentSpatializationPluginInterfaceInfo();
	return Info.IsValid() && Info.PluginName == FName(DLDolby::PluginName);
}

bool UDLAudioUserSettings::SetDolbyAtmos(const UObject* WorldContext, bool bEnable)
{
	if (bEnable && !IsDolbyAtmosAvailable())
	{
		UE_LOG(LogTemp, Warning, TEXT("[DLAudio] Dolby Atmos requested but the DolbyAtmos plugin is not loaded"));
		bEnable = false;
	}
	bDolbyAtmos = bEnable;
	SaveConfig();

	// The engine picks the spatializer from this key when the audio device starts. Written to the per-user
	// Saved/Config/<Platform>/Engine.ini only; the project's DefaultEngine.ini keeps it empty (off).
	if (GConfig)
	{
		GConfig->SetString(DLDolby::WindowsSection, TEXT("SpatializationPlugin"), bEnable ? DLDolby::PluginName : TEXT(""), GEngineIni);
		GConfig->Flush(false, GEngineIni);
	}
	const bool bNeedsRestart = (IsDolbyAtmosActive(WorldContext) != bEnable);
	UE_LOG(LogTemp, Log, TEXT("[DLAudio] Dolby Atmos %s%s"), bEnable ? TEXT("on") : TEXT("off"), bNeedsRestart ? TEXT(" (restart to apply)") : TEXT(""));
	return bNeedsRestart;
}

// DL.Audio.DolbyAtmos        -> prints available / wanted / active
// DL.Audio.DolbyAtmos 0|1    -> same as the settings toggle (restart to apply)
static FAutoConsoleCommandWithWorldAndArgs GDLDolbyAtmosCmd(
	TEXT("DL.Audio.DolbyAtmos"),
	TEXT("Dolby Atmos spatial audio: no args = status, 1 = on, 0 = off (restart to apply)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLAudioUserSettings* S = UDLAudioUserSettings::GetAudioUserSettings();
		if (!S) { return; }
		if (Args.Num() > 0)
		{
			const bool bNeedsRestart = S->SetDolbyAtmos(World, Args[0].ToBool());
			UE_LOG(LogTemp, Display, TEXT("[DLAudio] Dolby Atmos set to %d%s"), S->bDolbyAtmos ? 1 : 0, bNeedsRestart ? TEXT(", restart the game") : TEXT(""));
		}
		UE_LOG(LogTemp, Display, TEXT("[DLAudio] Dolby Atmos: available=%d wanted=%d active=%d"),
			UDLAudioUserSettings::IsDolbyAtmosAvailable() ? 1 : 0, S->bDolbyAtmos ? 1 : 0, UDLAudioUserSettings::IsDolbyAtmosActive(World) ? 1 : 0);
	}));
