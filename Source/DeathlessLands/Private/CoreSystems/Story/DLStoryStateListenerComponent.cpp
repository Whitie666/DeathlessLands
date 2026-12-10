#include "CoreSystems/Story/DLStoryStateListenerComponent.h"
#include "CoreSystems/Story/DLStoryStateComponent.h"
#include "CoreSystems/Environment/DLSeasonCalendar.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"

UDLStoryStateListenerComponent::UDLStoryStateListenerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UDLStoryStateListenerComponent::BeginPlay()
{
	Super::BeginPlay();
	TryBind();
	if (!Bound.IsValid())
	{
		// Clients: the GameState can arrive after level actors begin play.
		if (UWorld* World = GetWorld())
		{
			GameStateSetHandle = World->GameStateSetEvent.AddUObject(this, &UDLStoryStateListenerComponent::HandleGameStateSet);
		}
	}
}

void UDLStoryStateListenerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UDLStoryStateComponent* S = Bound.Get())
	{
		S->OnStoryStateChanged.RemoveDynamic(this, &UDLStoryStateListenerComponent::HandleStateChanged);
	}
	Bound.Reset();
	if (UWorld* World = GetWorld())
	{
		World->GameStateSetEvent.Remove(GameStateSetHandle);
	}
	GameStateSetHandle.Reset();
	Super::EndPlay(EndPlayReason);
}

void UDLStoryStateListenerComponent::HandleGameStateSet(AGameStateBase*)
{
	TryBind();
	if (Bound.IsValid())
	{
		if (UWorld* World = GetWorld()) World->GameStateSetEvent.Remove(GameStateSetHandle);
		GameStateSetHandle.Reset();
	}
}

void UDLStoryStateListenerComponent::TryBind()
{
	if (Bound.IsValid()) return;
	UDLStoryStateComponent* S = UDLStoryStateComponent::Get(this);
	if (!S) return;
	Bound = S;
	S->OnStoryStateChanged.AddUniqueDynamic(this, &UDLStoryStateListenerComponent::HandleStateChanged);
	Apply(S->IsStateSet(StoryState), true);
}

void UDLStoryStateListenerComponent::HandleStateChanged(FName State, bool bIsSet, bool bInitial)
{
	if (State == StoryState)
	{
		Apply(bIsSet, bInitial);
	}
}

void UDLStoryStateListenerComponent::Apply(bool bIsSet, bool bInitial)
{
	if (bApplied && bIsSet == bLastSet) return;
	bApplied = true;
	bLastSet = bIsSet;

	if (AActor* Owner = GetOwner())
	{
		bool bVisible = true;
		switch (Action)
		{
		case EDLStoryListenerAction::ShowWhenSet: bVisible = bIsSet; break;
		case EDLStoryListenerAction::HideWhenSet: bVisible = !bIsSet; break;
		default: break;
		}
		if (Action != EDLStoryListenerAction::EventOnly)
		{
			Owner->SetActorHiddenInGame(!bVisible);
			Owner->SetActorEnableCollision(bVisible);
		}
	}
	OnStoryStateApplied.Broadcast(bIsSet, bInitial);
}

float UDLStoryStateListenerComponent::GetSecondsSinceSet() const
{
	const UDLStoryStateComponent* S = Bound.Get();
	const int64 T = S ? S->GetStateSetUnixTime(StoryState) : 0;
	return T > 0 ? float(FDLSeasonCalendar::NowUnix() - T) : 0.f;
}
