#include "CoreSystems/Environment/DLHeatSourceComponent.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "Engine/World.h"

UDLHeatSourceComponent::UDLHeatSourceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

float UDLHeatSourceComponent::GetEffectiveRadius() const
{
	return Radius > 0.f ? Radius : UDLCoreSystemsSettings::Get()->DefaultHeatRadius;
}

void UDLHeatSourceComponent::OnRegister()
{
	Super::OnRegister();
	if (UWorld* World = GetWorld())
	{
		if (World->IsGameWorld())
		{
			if (UDLHeatSourceSubsystem* Sub = World->GetSubsystem<UDLHeatSourceSubsystem>()) Sub->Register(this);
		}
	}
}

void UDLHeatSourceComponent::OnUnregister()
{
	if (UWorld* World = GetWorld())
	{
		if (UDLHeatSourceSubsystem* Sub = World->GetSubsystem<UDLHeatSourceSubsystem>()) Sub->Unregister(this);
	}
	Super::OnUnregister();
}

bool UDLHeatSourceSubsystem::IsNearHeat(const FVector& Location) const
{
	for (const TWeakObjectPtr<UDLHeatSourceComponent>& Weak : Sources)
	{
		const UDLHeatSourceComponent* C = Weak.Get();
		if (!C || !C->bLit) continue;
		const float R = C->GetEffectiveRadius();
		if (FVector::DistSquared(C->GetComponentLocation(), Location) <= R * R) return true;
	}
	return false;
}
