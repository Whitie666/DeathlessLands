#include "Quests/DLQuestPOIComponent.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLQuestHooks.h"
#include "Quests/DLQuestWorldSubsystem.h"

#include "GameFramework/PlayerState.h"

UDLQuestPOIComponent::UDLQuestPOIComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UDLQuestPOIComponent::OnRegister()
{
	Super::OnRegister();
	if (GetWorld() && GetWorld()->IsGameWorld())
	{
		if (UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this)) W->RegisterPOI(this);
	}
}

void UDLQuestPOIComponent::OnUnregister()
{
	if (GetWorld() && GetWorld()->IsGameWorld())
	{
		if (UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this)) W->UnregisterPOI(this);
	}
	Super::OnUnregister();
}

float UDLQuestPOIComponent::GetRadius_cm() const
{
	if (Radius_m > 0.f) return Radius_m * 100.f;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const FDLQuestPOIRow* Row = DB ? DB->FindPOI(Id) : nullptr;
	return (Row ? Row->Radius_m : 15.f) * 100.f;
}

void UDLQuestPOIComponent::ReportInteract(APlayerState* Hero, int32 Count)
{
	if (!Hero || !GetOwner() || !GetOwner()->HasAuthority()) return;
	// Break (camps) is a group objective, the rest are personal.
	if (ObjectiveType == TEXT("Break"))
	{
		UDLQuestEvents::ReportGroupEvent(Hero, ObjectiveType, Id, Count);
	}
	else
	{
		UDLQuestEvents::ReportEvent(Hero, ObjectiveType, Id, Count);
	}
	// HF1: a pickup point of a Collect step (DT_QuestItemSources) hands over the quest item.
	FDLQuestItemHooks::OnInteract(Hero, Id);
}

bool UDLQuestPOIComponent::IsObjectiveForLocalHero() const
{
	const UDLQuestComponent* Q = UDLQuestComponent::GetLocal(this);
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!Q || !DB) return false;
	for (const FDLQuestProgress& P : Q->GetActiveQuests())
	{
		const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step);
		if (O && (O->Target == Id || O->Location == Id)) return true;
	}
	if (FDLQuestItemHooks::IsPickupForCurrentStep(Q, Id)) return true;   // HF1: Collect step pickup point
	return !bOnlyWhileQuestActive;
}
