#include "Breach/DLWorldEventsPlayerComponent.h"

#include "Breach/DLBreachActors.h"
#include "Breach/DLBreachPortal.h"
#include "Breach/DLBreachSettings.h"
#include "Breach/DLBreachSpawn.h"
#include "Breach/DLTown.h"
#include "Breach/DLTownDefense.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "Crafting/DLCraftingInventory.h"
#include "Characters/DLCharacterBase.h"

#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"

namespace
{
	/** Interiors live far off the playable map (see UDLBreachSettings::InteriorOrigin). */
	bool IsInBreachInterior(const FVector& L)
	{
		const FVector O = UDLBreachSettings::Get()->InteriorOrigin;
		return L.Z > O.Z - 50000.f && L.X > O.X - 100000.f && L.Y > O.Y - 100000.f;
	}
}

UDLWorldEventsPlayerComponent::UDLWorldEventsPlayerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

APawn* UDLWorldEventsPlayerComponent::GetPawn() const
{
	if (const AController* C = Cast<AController>(GetOwner())) { return C->GetPawn(); }
	return Cast<APawn>(GetOwner());
}

IDLCraftingInventory* UDLWorldEventsPlayerComponent::FindInventory() const
{
	APawn* P = GetPawn();
	UObject* Candidates[] = { P, P ? P->GetPlayerState() : nullptr, GetOwner() };
	for (UObject* O : Candidates)
	{
		if (IDLCraftingInventory* Inv = Cast<IDLCraftingInventory>(O)) { return Inv; }
	}
	// Also look at components (an inventory component on the pawn or PlayerState).
	AActor* Actors[] = { P, P ? P->GetPlayerState() : nullptr };
	for (AActor* A : Actors)
	{
		if (!A) { continue; }
		for (UActorComponent* C : A->GetComponents())
		{
			if (IDLCraftingInventory* Inv = Cast<IDLCraftingInventory>(C)) { return Inv; }
		}
	}
	return nullptr;
}

bool UDLWorldEventsPlayerComponent::ParseDefenseStack(FName StackId, FName& OutDefenseRow, int32& OutQuality)
{
	const FString S = StackId.ToString();
	int32 Idx = INDEX_NONE;
	if (!S.StartsWith(TEXT("DEF_")) || !S.FindLastChar(TEXT('_'), Idx)) { return false; }
	const FString Tail = S.Mid(Idx + 1);   // "Q2"
	if (Tail.Len() >= 2 && (Tail[0] == TEXT('Q') || Tail[0] == TEXT('q')) && Tail.Mid(1).IsNumeric())
	{
		OutDefenseRow = FName(*S.Left(Idx));
		OutQuality = FMath::Clamp(FCString::Atoi(*Tail.Mid(1)), 0, 3);
		return true;
	}
	// A bare DEF_ArrowTurret (e.g. a test item) counts as Common.
	OutDefenseRow = StackId;
	OutQuality = 0;
	return true;
}

// ---- Interact --------------------------------------------------------------------------------------------

void UDLWorldEventsPlayerComponent::RequestInteract(AActor* Target)
{
	if (Target) { ServerInteract(Target); }
}

AActor* UDLWorldEventsPlayerComponent::FindNearestInteractable() const
{
	const APawn* P = GetPawn();
	UWorld* World = GetWorld();
	if (!P || !World)
	{
		return nullptr;
	}
	const FVector From = P->GetActorLocation();
	AActor* Best = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	auto Consider = [&](AActor* A)
	{
		const IDLWorldEventInteractable* I = Cast<IDLWorldEventInteractable>(A);
		if (!A || !I || A->IsActorBeingDestroyed() || I->GetInteractPrompt(P).IsEmpty())   // empty prompt = not usable now
		{
			return;
		}
		const float Range = I->GetInteractRange_cm();
		const float DistSq = FVector::DistSquared(A->GetActorLocation(), From);
		if (DistSq <= Range * Range && DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Best = A;
		}
	};
	for (TActorIterator<ADLBreachChest> It(World); It; ++It) { Consider(*It); }
	for (TActorIterator<ADLBreachExit> It(World); It; ++It) { Consider(*It); }
	for (TActorIterator<ADLBreachPortal> It(World); It; ++It) { Consider(*It); }
	return Best;
}

bool UDLWorldEventsPlayerComponent::TryInteractNearest()
{
	if (AActor* Target = FindNearestInteractable())
	{
		RequestInteract(Target);
		return true;
	}
	return false;
}

void UDLWorldEventsPlayerComponent::ServerInteract_Implementation(AActor* Target)
{
	APawn* P = GetPawn();
	IDLWorldEventInteractable* I = Cast<IDLWorldEventInteractable>(Target);
	if (!P || !I || DLBreachSpawn::IsPawnDead(P)) { return; }
	if (const ADLCharacterBase* Hero = Cast<ADLCharacterBase>(P); Hero && Hero->IsDowned()) { return; }   // Downed: only the revive button
	if (FVector::Dist(P->GetActorLocation(), Target->GetActorLocation()) > I->GetInteractRange_cm() + 150.f) { return; }   // + lag slack
	I->ServerInteract(P);
}

