// DeathlessLands - pet battle traits (DT_PetTraits). Server-only UObjects owned by UDLMountComponent.
// Effects are applied from the OWNER's ability system, so pet damage counts as the owner's (DPS meter can split it by the
// GE asset tag Damage.Source.Pet). Make new traits as C++ or Blueprint children of UDLPetTraitBase and point a row at them.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Traversal/DLTraversalTypes.h"
#include "DLPetTraits.generated.h"

class UDLMountComponent;
class ADLPetCharacter;
class UAbilitySystemComponent;
class UGameplayEffect;
class ACharacter;

UCLASS(Abstract, Blueprintable, BlueprintType)
class DEATHLESSLANDS_API UDLPetTraitBase : public UObject
{
	GENERATED_BODY()

public:
	void Init(UDLMountComponent* InMount, FName InTraitId, const FDLPetTraitRow& InRow);

	/** Called every Row.Interval_s (if > 0) while the trait is active. */
	UFUNCTION(BlueprintNativeEvent, Category = "Pet Trait") void TraitTick();
	virtual void TraitTick_Implementation() {}
	UFUNCTION(BlueprintNativeEvent, Category = "Pet Trait") void TraitActivated();
	virtual void TraitActivated_Implementation() {}
	UFUNCTION(BlueprintNativeEvent, Category = "Pet Trait") void TraitDeactivated();
	virtual void TraitDeactivated_Implementation() {}

	UFUNCTION(BlueprintPure, Category = "Pet Trait") FName GetTraitId() const { return TraitId; }
	UFUNCTION(BlueprintPure, Category = "Pet Trait") FDLPetTraitRow GetRowCopy() const { return Row; }
	const FDLPetTraitRow& GetRow() const { return Row; }
	UFUNCTION(BlueprintPure, Category = "Pet Trait") ACharacter* GetOwnerHero() const;
	UFUNCTION(BlueprintPure, Category = "Pet Trait") ADLPetCharacter* GetPet() const;
	UFUNCTION(BlueprintPure, Category = "Pet Trait") AActor* GetCombatTarget() const;
	UFUNCTION(BlueprintPure, Category = "Pet Trait") bool IsRidden() const;

	float GetInterval() const { return Row.Interval_s; }
	float TimeUntilTick = 0.f;

	virtual UWorld* GetWorld() const override;

protected:
	UAbilitySystemComponent* GetOwnerASC() const;
	/** Apply an instant/duration GE from the owner's ASC to Target with one SetByCaller value. */
	bool ApplyFromOwner(TSoftClassPtr<UGameplayEffect> Effect, AActor* Target, FGameplayTag DataTag, float Value, float Duration = 0.f) const;
	static bool IsTargetAlive(const AActor* Target);

	TWeakObjectPtr<UDLMountComponent> Mount;
	FName TraitId;
	FDLPetTraitRow Row;
};

/** Passive only (Guardian, Scavenger): the row's PassiveEffect does the work. */
UCLASS()
class DEATHLESSLANDS_API UDLPetTrait_Passive : public UDLPetTraitBase
{
	GENERATED_BODY()
};

/** Runs to your target and hits it for Magnitude x your attack power every Interval. */
UCLASS()
class DEATHLESSLANDS_API UDLPetTrait_Fighter : public UDLPetTraitBase
{
	GENERATED_BODY()
public:
	virtual void TraitTick_Implementation() override;
	virtual void TraitDeactivated_Implementation() override;
};

/** Heals you Magnitude of max HP every Interval while you are below Magnitude2 HP. */
UCLASS()
class DEATHLESSLANDS_API UDLPetTrait_Medic : public UDLPetTraitBase
{
	GENERATED_BODY()
public:
	virtual void TraitTick_Implementation() override;
};

/** Marks your target: +Magnitude damage taken for Duration. */
UCLASS()
class DEATHLESSLANDS_API UDLPetTrait_Hunter : public UDLPetTraitBase
{
	GENERATED_BODY()
public:
	virtual void TraitTick_Implementation() override;
};
