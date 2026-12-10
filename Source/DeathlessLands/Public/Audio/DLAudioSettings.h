// Project Settings > Game > DeathlessLands Audio. Defaults match ue_python/create_audio_assets.py, so normally
// nothing needs to be set by hand. Values live in Config/DefaultGame.ini [/Script/DeathlessLands.DLAudioSettings].
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Audio/DLAudioTypes.h"
#include "DLAudioSettings.generated.h"

class UDataTable;
class USoundClass;
class USoundMix;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Audio"))
class DEATHLESSLANDS_API UDLAudioSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UDLAudioSettings();
	static const UDLAudioSettings* Get() { return GetDefault<UDLAudioSettings>(); }

	// ---- Tables
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> SoundSlotsTable;       // DT_SoundSlots
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> FootstepSurfacesTable;  // DT_FootstepSurfaces
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> WeaponAudioTable;       // DT_WeaponAudio
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> AmbienceZonesTable;     // DT_AmbienceZones
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> WeatherAudioTable;      // DT_WeatherAudio
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> RegionMusicTable;       // DT_RegionMusic

	/** Folder with ATT_*, CON_*, SC_*, SM_* (Sound Mix) assets. Slots name attenuation/concurrency by suffix. */
	UPROPERTY(Config, EditAnywhere, Category = "Mix") FString MixFolder = TEXT("/Game/DeathlessLands/Audio/Mix");

	/** Sound class per bus (volume sliders act on these). */
	UPROPERTY(Config, EditAnywhere, Category = "Mix") TMap<EDLAudioBus, TSoftObjectPtr<USoundClass>> BusClasses;
	UPROPERTY(Config, EditAnywhere, Category = "Mix") TSoftObjectPtr<USoundClass> MasterClass;

	/** Base mix that carries the user's volume sliders (pushed once, never popped). */
	UPROPERTY(Config, EditAnywhere, Category = "Mix") TSoftObjectPtr<USoundMix> UserVolumeMix;
	/** Pushed while the local hero is underwater (low-pass on SFX/Ambience). */
	UPROPERTY(Config, EditAnywhere, Category = "Mix") TSoftObjectPtr<USoundMix> UnderwaterMix;
	/** Pushed while Downed (everything muffled except Voice and the heartbeat). */
	UPROPERTY(Config, EditAnywhere, Category = "Mix") TSoftObjectPtr<USoundMix> DownedMix;
	/** Pushed while in combat: ambience -4 dB. */
	UPROPERTY(Config, EditAnywhere, Category = "Mix") TSoftObjectPtr<USoundMix> CombatMix;
	/** Pushed in a bMuteAll zone (Silent Abbey): everything to 0 incl. UI and music. */
	UPROPERTY(Config, EditAnywhere, Category = "Mix") TSoftObjectPtr<USoundMix> MuteAllMix;
	/** Pushed while a dialogue window is open: music/ambience duck. */
	UPROPERTY(Config, EditAnywhere, Category = "Mix") TSoftObjectPtr<USoundMix> DialogueMix;

	// ---- Footsteps
	/** Trace length below the foot (cm). */
	UPROPERTY(Config, EditAnywhere, Category = "Footsteps") float FootTraceDown = 60.f;
	/** Region snow cover (0..1) above which ground surfaces play the Snow set. */
	UPROPERTY(Config, EditAnywhere, Category = "Footsteps") float SnowThreshold = 0.25f;
	/** Region wetness (0..1) above which a wet splash layer is added. */
	UPROPERTY(Config, EditAnywhere, Category = "Footsteps") float WetThreshold = 0.5f;
	/** Other players' footsteps further than this are not played at all (cm). */
	UPROPERTY(Config, EditAnywhere, Category = "Footsteps") float RemoteFootstepCull = 3000.f;

	// ---- Music
	/** Seconds out of combat before combat music ends. */
	UPROPERTY(Config, EditAnywhere, Category = "Music") float CombatHangTime = 6.f;
	/** Radius (cm) in which fighting enemies count for the music (also catches fights of party members next to you). */
	UPROPERTY(Config, EditAnywhere, Category = "Music") float CombatScanRadius = 4500.f;
	/** Radius (cm) for boss music. */
	UPROPERTY(Config, EditAnywhere, Category = "Music") float BossScanRadius = 8000.f;

	// ---- Ambience
	UPROPERTY(Config, EditAnywhere, Category = "Ambience") float BedCrossfade = 4.f;
	/** Max ambience spot one-shots alive at once. */
	UPROPERTY(Config, EditAnywhere, Category = "Ambience") int32 MaxSpots = 6;
};
