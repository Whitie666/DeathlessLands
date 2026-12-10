// The player's audio options (Settings > Audio tab). Saved in Saved/Config/<Platform>/GameUserSettings.ini
// under [/Script/DeathlessLands.DLAudioUserSettings], next to the graphics options of the settings pack.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Audio/DLAudioTypes.h"
#include "DLAudioUserSettings.generated.h"

UCLASS(Config = GameUserSettings, BlueprintType)
class DEATHLESSLANDS_API UDLAudioUserSettings : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Audio Settings")
	static UDLAudioUserSettings* GetAudioUserSettings();

	/** 0..1 each. Master multiplies all. */
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") float Master = 1.0f;
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") float Music = 0.7f;
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") float Effects = 1.0f;   // SFX + Foley + Creature
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") float Voice = 1.0f;
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") float Ambience = 0.85f;
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") float UI = 0.8f;

	/** Mute when the game window is not focused. */
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") bool bMuteInBackground = true;
	/** Combat music on/off (some players want only ambience). */
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") bool bCombatMusic = true;
	/** Play hit-confirm and crit "ding" for your own hits. */
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") bool bHitConfirm = true;
	/** Low-HP heartbeat. */
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") bool bLowHealthHeartbeat = true;
	/** Output device id (empty = system default). */
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") FString OutputDeviceId;
	/** Hero voice set for your own character (Female / Male / None). Set by the character creator. */
	UPROPERTY(Config, BlueprintReadWrite, Category = "Audio Settings") FName DefaultHeroVoice = TEXT("Female");

	/** Push the values to the sound mix and save the ini. Call from the settings screen on Apply and on slider drag. */
	UFUNCTION(BlueprintCallable, Category = "Audio Settings", meta = (WorldContext = "WorldContext"))
	void ApplyAndSave(const UObject* WorldContext);

	UFUNCTION(BlueprintCallable, Category = "Audio Settings", meta = (WorldContext = "WorldContext"))
	void Apply(const UObject* WorldContext);

	/** Output devices for the dropdown (async; result through the delegate on the audio mixer library). */
	UFUNCTION(BlueprintCallable, Category = "Audio Settings", meta = (WorldContext = "WorldContext"))
	void SetOutputDevice(const UObject* WorldContext, const FString& DeviceId);

	// ---- Dolby Atmos (fix pack dolby_atmos) -------------------------------------------------------------------
	/** Player wants Dolby Atmos spatial audio. Needs the DolbyAtmos plugin, Windows "Spatial sound" set to a Dolby
	 *  Atmos mode (Dolby Access app) and a game restart: the spatializer is chosen when the audio device starts. */
	UPROPERTY(Config, BlueprintReadOnly, Category = "Audio Settings") bool bDolbyAtmos = false;

	/** True when the DolbyAtmos plugin module is loaded in this build (hide or grey out the toggle otherwise). */
	UFUNCTION(BlueprintPure, Category = "Audio Settings")
	static bool IsDolbyAtmosAvailable();

	/** True when the running audio device actually uses the Dolby Atmos spatializer right now. */
	UFUNCTION(BlueprintPure, Category = "Audio Settings", meta = (WorldContext = "WorldContext"))
	static bool IsDolbyAtmosActive(const UObject* WorldContext);

	/** Settings toggle. Saves the choice and writes SpatializationPlugin into the per-user Engine.ini.
	 *  Returns true when a restart is needed for it to take effect (show "Restart the game to apply"). */
	UFUNCTION(BlueprintCallable, Category = "Audio Settings", meta = (WorldContext = "WorldContext"))
	bool SetDolbyAtmos(const UObject* WorldContext, bool bEnable);
};
