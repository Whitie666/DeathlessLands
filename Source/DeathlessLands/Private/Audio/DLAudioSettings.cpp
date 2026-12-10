#include "Audio/DLAudioSettings.h"
#include "Engine/DataTable.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"

namespace DLAudioPrivate
{
	template <typename T>
	TSoftObjectPtr<T> AudioSoftPath(const TCHAR* Folder, const TCHAR* Name)
	{
		return TSoftObjectPtr<T>(FSoftObjectPath(FString::Printf(TEXT("%s/%s.%s"), Folder, Name, Name)));
	}
}
using DLAudioPrivate::AudioSoftPath;

UDLAudioSettings::UDLAudioSettings()
{
	CategoryName = TEXT("Game");
	SectionName = TEXT("DeathlessLands Audio");

	const TCHAR* Data = TEXT("/Game/DeathlessLands/Data/Audio");
	const TCHAR* Mix = TEXT("/Game/DeathlessLands/Audio/Mix");
	SoundSlotsTable = AudioSoftPath<UDataTable>(Data, TEXT("DT_SoundSlots"));
	FootstepSurfacesTable = AudioSoftPath<UDataTable>(Data, TEXT("DT_FootstepSurfaces"));
	WeaponAudioTable = AudioSoftPath<UDataTable>(Data, TEXT("DT_WeaponAudio"));
	AmbienceZonesTable = AudioSoftPath<UDataTable>(Data, TEXT("DT_AmbienceZones"));
	WeatherAudioTable = AudioSoftPath<UDataTable>(Data, TEXT("DT_WeatherAudio"));
	RegionMusicTable = AudioSoftPath<UDataTable>(Data, TEXT("DT_RegionMusic"));

	MasterClass = AudioSoftPath<USoundClass>(Mix, TEXT("SC_Master"));
	BusClasses.Add(EDLAudioBus::SFX, AudioSoftPath<USoundClass>(Mix, TEXT("SC_SFX")));
	BusClasses.Add(EDLAudioBus::Foley, AudioSoftPath<USoundClass>(Mix, TEXT("SC_Foley")));
	BusClasses.Add(EDLAudioBus::Creature, AudioSoftPath<USoundClass>(Mix, TEXT("SC_Creature")));
	BusClasses.Add(EDLAudioBus::Voice, AudioSoftPath<USoundClass>(Mix, TEXT("SC_Voice")));
	BusClasses.Add(EDLAudioBus::Ambience, AudioSoftPath<USoundClass>(Mix, TEXT("SC_Ambience")));
	BusClasses.Add(EDLAudioBus::Music, AudioSoftPath<USoundClass>(Mix, TEXT("SC_Music")));
	BusClasses.Add(EDLAudioBus::UI, AudioSoftPath<USoundClass>(Mix, TEXT("SC_UI")));

	UserVolumeMix = AudioSoftPath<USoundMix>(Mix, TEXT("SM_UserVolumes"));
	UnderwaterMix = AudioSoftPath<USoundMix>(Mix, TEXT("SM_Underwater"));
	DownedMix = AudioSoftPath<USoundMix>(Mix, TEXT("SM_Downed"));
	CombatMix = AudioSoftPath<USoundMix>(Mix, TEXT("SM_Combat"));
	MuteAllMix = AudioSoftPath<USoundMix>(Mix, TEXT("SM_MuteAll"));
	DialogueMix = AudioSoftPath<USoundMix>(Mix, TEXT("SM_Dialogue"));
}
