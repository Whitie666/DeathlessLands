#include "Quests/DLWaystone.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLQuestWorldSubsystem.h"

#include "Components/ArrowComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerState.h"

ADLWaystone::ADLWaystone()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;   // static level actor, same on every machine

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	ReturnPoint = CreateDefaultSubobject<UArrowComponent>(TEXT("ReturnPoint"));
	ReturnPoint->SetupAttachment(Mesh);
	ReturnPoint->SetRelativeLocation(FVector(300.f, 0.f, 100.f));
	ReturnPoint->ArrowColor = FColor(176, 96, 255);
}

void ADLWaystone::BeginPlay()
{
	Super::BeginPlay();
	if (UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this)) W->RegisterWaystone(this);
}

void ADLWaystone::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this)) W->UnregisterWaystone(this);
	Super::EndPlay(EndPlayReason);
}

FTransform ADLWaystone::GetReturnTransform() const
{
	return ReturnPoint ? ReturnPoint->GetComponentTransform() : GetActorTransform();
}

void ADLWaystone::Use(APlayerState* Hero)
{
	if (UDLExplorationComponent* E = UDLExplorationComponent::FindFor(Hero)) E->AttuneWaystone(WaystoneId);
}

bool ADLWaystone::IsAttunedForLocalHero() const
{
	const UDLExplorationComponent* E = UDLExplorationComponent::GetLocal(this);
	return E && E->IsWaystoneAttuned(WaystoneId);
}