// ---- Defences --------------------------------------------------------------------------------------------

EDLPlaceResult UDLWorldEventsPlayerComponent::ValidatePlacement(FName StackId, const FVector& Location, FVector& OutGround) const
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	const APawn* P = GetPawn();
	// The director exists on clients too, but only the server loads its tables: clients skip the table checks.
	const AActor* CompOwner = GetOwner();
	const bool bServer = CompOwner && CompOwner->HasAuthority();
	FName Row;
	int32 Q = 0;
	if (!ParseDefenseStack(StackId, Row, Q)) { return EDLPlaceResult::UnknownDefense; }
	const UDataTable* Nums = D ? D->GetDefensesTable() : nullptr;
	const FDLTownDefenseRow* N = Nums ? Nums->FindRow<FDLTownDefenseRow>(Row, TEXT("DLPlace"), false) : nullptr;
	if (bServer && !N) { return EDLPlaceResult::UnknownDefense; }   // clients have no tables: the server decides
	if (!P) { return EDLPlaceResult::TooFar; }
	if (FVector::Dist2D(P->GetActorLocation(), Location) > S->PlaceReach_m * 100.f + 50.f) { return EDLPlaceResult::TooFar; }
	if (IsInBreachInterior(Location)) { return EDLPlaceResult::InsideBreach; }

	// Where: inside a town's radius or near an active march route (or anywhere if the setting says so).
	if (!S->bPlaceAnywhere)
	{
		bool bOk = false;
		for (TActorIterator<ADLTown> It(GetWorld()); It && !bOk; ++It) { bOk = It->IsInside(Location); }
		if (!bOk && bServer && D && S->MarchRoutePlaceDistance_m > 0.f) { bOk = D->IsNearMarchRoute(Location, S->MarchRoutePlaceDistance_m * 100.f); }
		if (!bOk && !bServer) { bOk = true; }   // client preview: march routes are server-side, let the server decide
		if (!bOk) { return EDLPlaceResult::NotAllowedHere; }
	}

	// Ground: trace down, and not on a steep slope.
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLPlaceGround), false, P);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Location + FVector(0, 0, 300.f), Location - FVector(0, 0, 600.f), ECC_Visibility, Params)
		|| Hit.ImpactNormal.Z < 0.8f)
	{
		return EDLPlaceResult::Blocked;
	}
	OutGround = Hit.ImpactPoint;

	// Spacing from other defences.
	const float Gap = S->MinGap_m * 100.f;
	for (TActorIterator<ADLTownDefense> It(GetWorld()); It; ++It)
	{
		if (FVector::Dist2D(It->GetActorLocation(), OutGround) < Gap) { return EDLPlaceResult::Blocked; }
	}
	// Room to stand: no pawn or wall in the footprint.
	float Footprint = 100.f;
	if (const UDataTable* B = D ? D->GetDefenseBehavioursTable() : nullptr)
	{
		if (const FDLDefenseBehaviourRow* BR = B->FindRow<FDLDefenseBehaviourRow>(Row, TEXT("DLPlace"), false)) { Footprint = FMath::Max(30.f, BR->Footprint_m * 100.f); }
	}
	FCollisionQueryParams OParams(SCENE_QUERY_STAT(DLPlaceRoom), false);
	if (GetWorld()->OverlapAnyTestByChannel(OutGround + FVector(0, 0, Footprint + 20.f), FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(Footprint), OParams))
	{
		return EDLPlaceResult::Blocked;
	}
	return EDLPlaceResult::Ok;
}

EDLPlaceResult UDLWorldEventsPlayerComponent::CanPlaceAt(FName StackId, const FVector& Location) const
{
	FVector Ground;
	return ValidatePlacement(StackId, Location, Ground);
}

void UDLWorldEventsPlayerComponent::RequestPlaceDefense(FName StackId, int32 StackLevel, FVector Location, float Yaw)
{
	ServerPlaceDefense(StackId, StackLevel, Location, Yaw);
}

