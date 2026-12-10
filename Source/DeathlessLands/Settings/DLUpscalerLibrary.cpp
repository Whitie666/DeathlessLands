// DeathlessLands - see header for versions and what to verify.

#include "Settings/DLUpscalerLibrary.h"
#include "HAL/IConsoleManager.h"
#include "RHI.h"
#include "RHIGlobals.h"
#include "Engine/World.h"
#include "Misc/ConfigCacheIni.h"	// g3: [DeathlessLands.Graphics] AntiLag2CVar
#include "Misc/CoreDelegates.h"		// R6 leftovers: OnPostEngineInit
#include "CoreGlobals.h"			// GIsRunning
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/App.h"

#if DL_WITH_DLSS
#include "DLSSLibrary.h"				// UDLSSLibrary, UDLSSMode (module DLSSBlueprint)
#endif
#if DL_WITH_STREAMLINE
#include "StreamlineLibraryDLSSG.h"		// UStreamlineLibraryDLSSG, EStreamlineDLSSGMode (module StreamlineBlueprint)
#include "StreamlineLibraryReflex.h"	// UStreamlineLibraryReflex, EStreamlineReflexMode
#endif

DEFINE_LOG_CATEGORY_STATIC(LogDLGraphics, Log, All);

namespace DLUpscaler
{
	// AMD FSR plugin 4.1.2 CVars (GPUOpen UE-FSR guide, Nov 2026).
	static const TCHAR* FSR_Enabled		= TEXT("r.FidelityFX.FSR.Enabled");
	static const TCHAR* FSR_QualityMode	= TEXT("r.FidelityFX.FSR.QualityMode");	// 0 Native AA, 1 Q, 2 B, 3 P, 4 UP
	static const TCHAR* FSR_Sharpness	= TEXT("r.FidelityFX.FSR.Sharpness");		// 0..1 (RCAS)
	static const TCHAR* FSR_FI_Enabled	= TEXT("r.FidelityFX.FI.Enabled");

	// NVIDIA fallbacks if the Blueprint library is not linked. Names from older DLSS plugins, verify with "?".
	static const TCHAR* DLSS_Enable		= TEXT("r.NGX.DLSS.Enable");
	static const TCHAR* DLAA_Enable		= TEXT("r.NGX.DLAA.Enable");

	// AMD Anti-Lag 2 is a separate UE plugin (2.0.6). Its CVar is not documented on the public page:
	// open the plugin after install, find its enable CVar, and put it here. Empty = option hidden.
	static const TCHAR* AntiLag2_Enable	= TEXT("");

	// g3 (R5): the Anti-Lag 2 enable CVar is found at runtime instead of being hard-coded:
	//   1. [DeathlessLands.Graphics] AntiLag2CVar=<name> in DefaultGame.ini (set it once the name is known on the PC),
	//   2. known candidate names,
	//   3. any console variable whose name contains "AntiLag2" and ends in ".Enabled" / ".Enable".
	// Empty result = option hidden (same as before). Searched again until found (the plugin may register late).
	static FString GAntiLag2CVarName;
	static const TCHAR* FindAntiLag2CVar()
	{
		if (!GAntiLag2CVarName.IsEmpty())
		{
			return *GAntiLag2CVarName;
		}
		IConsoleManager& CM = IConsoleManager::Get();
		FString FromIni;
		if (GConfig && GConfig->GetString(TEXT("DeathlessLands.Graphics"), TEXT("AntiLag2CVar"), FromIni, GGameIni) && !FromIni.IsEmpty()
			&& CM.FindConsoleVariable(*FromIni))
		{
			GAntiLag2CVarName = FromIni;
			return *GAntiLag2CVarName;
		}
		static const TCHAR* Candidates[] = { TEXT("r.AntiLag2.Enabled"), TEXT("r.AntiLag2.Enable"), TEXT("r.AMD.AntiLag2.Enabled"),
			TEXT("r.FidelityFX.AntiLag2.Enabled"), TEXT("r.FidelityFX.AntiLag2.Enable"), TEXT("t.AntiLag2.Enabled") };
		for (const TCHAR* Candidate : Candidates)
		{
			if (CM.FindConsoleVariable(Candidate))
			{
				GAntiLag2CVarName = Candidate;
				return *GAntiLag2CVarName;
			}
		}
		FString Found;
		CM.ForEachConsoleObjectThatContains(FConsoleObjectVisitor::CreateLambda([&Found](const TCHAR* Name, IConsoleObject* Obj)
		{
			const FString N(Name);
			if (Found.IsEmpty() && Obj && Obj->AsVariable() && (N.EndsWith(TEXT(".Enabled")) || N.EndsWith(TEXT(".Enable"))))
			{
				Found = N;
			}
		}), TEXT("AntiLag2"));
		GAntiLag2CVarName = Found;
		return GAntiLag2CVarName.IsEmpty() ? AntiLag2_Enable : *GAntiLag2CVarName;
	}

