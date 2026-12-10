#include "Crafting/DLCraftingStationComponent.h"
#include "Crafting/DLCraftingSubsystem.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

UDLCraftingStationComponent::UDLCraftingStationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLCraftingStationComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UDLCraftingSubsystem* S = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr) S->RegisterStation(this);
}

void UDLCraftingStationComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UDLCraftingSubsystem* S = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr) S->UnregisterStation(this);
	Super::EndPlay(Reason);
}

void UDLCraftingStationComponent::SetOpen(bool bInOpen)
{
	bOpen = bInOpen;
}

void UDLCraftingStationComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLCraftingStationComponent, bOpen);
	DOREPLIFETIME(UDLCraftingStationComponent, Services);   // crafting_ui
}
