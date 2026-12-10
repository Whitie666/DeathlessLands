// Towns, their defendable buildings and the raid lanes into them.
//  ADLTown              one per town (Hearthmere first). Finds its NPCs and buildings, tracks Normal /
//                       UnderAttack / Wiped, respawns NPCs 4 real hours of server time after a wipe.
//  UDLRaidTargetComponent  on every building with a service (blacksmith, skill swap...) and on placed
//                       defences: structure HP that raiders chew through. 0 HP = Ruined (service closed).
//  ADLRaidLane          a spline from far outside a gate (point 0) to the gate (last point). Raid waves
//                       spawn on it and the SS march follows it. Placed by ue_python/place_raid_lanes.py.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"
#include "Breach/DLBreachTypes.h"
#include "DLTown.generated.h"

class USplineComponent;
class UDLRaidTargetComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLRaidTargetStateChanged, UDLRaidTargetComponent*, Target, EDLRaidTargetState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLTownStateChanged, ADLTown*, Town, EDLTownState, NewState);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLRaidTargetComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLRaidTargetComponent();

	/** DT_TownServices row (buildings). Empty on defences. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Raid") FName ServiceRow;   // g7 R5: replicated (initial only)
	/** Town this belongs to. Empty = the nearest ADLTown at BeginPlay. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Raid") FName TownId;
	/** Raiders stand this far from the actor's origin to hit it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Raid", meta = (Units = "m")) float AttackRadius_m = 4.f;
	/** Used when ServiceRow is empty or missing. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Raid") float DefaultStructureHP = 1500.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Raid") float Priority = 1.f;

	UFUNCTION(BlueprintPure, Category = "Raid") EDLRaidTargetState GetTargetState() const { return State; }
	UFUNCTION(BlueprintPure, Category = "Raid") float GetHPFraction() const { return MaxHP > 0.f ? HP / MaxHP : 0.f; }
	UFUNCTION(BlueprintPure, Category = "Raid") bool IsBuilding() const { return !ServiceRow.IsNone(); }
	UFUNCTION(BlueprintPure, Category = "Raid") bool IsRuined() const { return State == EDLRaidTargetState::Ruined; }
	/** Service closed (ruined) or the whole town wiped. Vendors / NPC widgets read this. */
	UFUNCTION(BlueprintPure, Category = "Raid") bool IsServiceOpen() const;

	/** Server. */
	void InitHP(float InMaxHP);
	void ApplyStructureDamage(float Amount, AActor* Source);
	void Repair();
	void SetRuinedFromSave(double RepairAt);
	double GetAutoRepairAt() const { return AutoRepairAt; }
	FString GetRepairCost() const;
	class ADLTown* GetTown() const { return Town.Get(); }

	UPROPERTY(BlueprintAssignable) FDLRaidTargetStateChanged OnTargetStateChanged;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	UFUNCTION() void OnRep_State();
	void SetState(EDLRaidTargetState NewState);
	void TryFindTown();
	int32 FindTownTries = 0;

	UPROPERTY(ReplicatedUsing = OnRep_State) EDLRaidTargetState State = EDLRaidTargetState::Intact;
	UPROPERTY(Replicated) float HP = 1500.f;
	UPROPERTY(Replicated) float MaxHP = 1500.f;
	double AutoRepairAt = 0.0;
	TWeakObjectPtr<class ADLTown> Town;
};

UCLASS()
class DEATHLESSLANDS_API ADLRaidLane : public AActor
{
	GENERATED_BODY()

public:
	ADLRaidLane();

	/** DT_RaidLanes row (Lane_North...). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Raid") FName LaneId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Raid") FName TownId = TEXT("T_Hearthmere");
	/** Regions whose raids prefer this lane (DT_RaidLanes.From). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Raid") TArray<FName> FromRegions;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Raid") TObjectPtr<USplineComponent> Spline;

	FVector GetGateLocation() const;
	FVector GetFarLocation() const;
	/** Point on the lane Distance_cm before the gate (measured along the spline). */
	FVector GetPointBeforeGate(float Distance_cm) const;
	float GetLength() const;
	/** World points from far end to gate, sampled every Step_cm. */
	void Sample(float Step_cm, TArray<FVector>& Out) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
};