	// Engine.
	static const TCHAR* AAMethod		= TEXT("r.AntiAliasingMethod");		// 0 off, 1 FXAA, 2 TAA, 3 MSAA, 4 TSR
	static const TCHAR* ScreenPct		= TEXT("r.ScreenPercentage");
	static const TCHAR* TemporalUpsample = TEXT("r.TemporalAA.Upsampling");
	static const TCHAR* TonemapSharpen	= TEXT("r.Tonemapper.Sharpen");

	static FDLGraphicsCapabilities GCaps;
	static bool bCapsValid = false;
	static EDLAntiAliasing LastFrameGenOwner = EDLAntiAliasing::Off;	// which vendor's FG is live this session

	// R6 leftovers: set by OnPostEngineInit (registered when this module loads, which is before PostEngineInit).
	static bool bPostEngineInitDone = false;
	struct FPostEngineInitWatch
	{
		FPostEngineInitWatch() { FCoreDelegates::OnPostEngineInit.AddStatic([]() { bPostEngineInitDone = true; }); }
	};
	static FPostEngineInitWatch GPostEngineInitWatch;
}

using namespace DLUpscaler;

// ----------------------------------------------------------------------------------------------
// CVar helpers
// ----------------------------------------------------------------------------------------------

bool UDLUpscalerLibrary::CVarExists(const TCHAR* Name)
{
	return Name && *Name && IConsoleManager::Get().FindConsoleVariable(Name) != nullptr;
}

void UDLUpscalerLibrary::SetCVarInt(const TCHAR* Name, int32 Value)
{
	if (IConsoleVariable* CVar = (Name && *Name) ? IConsoleManager::Get().FindConsoleVariable(Name) : nullptr)
	{
		// PerfP1: ECVF_SetByGameOverride. SetByGameSetting lost to DefaultEngine.ini (SetByProjectSetting), so the AA picker,
		// FSR options and sharpening were ignored ("lower priority" warnings in the 5 Dec play log). The console still wins.
		CVar->Set(Value, ECVF_SetByGameOverride);
	}
	else if (Name && *Name)
	{
		UE_LOG(LogDLGraphics, Verbose, TEXT("CVar %s not found (plugin missing or renamed)"), Name);
	}
}

void UDLUpscalerLibrary::SetCVarFloat(const TCHAR* Name, float Value)
{
	if (IConsoleVariable* CVar = (Name && *Name) ? IConsoleManager::Get().FindConsoleVariable(Name) : nullptr)
	{
		CVar->Set(Value, ECVF_SetByGameOverride);	// PerfP1: see SetCVarInt
	}
}

// ----------------------------------------------------------------------------------------------
// Capabilities
// ----------------------------------------------------------------------------------------------

bool UDLUpscalerLibrary::ArePluginsReady()
{
	return bPostEngineInitDone || GIsRunning;
}

bool UDLUpscalerLibrary::IsOffscreenRun()
{
	static const bool bOffscreen = FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"))
		|| FParse::Param(FCommandLine::Get(), TEXT("nullrhi")) || IsRunningCommandlet() || !FApp::CanEverRender();
	return bOffscreen;
}

