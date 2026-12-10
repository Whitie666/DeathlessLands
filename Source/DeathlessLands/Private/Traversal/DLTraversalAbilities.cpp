#include "Traversal/DLTraversalAbilities.h"

#include "Traversal/DLTraversalTypes.h"
#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLTraversalMovementComponent.h"
#include "Traversal/DLFallDamageComponent.h"
#include "Traversal/DLGliderComponent.h"
#include "Traversal/DLMountComponent.h"
#include "Traversal/DLMountLibrary.h"
#include "Traversal/DLPetCharacter.h"
#include "CoreSystems/DLCoreTypes.h"
#include "Characters/DLCharacterBase.h"
#include "Abilities/DLAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameplayEffect.h"
#include "GenericTeamAgentInterface.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Engine/DataTable.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "DLTraversalAbilities"

namespace
{
	const FDLGliderFlightRow& FlightRow()
	{
		static const FDLGliderFlightRow Default;
		const UDLTraversalSettings* S = UDLTraversalSettings::Get();
		if (const UDataTable* T = S->GliderFlightTable.LoadSynchronous())
		{
			if (const FDLGliderFlightRow* R = T->FindRow<FDLGliderFlightRow>(S->GliderFlightRow, TEXT("DiveStrike"), false)) return *R;
		}
		return Default;
	}

	UDLTraversalMovementComponent* MoveOf(const FGameplayAbilityActorInfo* Info)
	{
		const ACharacter* C = Info ? Cast<ACharacter>(Info->AvatarActor.Get()) : nullptr;
		return C ? Cast<UDLTraversalMovementComponent>(C->GetCharacterMovement()) : nullptr;
	}
}

// ============================================================================ Dive Strike

UDLGameplayAbility_DiveStrike::UDLGameplayAbility_DiveStrike()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	FGameplayTagContainer Tags;
	Tags.AddTag(DLTraversalTags::Ability_DiveStrike);
	Tags.AddTag(DLTraversalTags::Ability_AllowedWhileGliding);
	SetAssetTags(Tags);
	ActivationRequiredTags.AddTag(DLTraversalTags::State_Gliding);
}

bool UDLGameplayAbility_DiveStrike::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags)) return false;
	const UDLTraversalMovementComponent* Move = MoveOf(ActorInfo);
	const FDLGliderFlightRow& F = FlightRow();
	if (!Move || !Move->IsGliding() || Move->IsDiveStriking() || Move->GetHeightAboveGround_m() < F.DiveStrikeMinHeight_m) return false;
	return FindDiveTarget(F.DiveStrikeRange_m, F.DiveStrikeMinHeight_m) != nullptr;
}

void UDLGameplayAbility_DiveStrike::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	UDLTraversalMovementComponent* Move = MoveOf(ActorInfo);
	const FDLGliderFlightRow& F = FlightRow();
	AActor* Target = FindDiveTarget(F.DiveStrikeRange_m, F.DiveStrikeMinHeight_m);
	if (!Move || !Target)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	// Aim at the target's feet (the prediction key keeps client and server on the same activation; small target
	// position differences are fine because the impact is resolved on the server where the character really lands).
	FVector Aim = Target->GetActorLocation();
	if (const ACharacter* TC = Cast<ACharacter>(Target))
	{
		Aim.Z -= TC->GetSimpleCollisionHalfHeight() * 0.8f;
	}
	Move->OnDiveStrikeImpact.AddDynamic(this, &UDLGameplayAbility_DiveStrike::OnImpact);
	Move->StartDiveStrike(Aim);

	if (DiveMontage && ActorInfo->GetAnimInstance())
	{
		ActorInfo->GetAnimInstance()->Montage_Play(DiveMontage);
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(SafetyTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
		}), MaxDiveSeconds, false);
	}
}

