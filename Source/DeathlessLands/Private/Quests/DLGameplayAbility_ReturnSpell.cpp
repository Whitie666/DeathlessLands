#include "Quests/DLGameplayAbility_ReturnSpell.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLQuestSettings.h"
#include "Quests/DLQuestSystemTypes.h"
#include "CoreSystems/DLCoreTypes.h"
#include "Social/DLDuelSubsystem.h"

#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitDelay.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameplayEffect.h"
#include "TimerManager.h"

UDLGameplayAbility_ReturnSpell::UDLGameplayAbility_ReturnSpell()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	// The destination lives on the server (RequestReturn), so the server runs it; the client sees the cast bar via tags.
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;

	FGameplayTagContainer AbilityTagsInit;
	AbilityTagsInit.AddTag(DLQuestTags::Ability_ReturnSpell);
	SetAssetTags(AbilityTagsInit);   // 5.8: AbilityTags is behind SetAssetTags()

	// Combat rule: channeling locks casting, no buffering.
	ActivationOwnedTags.AddTag(DLTags::State_Channeling);
	ActivationOwnedTags.AddTag(DLQuestTags::State_Returning);
	ActivationBlockedTags.AddTag(DLTags::State_Channeling);
	ActivationBlockedTags.AddTag(DLTags::State_Downed);
	ActivationBlockedTags.AddTag(DLTags::State_Dead);
	ActivationBlockedTags.AddTag(DLQuestTags::State_Returning);

	CooldownTagsCache.AddTag(DLQuestTags::Cooldown_ReturnSpell);
}

const FGameplayTagContainer* UDLGameplayAbility_ReturnSpell::GetCooldownTags() const
{
	if (const FGameplayTagContainer* FromGE = Super::GetCooldownTags(); FromGE && FromGE->Num() > 0) return FromGE;
	return &CooldownTagsCache;
}

bool UDLGameplayAbility_ReturnSpell::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags)) return false;
	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	if (!ASC) return false;
	for (const FName& Name : UDLQuestSettings::Get()->ReturnBlockedTags)
	{
		const FGameplayTag T = DLQuestTags::Find(*Name.ToString());
		if (T.IsValid() && ASC->HasMatchingGameplayTag(T)) return false;   // e.g. in combat
	}
	// Social pack: no Return Spell out of a duel (State.Dueling), whatever ReturnBlockedTags holds.
	if (UDLDuelSubsystem::IsDueling(ActorInfo->AvatarActor.Get())) return false;
	return true;
}

void UDLGameplayAbility_ReturnSpell::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	AActor* Avatar = ActorInfo->AvatarActor.Get();
	UDLExplorationComponent* Explore = UDLExplorationComponent::FindFor(Avatar);
	Destination = Explore ? Explore->ConsumePendingReturn() : NAME_None;

	// Cooldown is applied at the end (a broken channel costs nothing).
	if (!Avatar || Destination.IsNone() || !CommitAbilityCost(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	StartLocation = Avatar->GetActorLocation();
	StartTime = Avatar->GetWorld()->GetTimeSeconds();

	if (ChannelMontage)
	{
		UAbilityTask_PlayMontageAndWait* Montage = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, ChannelMontage);
		Montage->ReadyForActivation();
	}

	for (const FName& Name : UDLQuestSettings::Get()->ReturnCancelEvents)
	{
		const FGameplayTag T = DLQuestTags::Find(*Name.ToString());
		if (!T.IsValid()) continue;
		UAbilityTask_WaitGameplayEvent* Wait = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, T, nullptr, /*OnlyTriggerOnce*/ true);
		Wait->EventReceived.AddDynamic(this, &UDLGameplayAbility_ReturnSpell::OnInterrupted);
		Wait->ReadyForActivation();
	}

	UAbilityTask_WaitDelay* Delay = UAbilityTask_WaitDelay::WaitDelay(this, UDLQuestSettings::Get()->ReturnChannelSeconds);
	Delay->OnFinish.AddDynamic(this, &UDLGameplayAbility_ReturnSpell::OnChannelFinished);
	Delay->ReadyForActivation();

	Avatar->GetWorld()->GetTimerManager().SetTimer(MoveCheck, this, &UDLGameplayAbility_ReturnSpell::CheckMovement, 0.2f, true);
}