FDLGraphicsCapabilities UDLUpscalerLibrary::GetCapabilities(bool bForceRefresh)
{
	if (bCapsValid && !bForceRefresh)
	{
		return GCaps;
	}
	const bool bVendorReady = ArePluginsReady();	// R6 leftovers: no DLSS / Streamline query before PostEngineInit

	FDLGraphicsCapabilities C;
	switch (GRHIVendorId)
	{
	case 0x10DE: C.Vendor = EDLGPUVendor::NVIDIA; break;
	case 0x1002: C.Vendor = EDLGPUVendor::AMD; break;
	case 0x8086: C.Vendor = EDLGPUVendor::Intel; break;
	default:     C.Vendor = EDLGPUVendor::Unknown; break;
	}
	C.GPUName = GRHIAdapterName;
	C.bDX12 = RHIGetInterfaceType() == ERHIInterfaceType::D3D12;
	C.bHardwareRayTracing = GRHISupportsRayTracing;

#if DL_WITH_DLSS
	C.bDLSS = bVendorReady && UDLSSLibrary::IsDLSSSupported();
	C.bDLAA = C.bDLSS && UDLSSLibrary::IsDLSSModeSupported(UDLSSMode::DLAA);
#else
	C.bDLSS = CVarExists(DLSS_Enable);
	C.bDLAA = CVarExists(DLAA_Enable);
#endif

#if DL_WITH_STREAMLINE
	C.bDLSSFrameGen = bVendorReady && UStreamlineLibraryDLSSG::IsDLSSGSupported();
	if (C.bDLSSFrameGen)
	{
		C.DLSSMaxFrameGenMultiplier = 2;
		const TArray<EStreamlineDLSSGMode> Modes = UStreamlineLibraryDLSSG::GetSupportedDLSSGModes();
		if (Modes.Contains(EStreamlineDLSSGMode::On3X)) { C.DLSSMaxFrameGenMultiplier = 3; }
		if (Modes.Contains(EStreamlineDLSSGMode::On4X)) { C.DLSSMaxFrameGenMultiplier = 4; }	// RTX 50 / Blackwell
	}
	C.bReflex = bVendorReady && UStreamlineLibraryReflex::IsReflexSupported();
#endif

	// FSR 4.1.2: DX12 only. The plugin itself picks ML FSR 4 (RX 9000/7000/6000, Ryzen AI)
	// or analytical FSR 3.1.6 (everything else, NVIDIA and Intel included).
	C.bFSR = C.bDX12 && CVarExists(FSR_Enabled);
	C.bFSRFrameGen = C.bFSR && CVarExists(FSR_FI_Enabled);
	if (IsOffscreenRun())
	{
		// R6 leftovers: shot/test runs with -RenderOffscreen have no viewport; FSR frame interpolation
		// asserts check(ViewportRHI) (FFXFrameInterpolation.cpp:1256). No frame generation there.
		C.bFSRFrameGen = false;
		C.bDLSSFrameGen = false;
	}
	C.bAntiLag2 = C.Vendor == EDLGPUVendor::AMD && CVarExists(FindAntiLag2CVar());	// g3: was the empty AntiLag2_Enable stub
	C.bHDRDisplay = GRHISupportsHDROutput;	// g3 (R5): was never filled

	GCaps = C;
	bCapsValid = bVendorReady;	// an early probe is not cached: the first call after PostEngineInit asks the plugins
	UE_LOG(LogDLGraphics, Log, TEXT("GPU %s | DX12 %d | DLSS %d DLAA %d FG x%d Reflex %d | FSR %d FSR-FG %d AntiLag2 %d | HWRT %d"),
		*C.GPUName, C.bDX12, C.bDLSS, C.bDLAA, C.DLSSMaxFrameGenMultiplier, C.bReflex, C.bFSR, C.bFSRFrameGen, C.bAntiLag2, C.bHardwareRayTracing);
	return GCaps;
}

// ----------------------------------------------------------------------------------------------
// Anti-aliasing / upscaling
// ----------------------------------------------------------------------------------------------

float UDLUpscalerLibrary::ScreenPercentageFor(EDLUpscaleQuality Quality)
{
	// Same ratios DLSS/FSR use, so switching method keeps the same performance class.
	switch (Quality)
	{
	case EDLUpscaleQuality::Native:				return 100.f;
	case EDLUpscaleQuality::Quality:			return 66.7f;	// 1.5x
	case EDLUpscaleQuality::Balanced:			return 58.8f;	// 1.7x
	case EDLUpscaleQuality::Performance:		return 50.f;	// 2.0x
	case EDLUpscaleQuality::UltraPerformance:	return 33.3f;	// 3.0x
	}
	return 100.f;
}

