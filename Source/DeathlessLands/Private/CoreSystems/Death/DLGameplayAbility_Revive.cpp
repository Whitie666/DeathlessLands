#include "CoreSystems/Death/DLGameplayAbility_Revive.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/DLCoreTypes.h"
#include "Abilities/DLAttributeSet.h"

#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "AbilitySystemComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

UDLGameplayAbility_Revive::UDLGameplayAbility_Revive()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	// Server decides who gets up; the client only sends the activation request (the 3 s channel hides the latency).
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	// Casting lock while channeling; cannot be used while downed/dead.
	FGameplayTagContainer Owned;
	Owned.AddTag(DLTags::State_Channeling);
	ActivationOwnedTags = Owned;
	ActivationBlockedTags.AddTag(DLTags::State_Downed);
	ActivationBlockedTags.AddTag(DLTags::State_Dead);
	ActivationBlockedTags.AddTag(DLTags::State_Channeling);
}

float UDLGameplayAbility_Revive::GetReviveRange_Implementation() const
{
	return ReviveRange;
}

UDLDeathComponent* UDLGameplayAbility_Revive::FindReviveTarget(const AActor* Avatar, const AActor* PreferredTarget) const
{
	if (!Avatar) return nullptr;
	const float Range = GetReviveRange();
	const float RangeSq = FMath::Square(Range);

	if (UDLDeathComponent* Pref = UDLDeathComponent::FindFor(PreferredTarget))
	{
		if (Pref->IsDowned() && FVector::DistSquared(PreferredTarget->GetActorLocation(), Avatar->GetActorLocation()) <= RangeSq)
		{
			return Pref;
		}
	}

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLReviveSearch), false, Avatar);
	Avatar->GetWorld()->OverlapMultiByObjectType(Overlaps, Avatar->GetActorLocation(), FQuat::Identity,
		FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(Range), Params);

	UDLDeathComponent* Best = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (const FOverlapResult& O : Overlaps)
	{
		const AActor* Other = O.GetActor();
		UDLDeathComponent* DC = UDLDeathComponent::FindFor(Other);
		if (!DC || !DC->IsDowned()) continue;
		const float D = FVector::DistSquared(Other->GetActorLocation(), Avatar->GetActorLocation());
		if (D < BestDistSq) { BestDistSq = D; Best = DC; }
	}
	return Best;
}

bool UDLGameplayAbility_Revive::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags)) return false;
	// ServerOnly ability: this runs on the server, which sees every downed pawn.
	if (ActorInfo && ActorInfo->IsNetAuthority())
	{
		return FindReviveTarget(ActorInfo->AvatarActor.Get(), nullptr) != nullptr;
	}
	return true;
}

void UDLGameplayAbility_Revive::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	const AActor* Preferred = TriggerEventData ? TriggerEventData->Target.Get() : nullptr;
	AActor* Avatar = ActorInfo->AvatarActor.Get();
	Target = FindReviveTarget(Avatar, Preferred);

	if (!Target.IsValid() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	ChannelStartLocation = Avatar->GetActorLocation();

	// ReviveSpeed (% faster, e.g. the Guardian Angel card +25) shortens the channel: 3 s / 1.25 = 2.4 s.
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	const float SpeedPct = ASC ? ASC->GetNumericAttribute(UDLAttributeSet::GetReviveSpeedAttribute()) : 0.f;
	const float ChannelSecs = ChannelSeconds / FMath::Max(0.1f, 1.f + SpeedPct / 100.f);

	if (ChannelMontage)
	{
		UAbilityTask_PlayMontageAndWait* Montage = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, ChannelMontage,
			ChannelSeconds / FMath::Max(0.01f, ChannelSecs));
		Montage->ReadyForActivation(); // cosmetic only; the delay below decides the outcome
	}

	UAbilityTask_WaitDelay* Wait = UAbilityTask_WaitDelay::WaitDelay(this, ChannelSecs);
	Wait->OnFinish.AddDynamic(this, &UDLGameplayAbility_Revive::OnChannelFinished);
	Wait->ReadyForActivation();
}

void UDLGameplayAbility_Revive::OnChannelFinished()
{
	const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
	AActor* Avatar = Info ? Info->AvatarActor.Get() : nullptr;
	bool bSuccess = false;

	if (Avatar && Avatar->HasAuthority() && Target.IsValid())
	{
		const AActor* TargetActor = Target->GetOwner();
		const float Range = GetReviveRange() + 100.f; // small grace
		const bool bInRange = TargetActor && FVector::DistSquared(TargetActor->GetActorLocation(), Avatar->GetActorLocation()) <= FMath::Square(Range);
		const bool bStayed = FVector::DistSquared(ChannelStartLocation, Avatar->GetActorLocation()) <= FMath::Square(MaxMoveWhileChanneling);
		if (bInRange && bStayed)
		{
			bSuccess = Target->ReviveBy(Avatar);
		}
	}

	EndAbility(GetCurrentAbilitySpecHandle(), Info, GetCurrentActivationInfo(), true, !bSuccess);
}

void UDLGameplayAbility_Revive::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	Target.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
