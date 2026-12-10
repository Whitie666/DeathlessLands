#include "GAS/DLGameplayAbility.h"
#include "GAS/DLGameplayEffects.h"
#include "Abilities/DLAttributeSet.h"
#include "Characters/DLCharacterBase.h"
#include "Characters/DLHeroCharacter.h"
#include "Core/DLGameplayTags.h"
#include "Abilities/DLAbilityTags.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"

UDLGameplayAbility::UDLGameplayAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	ActivationBlockedTags.AddTag(DLTags::State_Dead);
	// Downed heroes cannot attack or cast (only the free revive button works in the revive window).
	ActivationBlockedTags.AddTag(DLTags::State_Downed);
	// Combat rule (Whitie 3 Dec): no global cooldown; input is locked only during a committed animation or a charge/channel.
	ActivationBlockedTags.AddTag(DLAbilityTags::State_AnimLocked);
	// Card draft open: the hero is immortal and can't act (Whitie), so prototype attacks are blocked too.
	ActivationBlockedTags.AddTag(DLAbilityTags::State_Drafting);
	// Hard crowd control stops prototype attacks and skills too (same set as the pack skills; Status.Root only stops movement).
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Stun);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Freeze);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Knockup);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Charm);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Fear);
}

ADLCharacterBase* UDLGameplayAbility::GetCharacterFrom(const FGameplayAbilityActorInfo* ActorInfo)
{
	return ActorInfo ? Cast<ADLCharacterBase>(ActorInfo->AvatarActor.Get()) : nullptr;
}

ADLHeroCharacter* UDLGameplayAbility::GetHeroFrom(const FGameplayAbilityActorInfo* ActorInfo)
{
	return ActorInfo ? Cast<ADLHeroCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
}

ADLCharacterBase* UDLGameplayAbility::GetDLCharacter() const
{
	return Cast<ADLCharacterBase>(GetAvatarActorFromActorInfo());
}

ADLHeroCharacter* UDLGameplayAbility::GetHero() const
{
	return Cast<ADLHeroCharacter>(GetAvatarActorFromActorInfo());
}

int32 UDLGameplayAbility::GetSlotIndex(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const
{
	if (ActorInfo)
	{
		if (UAbilitySystemComponent* ASC = ActorInfo->AbilitySystemComponent.Get())
		{
			if (const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(Handle))
			{
				// R5: prototype skill slots are granted on ADLHeroCharacter::PrototypeSkillInputBase + slot.
				const int32 ProtoSlot = Spec->InputID - ADLHeroCharacter::PrototypeSkillInputBase;
				return (ProtoSlot >= 0 && ProtoSlot < ADLHeroCharacter::NumSkillSlots) ? ProtoSlot : Spec->InputID;
			}
		}
	}
	return INDEX_NONE;
}

bool UDLGameplayAbility::CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const
{
	const float Cost = GetManaCost(Handle, ActorInfo);
	if (Cost <= 0.f)
	{
		return true;
	}
	const ADLCharacterBase* Character = GetCharacterFrom(ActorInfo);
	return Character && Character->GetMana() >= Cost;
}

void UDLGameplayAbility::ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const
{
	const float Cost = GetManaCost(Handle, ActorInfo);
	if (Cost <= 0.f)
	{
		return;
	}
	FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(Handle, ActorInfo, ActivationInfo, UDLGE_ManaCost::StaticClass(), 1.f);
	if (Spec.IsValid())
	{
		Spec.Data->SetSetByCallerMagnitude(DLNames::ManaCost(), -Cost);
		ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, Spec);
	}
}

bool UDLGameplayAbility::CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const
{
	const ADLHeroCharacter* Hero = GetHeroFrom(ActorInfo);
	const int32 Slot = GetSlotIndex(Handle, ActorInfo);
	if (!Hero || Slot == INDEX_NONE)
	{
		return true;
	}
	return !Hero->IsSlotOnCooldown(Slot);
}

void UDLGameplayAbility::ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const
{
	ADLHeroCharacter* Hero = GetHeroFrom(ActorInfo);
	const int32 Slot = GetSlotIndex(Handle, ActorInfo);
	const float Duration = GetCooldownDuration(Handle, ActorInfo);
	if (Hero && Slot != INDEX_NONE && Duration > 0.f)
	{
		// Runs on the predicting client and on the server, each with its own clock.
		Hero->StartCooldown(Slot, Duration);
	}
}

void UDLGameplayAbility::GetCooldownTimeRemainingAndDuration(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, float& TimeRemaining, float& CooldownDurationOut) const
{
	Super::GetCooldownTimeRemainingAndDuration(Handle, ActorInfo, TimeRemaining, CooldownDurationOut);
	const ADLHeroCharacter* Hero = GetHeroFrom(ActorInfo);
	const int32 Slot = GetSlotIndex(Handle, ActorInfo);
	if (Hero && Slot != INDEX_NONE)
	{
		const float Remaining = Hero->GetCooldownRemaining(Slot);
		const float Fraction = Hero->GetCooldownFraction(Slot);
		if (Remaining > TimeRemaining && Fraction > 0.f)
		{
			TimeRemaining = Remaining;
			CooldownDurationOut = Remaining / Fraction;
		}
	}
}

void UDLGameplayAbility::WaitThen(float Seconds, FName CallbackFunction)
{
	UAbilityTask_WaitDelay* Task = UAbilityTask_WaitDelay::WaitDelay(this, FMath::Max(0.01f, Seconds));
	FScriptDelegate Delegate;
	Delegate.BindUFunction(this, CallbackFunction);
	Task->OnFinish.Add(Delegate);
	Task->ReadyForActivation();
}

void UDLGameplayAbility::EndSelf(bool bCancelled)
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, bCancelled);
}
