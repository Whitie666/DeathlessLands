#include "Audio/DLAmbienceComponent.h"
#include "Audio/DLAmbienceZone.h"
#include "Audio/DLAudioSettings.h"
#include "Audio/DLAudioSubsystem.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "Components/AudioComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "TimerManager.h"
#include "Movement/DLCharacterMovementComponent.h"

namespace DLAudioAmbiencePrivate
{
	constexpr float AmbTickInterval = 0.25f;
	constexpr float AmbRoofCheckInterval = 1.0f;
	constexpr float AmbRoofTraceUp = 2500.f;        // 25 m
	constexpr float AmbSpeedOfSound = 34300.f;       // cm/s

	const TCHAR* AmbSeasonName(int32 S)
	{
		switch (S) { case 0: return TEXT("Spring"); case 1: return TEXT("Summer"); case 2: return TEXT("Fall"); default: return TEXT("Winter"); }
	}
}
using namespace DLAudioAmbiencePrivate;

UDLAmbienceComponent::UDLAmbienceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = AmbTickInterval;
	SetIsReplicatedByDefault(false);
}

void UDLAmbienceComponent::BeginPlay()
{
	Super::BeginPlay();
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	bLocal = PC && PC->IsLocalController() && GetNetMode() != NM_DedicatedServer;
	SetComponentTickEnabled(bLocal);
	if (bLocal) { BuildRegionIndex(); }
}

void UDLAmbienceComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	for (FLoop* L : { &Bed, &Layer, &Precip, &Wind, &Extra })
	{
		if (UAudioComponent* C = L->Comp.Get()) { C->Stop(); C->DestroyComponent(); }
	}
	if (UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this))
	{
		A->ReleaseGroup(TEXT("Region"));
		A->ReleaseGroup(TEXT("OnDemand"));
		A->SetMixActive(this, EDLAudioMix::Underwater, false);
		A->SetMixActive(this, EDLAudioMix::MuteAll, false);
	}
	Super::EndPlay(Reason);
}

void UDLAmbienceComponent::BuildRegionIndex()
{
	const UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	const UDataTable* T = A ? A->GetAmbienceZones() : nullptr;
	if (!T) { return; }
	T->ForeachRow<FDLAmbienceZoneRow>(TEXT("AmbIndex"), [this](const FName& Name, const FDLAmbienceZoneRow& Row)
	{
		if (Row.Zone == TEXT("Region")) { RegionDefaultRow.Add(Row.Region, Name); }
	});
}

void UDLAmbienceComponent::OnRegionChanged(FName NewRegion)
{
	CurrentRegion = NewRegion;
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	const UDataTable* T = A ? A->GetAmbienceZones() : nullptr;
	if (!A || !T) { return; }

	// Keep only this region's ambience in memory. On-demand slots (beds asked for before the preload finished,
	// creatures, skills, stingers) are dropped too: playing sounds keep their own reference, and a slot is simply
	// requested again the next time it is used.
	A->ReleaseGroup(TEXT("Region"));
	A->ReleaseGroup(TEXT("OnDemand"));
	TArray<FName> Slots;
	T->ForeachRow<FDLAmbienceZoneRow>(TEXT("AmbPreload"), [&](const FName&, const FDLAmbienceZoneRow& Row)
	{
		if (Row.Region != NewRegion) { return; }
		Slots.Add(Row.BedDay); Slots.Add(Row.BedNight); Slots.Add(Row.Layer);
		for (const FString& S : Row.Spots) { FString L, R; Slots.Add(FName(*(S.Split(TEXT(":"), &L, &R) ? L : S))); }
	});
	Slots.RemoveAll([](const FName& N) { return N.IsNone(); });
	A->PreloadSlots(TEXT("Region"), Slots);
}

