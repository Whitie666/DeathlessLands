#include "DLNav/DLNavProbe.h"

#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "WorldPartition/WorldPartition.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "NavigationInvokerComponent.h"

ADLNavProbe::ADLNavProbe()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetCanBeDamaged(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Invoker = CreateDefaultSubobject<UNavigationInvokerComponent>(TEXT("NavInvoker"));
	StreamingSource = CreateDefaultSubobject<UWorldPartitionStreamingSourceComponent>(TEXT("StreamingSource"));
}

void ADLNavProbe::SetRadius(float GenerationRadius_cm, float RemovalRadius_cm)
{
	if (Invoker)
	{
		// The navigation system copies the radii when the invoker registers (on activation): changing them on an active
		// invoker does nothing until it registers again. R7: this was why the first self test only built ~30 m (the
		// component default) around the probe.
		Invoker->Deactivate();
		Invoker->SetGenerationRadii(GenerationRadius_cm, FMath::Max(RemovalRadius_cm, GenerationRadius_cm));
		Invoker->Activate(true);
	}
}

bool ADLNavProbe::IsStreamingDone() const
{
	const UWorld* World = GetWorld();
	if (!World || !World->GetWorldPartition() || !StreamingSource)
	{
		return true;
	}
	return StreamingSource->IsStreamingCompleted();
}
