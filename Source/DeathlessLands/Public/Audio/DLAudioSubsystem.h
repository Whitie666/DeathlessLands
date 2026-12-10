// UDLAudioSubsystem: the one place that turns a slot name into a playing sound.
//  - Loads the tables, preloads bPreload slots, async-loads the rest (no hitch: a slot that is not loaded yet
//    is skipped once and loads in the background).
//  - Picks a variation (no repeat), randomises volume/pitch, applies attenuation/concurrency/sound class.
//  - Owns the sound mixes (user volumes, underwater, downed, combat, mute-all, dialogue).
// Not created on a dedicated server (audio is client-only).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Engine/StreamableManager.h"
#include "Chaos/ChaosEngineInterface.h"   // EPhysicalSurface
#include "Audio/DLAudioTypes.h"
#include "DLAudioSubsystem.generated.h"

class UAudioComponent;
class USceneComponent;
class USoundAttenuation;
class USoundConcurrency;
class USoundClass;
class USoundMix;
class UDataTable;

UENUM(BlueprintType)
enum class EDLAudioMix : uint8
{
	Underwater, Downed, Combat, MuteAll, Dialogue
};

UCLASS()
class DEATHLESSLANDS_API UDLAudioSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UDLAudioSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ---------------- Slots
	/** Row after following Fallback (max 4 hops) to the first row that has sounds. Null = silence. */
	const FDLSoundSlotRow* ResolveSlot(FName Slot, FName* OutResolvedName = nullptr) const;
	UFUNCTION(BlueprintPure, Category = "Audio") bool HasSlot(FName Slot) const { return ResolveSlot(Slot) != nullptr; }

	/** Picks a loaded variation (or starts loading and returns null). Fills volume/pitch. */
	USoundBase* PickSound(FName Slot, float& OutVolume, float& OutPitch, const FDLSoundSlotRow** OutRow = nullptr);

	UFUNCTION(BlueprintCallable, Category = "Audio", meta = (WorldContext = "WorldContext"))
	void PlaySlotAtLocation(const UObject* WorldContext, FName Slot, FVector Location, float VolumeMult = 1.f, AActor* Owner = nullptr);

	UFUNCTION(BlueprintCallable, Category = "Audio", meta = (WorldContext = "WorldContext"))
	void PlaySlot2D(const UObject* WorldContext, FName Slot, float VolumeMult = 1.f);

	/** For loops and anything you need to stop. bAutoDestroy is on for one-shots. */
	UFUNCTION(BlueprintCallable, Category = "Audio")
	UAudioComponent* SpawnSlotAttached(FName Slot, USceneComponent* AttachTo, FName Socket = NAME_None, float VolumeMult = 1.f, float FadeIn = 0.f);

	UFUNCTION(BlueprintCallable, Category = "Audio", meta = (WorldContext = "WorldContext"))
	UAudioComponent* SpawnSlot2D(const UObject* WorldContext, FName Slot, float VolumeMult = 1.f, float FadeIn = 0.f);

	/** Make sure these slots are in memory (region change, boss arena). Released with ReleaseGroup. */
	void PreloadSlots(FName Group, const TArray<FName>& Slots);
	void PreloadSoftObjects(FName Group, const TArray<FSoftObjectPath>& Paths);
	void ReleaseGroup(FName Group);

	// ---------------- Mix
	UFUNCTION(BlueprintCallable, Category = "Audio|Mix", meta = (WorldContext = "WorldContext"))
	void SetMixActive(const UObject* WorldContext, EDLAudioMix Mix, bool bActive);

	/** Re-push the user volume mix (called by UDLAudioUserSettings::Apply and after map loads). */
	void ApplyUserVolumes(const UObject* WorldContext);

	USoundClass* GetBusClass(EDLAudioBus Bus) const;
	USoundAttenuation* GetAttenuation(FName Name) const;
	USoundConcurrency* GetConcurrency(FName Name) const;

	// ---------------- Tables (for the components)
	const UDataTable* GetFootstepSurfaces() const { return FootstepSurfaces; }
	const UDataTable* GetWeaponAudio() const { return WeaponAudio; }
	const UDataTable* GetAmbienceZones() const { return AmbienceZones; }
	const UDataTable* GetWeatherAudio() const { return WeatherAudio; }
	const UDataTable* GetRegionMusic() const { return RegionMusic; }

	/** Physical surface name ("Grass") for a surface enum, from Project Settings > Physics. */
	static FName GetSurfaceName(EPhysicalSurface Surface);

private:
	void LoadTables();
	void PreloadStartupSlots();
	void OnPostLoadMap(UWorld* World);

	UPROPERTY() TObjectPtr<UDataTable> SoundSlots;
	UPROPERTY() TObjectPtr<UDataTable> FootstepSurfaces;
	UPROPERTY() TObjectPtr<UDataTable> WeaponAudio;
	UPROPERTY() TObjectPtr<UDataTable> AmbienceZones;
	UPROPERTY() TObjectPtr<UDataTable> WeatherAudio;
	UPROPERTY() TObjectPtr<UDataTable> RegionMusic;

	UPROPERTY() TMap<EDLAudioBus, TObjectPtr<USoundClass>> BusClasses;
	UPROPERTY() TMap<EDLAudioMix, TObjectPtr<USoundMix>> Mixes;
	UPROPERTY() TObjectPtr<USoundMix> UserVolumeMix;
	UPROPERTY() TObjectPtr<USoundClass> MasterClass;
	UPROPERTY() mutable TMap<FName, TObjectPtr<USoundAttenuation>> AttenuationCache;
	UPROPERTY() mutable TMap<FName, TObjectPtr<USoundConcurrency>> ConcurrencyCache;

	/** Streamable handles keep loaded sounds alive. Group "Startup" lives for the whole session. */
	TMap<FName, TArray<TSharedPtr<FStreamableHandle>>> LoadGroups;
	/** Slots already requested on demand (so we request once). */
	TSet<FName> OnDemandRequested;

	TMap<FName, int32> LastVariation;
	TMap<FName, double> LastPlayTime;
	TSet<EDLAudioMix> ActiveMixes;
	FDelegateHandle PostLoadMapHandle;
};
