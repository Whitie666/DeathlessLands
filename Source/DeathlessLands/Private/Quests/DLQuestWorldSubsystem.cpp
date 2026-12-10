#include "Quests/DLQuestWorldSubsystem.h"
#include "Engine/Engine.h"
#include "Quests/DLQuestNPCComponent.h"
#include "Quests/DLQuestPOIComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLWaystone.h"

#include "Engine/World.h"

UDLQuestWorldSubsystem* UDLQuestWorldSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UDLQuestWorldSubsystem>() : nullptr;
}

void UDLQuestWorldSubsystem::RegisterNPC(UDLQuestNPCComponent* NPC)
{
	if (!NPC || NPC->NPCId.IsNone()) return;
	TArray<TWeakObjectPtr<UDLQuestNPCComponent>>& List = NPCs.FindOrAdd(NPC->NPCId);
	List.RemoveAll([](const TWeakObjectPtr<UDLQuestNPCComponent>& W) { return !W.IsValid(); });
	List.AddUnique(TWeakObjectPtr<UDLQuestNPCComponent>(NPC));
	OnRegistryChanged.Broadcast();
}

void UDLQuestWorldSubsystem::UnregisterNPC(UDLQuestNPCComponent* NPC)
{
	if (!NPC) return;
	TArray<TWeakObjectPtr<UDLQuestNPCComponent>>* List = NPCs.Find(NPC->NPCId);
	if (!List) return;
	// Remove only this actor: another board with the same id may still be loaded.
	const int32 Removed = List->RemoveAll([NPC](const TWeakObjectPtr<UDLQuestNPCComponent>& W) { return !W.IsValid() || W.Get() == NPC; });
	if (List->Num() == 0) NPCs.Remove(NPC->NPCId);
	if (Removed > 0) OnRegistryChanged.Broadcast();
}

void UDLQuestWorldSubsystem::RegisterPOI(UDLQuestPOIComponent* POI)
{
	if (POI && !POI->Id.IsNone()) POIs.Add(POI->Id, POI);
}

void UDLQuestWorldSubsystem::UnregisterPOI(UDLQuestPOIComponent* POI)
{
	if (!POI) return;
	if (const TWeakObjectPtr<UDLQuestPOIComponent>* Cur = POIs.Find(POI->Id); Cur && Cur->Get() == POI) POIs.Remove(POI->Id);
}

void UDLQuestWorldSubsystem::RegisterWaystone(ADLWaystone* Waystone)
{
	if (Waystone && !Waystone->WaystoneId.IsNone()) Waystones.Add(Waystone->WaystoneId, Waystone);
}

void UDLQuestWorldSubsystem::UnregisterWaystone(ADLWaystone* Waystone)
{
	if (!Waystone) return;
	if (const TWeakObjectPtr<ADLWaystone>* Cur = Waystones.Find(Waystone->WaystoneId); Cur && Cur->Get() == Waystone) Waystones.Remove(Waystone->WaystoneId);
}

UDLQuestNPCComponent* UDLQuestWorldSubsystem::FindNPC(FName NPCId) const
{
	if (const TArray<TWeakObjectPtr<UDLQuestNPCComponent>>* List = NPCs.Find(NPCId))
	{
		for (const TWeakObjectPtr<UDLQuestNPCComponent>& W : *List)
		{
			if (UDLQuestNPCComponent* C = W.Get()) return C;
		}
	}
	return nullptr;
}

UDLQuestNPCComponent* UDLQuestWorldSubsystem::FindNearestNPC(FName NPCId, const FVector& Near) const
{
	UDLQuestNPCComponent* Best = nullptr;
	double BestDistSq = TNumericLimits<double>::Max();
	if (const TArray<TWeakObjectPtr<UDLQuestNPCComponent>>* List = NPCs.Find(NPCId))
	{
		for (const TWeakObjectPtr<UDLQuestNPCComponent>& W : *List)
		{
			UDLQuestNPCComponent* C = W.Get();
			if (!C || !C->GetOwner()) continue;
			const double DistSq = FVector::DistSquared(C->GetOwner()->GetActorLocation(), Near);
			if (DistSq < BestDistSq) { BestDistSq = DistSq; Best = C; }
		}
	}
	return Best;
}

UDLQuestPOIComponent* UDLQuestWorldSubsystem::FindPOI(FName Id) const
{
	const TWeakObjectPtr<UDLQuestPOIComponent>* P = POIs.Find(Id);
	return P ? P->Get() : nullptr;
}

ADLWaystone* UDLQuestWorldSubsystem::FindWaystone(FName WaystoneId) const
{
	const TWeakObjectPtr<ADLWaystone>* P = Waystones.Find(WaystoneId);
	return P ? P->Get() : nullptr;
}

void UDLQuestWorldSubsystem::GetAllNPCs(TArray<UDLQuestNPCComponent*>& Out) const
{
	for (const TPair<FName, TArray<TWeakObjectPtr<UDLQuestNPCComponent>>>& P : NPCs)
	{
		for (const TWeakObjectPtr<UDLQuestNPCComponent>& W : P.Value)
		{
			if (UDLQuestNPCComponent* C = W.Get()) Out.Add(C);
		}
	}
}

void UDLQuestWorldSubsystem::GetAllPOIs(TArray<UDLQuestPOIComponent*>& Out) const
{
	for (const TPair<FName, TWeakObjectPtr<UDLQuestPOIComponent>>& P : POIs)
	{
		if (UDLQuestPOIComponent* C = P.Value.Get()) Out.Add(C);
	}
}

bool UDLQuestWorldSubsystem::ResolveLocation(FName Id, FVector& OutLocation, float& OutRadius_cm) const
{
	if (Id.IsNone()) return false;
	if (const UDLQuestPOIComponent* POI = FindPOI(Id))
	{
		OutLocation = POI->GetComponentLocation();
		OutRadius_cm = POI->GetRadius_cm();
		return true;
	}
	if (const UDLQuestNPCComponent* NPC = FindNPC(Id); NPC && NPC->GetOwner())
	{
		OutLocation = NPC->GetOwner()->GetActorLocation();
		OutRadius_cm = 500.f;
		return true;
	}
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!DB) return false;
	if (const FDLQuestPOIRow* Row = DB->FindPOI(Id))
	{
		OutLocation = Row->GetLocation();
		OutRadius_cm = FMath::Max(300.f, Row->Radius_m * 100.f);
		return true;
	}
	if (const FDLQuestNPCRow* N = DB->FindNPC(Id); N && N->bHasLocation)
	{
		OutLocation = N->GetLocation();
		OutRadius_cm = 500.f;
		return true;
	}
	return false;
}
