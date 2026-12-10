#include "WorldSpawn/DLWorldSpawnPOI.h"
#include "Quests/DLQuestPOIComponent.h"
#include "Quests/DLQuestWorldSubsystem.h"

#include "Net/UnrealNetwork.h"

ADLWorldSpawnPOI::ADLWorldSpawnPOI()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetReplicatingMovement(false);
	bAlwaysRelevant = true;          // a handful of actors; quest markers need them anywhere on the map
	SetNetUpdateFrequency(0.2f);     // nothing changes after spawn
	SetCanBeDamaged(false);
	SetHidden(true);

	POI = CreateDefaultSubobject<UDLQuestPOIComponent>(TEXT("POI"));
	RootComponent = POI;
}

void ADLWorldSpawnPOI::InitPOI(FName InPoiId, float InRadius_m, FName InObjectiveType, FName InSourceRow)
{
	PoiId = InPoiId;
	PoiRadius_m = FMath::Max(0.f, InRadius_m);
	ObjectiveType = InObjectiveType;
	SourceRow = InSourceRow;
	Tags.AddUnique(TEXT("DLWorldSpawn"));
	ApplyPoi();
}

void ADLWorldSpawnPOI::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ADLWorldSpawnPOI, PoiId, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLWorldSpawnPOI, PoiRadius_m, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLWorldSpawnPOI, ObjectiveType, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLWorldSpawnPOI, SourceRow, COND_InitialOnly);
}

void ADLWorldSpawnPOI::BeginPlay()
{
	Super::BeginPlay();
	ApplyPoi();
}

void ADLWorldSpawnPOI::OnRep_PoiId()
{
	ApplyPoi();
}

void ADLWorldSpawnPOI::ApplyPoi()
{
	if (!POI || PoiId.IsNone())
	{
		return;
	}
	UDLQuestWorldSubsystem* W = (GetWorld() && GetWorld()->IsGameWorld()) ? UDLQuestWorldSubsystem::Get(this) : nullptr;
	// OnRegister ran when the actor was created, before the id was known (RegisterPOI ignores None).
	if (W && POI->Id != PoiId && !POI->Id.IsNone())
	{
		W->UnregisterPOI(POI);
	}
	POI->Id = PoiId;
	POI->Radius_m = PoiRadius_m;
	if (!ObjectiveType.IsNone())
	{
		POI->ObjectiveType = ObjectiveType;
	}
	if (W && POI->IsRegistered() && W->FindPOI(PoiId) != POI)
	{
		W->RegisterPOI(POI);
	}
}