void UDLGameplayAbility_DiveStrike::OnImpact(FVector ImpactLocation, float DropHeight_m)
{
	const bool bAuth = CurrentActorInfo && CurrentActorInfo->IsNetAuthority();
	if (bAuth)
	{
		DoImpactDamage(ImpactLocation, DropHeight_m);
	}
	// Only the server replicates the end. The owning client reaches the impact first; replicating its end would end
	// (and unbind) the server's instance before the server simulates the same impact: no damage, full fall damage.
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*bReplicateEndAbility*/ bAuth, false);
}

void UDLGameplayAbility_DiveStrike::DoImpactDamage(const FVector& ImpactLocation, float DropHeight_m)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UAbilitySystemComponent* SourceASC = GetAbilitySystemComponentFromActorInfo();
	UWorld* World = GetWorld();
	if (!Avatar || !SourceASC || !World) return;

	const FDLGliderFlightRow& F = FlightRow();
	const float Mult = FMath::Clamp(1.f + DropHeight_m / FMath::Max(1.f, F.DiveStrikeHeightPerStep_m), 1.f, F.DiveStrikeMaxMult);
	TSubclassOf<UGameplayEffect> DamageGE = UDLTraversalSettings::Get()->DiveStrikeDamageEffect.LoadSynchronous();

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLDiveStrike), false, Avatar);
	World->OverlapMultiByObjectType(Overlaps, ImpactLocation, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
		FCollisionShape::MakeSphere(F.DiveStrikeRadius_m * 100.f), Params);

	TSet<AActor*> Hit;
	for (const FOverlapResult& O : Overlaps)
	{
		AActor* Other = O.GetActor();
		if (!Other || Hit.Contains(Other) || !IsHostile(Other)) continue;
		UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Other);
		if (!TargetASC) continue;
		const UDLAttributeSet* DiveKillSetBefore = TargetASC->GetSet<UDLAttributeSet>();
		const bool bDiveKillWasAlive = !DiveKillSetBefore || DiveKillSetBefore->GetHealth() > 0.f; // R5: no credit for corpses
		if (DamageGE)
		{
			FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(DamageGE, GetAbilityLevel());
			if (!Spec.IsValid()) continue;
			Spec.Data->SetSetByCallerMagnitude(DLTraversalTags::Data_DiveStrikeMult, Mult);
			SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
		}
		else
		{
			// No GE_DiveStrikeDamage asset set: the prototype hit (weapon damage x Mult, its crit roll and mitigation).
			ADLCharacterBase* DiveSource = Cast<ADLCharacterBase>(Avatar);
			ADLCharacterBase* DiveVictim = Cast<ADLCharacterBase>(Other);
			if (!DiveSource || !DiveVictim || !DiveSource->IsHostileTo(DiveVictim)) continue;
			bool bDiveCrit = false;
			const float DiveDamage = DiveSource->RollDamage(Mult, false, 0.f, bDiveCrit);
			DiveSource->DealDamageTo(DiveVictim, DiveDamage, bDiveCrit);
		}
		Hit.Add(Other);
		// R5: Death from Above kill credit (README 2.7): the dive strike hit killed it (server, damage applies at once).
		{
			const ADLCharacterBase* DiveKillVictim = Cast<ADLCharacterBase>(Other);
			const UDLAttributeSet* DiveKillSet = TargetASC->GetSet<UDLAttributeSet>();
			if (bDiveKillWasAlive && ((DiveKillVictim && DiveKillVictim->IsDead()) || TargetASC->HasMatchingGameplayTag(DLTags::State_Dead) || (DiveKillSet && DiveKillSet->GetHealth() <= 0.f)))
			{
				if (UDLGliderComponent* DiveKillGlider = UDLGliderComponent::FindFor(Avatar))
				{
					DiveKillGlider->ServerAddDiveStrikeKill();
				}
			}
		}
	}

	if (Hit.Num() > 0)
	{
		if (UDLFallDamageComponent* Fall = UDLFallDamageComponent::FindFor(Avatar))
		{
			Fall->CancelNextFallDamage(); // "a hit cancels your fall damage"
		}
	}

	FGameplayEventData Ev;
	Ev.EventTag = DLTraversalTags::Event_DiveStrikeImpact;
	Ev.Instigator = Avatar;
	Ev.EventMagnitude = Mult;
	Ev.TargetData = FGameplayAbilityTargetDataHandle();
	SourceASC->HandleGameplayEvent(Ev.EventTag, &Ev); // BP: camera shake, GameplayCue, impact FX (DiveStrikeImpactFX)
}