void UDLGameplayAbility_ReturnSpell::CheckMovement()
{
	const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
	const AActor* Avatar = Info ? Info->AvatarActor.Get() : nullptr;
	if (!Avatar) return;
	const float Max = UDLQuestSettings::Get()->ReturnMaxMove_m * 100.f;
	if (FVector::DistSquared2D(StartLocation, Avatar->GetActorLocation()) > FMath::Square(Max))
	{
		CancelAbility(GetCurrentAbilitySpecHandle(), Info, GetCurrentActivationInfo(), true);
	}
}

void UDLGameplayAbility_ReturnSpell::OnInterrupted(FGameplayEventData Payload)
{
	CancelAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), true);
}

void UDLGameplayAbility_ReturnSpell::OnChannelFinished()
{
	const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
	AActor* Avatar = Info ? Info->AvatarActor.Get() : nullptr;
	UDLExplorationComponent* Explore = UDLExplorationComponent::FindFor(Avatar);
	bool bOk = false;
	if (Explore && Avatar && Avatar->HasAuthority())
	{
		ApplyCooldown(GetCurrentAbilitySpecHandle(), Info, GetCurrentActivationInfo());
		bOk = Explore->PerformReturn(Destination);
	}
	EndAbility(GetCurrentAbilitySpecHandle(), Info, GetCurrentActivationInfo(), true, !bOk);
}

void UDLGameplayAbility_ReturnSpell::ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo) const
{
	UGameplayEffect* CooldownGE = GetCooldownGameplayEffect();
	if (!CooldownGE)
	{
		if (TSubclassOf<UGameplayEffect> FromSettings = UDLQuestSettings::Get()->ReturnCooldownEffect.LoadSynchronous())
		{
			CooldownGE = FromSettings->GetDefaultObject<UGameplayEffect>();
		}
	}
	const UDLExplorationComponent* Explore = UDLExplorationComponent::FindFor(ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr);
	float Seconds = Explore ? Explore->GetReturnCooldownSeconds() : UDLQuestSettings::Get()->ReturnCooldownSeconds;
	// Equipped title bonus Title.Effect.ReturnCooldown20 (social pack): -20% cooldown.
	static const FGameplayTag ReturnTitleTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Title.Effect.ReturnCooldown20")), false);
	if (const UAbilitySystemComponent* TitleASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
		TitleASC && ReturnTitleTag.IsValid() && TitleASC->HasMatchingGameplayTag(ReturnTitleTag))
	{
		Seconds *= 0.8f;
	}
	if (!CooldownGE)
	{
		// No GE_ReturnSpellCooldown asset: the same Cooldown.ReturnSpell tag as a timed loose tag, so the 15 min
		// cooldown still holds (CheckCooldown reads GetCooldownTags()).
		UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
		UWorld* World = ASC ? ASC->GetWorld() : nullptr;
		if (!World || Seconds <= 0.f) return;
		ASC->AddLooseGameplayTag(DLQuestTags::Cooldown_ReturnSpell, 1, EGameplayTagReplicationState::TagAndCountToAll);
		TWeakObjectPtr<UAbilitySystemComponent> WeakReturnASC(ASC);
		FTimerHandle ReturnCooldownTimer;
		World->GetTimerManager().SetTimer(ReturnCooldownTimer, FTimerDelegate::CreateWeakLambda(ASC, [WeakReturnASC]()
		{
			if (UAbilitySystemComponent* CooldownASC = WeakReturnASC.Get())
			{
				CooldownASC->RemoveLooseGameplayTag(DLQuestTags::Cooldown_ReturnSpell, 1, EGameplayTagReplicationState::TagAndCountToAll);
			}
		}), Seconds, false);
		return;
	}

	FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(Handle, ActorInfo, ActivationInfo, CooldownGE->GetClass(), GetAbilityLevel(Handle, ActorInfo));
	if (Spec.IsValid())
	{
		Spec.Data->SetSetByCallerMagnitude(DLQuestTags::Data_Cooldown, Seconds);
		ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, Spec);
	}
}

float UDLGameplayAbility_ReturnSpell::GetChannelProgress() const
{
	const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
	const AActor* Avatar = Info ? Info->AvatarActor.Get() : nullptr;
	if (!Avatar || !IsActive()) return 0.f;
	return FMath::Clamp((float)((Avatar->GetWorld()->GetTimeSeconds() - StartTime) / UDLQuestSettings::Get()->ReturnChannelSeconds), 0.f, 1.f);
}

void UDLGameplayAbility_ReturnSpell::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (ActorInfo && ActorInfo->AvatarActor.IsValid())
	{
		ActorInfo->AvatarActor->GetWorld()->GetTimerManager().ClearTimer(MoveCheck);
	}
	Destination = NAME_None;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
