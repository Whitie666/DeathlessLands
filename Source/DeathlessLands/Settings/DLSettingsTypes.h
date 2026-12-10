// DeathlessLands - settings enums shared by graphics, display and input code.
// Prepared 4 Dec 2026 (cloud, PC off). Target: UE 5.8.4, module "DeathlessLands".

#pragma once

#include "CoreMinimal.h"
#include "DLSettingsTypes.generated.h"

/** Anti-aliasing / upscaler choice shown in Settings > Graphics > Anti-aliasing. */
UENUM(BlueprintType)
enum class EDLAntiAliasing : uint8
{
	Off		UMETA(DisplayName = "Off"),
	FXAA	UMETA(DisplayName = "FXAA"),
	TAA		UMETA(DisplayName = "TAA"),
	TSR		UMETA(DisplayName = "TSR (Unreal)"),
	DLSS	UMETA(DisplayName = "NVIDIA DLSS"),
	FSR		UMETA(DisplayName = "AMD FSR 4")
};

/**
 * Render resolution mode for TSR / DLSS / FSR.
 * Native = DLAA for DLSS, "Native AA" for FSR, 100 % for TSR.
 */
UENUM(BlueprintType)
enum class EDLUpscaleQuality : uint8
{
	Native				UMETA(DisplayName = "Native (DLAA / Native AA)"),
	Quality				UMETA(DisplayName = "Quality"),
	Balanced			UMETA(DisplayName = "Balanced"),
	Performance			UMETA(DisplayName = "Performance"),
	UltraPerformance	UMETA(DisplayName = "Ultra Performance")
};

/** Frame generation. Multi-frame (3x/4x) only on DLSS with an RTX 50 GPU. */
UENUM(BlueprintType)
enum class EDLFrameGeneration : uint8
{
	Off	UMETA(DisplayName = "Off"),
	X2	UMETA(DisplayName = "On (2x)"),
	X3	UMETA(DisplayName = "3x (DLSS Multi Frame Gen)"),
	X4	UMETA(DisplayName = "4x (DLSS Multi Frame Gen)")
};

/** NVIDIA Reflex or AMD Anti-Lag 2, whichever the GPU supports. */
UENUM(BlueprintType)
enum class EDLLowLatency : uint8
{
	Off		UMETA(DisplayName = "Off"),
	On		UMETA(DisplayName = "On"),
	Boost	UMETA(DisplayName = "On + Boost (Reflex only)")
};

/** Overall preset. Custom = the player changed a single setting after picking a preset. */
UENUM(BlueprintType)
enum class EDLGraphicsPreset : uint8
{
	Low		UMETA(DisplayName = "Low"),
	Medium	UMETA(DisplayName = "Medium"),
	High	UMETA(DisplayName = "High"),
	Epic	UMETA(DisplayName = "Epic"),
	Custom	UMETA(DisplayName = "Custom")
};

/** MetaHuman hair. Matches GUIDE.md 3.7. */
UENUM(BlueprintType)
enum class EDLHairQuality : uint8
{
	Cards			UMETA(DisplayName = "Cards (everyone)"),
	StrandsSelf		UMETA(DisplayName = "Strands: my hero, close up"),
	StrandsParty	UMETA(DisplayName = "Strands: party, close up")
};

/** Which button glyphs to show. Auto follows the last used device. */
UENUM(BlueprintType)
enum class EDLPromptStyle : uint8
{
	Auto		UMETA(DisplayName = "Automatic"),
	Xbox		UMETA(DisplayName = "Xbox"),
	PlayStation	UMETA(DisplayName = "PlayStation"),
	Nintendo	UMETA(DisplayName = "Nintendo Switch"),
	Generic		UMETA(DisplayName = "Generic")
};

/** Detected GPU vendor (from GRHIVendorId). Used for the auto preset and to grey out options. */
UENUM(BlueprintType)
enum class EDLGPUVendor : uint8
{
	Unknown, NVIDIA, AMD, Intel
};

/** What the current machine supports. Filled once at startup, used to grey out menu options. */
USTRUCT(BlueprintType)
struct FDLGraphicsCapabilities
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) EDLGPUVendor Vendor = EDLGPUVendor::Unknown;
	UPROPERTY(BlueprintReadOnly) FString GPUName;
	UPROPERTY(BlueprintReadOnly) bool bDX12 = false;
	UPROPERTY(BlueprintReadOnly) bool bDLSS = false;
	UPROPERTY(BlueprintReadOnly) bool bDLAA = false;
	UPROPERTY(BlueprintReadOnly) bool bDLSSFrameGen = false;
	UPROPERTY(BlueprintReadOnly) int32 DLSSMaxFrameGenMultiplier = 0;	// 0, 2, 3 or 4
	UPROPERTY(BlueprintReadOnly) bool bReflex = false;
	UPROPERTY(BlueprintReadOnly) bool bFSR = false;
	UPROPERTY(BlueprintReadOnly) bool bFSRFrameGen = false;
	UPROPERTY(BlueprintReadOnly) bool bAntiLag2 = false;
	UPROPERTY(BlueprintReadOnly) bool bHardwareRayTracing = false;
	UPROPERTY(BlueprintReadOnly) bool bHDRDisplay = false;
	UPROPERTY(BlueprintReadOnly) int32 HDRDisplayMaxNits = 0;
};
