// A placed town defence (barricade, spike trap, arrow / flame / frost / shock / venom turret, healing totem,
// siege cannon). One C++ class for all nine:
//   - numbers (damage, radius, interval, duration, triggers, HP) come from the crafting pack's DT_TownDefenses
//   - behaviour, VFX class, cone, chain count, slow and heal come from this pack's DT_DefenseBehaviours
// Server-authoritative: it finds enemies with a cheap sphere overlap on its interval and hurts them with your
// damage GE. Strength = base x (1 + 0.12 x crafter level) x (1 + quality bonus), same as the crafting pack,
// so defences stay useful with no level cap.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Breach/DLBreachTypes.h"
#include "Crafting/DLCraftingTypes.h"   // FDLTownDefenseRow (crafting pack)
#include "DLTownDefense.generated.h"

class UDLRaidTargetComponent;
class UStaticMeshComponent;
class UBoxComponent;
class UDLWorldEventsPlayerComponent;

UCLASS()
class DEATHLESSLANDS_API ADLTownDefense : public AActor
{
	GENERATED_BODY()

public:
	ADLTownDefense();

	/** Server, right after spawning (deferred spawn, before FinishSpawning is fine too). */
	void Setup(FName InRow, const FDLTownDefenseRow& InNumbers, const FDLDefenseBehaviourRow& InBehaviour, APawn* InOwnerPawn,
		UDLWorldEventsPlayerComponent* InPlacer, int32 InQuality, int32 InCrafterLevel);

	UFUNCTION(BlueprintPure, Category = "Defense") FName GetRowName() const { return Row; }
	/** 0 Common, 1 Magic, 2 Rare, 3 Epic. */
	UFUNCTION(BlueprintPure, Category = "Defense") int32 GetQuality() const { return Quality; }
	/** 1 -> 0 over its lifetime (1 for permanent ones like the Barricade). */
	UFUNCTION(BlueprintPure, Category = "Defense") float GetLifeFraction() const;
	UFUNCTION(BlueprintPure, Category = "Defense") float GetRange_cm() const { return Range_cm; }
	UFUNCTION(BlueprintPure, Category = "Defense") EDLDefenseBehaviour GetBehaviour() const { return BehaviourKind; }

	/** BP cosmetics: muzzle flash / beam / cloud at the targets the server hit this pulse. */
	UFUNCTION(NetMulticast, Unreliable) void MulticastFired(const TArray<FVector_NetQuantize>& HitLocations);
	UFUNCTION(BlueprintImplementableEvent, Category = "Defense") void OnFired(const TArray<FVector>& HitLocations);
	UFUNCTION(BlueprintImplementableEvent, Category = "Defense") void OnDefenseBroken();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION() void HandleTargetState(UDLRaidTargetComponent* Target, EDLRaidTargetState NewState);

	void Pulse();
	void GatherEnemies(float Radius_cm, TArray<APawn*>& Out) const;
	void GatherFriends(float Radius_cm, TArray<AActor*>& Out) const;
	void ApplyDamage(APawn* Enemy, float Amount, bool bSlow);
	void ApplyHeal(AActor* Friend, float Fraction);
	void Break();

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Blocker;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UDLRaidTargetComponent> RaidTarget;

	UPROPERTY(Replicated) FName Row;
	UPROPERTY(Replicated) int32 Quality = 0;
	UPROPERTY(Replicated) EDLDefenseBehaviour BehaviourKind = EDLDefenseBehaviour::Shooter;
	UPROPERTY(Replicated) float Range_cm = 1500.f;
	/** GameState server time when it expires (0 = never) and its total lifetime, for the HUD bar. */
	UPROPERTY(Replicated) double ExpireServerTime = 0.0;
	UPROPERTY(Replicated) float TotalLifetime = 0.f;

	FDLTownDefenseRow Numbers;
	FDLDefenseBehaviourRow Behaviour;
	TWeakObjectPtr<APawn> OwnerPawn;
	TWeakObjectPtr<UDLWorldEventsPlayerComponent> Placer;
	int32 CrafterLevel = 1;
	float Damage = 0.f;
	int32 TriggersLeft = 0;
	double NextPulse = 0.0;
	double ExpireAt = 0.0;
	TMap<TWeakObjectPtr<APawn>, double> TrapCooldown;
	bool bBroken = false;
	bool bWarnedNoGE = false;
};
