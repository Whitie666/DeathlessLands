#include "Breach/DLTown.h"

#include "Breach/DLBreachSettings.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "Breach/DLWorldEventsComponent.h"
#include "Breach/DLTownAutoSetup.h"
#include "Crafting/DLCraftingStationComponent.h"   // crafting pack: SetOpen(false) while a service is down
#include "Components/SplineComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Controller.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "DLTown"

namespace
{
	double ActiveNow(const UObject* Ctx)
	{
		const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(Ctx);
		return D ? D->GetActiveTime() : 0.0;
	}

	void SetStationsOpen(AActor* Actor, bool bOpen)
	{
		if (!Actor) { return; }
		TInlineComponentArray<UDLCraftingStationComponent*> Stations(Actor);
		for (UDLCraftingStationComponent* S : Stations) { S->SetOpen(bOpen); }
	}
}

// =====================================================================================================
// UDLRaidTargetComponent
// =====================================================================================================

UDLRaidTargetComponent::UDLRaidTargetComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLRaidTargetComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLRaidTargetComponent, State);
	DOREPLIFETIME(UDLRaidTargetComponent, HP);
	DOREPLIFETIME(UDLRaidTargetComponent, MaxHP);
	DOREPLIFETIME_CONDITION(UDLRaidTargetComponent, ServiceRow, COND_InitialOnly);   // g7 R5: clients see buildings
}

void UDLRaidTargetComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }

	// Buildings take their HP from DT_TownServices. Defences call InitHP themselves (Setup).
	float StartHP = DefaultStructureHP;
	if (const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this))
	{
		if (const UDataTable* T = D->GetServicesTable(); T && !ServiceRow.IsNone())
		{
			if (const FDLTownServiceRow* Row = T->FindRow<FDLTownServiceRow>(ServiceRow, TEXT("DLRaidTarget"), false))
			{
				StartHP = Row->StructureHP;
				Priority = Row->Priority;
			}
		}
	}
	if (IsBuilding()) { InitHP(StartHP); }

	// Find the town. Towns are always loaded but may BeginPlay after us: retry for a few frames.
	TryFindTown();
}

void UDLRaidTargetComponent::TryFindTown()
{
	if (Town.IsValid() || !GetOwner()) { return; }
	const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	ADLTown* Best = nullptr;
	double BestD = TNumericLimits<double>::Max();
	const FVector Me = GetOwner()->GetActorLocation();
	if (D)
	{
		for (const TWeakObjectPtr<ADLTown>& W : D->GetTowns())
		{
			ADLTown* T = W.Get();
			if (!T) { continue; }
			if (!TownId.IsNone())
			{
				if (T->TownId == TownId) { Best = T; break; }
				continue;
			}
			const double Dist = FVector::DistSquared(T->GetActorLocation(), Me);
			if (Dist < BestD && T->IsInside(Me)) { BestD = Dist; Best = T; }
		}
	}
	if (Best)
	{
		Town = Best;
		TownId = Best->TownId;
		Best->RegisterTarget(this);
	}
	else if (++FindTownTries < 30 && GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimerForNextTick(this, &ThisClass::TryFindTown);
	}
}

void UDLRaidTargetComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ADLTown* T = Town.Get()) { T->UnregisterTarget(this); }
	Super::EndPlay(Reason);
}

void UDLRaidTargetComponent::InitHP(float InMaxHP)
{
	MaxHP = FMath::Max(1.f, InMaxHP);
	HP = MaxHP;
	SetState(EDLRaidTargetState::Intact);
}

bool UDLRaidTargetComponent::IsServiceOpen() const
{
	if (State == EDLRaidTargetState::Ruined) { return false; }
	const ADLTown* T = Town.Get();
	return !T || T->GetTownState() != EDLTownState::Wiped;
}

void UDLRaidTargetComponent::ApplyStructureDamage(float Amount, AActor* Source)
{
	if (Amount <= 0.f || State == EDLRaidTargetState::Ruined || !GetOwner() || !GetOwner()->HasAuthority()) { return; }
	HP = FMath::Max(0.f, HP - Amount);
	if (HP <= 0.f)
	{
		float RepairMin = 20.f;
		if (const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this))
		{
			if (const UDataTable* T = D->GetServicesTable(); T && !ServiceRow.IsNone())
			{
				if (const FDLTownServiceRow* Row = T->FindRow<FDLTownServiceRow>(ServiceRow, TEXT("DLRaidTarget"), false)) { RepairMin = Row->AutoRepair_min; }
			}
		}
		AutoRepairAt = ActiveNow(this) + RepairMin * 60.0;
		SetState(EDLRaidTargetState::Ruined);
		if (IsBuilding())
		{
			if (UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this))
			{
				FText Name = FText::FromName(ServiceRow);
				if (const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this))
				{
					if (const UDataTable* T = D->GetServicesTable())
					{
						if (const FDLTownServiceRow* Row = T->FindRow<FDLTownServiceRow>(ServiceRow, TEXT("DLRaidTarget"), false)) { Name = Row->DisplayName; }
					}
				}
				E->Announce(EDLWorldAnnouncement::BuildingRuined, FText::Format(LOCTEXT("Ruined", "The {0} has fallen!"), Name), GetOwner()->GetActorLocation());
			}
			if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->RequestSave(); }
		}
	}
	else
	{
		SetState(HP < MaxHP * 0.5f ? EDLRaidTargetState::Damaged : EDLRaidTargetState::Intact);
	}
}