void UDLGameplayAbility_DiveStrike::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(SafetyTimer);
	}
	if (UDLTraversalMovementComponent* Move = MoveOf(ActorInfo))
	{
		Move->OnDiveStrikeImpact.RemoveDynamic(this, &UDLGameplayAbility_DiveStrike::OnImpact);
		if (bWasCancelled) Move->StopDiveStrike();
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

bool UDLGameplayAbility_DiveStrike::IsHostile(const AActor* Other) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Other || Other == Avatar || Other->IsA<ADLPetCharacter>()) return false;
	if (const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Other))
	{
		if (ASC->HasMatchingGameplayTag(DLTags::State_Dead)) return false;
	}
	const IGenericTeamAgentInterface* A = Cast<const IGenericTeamAgentInterface>(Avatar);
	const IGenericTeamAgentInterface* B = Cast<const IGenericTeamAgentInterface>(Other);
	if (A && B)
	{
		return FGenericTeamId::GetAttitude(Avatar, Other) == ETeamAttitude::Hostile;
	}
	// Fallback: anything that is not a player-controlled pawn is a target (duels disable the glider anyway).
	const APawn* P = Cast<APawn>(Other);
	return P && !P->IsPlayerControlled();
}

AActor* UDLGameplayAbility_DiveStrike::FindDiveTarget_Implementation(float MaxRange_m, float MinHeight_m) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	UWorld* World = GetWorld();
	if (!Avatar || !World) return nullptr;
	const FVector Me = Avatar->GetActorLocation();
	const float RangeCm = MaxRange_m * 100.f;
	const float MinHCm = MinHeight_m * 100.f;

	auto Valid = [&](const AActor* T)
	{
		if (!T || !IsHostile(T)) return false;
		const FVector P = T->GetActorLocation();
		return (Me.Z - P.Z) >= MinHCm && FVector::Dist(Me, P) <= RangeCm;
	};

	if (const UDLMountComponent* Mount = UDLMountComponent::FindFor(Avatar))
	{
		if (Valid(Mount->GetCombatTarget())) return Mount->GetCombatTarget();
	}

	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLDiveTarget), false, Avatar);
	World->OverlapMultiByObjectType(Overlaps, Me, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeSphere(RangeCm), Params);

	const FVector Fwd = Avatar->GetActorForwardVector().GetSafeNormal2D();
	const float CosCone = FMath::Cos(FMath::DegreesToRadians(70.f));
	AActor* Best = nullptr;
	float BestDist = TNumericLimits<float>::Max();
	for (const FOverlapResult& O : Overlaps)
	{
		AActor* T = O.GetActor();
		if (!Valid(T)) continue;
		const FVector To = T->GetActorLocation() - Me;
		const FVector To2D = To.GetSafeNormal2D();
		if (!To2D.IsNearlyZero() && FVector::DotProduct(Fwd, To2D) < CosCone) continue;
		const float D = To.Size();
		if (D < BestDist) { BestDist = D; Best = T; }
	}
	return Best;
}

// ============================================================================ Mount toggle