static void DisableDLSS(const UObject* WorldContext)
{
#if DL_WITH_DLSS
	UDLSSLibrary::SetDLSSMode(const_cast<UObject*>(WorldContext), UDLSSMode::Off);
#else
	UDLUpscalerLibrary::SetCVarInt(DLSS_Enable, 0);
	UDLUpscalerLibrary::SetCVarInt(DLAA_Enable, 0);
#endif
}

static void DisableFSR()
{
	UDLUpscalerLibrary::SetCVarInt(FSR_Enabled, 0);
	UDLUpscalerLibrary::SetCVarFloat(FSR_Sharpness, 0.f);
}

void UDLUpscalerLibrary::ApplyAntiAliasing(const UObject* WorldContext, EDLAntiAliasing Method, EDLUpscaleQuality Quality, float Sharpening01, float NativeScreenPct)
{
	const FDLGraphicsCapabilities Caps = GetCapabilities();
	EDLFrameGeneration DummyFG = EDLFrameGeneration::Off;
	EDLLowLatency DummyLL = EDLLowLatency::Off;
	SanitizeForCapabilities(Method, Quality, DummyFG, DummyLL);
	Sharpening01 = FMath::Clamp(Sharpening01, 0.f, 1.f);
	// Without an upscaler step the player's 3D resolution scale (prototype menu slider) decides, not a hard 100.
	NativeScreenPct = NativeScreenPct >= 10.f ? FMath::Min(NativeScreenPct, 100.f) : 100.f;
	const float TemporalScreenPct = Quality == EDLUpscaleQuality::Native ? NativeScreenPct : ScreenPercentageFor(Quality);

	// Only one temporal upscaler at a time (both vendors require this).
	if (Method != EDLAntiAliasing::DLSS) { DisableDLSS(WorldContext); }
	if (Method != EDLAntiAliasing::FSR)  { DisableFSR(); }

	switch (Method)
	{
	case EDLAntiAliasing::Off:
		SetCVarInt(AAMethod, 0);
		SetCVarFloat(ScreenPct, NativeScreenPct);
		SetCVarFloat(TonemapSharpen, Sharpening01 * 2.f);
		break;

	case EDLAntiAliasing::FXAA:
		SetCVarInt(AAMethod, 1);
		SetCVarFloat(ScreenPct, NativeScreenPct);
		SetCVarFloat(TonemapSharpen, Sharpening01 * 2.f);
		break;

	case EDLAntiAliasing::TAA:
		SetCVarInt(AAMethod, 2);
		SetCVarFloat(ScreenPct, NativeScreenPct);
		SetCVarFloat(TonemapSharpen, Sharpening01 * 2.f);	// TAA blur benefits most from this
		break;

	case EDLAntiAliasing::TSR:
		SetCVarInt(AAMethod, 4);
		SetCVarInt(TemporalUpsample, 1);
		SetCVarFloat(ScreenPct, TemporalScreenPct);
		SetCVarFloat(TonemapSharpen, Sharpening01 * 2.f);
		break;

	case EDLAntiAliasing::DLSS:
	{
		// DLSS replaces the engine's temporal upscaler; the AA method must stay temporal.
		SetCVarInt(AAMethod, 4);
		SetCVarInt(TemporalUpsample, 1);
#if DL_WITH_DLSS
		UDLSSMode Mode = UDLSSMode::Quality;
		switch (Quality)
		{
		case EDLUpscaleQuality::Native:				Mode = UDLSSMode::DLAA; break;
		case EDLUpscaleQuality::Quality:			Mode = UDLSSMode::Quality; break;
		case EDLUpscaleQuality::Balanced:			Mode = UDLSSMode::Balanced; break;
		case EDLUpscaleQuality::Performance:		Mode = UDLSSMode::Performance; break;
		case EDLUpscaleQuality::UltraPerformance:	Mode = UDLSSMode::UltraPerformance; break;
		}
		UDLSSLibrary::SetDLSSMode(const_cast<UObject*>(WorldContext), Mode);	// also sets screen percentage
#else
		const bool bDLAA = Quality == EDLUpscaleQuality::Native;
		SetCVarInt(DLAA_Enable, bDLAA ? 1 : 0);
		SetCVarInt(DLSS_Enable, bDLAA ? 0 : 1);
		SetCVarFloat(ScreenPct, TemporalScreenPct);
#endif
		// DLSS 4.5 has no built-in sharpener: use the engine tonemapper sharpen.
		SetCVarFloat(TonemapSharpen, Sharpening01 * 2.f);
		break;
	}

	case EDLAntiAliasing::FSR:
	{
		// Plugin guide: AA method TSR + temporal upsampling on, then enable FSR.
		SetCVarInt(AAMethod, 4);
		SetCVarInt(TemporalUpsample, 1);
		int32 QualityMode = 1;
		switch (Quality)
		{
		case EDLUpscaleQuality::Native:				QualityMode = 0; break;
		case EDLUpscaleQuality::Quality:			QualityMode = 1; break;
		case EDLUpscaleQuality::Balanced:			QualityMode = 2; break;
		case EDLUpscaleQuality::Performance:		QualityMode = 3; break;
		case EDLUpscaleQuality::UltraPerformance:	QualityMode = 4; break;
		}
		SetCVarInt(FSR_QualityMode, QualityMode);	// overrides r.ScreenPercentage
		SetCVarInt(FSR_Enabled, 1);
		// FSR has its own RCAS sharpener; turn the tonemapper one off so it is not applied twice.
		SetCVarFloat(FSR_Sharpness, Sharpening01);
		SetCVarFloat(TonemapSharpen, 0.f);
		break;
	}
	}
}

