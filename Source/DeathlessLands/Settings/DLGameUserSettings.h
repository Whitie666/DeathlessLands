// DeathlessLands - game user settings (graphics, display, HDR).
// Saved by the engine to GameUserSettings.ini:
//   packaged: %LOCALAPPDATA%\DeathlessLands\Saved\Config\Windows\GameUserSettings.ini
//   editor:   D:\Data\DeathlessLands\Saved\Config\WindowsEditor\GameUserSettings.ini
// Register in Config/DefaultEngine.ini:
//   [/Script/Engine.Engine]
//   GameUserSettingsClassName=/Script/DeathlessLands.DLGameUserSettings
//
// Keybinds and controller options are NOT here: they live in DeathlessInput.ini (UDLInputSettings).

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameUserSettings.h"
#include "DLSettingsTypes.h"
#include "DLGameUserSettings.generated.h"

DECLARE_MULTICAST_DELEGATE(FDLOnSettingsApplied);

UCLASS(config = GameUserSettings, configdonotcheckdefaults)
class DEATHLESSLANDS_API UDLGameUserSettings : public UGameUserSettings
{
	GENERATED_BODY()

public:
	UDLGameUserSettings();

	/** Typed accessor. Never null after engine init. */
	UFUNCTION(BlueprintPure, Category = "DL|Settings", meta = (DisplayName = "Get DL Game User Settings"))
	static UDLGameUserSettings* GetDLGameUserSettings();

	// --- UGameUserSettings ---
	virtual void ApplyNonResolutionSettings() override;
	virtual void SetToDefaults() override;
	virtual void ValidateSettings() override;

	/** Pick Low/Medium/High/Epic: sets all scalability groups plus our extras (AA, hair, RT, blur). */
	UFUNCTION(BlueprintCallable, Category = "DL|Settings")
	void ApplyPreset(EDLGraphicsPreset NewPreset);

	/** First launch / "Auto-detect" button: hardware benchmark, then a preset and vendor upscaler. */
	UFUNCTION(BlueprintCallable, Category = "DL|Settings")
	EDLGraphicsPreset AutoDetect();

	/** Called by the menu after any single change: marks the preset Custom if it no longer matches. */
	UFUNCTION(BlueprintCallable, Category = "DL|Settings")
	void RefreshPresetLabel();

	/** True if the last Apply changed something that needs a restart (frame-gen vendor switch, HW ray tracing). */
	UFUNCTION(BlueprintPure, Category = "DL|Settings")
	bool IsRestartRequired() const { return bRestartRequired; }

	FDLOnSettingsApplied OnSettingsApplied;

	/** True until the first-launch auto-detect has run once. */
	bool NeedsAutoDetect() const { return !bAutoDetectDone; }

