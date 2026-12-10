// DeathlessLands - one place that talks to TSR, NVIDIA DLSS (Streamline) and AMD FSR.
// Prepared 4 Dec 2026 (cloud, PC off). Verified against public docs that day:
//   NVIDIA DLSS 4.5 UE plugin 8.9.0 for UE 5.8 (2026-10-16, Streamline 2.14.16)
//   AMD FSR UE plugin 4.1.2 (2026-11-16, FSR 4.1.2 upscaling, FSR FG 4.0.2)
// NVIDIA class/enum names (UDLSSLibrary, UDLSSMode, UStreamlineLibraryDLSSG, UStreamlineLibraryReflex)
// come from earlier plugin versions and are NOT on NVIDIA's public page: open the plugin's
// Public/*.h after install and fix any rename (see README "Verify on the PC").
//
// If a plugin is missing, DL_WITH_DLSS / DL_WITH_STREAMLINE are 0 (set by Build.cs) and those
// options are simply greyed out. FSR is driven only by console variables, so it needs no link.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DLSettingsTypes.h"
#include "DLUpscalerLibrary.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLUpscalerLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Probe the GPU and plugins. Cheap after the first call (cached). */
	UFUNCTION(BlueprintCallable, Category = "DL|Graphics")
	static FDLGraphicsCapabilities GetCapabilities(bool bForceRefresh = false);

	/** R6 leftovers: true once the engine has finished PostEngineInit. The DLSS / Streamline plugins log an error
	 *  ("called before PostEngineInit") when they are asked anything earlier, so callers skip vendor work until then. */
	static bool ArePluginsReady();
	/** True for -RenderOffscreen / -nullrhi / commandlet runs: no swap chain, so frame generation stays off (FSR FI crashes on check(ViewportRHI)). */
	static bool IsOffscreenRun();

	/** Apply the AA/upscaler choice. Disables the other vendors first, so only one temporal upscaler runs.
	 *  NativeScreenPct: the engine's 3D resolution scale, used where no upscaler sets its own (Off/FXAA/TAA, Native). */
	static void ApplyAntiAliasing(const UObject* WorldContext, EDLAntiAliasing Method, EDLUpscaleQuality Quality, float Sharpening01, float NativeScreenPct = 100.f);

	/** Frame generation. Returns true if a restart is needed for it to take effect (FSR swap chain). */
	static bool ApplyFrameGeneration(EDLAntiAliasing Method, EDLFrameGeneration FrameGen);

	/** Reflex (NVIDIA) or Anti-Lag 2 (AMD). */
	static void ApplyLowLatency(EDLLowLatency Mode);

	/** Screen percentage used by TSR for each quality step (DLSS and FSR pick their own). */
	static float ScreenPercentageFor(EDLUpscaleQuality Quality);

	/** Best AA for a preset on this machine (vendor upscaler where it exists, TSR otherwise). */
	static void PickDefaultsForPreset(EDLGraphicsPreset Preset, EDLAntiAliasing& OutMethod, EDLUpscaleQuality& OutQuality);

	/** Clamp a saved choice to what this PC supports (for example DLSS saved, then GPU swapped to AMD). */
	static void SanitizeForCapabilities(EDLAntiAliasing& InOutMethod, EDLUpscaleQuality& InOutQuality, EDLFrameGeneration& InOutFrameGen, EDLLowLatency& InOutLatency);

	/** Helpers. Setting a CVar that does not exist logs once and does nothing. */
	static void SetCVarInt(const TCHAR* Name, int32 Value);
	static void SetCVarFloat(const TCHAR* Name, float Value);
	static bool CVarExists(const TCHAR* Name);
};
