#include "Traversal/DLPetTraits.h"

#include "Traversal/DLMountComponent.h"
#include "Traversal/DLPetCharacter.h"
#include "Traversal/DLTraversalSettings.h"
#include "CoreSystems/DLCoreTypes.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameplayEffect.h"
#include "GameFramework/Character.h"
#include "Traversal/DLTraversalEffects.h"
#include "Abilities/DLAbilityTags.h"

void UDLPetTraitBase::Init(UDLMountComponent* InMount, FName InTraitId, const FDLPetTraitRow& InRow)
{
	Mount = InMount;
	TraitId = InTraitId;
	Row = InRow;
	TimeUntilTick = FMath::Min(1.f, Row.Interval_s); // first tick soon after summoning
}

UWorld* UDLPetTraitBase::GetWorld() const
{
	return Mount.IsValid() ? Mount->GetWorld() : nullptr;
}

ACharacter* UDLPetTraitBase::GetOwnerHero() const
{
	return Mount.IsValid() ? Cast<ACharacter>(Mount->GetOwner()) : nullptr;
}

ADLPetCharacter* UDLPetTraitBase::GetPet() const
{
	return Mount.IsValid() ? Mount->GetPet() : nullptr;
}

AActor* UDLPetTraitBase::GetCombatTarget() const
{
	AActor* T = Mount.IsValid() ? Mount->GetCombatTarget() : nullptr;
	return IsTargetAlive(T) ? T : nullptr;
}

bool UDLPetTraitBase::IsRidden() const
{
	return Mount.IsValid() && Mount->IsMounted();
}

UAbilitySystemComponent* UDLPetTraitBase::GetOwnerASC() const
{
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwnerHero());
}

bool UDLPetTraitBase::IsTargetAlive(const AActor* Target)
{
	if (!IsValid(Target)) return false;
	if (const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target))
	{
		return !ASC->HasMatchingGameplayTag(DLTags::State_Dead) && !ASC->HasMatchingGameplayTag(DLTags::State_Downed);
	}
	return true;
}

bool UDLPetTraitBase::ApplyFromOwner(TSoftClassPtr<UGameplayEffect> Effect, AActor* Target, FGameplayTag DataTag, float Value, float Duration) const
{
	UAbilitySystemComponent* Source = GetOwnerASC();
	UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
	TSubclassOf<UGameplayEffect> Cls = Effect.LoadSynchronous();
	if (!Source || !TargetASC || !Cls) return false;

	FGameplayEffectContextHandle Ctx = Source->MakeEffectContext();
	Ctx.AddSourceObject(GetPet() ? static_cast<UObject*>(GetPet()) : static_cast<UObject*>(GetOwnerHero())); // DPS meter: "Pet"
	FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(Cls, 1.f, Ctx);
	if (!Spec.IsValid()) return false;
	Spec.Data->SetSetByCallerMagnitude(DataTag, Value);
	if (Duration > 0.f)
	{
		Spec.Data->SetSetByCallerMagnitude(DLTraversalTags::Data_Duration, Duration);
		if (Cls.GetDefaultObject()->DurationPolicy == EGameplayEffectDurationType::HasDuration) { Spec.Data->SetDuration(Duration, true); } // R5
	}
	// R5: pet damage through UDLDamageExecution (native UDLGE_TraversalPetDamage or a BP with that exec): the exec reads
	// Data.Damage.WeaponPct, so 0.08 PetDamagePct = 8% weapon damage scaled by attack power. Damage.Source.Pet for the meter.
	if (DataTag == DLTraversalTags::Data_PetDamagePct)
	{
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_WeaponPct, Value * 100.f);
		Spec.Data->AddDynamicAssetTag(DLTraversalEffectTags::Damage_Source_Pet);
	}
	Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
	return true;
}

// ============================================================================ Fighter

void UDLPetTrait_Fighter::TraitTick_Implementation()
{
	ADLPetCharacter* Pet = GetPet();
	AActor* Target = GetCombatTarget();
	if (IsRidden())
	{
		// Legendary mounts with Fighter + ActiveWhileRidden: the mount bites what you fight, if close.
		ACharacter* Hero = GetOwnerHero();
		if (Hero && Target && FVector::Dist2D(Hero->GetActorLocation(), Target->GetActorLocation()) <= (Row.Range_m + 1.f) * 100.f)
		{
			ApplyFromOwner(UDLTraversalSettings::Get()->PetDamageEffect, Target, DLTraversalTags::Data_PetDamagePct, Row.Magnitude);
		}
		return;
	}
	if (!Pet) return;
	Pet->SetAttackTarget(Target, Row.Range_m);
	if (Target && Pet->IsInRange(Target, Row.Range_m))
	{
		Pet->MulticastPlayAttack();
		ApplyFromOwner(UDLTraversalSettings::Get()->PetDamageEffect, Target, DLTraversalTags::Data_PetDamagePct, Row.Magnitude);
	}
}

void UDLPetTrait_Fighter::TraitDeactivated_Implementation()
{
	if (ADLPetCharacter* Pet = GetPet())
	{
		Pet->SetAttackTarget(nullptr, 0.f);
	}
}

// ============================================================================ Medic

void UDLPetTrait_Medic::TraitTick_Implementation()
{
	ACharacter* Hero = GetOwnerHero();
	UAbilitySystemComponent* ASC = GetOwnerASC();
	const UDLTraversalSettings* S = UDLTraversalSettings::Get();
	if (!Hero || !ASC || !S->HealthAttribute.IsValid() || !S->MaxHealthAttribute.IsValid()) return;
	if (ASC->HasMatchingGameplayTag(DLTags::State_Dead) || ASC->HasMatchingGameplayTag(DLTags::State_Downed)) return; // no free revive by pet
	if (const ADLPetCharacter* Pet = GetPet(); Pet && !IsRidden() && FVector::Dist(Pet->GetActorLocation(), Hero->GetActorLocation()) > Row.Range_m * 100.f) return;

	bool bFoundHP = false, bFoundMax = false;
	const float HP = ASC->GetGameplayAttributeValue(S->HealthAttribute, bFoundHP);
	const float MaxHP = ASC->GetGameplayAttributeValue(S->MaxHealthAttribute, bFoundMax);
	if (!bFoundHP || !bFoundMax || MaxHP <= 0.f) return;
	if (HP / MaxHP < Row.Magnitude2)
	{
		ApplyFromOwner(S->PetHealEffect, Hero, DLTraversalTags::Data_PetHealPct, Row.Magnitude);
	}
}

// ============================================================================ Hunter

void UDLPetTrait_Hunter::TraitTick_Implementation()
{
	ACharacter* Hero = GetOwnerHero();
	AActor* Target = GetCombatTarget();
	if (!Hero || !Target) return;
	if (FVector::Dist(Hero->GetActorLocation(), Target->GetActorLocation()) > Row.Range_m * 100.f) return;
	if (ApplyFromOwner(UDLTraversalSettings::Get()->PetMarkEffect, Target, DLTraversalTags::Data_PetMarkPct, Row.Magnitude, Row.Duration_s))
	{
		if (ADLPetCharacter* Pet = GetPet(); Pet && !IsRidden()) Pet->MulticastPlayAttack(); // howl / point
	}
}
