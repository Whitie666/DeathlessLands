// DeathlessLands - see header.

#include "Settings/DLSettingsSubsystem.h"
#include "Settings/DLGameUserSettings.h"
#include "Settings/DLUpscalerLibrary.h"
#include "Input/DLInputSettings.h"
#include "CoreGlobals.h"
#include "Misc/App.h"

bool UDLSettingsSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Dedicated server is -nullrhi: no graphics, no input.
	return !IsRunningDedicatedServer();
}

void UDLSettingsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Graphics settings set process-wide render CVars (AA, screen percentage, scalability, ray tracing): not in editor
	// PIE (it would change the editor's own viewport and stay after PIE) and not without a renderer (-nullrhi automation).
	// Standalone / -game runs have GIsEditor == false and still auto-detect and apply.
	if (!GIsEditor && FApp::CanEverRender())
	{
		// Game instance subsystems initialize inside UGameEngine::Init, before the PostEngineInit plugins (DLSS, FSR,
		// Streamline) can report support: probe and apply on the first engine tick instead.
		InitialApplyHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			InitialApplyHandle.Reset();
			DoInitialApply();
			return false; // once
		}));
	}

	// DeathlessInput.ini (keybinds + controller options) is loaded by UDLKeybindSubsystem per local player.
	UDLInputSettings::Get()->ReloadFromDisk();
}

void UDLSettingsSubsystem::DoInitialApply()
{
	UDLUpscalerLibrary::GetCapabilities(true);	// plugins are loaded by now (first tick after PostEngineInit)

	if (UDLGameUserSettings* Settings = UDLGameUserSettings::GetDLGameUserSettings())
	{
		if (Settings->NeedsAutoDetect())
		{
			Settings->AutoDetect();	// applies and saves
			bAutoDetectedThisLaunch = true;
		}
		else
		{
			Settings->ApplySettings(false);
		}
	}
}

void UDLSettingsSubsystem::Deinitialize()
{
	if (InitialApplyHandle.IsValid())
	{
		FTSTicker::RemoveTicker(InitialApplyHandle);
		InitialApplyHandle.Reset();
	}
	Super::Deinitialize();
}