	// ------------------------------------------------------------------ Graphics
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Graphics") void SetAntiAliasing(EDLAntiAliasing V) { AntiAliasing = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") EDLAntiAliasing GetAntiAliasing() const { return AntiAliasing; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Graphics") void SetUpscaleQuality(EDLUpscaleQuality V) { UpscaleQuality = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") EDLUpscaleQuality GetUpscaleQuality() const { return UpscaleQuality; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Graphics") void SetSharpening(float V) { Sharpening = FMath::Clamp(V, 0.f, 1.f); }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") float GetSharpening() const { return Sharpening; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Graphics") void SetFrameGeneration(EDLFrameGeneration V) { FrameGeneration = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") EDLFrameGeneration GetFrameGeneration() const { return FrameGeneration; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Graphics") void SetLowLatency(EDLLowLatency V) { LowLatency = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") EDLLowLatency GetLowLatency() const { return LowLatency; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Graphics") void SetMotionBlur(bool V) { bMotionBlur = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") bool GetMotionBlur() const { return bMotionBlur; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Graphics") void SetHairQuality(EDLHairQuality V) { HairQuality = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") EDLHairQuality GetHairQuality() const { return HairQuality; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Graphics") void SetHardwareRayTracing(bool V) { bHardwareRayTracing = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") bool GetHardwareRayTracing() const { return bHardwareRayTracing; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Graphics") void SetUIBackgroundBlur(bool V) { bUIBackgroundBlur = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") bool GetUIBackgroundBlur() const { return bUIBackgroundBlur; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Graphics") EDLGraphicsPreset GetPreset() const { return Preset; }

	// ------------------------------------------------------------------ Display
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Display") void SetFieldOfView(float V) { FieldOfView = FMath::Clamp(V, 70.f, 110.f); }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Display") float GetFieldOfView() const { return FieldOfView; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Display") void SetSDRGamma(float V) { SDRGamma = FMath::Clamp(V, 1.8f, 2.6f); }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Display") float GetSDRGamma() const { return SDRGamma; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|Display") void SetMenuFrameRateLimit(float V) { MenuFrameRateLimit = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|Display") float GetMenuFrameRateLimit() const { return MenuFrameRateLimit; }

	// ------------------------------------------------------------------ HDR
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|HDR") bool IsHDRSupported() const;
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|HDR") void SetDLHDREnabled(bool V) { bHDREnabled = V; }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|HDR") bool GetHDREnabled() const { return bHDREnabled; }
	/** Peak brightness of the display (calibration step 1: "make the logo barely visible"). */
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|HDR") void SetHDRPeakNits(int32 V) { HDRPeakNits = FMath::Clamp(V, 400, 4000); }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|HDR") int32 GetHDRPeakNits() const { return HDRPeakNits; }
	/** Paper white for the game scene (calibration step 2). Drives r.HDR.Display.MidLuminance. */
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|HDR") void SetHDRScenePaperWhiteNits(int32 V) { HDRScenePaperWhiteNits = FMath::Clamp(V, 80, 500); }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|HDR") int32 GetHDRScenePaperWhiteNits() const { return HDRScenePaperWhiteNits; }
	/** Black level (calibration step 3). Drives r.HDR.Display.MinLuminanceLog10. */
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|HDR") void SetHDRBlackLevel(float V) { HDRBlackLevelLog10 = FMath::Clamp(V, -4.f, -1.f); }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|HDR") float GetHDRBlackLevel() const { return HDRBlackLevelLog10; }
	/** UI brightness in HDR, 0.6..1.6 (main-menu README §6). Drives r.HDR.UI.Level. */
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|HDR") void SetHDRUIBrightness(float V) { HDRUIBrightness = FMath::Clamp(V, 0.6f, 1.6f); }
	UFUNCTION(BlueprintPure,     Category = "DL|Settings|HDR") float GetHDRUIBrightness() const { return HDRUIBrightness; }
	UFUNCTION(BlueprintCallable, Category = "DL|Settings|HDR") void ResetHDRCalibration();

	/** Main menu calls these so the menu runs at 60 fps (main-menu README §3) and restores on leave. */
	void EnterMenuFrameCap();
	void LeaveMenuFrameCap();

protected:
	void ApplyGraphicsExtras();
	void ApplyDisplayExtras();
	void ApplyHDR();
	bool MatchesPreset(EDLGraphicsPreset P) const;

	UPROPERTY(Config) EDLGraphicsPreset Preset = EDLGraphicsPreset::High;
	UPROPERTY(Config) EDLAntiAliasing AntiAliasing = EDLAntiAliasing::TSR;
	UPROPERTY(Config) EDLUpscaleQuality UpscaleQuality = EDLUpscaleQuality::Native;
	UPROPERTY(Config) float Sharpening = 0.25f;
	UPROPERTY(Config) EDLFrameGeneration FrameGeneration = EDLFrameGeneration::Off;	// off by default (GUIDE 3.6)
	UPROPERTY(Config) EDLLowLatency LowLatency = EDLLowLatency::On;
	UPROPERTY(Config) bool bMotionBlur = false;
	UPROPERTY(Config) EDLHairQuality HairQuality = EDLHairQuality::StrandsSelf;
	UPROPERTY(Config) bool bHardwareRayTracing = false;
	UPROPERTY(Config) bool bUIBackgroundBlur = true;

	UPROPERTY(Config) float FieldOfView = 90.f;
	UPROPERTY(Config) float SDRGamma = 2.2f;
	UPROPERTY(Config) float MenuFrameRateLimit = 60.f;

	UPROPERTY(Config) bool bHDREnabled = false;
	UPROPERTY(Config) int32 HDRPeakNits = 1000;
	UPROPERTY(Config) int32 HDRScenePaperWhiteNits = 200;
	UPROPERTY(Config) float HDRBlackLevelLog10 = -3.f;
	UPROPERTY(Config) float HDRUIBrightness = 1.0f;

	/** Set once a first-launch auto-detect has run, so it never runs again on its own. */
	UPROPERTY(Config) bool bAutoDetectDone = false;

private:
	bool bRestartRequired = false;
	float SavedFrameRateLimit = 0.f;
	bool bInMenuCap = false;
};
