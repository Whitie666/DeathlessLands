#include "Audio/DLAudioSubsystem.h"
#include "Audio/DLAudioSettings.h"
#include "Audio/DLAudioUserSettings.h"
#include "Components/AudioComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundMix.h"
#include "Misc/App.h"

DEFINE_LOG_CATEGORY(LogDLAudio);

namespace DLAudioTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Audio_Swing, "GameplayCue.Audio.Swing", "Weapon swing sound (source weapon type tag)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Audio_Hit, "GameplayCue.Audio.Hit", "Weapon/skill hit sound (target material)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Audio_Block, "GameplayCue.Audio.Block", "Blocked hit");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(GameplayCue_Audio_Parry, "GameplayCue.Audio.Parry", "Parried hit");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Audio_Material, "Audio.Material", "Parent: what an actor sounds like when hit");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Weapon_Type, "Weapon.Type", "Parent: weapon type of the source");
}

namespace DLAudioPrivate
{
	template <typename T>
	T* AudioLoadSoft(const TSoftObjectPtr<T>& Ptr) { return Ptr.IsNull() ? nullptr : Ptr.LoadSynchronous(); }

	constexpr int32 AudioMaxFallbackHops = 4;
}
using namespace DLAudioPrivate;

UDLAudioSubsystem* UDLAudioSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UDLAudioSubsystem>() : nullptr;
}

bool UDLAudioSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UDLAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	LoadTables();
	PreloadStartupSlots();
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UDLAudioSubsystem::OnPostLoadMap);

	if (UDLAudioUserSettings* User = UDLAudioUserSettings::GetAudioUserSettings())
	{
		FApp::SetUnfocusedVolumeMultiplier(User->bMuteInBackground ? 0.f : 1.f);
	}
}

void UDLAudioSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	for (auto& Pair : LoadGroups)
	{
		for (TSharedPtr<FStreamableHandle>& H : Pair.Value) { if (H.IsValid()) { H->ReleaseHandle(); } }
	}
	LoadGroups.Empty();
	Super::Deinitialize();
}

void UDLAudioSubsystem::LoadTables()
{
	const UDLAudioSettings* S = UDLAudioSettings::Get();
	SoundSlots = AudioLoadSoft(S->SoundSlotsTable);
	FootstepSurfaces = AudioLoadSoft(S->FootstepSurfacesTable);
	WeaponAudio = AudioLoadSoft(S->WeaponAudioTable);
	AmbienceZones = AudioLoadSoft(S->AmbienceZonesTable);
	WeatherAudio = AudioLoadSoft(S->WeatherAudioTable);
	RegionMusic = AudioLoadSoft(S->RegionMusicTable);
	if (!SoundSlots) { UE_LOG(LogDLAudio, Warning, TEXT("DT_SoundSlots not set in Project Settings > DeathlessLands Audio: game is silent.")); }

	for (const TPair<EDLAudioBus, TSoftObjectPtr<USoundClass>>& Pair : S->BusClasses)
	{
		if (USoundClass* C = AudioLoadSoft(Pair.Value)) { BusClasses.Add(Pair.Key, C); }
	}
	MasterClass = AudioLoadSoft(S->MasterClass);
	UserVolumeMix = AudioLoadSoft(S->UserVolumeMix);
	auto AddMix = [this](EDLAudioMix K, const TSoftObjectPtr<USoundMix>& P) { if (USoundMix* M = AudioLoadSoft(P)) { Mixes.Add(K, M); } };
	AddMix(EDLAudioMix::Underwater, S->UnderwaterMix);
	AddMix(EDLAudioMix::Downed, S->DownedMix);
	AddMix(EDLAudioMix::Combat, S->CombatMix);
	AddMix(EDLAudioMix::MuteAll, S->MuteAllMix);
	AddMix(EDLAudioMix::Dialogue, S->DialogueMix);
}

void UDLAudioSubsystem::PreloadStartupSlots()
{
	if (!SoundSlots) { return; }
	TArray<FSoftObjectPath> Paths;
	SoundSlots->ForeachRow<FDLSoundSlotRow>(TEXT("Preload"), [&Paths](const FName&, const FDLSoundSlotRow& Row)
	{
		if (!Row.bPreload) { return; }
		for (const TSoftObjectPtr<USoundBase>& S : Row.Sounds) { if (!S.IsNull()) { Paths.Add(S.ToSoftObjectPath()); } }
	});
	PreloadSoftObjects(TEXT("Startup"), Paths);
	UE_LOG(LogDLAudio, Log, TEXT("Preloading %d startup sounds"), Paths.Num());
}