UDLGameplayAbility_MountToggle::UDLGameplayAbility_MountToggle()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	FGameplayTagContainer Tags;
	Tags.AddTag(DLTraversalTags::Ability_MountToggle);
	Tags.AddTag(DLTraversalTags::Ability_NoDismount);
	SetAssetTags(Tags);
	ActivationBlockedTags.AddTag(DLTags::State_Channeling);
	ActivationBlockedTags.AddTag(DLTags::State_Downed);
	ActivationBlockedTags.AddTag(DLTags::State_Dead);
	ActivationBlockedTags.AddTag(DLTraversalTags::State_Gliding);
}

void UDLGameplayAbility_MountToggle::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	UDLMountComponent* Mount = UDLMountComponent::FindFor(Avatar);
	if (!Mount || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	if (Mount->IsMounted())
	{
		Mount->ServerDismount(false); // instant
		EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
		return;
	}
	FText Reason;
	if (!Mount->CanMountNow(Reason))
	{
		OnMountFailed(Reason);
		Mount->ClientMountFailed(Reason);
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const FDLMountDefRow* Def = UDLMountLibrary::FindMount(Mount->GetMountId());
	const float CastTime = Def ? Def->SummonCastSeconds : 1.f;
	if (CastTime <= 0.f)
	{
		FinishCast();
		return;
	}

	// Cast: the combat rule's lock (State.Channeling, replicated so the client blocks other skills too).
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		// Local count on the server + replicated to the owning client (UE 5.8 loose-tag API).
		ASC->AddLooseGameplayTag(DLTags::State_Channeling, 1, EGameplayTagReplicationState::TagAndCountToAll);
		bAddedChanneling = true;
	}
	if (SummonMontage && ActorInfo->GetAnimInstance())
	{
		ActorInfo->GetAnimInstance()->Montage_Play(SummonMontage);
	}
	CastStartLocation = Avatar->GetActorLocation();
	FTimerManager& TM = GetWorld()->GetTimerManager();
	TM.SetTimer(CastTimer, FTimerDelegate::CreateUObject(this, &UDLGameplayAbility_MountToggle::FinishCast), CastTime, false);
	TM.SetTimer(MoveCheckTimer, FTimerDelegate::CreateUObject(this, &UDLGameplayAbility_MountToggle::CastTick), 0.1f, true);
}

void UDLGameplayAbility_MountToggle::CastTick()
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	const UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	const bool bMoved = Avatar && FVector::DistSquared(Avatar->GetActorLocation(), CastStartLocation) > FMath::Square(MaxMoveDuringCastCm);
	const bool bDown = ASC && (ASC->HasMatchingGameplayTag(DLTags::State_Downed) || ASC->HasMatchingGameplayTag(DLTags::State_Dead));
	if (bMoved || bDown)
	{
		OnMountFailed(LOCTEXT("Interrupted", "Interrupted."));
		if (UDLMountComponent* Mount = UDLMountComponent::FindFor(Avatar))
		{
			Mount->ClientMountFailed(LOCTEXT("Interrupted", "Interrupted."));
		}
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
	}
}

void UDLGameplayAbility_MountToggle::FinishCast()
{
	if (UDLMountComponent* Mount = UDLMountComponent::FindFor(GetAvatarActorFromActorInfo()))
	{
		FText Reason;
		if (!Mount->ServerMount(Reason))
		{
			OnMountFailed(Reason);
			Mount->ClientMountFailed(Reason);
		}
	}
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UDLGameplayAbility_MountToggle::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(CastTimer);
		World->GetTimerManager().ClearTimer(MoveCheckTimer);
	}
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		if (bAddedChanneling)
		{
			bAddedChanneling = false;
			ASC->RemoveLooseGameplayTag(DLTags::State_Channeling, 1, EGameplayTagReplicationState::TagAndCountToAll);
		}
	}
	if (bWasCancelled && SummonMontage && ActorInfo && ActorInfo->GetAnimInstance())
	{
		ActorInfo->GetAnimInstance()->Montage_Stop(0.2f, SummonMontage);
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

#undef LOCTEXT_NAMESPACE
