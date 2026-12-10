#include "CoreSystems/Story/DLStoryDataLayerController.h"
#include "CoreSystems/Story/DLStoryStateComponent.h"
#include "CoreSystems/DLCoreTypes.h"

#include "Engine/World.h"
#include "TimerManager.h"
#include "WorldPartition/DataLayer/DataLayerAsset.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"
#include "WorldPartition/DataLayer/DataLayerManager.h"

ADLStoryDataLayerController::ADLStoryDataLayerController()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false; // server-only logic; data layer runtime states replicate through World Partition
	SetHidden(true);
}

void ADLStoryDataLayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!HasAuthority()) return;

	// The GameState components begin play in the same frame; retry until the story component exists and has loaded.
	GetWorldTimerManager().SetTimer(RetryTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (UDLStoryStateComponent* S = UDLStoryStateComponent::Get(this))
		{
			GetWorldTimerManager().ClearTimer(RetryTimer);
			Bound = S;
			S->OnStoryStateChanged.AddUniqueDynamic(this, &ADLStoryDataLayerController::HandleStateChanged);
			ApplyAll();
		}
	}), 0.2f, true, 0.f);
}

void ADLStoryDataLayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(RetryTimer);
	if (UDLStoryStateComponent* S = Bound.Get())
	{
		S->OnStoryStateChanged.RemoveDynamic(this, &ADLStoryDataLayerController::HandleStateChanged);
	}
	Bound.Reset();
	Super::EndPlay(EndPlayReason);
}

void ADLStoryDataLayerController::ApplyAll()
{
	const UDLStoryStateComponent* S = Bound.Get();
	if (!S) return;
	for (const FDLStoryDataLayerBinding& B : Bindings)
	{
		ApplyBinding(B, S->IsStateSet(B.StoryState));
	}
}

void ADLStoryDataLayerController::HandleStateChanged(FName State, bool bIsSet, bool bInitial)
{
	for (const FDLStoryDataLayerBinding& B : Bindings)
	{
		if (B.StoryState == State) ApplyBinding(B, bIsSet);
	}
}

void ADLStoryDataLayerController::ApplyBinding(const FDLStoryDataLayerBinding& B, bool bIsSet)
{
	UDataLayerManager* Manager = UDataLayerManager::GetDataLayerManager(this);
	if (!Manager)
	{
		UE_LOG(LogDLCore, Warning, TEXT("Story data layers: no DataLayerManager (is World Partition enabled?)."));
		return;
	}
	auto SetLayer = [Manager](const UDataLayerAsset* Asset, bool bActive)
	{
		if (!Asset) return;
		if (const UDataLayerInstance* Inst = Manager->GetDataLayerInstanceFromAsset(Asset))
		{
			Manager->SetDataLayerInstanceRuntimeState(Inst, bActive ? EDataLayerRuntimeState::Activated : EDataLayerRuntimeState::Unloaded);
		}
		else
		{
			UE_LOG(LogDLCore, Warning, TEXT("Story data layers: %s is not in this world."), *GetNameSafe(Asset));
		}
	};
	SetLayer(B.LayerWhenSet, bIsSet);
	SetLayer(B.LayerWhenUnset, !bIsSet);
}