void UDLAmbienceComponent::UpdateLoop(FLoop& Loop, FName WantedSlot, float WantedVolume, float Fade)
{
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	if (!A) { return; }
	if (WantedVolume <= 0.01f) { WantedSlot = NAME_None; }

	if (Loop.Slot != WantedSlot || (!WantedSlot.IsNone() && !Loop.Comp.IsValid()))
	{
		if (UAudioComponent* Old = Loop.Comp.Get()) { Old->bAutoDestroy = true; Old->FadeOut(Fade, 0.f); }
		Loop.Comp = nullptr;
		Loop.Slot = WantedSlot;
		Loop.Volume = WantedVolume;
		if (!WantedSlot.IsNone())
		{
			// Null while the region's sounds are still loading: retried next tick.
			// Spawn at unit multiplier (row volume only) and let the fader carry WantedVolume,
			// so the AdjustVolume below sets an absolute level as the weather/roof scaling changes.
			UAudioComponent* C = A->SpawnSlot2D(this, WantedSlot, 1.f, 0.f);
			if (C)
			{
				if (Fade > 0.f) { C->FadeIn(Fade, WantedVolume); }
				else { C->AdjustVolume(0.f, WantedVolume); }
			}
			Loop.Comp = C;
			if (!C) { Loop.Slot = NAME_None; }
		}
		return;
	}
	if (UAudioComponent* C = Loop.Comp.Get(); C && FMath::Abs(Loop.Volume - WantedVolume) > 0.04f)
	{
		C->AdjustVolume(1.0f, WantedVolume);
		Loop.Volume = WantedVolume;
	}
}

bool UDLAmbienceComponent::SpotConditionPasses(const FString& Cond, bool bNight, int32 Season, const FName& Weather) const
{
	// "Night", "Day", "Spring|Summer", "Night+Summer", "Clear", "Rain"
	TArray<FString> AllOf;
	Cond.ParseIntoArray(AllOf, TEXT("+"));
	for (const FString& Group : AllOf)
	{
		TArray<FString> AnyOf;
		Group.ParseIntoArray(AnyOf, TEXT("|"));
		bool bAny = false;
		for (const FString& C : AnyOf)
		{
			if (C == TEXT("Night")) { bAny |= bNight; }
			else if (C == TEXT("Day")) { bAny |= !bNight; }
			else if (C == TEXT("Clear")) { bAny |= Weather == TEXT("W_Clear") || Weather == TEXT("W_FewClouds"); }
			else if (C == TEXT("Rain")) { bAny |= Weather.ToString().Contains(TEXT("Rain")) || Weather == TEXT("W_Downpour") || Weather == TEXT("W_Thunderstorm"); }
			else { bAny |= C == AmbSeasonName(Season); }
		}
		if (!bAny) { return false; }
	}
	return true;
}

void UDLAmbienceComponent::UpdateSpots(float Dt, const FVector& Listener, bool bNight, int32 Season, const FName& Weather)
{
	SpotTimer -= Dt;
	if (SpotTimer > 0.f || !CurrentRow || CurrentRow->Spots.Num() == 0) { return; }
	SpotTimer = FMath::FRandRange(CurrentRow->SpotIntervalMin, FMath::Max(CurrentRow->SpotIntervalMin, CurrentRow->SpotIntervalMax));

	TArray<FName, TInlineAllocator<16>> Candidates;
	for (const FString& Entry : CurrentRow->Spots)
	{
		FString Slot = Entry, Cond;
		if (Entry.Split(TEXT(":"), &Slot, &Cond) && !SpotConditionPasses(Cond, bNight, Season, Weather)) { continue; }
		Candidates.Add(FName(*Slot));
	}
	if (Candidates.Num() == 0) { return; }

	const float Dist = FMath::FRandRange(CurrentRow->SpotDistanceMin, CurrentRow->SpotDistanceMax) * 100.f;
	const float Yaw = FMath::FRandRange(0.f, 360.f);
	const FVector Pos = Listener + FRotator(0.f, Yaw, 0.f).Vector() * Dist + FVector(0, 0, FMath::FRandRange(-200.f, 1000.f));
	if (UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this))
	{
		A->PlaySlotAtLocation(this, Candidates[FMath::RandRange(0, Candidates.Num() - 1)], Pos, bUnderRoof ? 0.5f : 1.f);
	}
}

