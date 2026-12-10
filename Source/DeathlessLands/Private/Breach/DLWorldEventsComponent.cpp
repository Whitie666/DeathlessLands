#include "Breach/DLWorldEventsComponent.h"

#include "Breach/DLBreachSettings.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundBase.h"

UDLWorldEventsComponent::UDLWorldEventsComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLWorldEventsComponent* UDLWorldEventsComponent::GetWorldEvents(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS ? GS->FindComponentByClass<UDLWorldEventsComponent>() : nullptr;
}

void UDLWorldEventsComponent::BeginPlay()
{
	Super::BeginPlay();
	Markers.Owner = this;
}

void UDLWorldEventsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLWorldEventsComponent, Markers);
}

void UDLWorldEventsComponent::UpsertMarker(const FDLWorldEventMarker& Marker)
{
	Markers.Owner = this;
	for (FDLWorldEventMarker& M : Markers.Items)
	{
		if (M.Id == Marker.Id)
		{
			// Keep the fast-array bookkeeping (ReplicationID / key) of the existing item.
			const int32 RepId = M.ReplicationID;
			const int32 RepKey = M.ReplicationKey;
			const int32 MostRecent = M.MostRecentArrayReplicationKey;
			M = Marker;
			M.ReplicationID = RepId;
			M.ReplicationKey = RepKey;
			M.MostRecentArrayReplicationKey = MostRecent;
			Markers.MarkItemDirty(M);
			ReceivedAt.Add(Marker.Id, FPlatformTime::Seconds());
			NotifyMarkersChanged();
			return;
		}
	}
	FDLWorldEventMarker& Added = Markers.Items.Add_GetRef(Marker);
	Markers.MarkItemDirty(Added);
	ReceivedAt.Add(Marker.Id, FPlatformTime::Seconds());
	NotifyMarkersChanged();
}

void UDLWorldEventsComponent::RemoveMarker(int32 Id)
{
	const int32 Removed = Markers.Items.RemoveAll([Id](const FDLWorldEventMarker& M) { return M.Id == Id; });
	if (Removed > 0)
	{
		Markers.MarkArrayDirty();
		ReceivedAt.Remove(Id);
		NotifyMarkersChanged();
	}
}

bool UDLWorldEventsComponent::FindMarker(int32 Id, FDLWorldEventMarker& Out) const
{
	for (const FDLWorldEventMarker& M : Markers.Items)
	{
		if (M.Id == Id) { Out = M; return true; }
	}
	return false;
}

float UDLWorldEventsComponent::GetLiveRemaining(const FDLWorldEventMarker& Marker) const
{
	const double* At = ReceivedAt.Find(Marker.Id);
	const double Elapsed = At ? FPlatformTime::Seconds() - *At : 0.0;
	return FMath::Max(0.f, Marker.RemainingSeconds - static_cast<float>(Elapsed));
}

void UDLWorldEventsComponent::NotifyMarkersChanged()
{
	OnMarkersChanged.Broadcast();
}

void UDLWorldEventsComponent::Announce(EDLWorldAnnouncement Kind, const FText& Text, const FVector& Location)
{
	MulticastAnnounce(Kind, Text, Location);
}

void UDLWorldEventsComponent::MulticastAnnounce_Implementation(EDLWorldAnnouncement Kind, const FText& Text, FVector_NetQuantize Location)
{
	if (GetNetMode() != NM_DedicatedServer)
	{
		if (const TSoftObjectPtr<USoundBase>* Sound = UDLBreachSettings::Get()->AnnouncementSounds.Find(Kind))
		{
			if (USoundBase* S = Sound->LoadSynchronous()) { UGameplayStatics::PlaySound2D(this, S); }
		}
	}
	OnAnnouncement.Broadcast(Kind, Text, Location);
}
