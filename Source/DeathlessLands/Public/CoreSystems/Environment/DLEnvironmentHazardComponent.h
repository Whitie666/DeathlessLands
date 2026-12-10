// On the hero Character. Server, 1 Hz: Freezing (Deep Frost) / Overheating (Heatwave) stacks and protection checks.
//
// Deep Frost protection: torch in a hand, Warm trait >= 1, within a heat source radius, indoors (DL.Indoors volume or roof trace).
// Heatwave protection:   no chest armor (coat counts as chest), tree shade or roof (trace toward the sun), standing in water.
// Protected outdoors during an event => State.Weather.Protected tag (+20% XP, +5% rarity; XP/loot code reads the tag).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ActiveGameplayEffectHandle.h"
#include "CoreSystems/DLCoreTypes.h"
#include "DLEnvironmentHazardComponent.generated.h"

class UAbilitySystemComponent;
class UGameplayEffect;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnHazardChanged, EDLHazardType, Hazard, int32, Stacks);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnExtremeEventSurvived, FName, Event, FName, Achievement);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLEnvironmentHazardComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLEnvironmentHazardComponent();

	UFUNCTION(BlueprintPure, Category = "Hazard") EDLHazardType GetHazard() const { return Hazard; }
	UFUNCTION(BlueprintPure, Category = "Hazard") int32 GetStacks() const { return Stacks; }
	UFUNCTION(BlueprintPure, Category = "Hazard") bool IsProtected() const { return bProtected; }
	UFUNCTION(BlueprintPure, Category = "Hazard") bool IsIndoors() const { return bIndoors; }

	/** Owner + server. For the HUD debuff icon and the "find a torch / take off your chest" hint. */
	UPROPERTY(BlueprintAssignable, Category = "Hazard") FDLOnHazardChanged OnHazardChanged;
	/** Server. Hero spent enough of an event protected outdoors -> achievement (ACH_Weather_Torchbearer / ACH_Weather_Shirtless). */
	UPROPERTY(BlueprintAssignable, Category = "Hazard") FDLOnExtremeEventSurvived OnExtremeEventSurvived;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION() void OnRep_Stacks();

private:
	bool CheckFreezingProtection(const UAbilitySystemComponent* ASC) const;
	bool CheckOverheatingProtection(const UAbilitySystemComponent* ASC) const;
	bool TraceRoof() const;
	bool TraceSunBlocked(const FVector& SunDir) const;
	bool IsInIndoorVolume() const;
	bool IsInWater() const;

	void SetHazardType(EDLHazardType NewType, UAbilitySystemComponent* ASC);
	void AddStack(UAbilitySystemComponent* ASC);
	void RemoveStack(UAbilitySystemComponent* ASC);
	void ClearAllStacks(UAbilitySystemComponent* ASC);
	void UpdateExposure(UAbilitySystemComponent* ASC);
	void SetProtectedTag(UAbilitySystemComponent* ASC, bool bOn);
	TSubclassOf<UGameplayEffect> GetStackEffect(EDLHazardType Type) const;
	void FinishEventTracking();

	UPROPERTY(Replicated) EDLHazardType Hazard = EDLHazardType::None;
	UPROPERTY(ReplicatedUsing = OnRep_Stacks) int32 Stacks = 0;
	UPROPERTY(Replicated) bool bProtected = false;
	UPROPERTY(Replicated) bool bIndoors = false;

	float StackTimer = 0.f;
	float DecayTimer = 0.f;
	FActiveGameplayEffectHandle ExposureHandle;
	bool bProtectedTagOn = false;

	// Achievement tracking for the current event
	FName TrackedEvent;
	float EventOutdoorSeconds = 0.f;
	float EventProtectedSeconds = 0.f;
};