// ----------------------------------------------------------------------------------------------
// Frame generation and latency
// ----------------------------------------------------------------------------------------------

bool UDLUpscalerLibrary::ApplyFrameGeneration(EDLAntiAliasing Method, EDLFrameGeneration FrameGen)
{
	const FDLGraphicsCapabilities Caps = GetCapabilities();
	bool bNeedsRestart = false;

	const bool bWantDLSSG = Method == EDLAntiAliasing::DLSS && FrameGen != EDLFrameGeneration::Off && Caps.bDLSSFrameGen;
	const bool bWantFSRFG = Method == EDLAntiAliasing::FSR && FrameGen != EDLFrameGeneration::Off && Caps.bFSRFrameGen;
	if (IsOffscreenRun())
	{
		SetCVarInt(FSR_FI_Enabled, 0);	// also covers a saved FG choice from a normal session
	}

#if DL_WITH_STREAMLINE
	EStreamlineDLSSGMode Mode = EStreamlineDLSSGMode::Off;
	if (bWantDLSSG)
	{
		const int32 Mult = FMath::Min(FrameGen == EDLFrameGeneration::X4 ? 4 : FrameGen == EDLFrameGeneration::X3 ? 3 : 2, Caps.DLSSMaxFrameGenMultiplier);
		Mode = Mult >= 4 ? EStreamlineDLSSGMode::On4X : Mult == 3 ? EStreamlineDLSSGMode::On3X : EStreamlineDLSSGMode::On2X;
	}
	UStreamlineLibraryDLSSG::SetDLSSGMode(Mode);
#endif

	SetCVarInt(FSR_FI_Enabled, bWantFSRFG ? 1 : 0);

	// Only one frame-interpolation technology per process (AMD guide). Switching vendor = restart.
	const EDLAntiAliasing NewOwner = bWantDLSSG ? EDLAntiAliasing::DLSS : bWantFSRFG ? EDLAntiAliasing::FSR : EDLAntiAliasing::Off;
	if (NewOwner != EDLAntiAliasing::Off)
	{
		if (LastFrameGenOwner != EDLAntiAliasing::Off && LastFrameGenOwner != NewOwner)
		{
			bNeedsRestart = true;
		}
		LastFrameGenOwner = NewOwner;
	}
	return bNeedsRestart;
}

void UDLUpscalerLibrary::ApplyLowLatency(EDLLowLatency Mode)
{
	const FDLGraphicsCapabilities Caps = GetCapabilities();
#if DL_WITH_STREAMLINE
	if (Caps.bReflex)
	{
		UStreamlineLibraryReflex::SetReflexMode(
			Mode == EDLLowLatency::Off ? EStreamlineReflexMode::Off :
			Mode == EDLLowLatency::Boost ? EStreamlineReflexMode::Boost : EStreamlineReflexMode::Enabled);
	}
#endif
	if (Caps.bAntiLag2)
	{
		SetCVarInt(FindAntiLag2CVar(), Mode == EDLLowLatency::Off ? 0 : 1);	// g3: found at runtime
	}
}