UCLASS()
class DEATHLESSLANDS_API ADLTown : public AActor
{
	GENERATED_BODY()

public:
	ADLTown();

	/** DT_WorldLocations id (T_Hearthmere). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Town") FName TownId = TEXT("T_Hearthmere");
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Town") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Town") FName RegionId = TEXT("R_Hearthmere");
	/** Defences may be placed inside it; "abandoned" means no player inside it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Town", meta = (Units = "m")) float TownRadius_m = 450.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Town") bool bRaidable = true;
	/** Actors with this tag inside TownRadius are the town's NPCs (killed on a wipe, respawned later). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Town") FName NPCTag = TEXT("TownNPC");
	/** Town guards fight with the party (any actor; spawned again after a wipe like NPCs). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Town") FName GuardTag = TEXT("TownGuard");

	UFUNCTION(BlueprintPure, Category = "Town") EDLTownState GetTownState() const { return TownState; }
	UFUNCTION(BlueprintPure, Category = "Town") bool HasMorale() const;
	UFUNCTION(BlueprintPure, Category = "Town") float GetVendorDiscount() const;
	UFUNCTION(BlueprintPure, Category = "Town") bool IsInside(const FVector& Location) const;

	// Server
	void RegisterTarget(UDLRaidTargetComponent* Target);
	void UnregisterTarget(UDLRaidTargetComponent* Target);
	const TArray<TWeakObjectPtr<UDLRaidTargetComponent>>& GetTargets() const { return Targets; }
	int32 NumBuildingsRuined() const;
	int32 NumBuildings() const;
	bool AllBuildingsRuined() const;
	void SetUnderAttack(bool bAttack);
	/** Kill every NPC and guard, close all services. Respawns at ActiveTime + TownRespawnActiveSeconds. */
	void WipeTown();
	void RestoreTown();
	void GrantMorale();
	void ServerTick(double ActiveTime);
	double GetRespawnAt() const { return RespawnAt; }
	void ApplySave(EDLTownState State, double InRespawnAt, double InMoraleUntil);
	double GetMoraleUntil() const { return MoraleUntil; }
	/** Saved ruined buildings (owner actor name -> auto repair time). Registered buildings take theirs now; the rest are
	 *  kept and applied when the building registers (spatially loaded buildings find the town frames later). */
	void ApplySavedRuins(const TMap<FString, double>& Ruined);
	/** Ruined buildings that are not registered right now (not loaded yet, or streamed out while ruined). */
	const TMap<FString, double>& GetPendingRuined() const { return PendingRuined; }

	/** BP: hide / show NPC meshes, play ruin effects, swap Data Layer for the ruined town. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Town") void OnTownStateChanged(EDLTownState NewState);

	UPROPERTY(BlueprintAssignable) FDLTownStateChanged OnStateChanged;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	UFUNCTION() void OnRep_TownState();
	void SetTownState(EDLTownState NewState);
	void GatherResidents();
	void SetResidentsActive(bool bActive);

	UPROPERTY(ReplicatedUsing = OnRep_TownState) EDLTownState TownState = EDLTownState::Normal;
	UPROPERTY(Replicated) float MoraleSecondsLeft = 0.f;

	TArray<TWeakObjectPtr<UDLRaidTargetComponent>> Targets;
	TArray<TWeakObjectPtr<AActor>> Residents;
	TMap<FString, double> PendingRuined;   // server: see GetPendingRuined
	bool bResidentsActive = true;          // local on every machine: residents are only switched on a Wiped change
	double RespawnAt = 0.0;
	double MoraleUntil = 0.0;
	double LastActiveTime = 0.0;
};