void UDLRaidTargetComponent::Repair()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }
	const bool bWasRuined = State == EDLRaidTargetState::Ruined;
	HP = MaxHP;
	AutoRepairAt = 0.0;
	SetState(EDLRaidTargetState::Intact);
	if (bWasRuined && IsBuilding())
	{
		if (UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this))
		{
			E->Announce(EDLWorldAnnouncement::BuildingRepaired, LOCTEXT("Repaired", "A town building was repaired."), GetOwner()->GetActorLocation());
		}
		if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->RequestSave(); }
	}
}

void UDLRaidTargetComponent::SetRuinedFromSave(double RepairAt)
{
	HP = 0.f;
	AutoRepairAt = RepairAt;
	SetState(EDLRaidTargetState::Ruined);
}

FString UDLRaidTargetComponent::GetRepairCost() const
{
	if (const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this))
	{
		if (const UDataTable* T = D->GetServicesTable(); T && !ServiceRow.IsNone())
		{
			if (const FDLTownServiceRow* Row = T->FindRow<FDLTownServiceRow>(ServiceRow, TEXT("DLRaidTarget"), false)) { return Row->RepairCost; }
		}
	}
	return FString();
}

void UDLRaidTargetComponent::SetState(EDLRaidTargetState NewState)
{
	if (State == NewState) { return; }
	State = NewState;
	OnRep_State();
}

void UDLRaidTargetComponent::OnRep_State()
{
	// Buildings: the crafting station on the same actor follows the service state (server and clients).
	if (IsBuilding()) { SetStationsOpen(GetOwner(), IsServiceOpen()); }
	OnTargetStateChanged.Broadcast(this, State);
}

// =====================================================================================================
// ADLRaidLane
// =====================================================================================================

ADLRaidLane::ADLRaidLane()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	Spline = CreateDefaultSubobject<USplineComponent>(TEXT("Spline"));
	RootComponent = Spline;
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false;   // the director needs every lane, wherever the players are
#endif
}

void ADLRaidLane::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->RegisterLane(this); }
	}
}

void ADLRaidLane::EndPlay(const EEndPlayReason::Type Reason)
{
	if (HasAuthority())
	{
		if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->UnregisterLane(this); }
	}
	Super::EndPlay(Reason);
}

FVector ADLRaidLane::GetGateLocation() const
{
	const int32 N = Spline->GetNumberOfSplinePoints();
	return N > 0 ? Spline->GetLocationAtSplinePoint(N - 1, ESplineCoordinateSpace::World) : GetActorLocation();
}

FVector ADLRaidLane::GetFarLocation() const
{
	return Spline->GetNumberOfSplinePoints() > 0 ? Spline->GetLocationAtSplinePoint(0, ESplineCoordinateSpace::World) : GetActorLocation();
}

float ADLRaidLane::GetLength() const
{
	return Spline->GetSplineLength();
}

FVector ADLRaidLane::GetPointBeforeGate(float Distance_cm) const
{
	const float L = GetLength();
	return Spline->GetLocationAtDistanceAlongSpline(FMath::Clamp(L - Distance_cm, 0.f, L), ESplineCoordinateSpace::World);
}

void ADLRaidLane::Sample(float Step_cm, TArray<FVector>& Out) const
{
	const float L = GetLength();
	Step_cm = FMath::Max(100.f, Step_cm);
	for (float D = 0.f; D < L; D += Step_cm)
	{
		Out.Add(Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::World));
	}
	Out.Add(GetGateLocation());
}

// =====================================================================================================
// ADLTown
// =====================================================================================================

ADLTown::ADLTown()
{
	PrimaryActorTick.bCanEverTick = false;   // the director calls ServerTick once a second
	bReplicates = true;
	bAlwaysRelevant = true;                  // a handful of towns; the HUD shows their state anywhere
	SetNetUpdateFrequency(1.f);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false;
#endif
}