void UDLWorldEventsPlayerComponent::ServerPlaceDefense_Implementation(FName StackId, int32 StackLevel, FVector_NetQuantize Location, float Yaw)
{
	UWorld* World = GetWorld();
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	if (!World || !D) { return; }
	if (World->GetTimeSeconds() - LastPlaceTime < 0.5) { return; }   // spam guard
	LastPlaceTime = World->GetTimeSeconds();

	FVector Ground;
	EDLPlaceResult R = ValidatePlacement(StackId, Location, Ground);
	FName Row;
	int32 Quality = 0;
	ParseDefenseStack(StackId, Row, Quality);
	const FDLTownDefenseRow* Numbers = D->GetDefensesTable() ? D->GetDefensesTable()->FindRow<FDLTownDefenseRow>(Row, TEXT("DLPlace"), false) : nullptr;
	FDLDefenseBehaviourRow Behaviour;
	if (const UDataTable* B = D->GetDefenseBehavioursTable())
	{
		if (const FDLDefenseBehaviourRow* BR = B->FindRow<FDLDefenseBehaviourRow>(Row, TEXT("DLPlace"), false)) { Behaviour = *BR; }
		else { R = R == EDLPlaceResult::Ok ? EDLPlaceResult::UnknownDefense : R; }
	}
	if (R == EDLPlaceResult::Ok && !Numbers) { R = EDLPlaceResult::UnknownDefense; }
	if (R == EDLPlaceResult::Ok && !ConsumeDefenseItem(StackId, StackLevel)) { R = EDLPlaceResult::NoItem; }
	if (R != EDLPlaceResult::Ok)
	{
		ClientPlaceResult(StackId, R);
		return;
	}

	// Max 3 standing: the oldest goes.
	Placed.RemoveAll([](const TWeakObjectPtr<ADLTownDefense>& W) { return !W.IsValid(); });
	while (Placed.Num() >= FMath::Max(1, UDLBreachSettings::Get()->MaxDefensesPerPlayer))
	{
		if (ADLTownDefense* Old = Placed[0].Get()) { Old->Destroy(); }
		Placed.RemoveAt(0);
	}

	UClass* Cls = Behaviour.ActorClass.LoadSynchronous();
	if (!Cls || !Cls->IsChildOf(ADLTownDefense::StaticClass())) { Cls = ADLTownDefense::StaticClass(); }
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SP.Owner = GetOwner();
	SP.Instigator = GetPawn();
	ADLTownDefense* Def = World->SpawnActor<ADLTownDefense>(Cls, FTransform(FRotator(0.f, Yaw, 0.f), Ground), SP);
	if (!Def)
	{
		ClientPlaceResult(StackId, EDLPlaceResult::Blocked);
		return;
	}
	Def->Setup(Row, *Numbers, Behaviour, GetPawn(), this, Quality, StackLevel);
	Placed.Add(Def);
	ClientPlaceResult(StackId, EDLPlaceResult::Ok);
}

void UDLWorldEventsPlayerComponent::ForgetDefense(ADLTownDefense* Defense)
{
	Placed.RemoveAll([Defense](const TWeakObjectPtr<ADLTownDefense>& W) { return !W.IsValid() || W.Get() == Defense; });
}

void UDLWorldEventsPlayerComponent::ClientPlaceResult_Implementation(FName StackId, EDLPlaceResult Result)
{
	OnPlaceResult.Broadcast(StackId, Result);
}

bool UDLWorldEventsPlayerComponent::ConsumeDefenseItem_Implementation(FName StackId, int32 StackLevel)
{
	if (IDLCraftingInventory* Inv = FindInventory())
	{
		if (Inv->CountStack(StackId, StackLevel) <= 0) { return false; }
		return Inv->RemoveStack(StackId, 1, StackLevel);
	}
	UE_LOG(LogTemp, Warning, TEXT("DL Defense: no IDLCraftingInventory on %s, placing %s without taking an item (test mode)"), *GetNameSafe(GetOwner()), *StackId.ToString());
	return true;
}

// ---- Repair ----------------------------------------------------------------------------------------------

void UDLWorldEventsPlayerComponent::RequestRepair(UDLRaidTargetComponent* Building)
{
	if (Building) { ServerRepair(Building); }
}

void UDLWorldEventsPlayerComponent::ServerRepair_Implementation(UDLRaidTargetComponent* Building)
{
	APawn* P = GetPawn();
	if (!P || !Building || !Building->IsBuilding() || !Building->IsRuined() || !Building->GetOwner()) { return; }
	const ADLTown* T = Building->GetTown();
	if (T && T->GetTownState() != EDLTownState::Normal) { return; }   // not mid-raid, not while the town is wiped
	if (FVector::Dist(P->GetActorLocation(), Building->GetOwner()->GetActorLocation()) > 1500.f) { return; }
	if (!ConsumeRepairMaterials(Building->GetRepairCost())) { return; }
	Building->Repair();
}

bool UDLWorldEventsPlayerComponent::ConsumeRepairMaterials_Implementation(const FString& RepairCost)
{
	IDLCraftingInventory* Inv = FindInventory();
	if (!Inv)
	{
		UE_LOG(LogTemp, Warning, TEXT("DL Repair: no IDLCraftingInventory on %s, repairing for free (test mode)"), *GetNameSafe(GetOwner()));
		return true;
	}
	TArray<TPair<FName, int32>> Needs;
	TArray<FString> Parts;
	RepairCost.ParseIntoArray(Parts, TEXT(";"));
	for (const FString& Part : Parts)
	{
		FString Id, Count;
		if (Part.Split(TEXT(":"), &Id, &Count)) { Needs.Emplace(FName(*Id.TrimStartAndEnd()), FMath::Max(1, FCString::Atoi(*Count))); }
	}
	for (const TPair<FName, int32>& N : Needs) { if (Inv->CountStack(N.Key) < N.Value) { return false; } }   // check all first
	for (const TPair<FName, int32>& N : Needs) { Inv->RemoveStack(N.Key, N.Value); }
	return true;
}