void UDLAudioSubsystem::OnPostLoadMap(UWorld* World)
{
	ActiveMixes.Empty();   // mixes do not survive a map change on all platforms; re-push below
	ApplyUserVolumes(World);
}

// ---------------------------------------------------------------------------
// Slots
// ---------------------------------------------------------------------------
const FDLSoundSlotRow* UDLAudioSubsystem::ResolveSlot(FName Slot, FName* OutResolvedName) const
{
	if (!SoundSlots || Slot.IsNone()) { return nullptr; }
	FName Name = Slot;
	for (int32 Hop = 0; Hop <= AudioMaxFallbackHops && !Name.IsNone(); ++Hop)
	{
		const FDLSoundSlotRow* Row = SoundSlots->FindRow<FDLSoundSlotRow>(Name, TEXT(""), false);
		if (!Row) { return nullptr; }
		if (Row->Sounds.Num() > 0)
		{
			if (OutResolvedName) { *OutResolvedName = Name; }
			return Row;
		}
		Name = Row->Fallback;
	}
	return nullptr;
}

USoundBase* UDLAudioSubsystem::PickSound(FName Slot, float& OutVolume, float& OutPitch, const FDLSoundSlotRow** OutRow)
{
	FName Resolved;
	const FDLSoundSlotRow* Row = ResolveSlot(Slot, &Resolved);
	if (!Row) { return nullptr; }
	if (OutRow) { *OutRow = Row; }

	// Cooldown per requested slot (not per resolved one, so Loot.Rare and Loot.Epic don't block each other).
	const double Now = FPlatformTime::Seconds();
	if (Row->Cooldown > 0.f)
	{
		if (const double* Last = LastPlayTime.Find(Slot); Last && Now - *Last < Row->Cooldown) { return nullptr; }
	}

	// Gather loaded variations; request the missing ones once.
	TArray<int32, TInlineAllocator<16>> Loaded;
	bool bAnyMissing = false;
	for (int32 i = 0; i < Row->Sounds.Num(); ++i)
	{
		if (Row->Sounds[i].Get()) { Loaded.Add(i); } else if (!Row->Sounds[i].IsNull()) { bAnyMissing = true; }
	}
	if (bAnyMissing && !OnDemandRequested.Contains(Resolved))
	{
		OnDemandRequested.Add(Resolved);
		PreloadSlots(TEXT("OnDemand"), { Resolved });
	}
	if (Loaded.Num() == 0) { return nullptr; }

	int32 Pick = Loaded[FMath::RandRange(0, Loaded.Num() - 1)];
	if (Loaded.Num() > 1)
	{
		const int32* Last = LastVariation.Find(Resolved);
		while (Last && Pick == *Last) { Pick = Loaded[FMath::RandRange(0, Loaded.Num() - 1)]; }
	}
	LastVariation.Add(Resolved, Pick);
	LastPlayTime.Add(Slot, Now);

	OutVolume = FMath::FRandRange(FMath::Min(Row->VolumeMin, Row->VolumeMax), FMath::Max(Row->VolumeMin, Row->VolumeMax));
	OutPitch = FMath::FRandRange(FMath::Min(Row->PitchMin, Row->PitchMax), FMath::Max(Row->PitchMin, Row->PitchMax));
	return Row->Sounds[Pick].Get();
}

void UDLAudioSubsystem::PlaySlotAtLocation(const UObject* WorldContext, FName Slot, FVector Location, float VolumeMult, AActor* Owner)
{
	float Vol = 1.f, Pitch = 1.f;
	const FDLSoundSlotRow* Row = nullptr;
	USoundBase* Sound = PickSound(Slot, Vol, Pitch, &Row);
	if (!Sound || !Row) { return; }
	if (Row->Attenuation.IsNone())
	{
		UGameplayStatics::PlaySound2D(WorldContext, Sound, Vol * VolumeMult, Pitch, 0.f, GetConcurrency(Row->Concurrency), Owner, Row->Bus == EDLAudioBus::UI);
		return;
	}
	UGameplayStatics::PlaySoundAtLocation(WorldContext, Sound, Location, FRotator::ZeroRotator, Vol * VolumeMult, Pitch, 0.f,
		GetAttenuation(Row->Attenuation), GetConcurrency(Row->Concurrency), Owner);
}