void ADLTown::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLTown, TownState);
	DOREPLIFETIME(ADLTown, MoraleSecondsLeft);
}

void ADLTown::BeginPlay()
{
	Super::BeginPlay();
	GatherResidents();
	if (HasAuthority())
	{
		if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->RegisterTown(this); }
		DLTownAutoSetup::StartForTown(this);   // g7 R5: SVC_* / DLVendor:* actor tags -> raid targets and vendors
	}
	else if (TownState == EDLTownState::Wiped)
	{
		bResidentsActive = false;
		SetResidentsActive(false);
	}
}

void ADLTown::EndPlay(const EEndPlayReason::Type Reason)
{
	if (HasAuthority())
	{
		if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->UnregisterTown(this); }
	}
	Super::EndPlay(Reason);
}

bool ADLTown::IsInside(const FVector& Location) const
{
	return FVector::DistSquared2D(Location, GetActorLocation()) <= FMath::Square(TownRadius_m * 100.f);
}

bool ADLTown::HasMorale() const
{
	return MoraleSecondsLeft > 0.f;
}

float ADLTown::GetVendorDiscount() const
{
	return HasMorale() ? UDLBreachSettings::Get()->MoraleVendorDiscount : 0.f;
}

void ADLTown::RegisterTarget(UDLRaidTargetComponent* Target)
{
	Targets.AddUnique(Target);
	// A building ruined before a restart (or before it streamed out) comes back ruined. Live state rules from here on.
	if (Target && Target->IsBuilding() && Target->GetOwner())
	{
		double PendingAt = 0.0;
		if (PendingRuined.RemoveAndCopyValue(Target->GetOwner()->GetName(), PendingAt) && !Target->IsRuined())
		{
			Target->SetRuinedFromSave(PendingAt);
		}
	}
	if (TownState == EDLTownState::Wiped && Target && Target->IsBuilding() && !Target->IsRuined())
	{
		Target->SetRuinedFromSave(RespawnAt);
	}
}

void ADLTown::UnregisterTarget(UDLRaidTargetComponent* Target)
{
	if (HasAuthority() && Target && Target->IsBuilding() && Target->GetOwner())
	{
		const FString BuildingName = Target->GetOwner()->GetName();
		if (Target->IsRuined()) { PendingRuined.Add(BuildingName, Target->GetAutoRepairAt()); }
		else { PendingRuined.Remove(BuildingName); }
	}
	Targets.Remove(Target);
}

void ADLTown::ApplySavedRuins(const TMap<FString, double>& Ruined)
{
	PendingRuined = Ruined;
	for (const TWeakObjectPtr<UDLRaidTargetComponent>& W : Targets)
	{
		UDLRaidTargetComponent* T = W.Get();
		if (!T || !T->GetOwner()) { continue; }
		double At = 0.0;
		if (PendingRuined.RemoveAndCopyValue(T->GetOwner()->GetName(), At)) { T->SetRuinedFromSave(At); }
	}
}

int32 ADLTown::NumBuildings() const
{
	int32 N = 0;
	for (const TWeakObjectPtr<UDLRaidTargetComponent>& W : Targets) { if (W.IsValid() && W->IsBuilding()) { ++N; } }
	return N;
}

int32 ADLTown::NumBuildingsRuined() const
{
	int32 N = 0;
	for (const TWeakObjectPtr<UDLRaidTargetComponent>& W : Targets) { if (W.IsValid() && W->IsBuilding() && W->IsRuined()) { ++N; } }
	return N;
}

bool ADLTown::AllBuildingsRuined() const
{
	const int32 N = NumBuildings();
	return N > 0 && NumBuildingsRuined() == N;
}

void ADLTown::SetUnderAttack(bool bAttack)
{
	if (TownState == EDLTownState::Wiped) { return; }
	SetTownState(bAttack ? EDLTownState::UnderAttack : EDLTownState::Normal);
}

void ADLTown::WipeTown()
{
	if (!HasAuthority()) { return; }
	RespawnAt = LastActiveTime + UDLBreachSettings::Get()->TownRespawnActiveSeconds;
	MoraleUntil = 0.0;
	MoraleSecondsLeft = 0.f;
	for (const TWeakObjectPtr<UDLRaidTargetComponent>& W : Targets)
	{
		if (UDLRaidTargetComponent* T = W.Get(); T && T->IsBuilding() && !T->IsRuined())
		{
			// Buildings come back with the NPCs (or earlier if players repair them).
			T->SetRuinedFromSave(RespawnAt);
		}
	}
	SetTownState(EDLTownState::Wiped);
	if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->RequestSave(); }
}

