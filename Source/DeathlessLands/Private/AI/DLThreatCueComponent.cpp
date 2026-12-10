#include "AI/DLThreatCueComponent.h"

#include "Audio/DLSoundLibrary.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

UDLThreatCueComponent::UDLThreatCueComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	CueSoundSlots.Add(EDLEnemyCue::AssistJoining, TEXT("Combat.Assist.Warning"));
	CueSoundSlots.Add(EDLEnemyCue::AlarmRaised, TEXT("Combat.Assist.Warning"));
}

void UDLThreatCueComponent::ClientEnemyCue_Implementation(AActor* Enemy, EDLEnemyCue Cue)
{
	if (const TObjectPtr<USoundBase>* Sound = CueSounds.Find(Cue); Sound && *Sound)
	{
		UGameplayStatics::PlaySound2D(this, *Sound);
	}
	else if (const FName* Slot = CueSoundSlots.Find(Cue); Slot && !Slot->IsNone())
	{
		UDLSoundLibrary::PlaySlot2D(this, *Slot);
	}
	if (Enemy && (Cue == EDLEnemyCue::AssistJoining || Cue == EDLEnemyCue::AlarmRaised || Cue == EDLEnemyCue::Noticed))
	{
		const UWorld* World = GetWorld();
		const double Now = World ? World->GetTimeSeconds() : 0.0;
		FMarker* Existing = Markers.FindByPredicate([Enemy](const FMarker& M) { return M.Enemy.Get() == Enemy; });
		FMarker& M = Existing ? *Existing : Markers.AddDefaulted_GetRef();
		M.Enemy = Enemy;
		M.Cue = Cue;
		M.Until = Now + MarkerSeconds;
	}
	OnEnemyCue.Broadcast(Enemy, Cue);
}

const TArray<UDLThreatCueComponent::FMarker>& UDLThreatCueComponent::GetMarkers()
{
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	Markers.RemoveAll([Now](const FMarker& M) { return !M.Enemy.IsValid() || M.Until < Now; });
	return Markers;
}