void UDLAudioSubsystem::PlaySlot2D(const UObject* WorldContext, FName Slot, float VolumeMult)
{
	float Vol = 1.f, Pitch = 1.f;
	const FDLSoundSlotRow* Row = nullptr;
	if (USoundBase* Sound = PickSound(Slot, Vol, Pitch, &Row))
	{
		UGameplayStatics::PlaySound2D(WorldContext, Sound, Vol * VolumeMult, Pitch, 0.f, GetConcurrency(Row->Concurrency), nullptr, Row->Bus == EDLAudioBus::UI);
	}
}

UAudioComponent* UDLAudioSubsystem::SpawnSlotAttached(FName Slot, USceneComponent* AttachTo, FName Socket, float VolumeMult, float FadeIn)
{
	if (!AttachTo) { return nullptr; }
	float Vol = 1.f, Pitch = 1.f;
	const FDLSoundSlotRow* Row = nullptr;
	USoundBase* Sound = PickSound(Slot, Vol, Pitch, &Row);
	if (!Sound || !Row) { return nullptr; }
	UAudioComponent* AC = UGameplayStatics::SpawnSoundAttached(Sound, AttachTo, Socket, FVector::ZeroVector, EAttachLocation::KeepRelativeOffset,
		/*bStopWhenAttachedToDestroyed*/ true, Vol * VolumeMult, Pitch, 0.f, GetAttenuation(Row->Attenuation), GetConcurrency(Row->Concurrency),
		/*bAutoDestroy*/ !Row->bLoop);
	if (AC)
	{
		AC->SoundClassOverride = GetBusClass(Row->Bus);
		if (Row->Attenuation.IsNone()) { AC->bAllowSpatialization = false; }
		// The row and caller volume already sit in VolumeMultiplier: fade the fader to unit, not to that volume again.
		if (FadeIn > 0.f) { AC->FadeIn(FadeIn, 1.f); }
	}
	return AC;
}

UAudioComponent* UDLAudioSubsystem::SpawnSlot2D(const UObject* WorldContext, FName Slot, float VolumeMult, float FadeIn)
{
	float Vol = 1.f, Pitch = 1.f;
	const FDLSoundSlotRow* Row = nullptr;
	USoundBase* Sound = PickSound(Slot, Vol, Pitch, &Row);
	if (!Sound || !Row) { return nullptr; }
	UAudioComponent* AC = UGameplayStatics::SpawnSound2D(WorldContext, Sound, Vol * VolumeMult, Pitch, 0.f, GetConcurrency(Row->Concurrency),
		/*bPersistAcrossLevelTransition*/ false, /*bAutoDestroy*/ !Row->bLoop);
	if (AC)
	{
		AC->SoundClassOverride = GetBusClass(Row->Bus);
		AC->bIsUISound = Row->Bus == EDLAudioBus::UI;
		// The row and caller volume already sit in VolumeMultiplier: fade the fader to unit, not to that volume again.
		if (FadeIn > 0.f) { AC->FadeIn(FadeIn, 1.f); }
	}
	return AC;
}

void UDLAudioSubsystem::PreloadSlots(FName Group, const TArray<FName>& Slots)
{
	TArray<FSoftObjectPath> Paths;
	for (const FName& Slot : Slots)
	{
		if (const FDLSoundSlotRow* Row = ResolveSlot(Slot))
		{
			for (const TSoftObjectPtr<USoundBase>& S : Row->Sounds) { if (!S.IsNull() && !S.Get()) { Paths.Add(S.ToSoftObjectPath()); } }
		}
	}
	PreloadSoftObjects(Group, Paths);
}

void UDLAudioSubsystem::PreloadSoftObjects(FName Group, const TArray<FSoftObjectPath>& Paths)
{
	if (Paths.Num() == 0) { return; }
	TSharedPtr<FStreamableHandle> H = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate(),
		FStreamableManager::AsyncLoadHighPriority - 10);
	if (H.IsValid()) { LoadGroups.FindOrAdd(Group).Add(H); }
}

void UDLAudioSubsystem::ReleaseGroup(FName Group)
{
	if (TArray<TSharedPtr<FStreamableHandle>>* Handles = LoadGroups.Find(Group))
	{
		for (TSharedPtr<FStreamableHandle>& H : *Handles) { if (H.IsValid()) { H->ReleaseHandle(); } }
		LoadGroups.Remove(Group);
	}
	if (Group == TEXT("OnDemand")) { OnDemandRequested.Empty(); }
}