void ADLTown::RestoreTown()
{
	if (!HasAuthority()) { return; }
	RespawnAt = 0.0;
	PendingRuined.Reset();   // every building comes back with the town, loaded or not
	SetTownState(EDLTownState::Normal);
	for (const TWeakObjectPtr<UDLRaidTargetComponent>& W : Targets)
	{
		if (UDLRaidTargetComponent* T = W.Get(); T && T->IsBuilding() && T->IsRuined()) { T->Repair(); }
	}
	if (UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this))
	{
		E->Announce(EDLWorldAnnouncement::TownRestored, FText::Format(LOCTEXT("Restored", "{0} has been rebuilt. Its people have returned."), DisplayName), GetActorLocation());
	}
	if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->RequestSave(); }
}

void ADLTown::GrantMorale()
{
	MoraleUntil = LastActiveTime + UDLBreachSettings::Get()->MoraleSeconds;
	MoraleSecondsLeft = UDLBreachSettings::Get()->MoraleSeconds;
}

void ADLTown::ServerTick(double ActiveTime)
{
	LastActiveTime = ActiveTime;

	if (TownState == EDLTownState::Wiped && ActiveTime >= RespawnAt)
	{
		RestoreTown();
	}

	// Morale countdown: replicate in 5 s steps (the HUD only shows minutes).
	const float Left = static_cast<float>(FMath::Max(0.0, MoraleUntil - ActiveTime));
	if (FMath::Abs(Left - MoraleSecondsLeft) >= 5.f || (Left <= 0.f && MoraleSecondsLeft > 0.f))
	{
		MoraleSecondsLeft = Left;
	}

	// Ruined buildings repair themselves after a while, but not mid-raid and not while the town is wiped.
	if (TownState == EDLTownState::Normal)
	{
		for (const TWeakObjectPtr<UDLRaidTargetComponent>& W : Targets)
		{
			UDLRaidTargetComponent* T = W.Get();
			if (T && T->IsBuilding() && T->IsRuined() && T->GetAutoRepairAt() > 0.0 && ActiveTime >= T->GetAutoRepairAt())
			{
				T->Repair();
			}
		}
	}
}

void ADLTown::ApplySave(EDLTownState State, double InRespawnAt, double InMoraleUntil)
{
	RespawnAt = InRespawnAt;
	MoraleUntil = InMoraleUntil;
	SetTownState(State == EDLTownState::UnderAttack ? EDLTownState::Normal : State);
}

void ADLTown::SetTownState(EDLTownState NewState)
{
	if (TownState == NewState) { return; }
	TownState = NewState;
	OnRep_TownState();
	if (HasAuthority())
	{
		if (UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this)) { D->OnTownStateChanged.Broadcast(this, NewState); }
	}
}

void ADLTown::OnRep_TownState()
{
	// Only a wipe or a restore switches residents: Normal <-> UnderAttack must not re-show NPCs that quests or story
	// states hid, or reopen the station of a building ruined mid-raid.
	const bool bWantResidents = TownState != EDLTownState::Wiped;
	if (bWantResidents != bResidentsActive)
	{
		bResidentsActive = bWantResidents;
		SetResidentsActive(bWantResidents);
	}
	OnTownStateChanged(TownState);
	OnStateChanged.Broadcast(this, TownState);
}

void ADLTown::GatherResidents()
{
	Residents.Reset();
	const float R2 = FMath::Square(TownRadius_m * 100.f);
	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		AActor* A = *It;
		if (A && (A->ActorHasTag(NPCTag) || A->ActorHasTag(GuardTag)) && FVector::DistSquared2D(A->GetActorLocation(), GetActorLocation()) <= R2)
		{
			Residents.Add(A);
		}
	}
}

void ADLTown::SetResidentsActive(bool bActive)
{
	// NPCs placed in World Partition cells may stream in after BeginPlay: gather again when it matters.
	GatherResidents();
	for (const TWeakObjectPtr<AActor>& W : Residents)
	{
		AActor* A = W.Get();
		if (!A) { continue; }
		A->SetActorHiddenInGame(!bActive);
		A->SetActorEnableCollision(bActive);
		A->SetActorTickEnabled(bActive);
		// A service building decides its own station (closed while ruined); others follow the town.
		const UDLRaidTargetComponent* RT = A->FindComponentByClass<UDLRaidTargetComponent>();
		SetStationsOpen(A, bActive && (RT && RT->IsBuilding() ? RT->IsServiceOpen() : true));
		if (const APawn* P = Cast<APawn>(A); P && HasAuthority())
		{
			if (AController* C = P->GetController()) { C->SetActorTickEnabled(bActive); }
		}
	}
}

#undef LOCTEXT_NAMESPACE