void UDLAmbienceComponent::UpdateThunder(float Dt, float ThunderAmount, const FName& Slot)
{
	if (ThunderAmount <= 0.05f || Slot.IsNone()) { return; }
	ThunderTimer -= Dt;
	if (ThunderTimer > 0.f) { return; }

	const UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	const UDataTable* T = A ? A->GetWeatherAudio() : nullptr;
	const FDLWeatherAudioRow* Row = nullptr;
	if (T) { T->ForeachRow<FDLWeatherAudioRow>(TEXT("Thunder"), [&](const FName&, const FDLWeatherAudioRow& R) { if (!Row && R.Thunder == Slot) { Row = &R; } }); }
	const float Min = Row ? Row->ThunderIntervalMin : 12.f, Max = Row ? Row->ThunderIntervalMax : 45.f;
	ThunderTimer = FMath::FRandRange(Min, Max) / FMath::Max(0.25f, ThunderAmount);

	// Strike somewhere 300 m .. 3 km away; the rumble arrives later and quieter the further it is.
	const float DistCm = FMath::FRandRange(30000.f, 300000.f);
	const float Delay = DistCm / AmbSpeedOfSound;
	const float Vol = FMath::GetMappedRangeValueClamped(FVector2D(30000.f, 300000.f), FVector2D(1.f, 0.35f), DistCm) * (bUnderRoof ? 0.6f : 1.f);
	const FName Use = DistCm < 60000.f ? FName(*(Slot.ToString() + TEXT(".Near"))) : Slot;

	FTimerHandle H;
	TWeakObjectPtr<UDLAmbienceComponent> WeakThis(this);
	GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([WeakThis, Use, Slot, Vol]()
	{
		if (!WeakThis.IsValid()) { return; }
		if (UDLAudioSubsystem* Audio = UDLAudioSubsystem::Get(WeakThis.Get()))
		{
			Audio->PlaySlot2D(WeakThis.Get(), Audio->HasSlot(Use) ? Use : Slot, Vol);
		}
	}), FMath::Max(0.01f, Delay), false);
}

void UDLAmbienceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	UDLAudioSubsystem* A = UDLAudioSubsystem::Get(this);
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	if (!PC || !PC->PlayerCameraManager || !A) { return; }

	const UDLAudioSettings* S = UDLAudioSettings::Get();
	const FVector Listener = PC->PlayerCameraManager->GetCameraLocation();

	// No world environment (main menu, or a client before the GameState arrives): no world ambience.
	// The menu theme plays from UDLMusicComponent instead of the Hearthmere region bed.
	if (!Env)
	{
		UpdateLoop(Bed, NAME_None, 0.f, S->BedCrossfade);
		UpdateLoop(Layer, NAME_None, 0.f, S->BedCrossfade);
		UpdateLoop(Precip, NAME_None, 0.f, 3.f);
		UpdateLoop(Wind, NAME_None, 0.f, 3.f);
		UpdateLoop(Extra, NAME_None, 0.f, 3.f);
		return;
	}

	// ---- Where are we
	const FName Region = Env->GetRegionAt(Listener);
	if (Region != CurrentRegion) { OnRegionChanged(Region); }

	FName RowName;
	if (const UDLAmbienceZoneSubsystem* Zones = GetWorld()->GetSubsystem<UDLAmbienceZoneSubsystem>())
	{
		if (const ADLAmbienceZone* Z = Zones->FindZoneAt(Listener)) { RowName = Z->ZoneRow; }
	}
	if (RowName.IsNone()) { if (const FName* D = RegionDefaultRow.Find(Region)) { RowName = *D; } }
	const UDataTable* ZT = A->GetAmbienceZones();
	CurrentRow = (ZT && !RowName.IsNone()) ? ZT->FindRow<FDLAmbienceZoneRow>(RowName, TEXT(""), false) : nullptr;
	CurrentRowName = CurrentRow ? RowName : NAME_None;

	// ---- Mute-all zone (Silent Abbey)
	const bool bWantMute = CurrentRow && CurrentRow->bMuteAll;
	if (bWantMute != bMuted) { A->SetMixActive(this, EDLAudioMix::MuteAll, bWantMute); bMuted = bWantMute; }

	// ---- Underwater
	const ACharacter* Hero = Cast<ACharacter>(PC->GetPawn());
	const UCharacterMovementComponent* CMC = Hero ? Hero->GetCharacterMovement() : nullptr;
	// Heroes swim in the custom EDLMoveMode::Swim mode (IsSwimming() is false there); other movers use MOVE_Swimming.
	const UDLCharacterMovementComponent* AmbDLMove = Cast<UDLCharacterMovementComponent>(CMC);
	const bool bNowUnder = (AmbDLMove && AmbDLMove->IsSwimmingDL() && AmbDLMove->IsUnderwater())
		|| (CMC && CMC->IsSwimming() && CMC->ImmersionDepth() > 0.9f);
	if (bNowUnder != bUnderwater) { A->SetMixActive(this, EDLAudioMix::Underwater, bNowUnder); bUnderwater = bNowUnder; }

	// ---- Roof check (rain on roof, muffled wind)
	RoofTimer -= DeltaTime;
	if (RoofTimer <= 0.f)
	{
		RoofTimer = AmbRoofCheckInterval;
		FCollisionQueryParams P(SCENE_QUERY_STAT(DLAmbRoof), false, PC->GetPawn());
		FHitResult Hit;
		bUnderRoof = GetWorld()->LineTraceSingleByChannel(Hit, Listener, Listener + FVector(0, 0, AmbRoofTraceUp), ECC_Visibility, P);
	}

	// ---- Time / season / weather
	const bool bNight = Env && Env->IsNight();
	const int32 Season = Env ? static_cast<int32>(Env->GetSeason()) : 0;
	const FName Weather = Env ? Env->GetWeatherInRegion(Region) : FName(TEXT("W_Clear"));
	const FDLWeatherVisual Visual = Env ? Env->GetRegionVisual(Region) : FDLWeatherVisual();
	const FDLWeatherAudioRow* WRow = A->GetWeatherAudio() ? A->GetWeatherAudio()->FindRow<FDLWeatherAudioRow>(Weather, TEXT(""), false) : nullptr;

	// ---- Beds
	FName BedSlot = NAME_None, LayerSlot = NAME_None;
	if (bUnderwater) { BedSlot = TEXT("Ambience.Underwater"); }
	else if (CurrentRow)
	{
		BedSlot = (bNight && !CurrentRow->BedNight.IsNone()) ? CurrentRow->BedNight : CurrentRow->BedDay;
		LayerSlot = CurrentRow->Layer;
	}
	const float BedVol = (WRow ? WRow->BedDuck : 1.f) * (bUnderRoof && !bUnderwater ? 0.7f : 1.f);
	UpdateLoop(Bed, BedSlot, BedVol, S->BedCrossfade);
	UpdateLoop(Layer, LayerSlot, bUnderwater ? 0.f : 1.f, S->BedCrossfade);

	// ---- Weather loops (volumes follow the blended visual, so a storm fades in with the clouds)
	FName PrecipSlot = (WRow && !bUnderwater) ? WRow->PrecipLoop : NAME_None;
	if (!PrecipSlot.IsNone() && bUnderRoof)
	{
		const FName Roof(*(PrecipSlot.ToString() + TEXT(".Roof")));
		if (A->HasSlot(Roof)) { PrecipSlot = Roof; }
	}
	UpdateLoop(Precip, PrecipSlot, FMath::Clamp(Visual.PrecipRate, 0.f, 1.f) * (bUnderRoof ? 0.8f : 1.f), 3.f);
	UpdateLoop(Wind, (WRow && !bUnderwater) ? WRow->WindLoop : NAME_None, FMath::Clamp(Visual.Wind, 0.f, 1.f) * (bUnderRoof ? 0.4f : 1.f), 3.f);
	UpdateLoop(Extra, (WRow && !bUnderwater) ? WRow->ExtraLoop : NAME_None, bUnderRoof ? 0.4f : 1.f, 3.f);
	UpdateThunder(DeltaTime, bUnderwater ? 0.f : Visual.Thunder, WRow ? WRow->Thunder : NAME_None);

	// ---- Spots
	if (!bUnderwater && !(WRow && WRow->bSilenceSpots)) { UpdateSpots(DeltaTime, Listener, bNight, Season, Weather); }
}

FString UDLAmbienceComponent::GetDebugString() const
{
	return FString::Printf(TEXT("Region %s | Row %s | Bed %s | Layer %s | Precip %s | Wind %s | Extra %s | Roof %d | Under %d"),
		*CurrentRegion.ToString(), *CurrentRowName.ToString(), *Bed.Slot.ToString(), *Layer.Slot.ToString(),
		*Precip.Slot.ToString(), *Wind.Slot.ToString(), *Extra.Slot.ToString(), bUnderRoof ? 1 : 0, bUnderwater ? 1 : 0);
}