// ----------------------------------------------------------------------------------------------
// Presets and sanitizing
// ----------------------------------------------------------------------------------------------

void UDLUpscalerLibrary::PickDefaultsForPreset(EDLGraphicsPreset Preset, EDLAntiAliasing& OutMethod, EDLUpscaleQuality& OutQuality)
{
	const FDLGraphicsCapabilities Caps = GetCapabilities();
	// Vendor upscaler first: DLSS on NVIDIA RTX, FSR on AMD (ML FSR 4 on RX 6000+), TSR otherwise.
	EDLAntiAliasing Vendor = EDLAntiAliasing::TSR;
	if (Caps.Vendor == EDLGPUVendor::NVIDIA && Caps.bDLSS)	{ Vendor = EDLAntiAliasing::DLSS; }
	else if (Caps.Vendor == EDLGPUVendor::AMD && Caps.bFSR)	{ Vendor = EDLAntiAliasing::FSR; }

	switch (Preset)
	{
	// Tier table (starting-area/PCG_AND_PERFORMANCE.md): Low and Medium rely on an upscaler,
	// High targets 60 fps native (GUIDE 3.1), Epic uses DLAA / FSR Native AA where available.
	case EDLGraphicsPreset::Low:	OutMethod = Vendor; OutQuality = EDLUpscaleQuality::Performance; break;
	case EDLGraphicsPreset::Medium:	OutMethod = Vendor; OutQuality = EDLUpscaleQuality::Balanced; break;
	case EDLGraphicsPreset::High:	OutMethod = EDLAntiAliasing::TSR; OutQuality = EDLUpscaleQuality::Native; break;
	case EDLGraphicsPreset::Epic:
		OutMethod = (Vendor == EDLAntiAliasing::DLSS && Caps.bDLAA) || Vendor == EDLAntiAliasing::FSR ? Vendor : EDLAntiAliasing::TSR;
		OutQuality = EDLUpscaleQuality::Native;
		break;
	default: break;	// Custom: leave as is
	}
}

void UDLUpscalerLibrary::SanitizeForCapabilities(EDLAntiAliasing& InOutMethod, EDLUpscaleQuality& InOutQuality, EDLFrameGeneration& InOutFrameGen, EDLLowLatency& InOutLatency)
{
	const FDLGraphicsCapabilities Caps = GetCapabilities();

	if (InOutMethod == EDLAntiAliasing::DLSS && !Caps.bDLSS) { InOutMethod = EDLAntiAliasing::TSR; }
	if (InOutMethod == EDLAntiAliasing::FSR && !Caps.bFSR)   { InOutMethod = EDLAntiAliasing::TSR; }
	if (InOutMethod == EDLAntiAliasing::DLSS && InOutQuality == EDLUpscaleQuality::Native && !Caps.bDLAA)
	{
		InOutQuality = EDLUpscaleQuality::Quality;
	}

	const bool bFGAllowed = (InOutMethod == EDLAntiAliasing::DLSS && Caps.bDLSSFrameGen) || (InOutMethod == EDLAntiAliasing::FSR && Caps.bFSRFrameGen);
	if (!bFGAllowed) { InOutFrameGen = EDLFrameGeneration::Off; }
	if (InOutMethod == EDLAntiAliasing::FSR && InOutFrameGen > EDLFrameGeneration::X2) { InOutFrameGen = EDLFrameGeneration::X2; }
	if (InOutMethod == EDLAntiAliasing::DLSS)
	{
		const int32 Max = Caps.DLSSMaxFrameGenMultiplier;
		if (InOutFrameGen == EDLFrameGeneration::X4 && Max < 4) { InOutFrameGen = Max >= 3 ? EDLFrameGeneration::X3 : EDLFrameGeneration::X2; }
		if (InOutFrameGen == EDLFrameGeneration::X3 && Max < 3) { InOutFrameGen = EDLFrameGeneration::X2; }
	}

	if (!Caps.bReflex && !Caps.bAntiLag2) { InOutLatency = EDLLowLatency::Off; }
	if (InOutLatency == EDLLowLatency::Boost && !Caps.bReflex) { InOutLatency = EDLLowLatency::On; }
}
