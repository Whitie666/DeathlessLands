// DeathlessLands - game user settings. See header.

#include "Settings/DLGameUserSettings.h"
#include "Settings/DLUpscalerLibrary.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"

// Game-side CVars that our own code reads (hero BP, WBP_RoyalFrame). Shown in the console with "dl.".
static TAutoConsoleVariable<int32> CVarDLHairQuality(
	TEXT("dl.Hair.Quality"), 1,
	TEXT("MetaHuman hair: 0 = cards for everyone, 1 = strands for the local hero within 6 m, 2 = strands for party within 8 m. Read by UDLHeroGroomComponent."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarDLUIBlur(
	TEXT("dl.UI.BackgroundBlur"), 1,
	TEXT("1 = big windows draw a background blur (costs a full-screen pass). Read by WBP_RoyalFrame."),
	ECVF_Default);

UDLGameUserSettings::UDLGameUserSettings()
{
}

UDLGameUserSettings* UDLGameUserSettings::GetDLGameUserSettings()
{
	return GEngine ? Cast<UDLGameUserSettings>(GEngine->GetGameUserSettings()) : nullptr;
}

void UDLGameUserSettings::SetToDefaults()
{
	Super::SetToDefaults();
	Preset = EDLGraphicsPreset::High;
	AntiAliasing = EDLAntiAliasing::TSR;
	UpscaleQuality = EDLUpscaleQuality::Native;
	Sharpening = 0.25f;
	FrameGeneration = EDLFrameGeneration::Off;
	LowLatency = EDLLowLatency::On;
	bMotionBlur = false;
	HairQuality = EDLHairQuality::StrandsSelf;
	bHardwareRayTracing = false;
	bUIBackgroundBlur = true;
	FieldOfView = 90.f;
	SDRGamma = 2.2f;
	MenuFrameRateLimit = 60.f;
	bHDREnabled = false;
	ResetHDRCalibration();
	// bAutoDetectDone is deliberately NOT reset: "Reset to defaults" must not re-run the benchmark.
}

void UDLGameUserSettings::ResetHDRCalibration()
{
	HDRPeakNits = 1000;
	HDRScenePaperWhiteNits = 200;
	HDRBlackLevelLog10 = -3.f;
	HDRUIBrightness = 1.0f;
}

void UDLGameUserSettings::ValidateSettings()
{
	Super::ValidateSettings();
	// Hand-edited ini values are clamped instead of trusted.
	Sharpening = FMath::Clamp(Sharpening, 0.f, 1.f);
	FieldOfView = FMath::Clamp(FieldOfView, 70.f, 110.f);
	SDRGamma = FMath::Clamp(SDRGamma, 1.8f, 2.6f);
	HDRPeakNits = FMath::Clamp(HDRPeakNits, 400, 4000);
	HDRScenePaperWhiteNits = FMath::Clamp(HDRScenePaperWhiteNits, 80, 500);
	HDRBlackLevelLog10 = FMath::Clamp(HDRBlackLevelLog10, -4.f, -1.f);
	HDRUIBrightness = FMath::Clamp(HDRUIBrightness, 0.6f, 1.6f);
}

// ----------------------------------------------------------------------------------------------
// Apply
// ----------------------------------------------------------------------------------------------

void UDLGameUserSettings::ApplyNonResolutionSettings()
{
	// Scalability groups, VSync, frame rate limit, HDR flag (engine part).
	Super::ApplyNonResolutionSettings();

	bRestartRequired = false;
	ApplyGraphicsExtras();
	ApplyDisplayExtras();
	ApplyHDR();

	OnSettingsApplied.Broadcast();
}

void UDLGameUserSettings::ApplyGraphicsExtras()
{
	// Saved choices may not fit this PC any more (GPU swap, plugin removed). Sanitize copies only: the saved choice
	// stays as the player set it, so a DLSS/FSR pick survives an apply that runs before the vendor plugins report
	// support (and comes back when the plugin is installed again).
	EDLAntiAliasing AA = AntiAliasing;
	EDLUpscaleQuality UQ = UpscaleQuality;
	EDLFrameGeneration FG = FrameGeneration;
	EDLLowLatency LL = LowLatency;
	UDLUpscalerLibrary::SanitizeForCapabilities(AA, UQ, FG, LL);

	// NVIDIA requires Reflex while DLSS Frame Generation runs; AMD recommends Anti-Lag 2 with FSR FG.
	if (FG != EDLFrameGeneration::Off && LL == EDLLowLatency::Off)
	{
		LL = EDLLowLatency::On;
		UDLUpscalerLibrary::SanitizeForCapabilities(AA, UQ, FG, LL);
	}

	// The engine's 3D resolution scale (prototype menu slider) is kept wherever no upscaler step sets the percentage.
	float ScaleNormalized = 1.f, ScaleValue = 100.f, ScaleMin = 0.f, ScaleMax = 100.f;
	GetResolutionScaleInformationEx(ScaleNormalized, ScaleValue, ScaleMin, ScaleMax);
	// R6 leftovers: the engine applies saved settings once during its own init, before PostEngineInit. The vendor
	// plugins log an error when touched that early, so the upscaler part waits for UDLSettingsSubsystem's first-tick apply.
	if (UDLUpscalerLibrary::ArePluginsReady())
	{
		UDLUpscalerLibrary::ApplyAntiAliasing(GEngine ? GEngine->GameViewport : nullptr, AA, UQ, Sharpening, ScaleValue);
		bRestartRequired |= UDLUpscalerLibrary::ApplyFrameGeneration(AA, FG);
		UDLUpscalerLibrary::ApplyLowLatency(LL);
	}

	// Motion blur: off = 0; on = the value the post-process scalability tier would use.
	static const int32 MotionBlurByTier[] = { 0, 2, 3, 4 };
	const int32 PPTier = FMath::Clamp(ScalabilityQuality.PostProcessQuality, 0, 3);
	UDLUpscalerLibrary::SetCVarInt(TEXT("r.MotionBlurQuality"), bMotionBlur ? MotionBlurByTier[PPTier] : 0);

	// Hardware ray tracing (Lumen HW RT) only where the GPU can; needs r.RayTracing.EnableOnDemand=1
	// in DefaultEngine.ini to toggle without a restart (see README "Verify on the PC").
	const bool bHWRT = bHardwareRayTracing && UDLUpscalerLibrary::GetCapabilities().bHardwareRayTracing;
	UDLUpscalerLibrary::SetCVarInt(TEXT("r.Lumen.HardwareRayTracing"), bHWRT ? 1 : 0);
	if (IConsoleVariable* RTEnable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.RayTracing.Enable")))
	{
		if (RTEnable->GetInt() != (bHWRT ? 1 : 0))
		{
			const bool bOnDemand = UDLUpscalerLibrary::CVarExists(TEXT("r.RayTracing.EnableOnDemand"))
				&& IConsoleManager::Get().FindConsoleVariable(TEXT("r.RayTracing.EnableOnDemand"))->GetInt() != 0;
			if (bOnDemand) { RTEnable->Set(bHWRT ? 1 : 0, ECVF_SetByGameSetting); }
			else { bRestartRequired = true; }
		}
	}

	CVarDLHairQuality->Set(static_cast<int32>(HairQuality), ECVF_SetByGameSetting);
	CVarDLUIBlur->Set(bUIBackgroundBlur ? 1 : 0, ECVF_SetByGameSetting);
}

void UDLGameUserSettings::ApplyDisplayExtras()
{
	if (GEngine)
	{
		GEngine->DisplayGamma = SDRGamma;	// SDR brightness/gamma slider; ignored by the HDR output path
	}
	// FieldOfView is read by ADLHeroCharacter::ApplyUserSettings (DLUserSettings::GetFieldOfView forwards here; no CVar needed).
}

bool UDLGameUserSettings::IsHDRSupported() const
{
	return SupportsHDRDisplayOutput();
}

void UDLGameUserSettings::ApplyHDR()
{
	const bool bUseHDR = bHDREnabled && IsHDRSupported();

	// Engine switch: picks the ACES 1000 or 2000 nit output device and saves bUseHDRDisplayOutput.
	EnableHDRDisplayOutput(bUseHDR, HDRPeakNits >= 1500 ? 2000 : 1000);

	if (!bUseHDR)
	{
		return;
	}

	// Calibration values. All four CVars exist in UE 5.4+ (checked 4 Dec 2026); confirm in 5.8 with "?".
	UDLUpscalerLibrary::SetCVarFloat(TEXT("r.HDR.Display.MaxLuminance"), static_cast<float>(HDRPeakNits));
	// Paper white = 100 % reflectance. Mid luminance is the nits of 18 % grey, so 0.18 x paper white.
	UDLUpscalerLibrary::SetCVarFloat(TEXT("r.HDR.Display.MidLuminance"), HDRScenePaperWhiteNits * 0.18f);
	UDLUpscalerLibrary::SetCVarFloat(TEXT("r.HDR.Display.MinLuminanceLog10"), HDRBlackLevelLog10);

	// UI is composited separately (GUIDE 3.10), its white sits at paper white, scaled by the UI slider.
	UDLUpscalerLibrary::SetCVarInt(TEXT("r.HDR.UI.CompositeMode"), 1);
	UDLUpscalerLibrary::SetCVarFloat(TEXT("r.HDR.UI.Luminance"), static_cast<float>(HDRScenePaperWhiteNits));
	UDLUpscalerLibrary::SetCVarFloat(TEXT("r.HDR.UI.Level"), HDRUIBrightness);
}

// ----------------------------------------------------------------------------------------------
// Presets
// ----------------------------------------------------------------------------------------------

static EDLHairQuality HairForPreset(EDLGraphicsPreset P)
{
	switch (P)
	{
	case EDLGraphicsPreset::Low:
	case EDLGraphicsPreset::Medium:	return EDLHairQuality::Cards;
	case EDLGraphicsPreset::High:	return EDLHairQuality::StrandsSelf;
	case EDLGraphicsPreset::Epic:	return EDLHairQuality::StrandsParty;
	default:						return EDLHairQuality::StrandsSelf;
	}
}

void UDLGameUserSettings::ApplyPreset(EDLGraphicsPreset NewPreset)
{
	if (NewPreset == EDLGraphicsPreset::Custom)
	{
		return;
	}
	const int32 Level = static_cast<int32>(NewPreset);	// Low 0 .. Epic 3, matches DefaultScalability tiers
	SetOverallScalabilityLevel(Level);

	UDLUpscalerLibrary::PickDefaultsForPreset(NewPreset, AntiAliasing, UpscaleQuality);
	HairQuality = HairForPreset(NewPreset);
	bUIBackgroundBlur = Level >= 2;	// main-menu README §4: blur only on High/Epic
	bHardwareRayTracing = NewPreset == EDLGraphicsPreset::Epic && UDLUpscalerLibrary::GetCapabilities().bHardwareRayTracing;
	FrameGeneration = EDLFrameGeneration::Off;	// never turned on by a preset

	Preset = NewPreset;
}

bool UDLGameUserSettings::MatchesPreset(EDLGraphicsPreset P) const
{
	if (P == EDLGraphicsPreset::Custom)
	{
		return false;
	}
	const int32 Level = static_cast<int32>(P);
	if (GetOverallScalabilityLevel() != Level)
	{
		return false;
	}
	EDLAntiAliasing Method; EDLUpscaleQuality Quality;
	UDLUpscalerLibrary::PickDefaultsForPreset(P, Method, Quality);
	return Method == AntiAliasing && Quality == UpscaleQuality && HairQuality == HairForPreset(P) && bUIBackgroundBlur == (Level >= 2);
}

void UDLGameUserSettings::RefreshPresetLabel()
{
	for (EDLGraphicsPreset P : { EDLGraphicsPreset::Low, EDLGraphicsPreset::Medium, EDLGraphicsPreset::High, EDLGraphicsPreset::Epic })
	{
		if (MatchesPreset(P))
		{
			Preset = P;
			return;
		}
	}
	Preset = EDLGraphicsPreset::Custom;
}

EDLGraphicsPreset UDLGameUserSettings::AutoDetect()
{
	// Engine CPU/GPU benchmark (about 1-2 s, run behind the "Preparing shaders" screen on first launch).
	RunHardwareBenchmark();
	ApplyHardwareBenchmarkResults();	// fills ScalabilityQuality

	int32 Level = GetOverallScalabilityLevel();
	if (Level < 0)
	{
		Level = ScalabilityQuality.GetMinQualityLevel();	// mixed result: be conservative
	}
	const EDLGraphicsPreset Detected = static_cast<EDLGraphicsPreset>(FMath::Clamp(Level, 0, 3));
	ApplyPreset(Detected);

	bAutoDetectDone = true;
	ApplySettings(false);
	SaveSettings();
	return Detected;
}

// ----------------------------------------------------------------------------------------------
// Menu frame cap
// ----------------------------------------------------------------------------------------------

void UDLGameUserSettings::EnterMenuFrameCap()
{
	if (bInMenuCap)
	{
		return;
	}
	bInMenuCap = true;
	SavedFrameRateLimit = GetFrameRateLimit();
	// Runtime only, not saved: GEngine->SetMaxFPS leaves the player's saved limit alone.
	if (GEngine && MenuFrameRateLimit > 0.f)
	{
		GEngine->SetMaxFPS(MenuFrameRateLimit);
	}
}

void UDLGameUserSettings::LeaveMenuFrameCap()
{
	if (!bInMenuCap)
	{
		return;
	}
	bInMenuCap = false;
	if (GEngine)
	{
		GEngine->SetMaxFPS(SavedFrameRateLimit);	// 0 = unlimited
	}
}