// ---------------------------------------------------------------------------
// Mix
// ---------------------------------------------------------------------------
USoundClass* UDLAudioSubsystem::GetBusClass(EDLAudioBus Bus) const
{
	const TObjectPtr<USoundClass>* C = BusClasses.Find(Bus);
	return C ? C->Get() : nullptr;
}

USoundAttenuation* UDLAudioSubsystem::GetAttenuation(FName Name) const
{
	if (Name.IsNone()) { return nullptr; }
	if (const TObjectPtr<USoundAttenuation>* Found = AttenuationCache.Find(Name)) { return Found->Get(); }
	const FString Asset = FString::Printf(TEXT("ATT_%s"), *Name.ToString());
	const FString Path = FString::Printf(TEXT("%s/%s.%s"), *UDLAudioSettings::Get()->MixFolder, *Asset, *Asset);
	USoundAttenuation* A = LoadObject<USoundAttenuation>(nullptr, *Path, nullptr, LOAD_NoWarn);
	if (!A) { UE_LOG(LogDLAudio, Warning, TEXT("Missing attenuation %s"), *Path); }
	AttenuationCache.Add(Name, A);
	return A;
}

USoundConcurrency* UDLAudioSubsystem::GetConcurrency(FName Name) const
{
	if (Name.IsNone()) { return nullptr; }
	if (const TObjectPtr<USoundConcurrency>* Found = ConcurrencyCache.Find(Name)) { return Found->Get(); }
	const FString Asset = FString::Printf(TEXT("CON_%s"), *Name.ToString());
	const FString Path = FString::Printf(TEXT("%s/%s.%s"), *UDLAudioSettings::Get()->MixFolder, *Asset, *Asset);
	USoundConcurrency* C = LoadObject<USoundConcurrency>(nullptr, *Path, nullptr, LOAD_NoWarn);
	if (!C) { UE_LOG(LogDLAudio, Warning, TEXT("Missing concurrency %s"), *Path); }
	ConcurrencyCache.Add(Name, C);
	return C;
}

void UDLAudioSubsystem::SetMixActive(const UObject* WorldContext, EDLAudioMix Mix, bool bActive)
{
	const TObjectPtr<USoundMix>* M = Mixes.Find(Mix);
	if (!M || !*M) { return; }
	const bool bIsActive = ActiveMixes.Contains(Mix);
	if (bActive == bIsActive) { return; }
	if (bActive)
	{
		UGameplayStatics::PushSoundMixModifier(WorldContext, *M);
		ActiveMixes.Add(Mix);
	}
	else
	{
		UGameplayStatics::PopSoundMixModifier(WorldContext, *M);
		ActiveMixes.Remove(Mix);
	}
}

void UDLAudioSubsystem::ApplyUserVolumes(const UObject* WorldContext)
{
	const UDLAudioUserSettings* U = UDLAudioUserSettings::GetAudioUserSettings();
	if (!U || !UserVolumeMix || !WorldContext) { return; }

	auto Set = [&](USoundClass* C, float V)
	{
		if (C) { UGameplayStatics::SetSoundMixClassOverride(WorldContext, UserVolumeMix, C, FMath::Clamp(V, 0.f, 1.f), 1.f, 0.1f, /*bApplyToChildren*/ true); }
	};
	Set(MasterClass, U->Master);
	Set(GetBusClass(EDLAudioBus::Music), U->Music);
	Set(GetBusClass(EDLAudioBus::SFX), U->Effects);       // Foley and Creature are children of SFX
	Set(GetBusClass(EDLAudioBus::Voice), U->Voice);
	Set(GetBusClass(EDLAudioBus::Ambience), U->Ambience);
	Set(GetBusClass(EDLAudioBus::UI), U->UI);
	UGameplayStatics::PushSoundMixModifier(WorldContext, UserVolumeMix);   // pushing twice is a no-op for the same mix
	FApp::SetUnfocusedVolumeMultiplier(U->bMuteInBackground ? 0.f : 1.f);
}

FName UDLAudioSubsystem::GetSurfaceName(EPhysicalSurface Surface)
{
	if (Surface == SurfaceType_Default) { return TEXT("Default"); }
	for (const FPhysicalSurfaceName& S : UPhysicsSettings::Get()->PhysicalSurfaces)
	{
		if (S.Type == Surface) { return S.Name; }
	}
	return TEXT("Default");
}
