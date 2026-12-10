#include "Breach/DLBreachAnchor.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "Components/BillboardComponent.h"

ADLBreachAnchor::ADLBreachAnchor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetHidden(true);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
#if WITH_EDITORONLY_DATA
	Sprite = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("Sprite"));
	if (Sprite) { Sprite->SetupAttachment(RootComponent); }
	bIsSpatiallyLoaded = false;   // World Partition: always loaded (tiny), the director needs all of them
#endif
}

void ADLBreachAnchor::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->RegisterAnchor(this); }
	}
}

void ADLBreachAnchor::EndPlay(const EEndPlayReason::Type Reason)
{
	if (HasAuthority())
	{
		if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->UnregisterAnchor(this); }
	}
	Super::EndPlay(Reason);
}
