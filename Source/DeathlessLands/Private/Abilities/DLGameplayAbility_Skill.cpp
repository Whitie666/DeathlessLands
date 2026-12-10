#include "Abilities/DLGameplayAbility_Skill.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLCurses.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/DLSkillProjectile.h"
#include "Abilities/DLSkillAreaActor.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Animation/AnimMontage.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_ApplyRootMotionJumpForce.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AIController.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "CoreSystems/DLCoreTypes.h"
#include "Characters/DLHeroCharacter.h"
#include "Traversal/DLTraversalTypes.h"
#include "Crafting/DLSupportGemRuntime.h"   // R5: support-gem cost / cast hooks
#include "RedUltimates/DLRedUltimateRuntime.h"   // boss_ultimates
#include "Abilities/DLSkillMoveSettings.h"   // dash_direction
#include "Abilities/DLSkillCombat.h"   // dash_direction: IsAlive
#include "Movement/DLCharacterMovementComponent.h"   // dash_direction: facing lock
#include "Animation/AnimSequenceBase.h"
#if __has_include("Crafting/DLSkillSupportComponent.h")
#include "Crafting/DLSkillSupportComponent.h"
#define DL_WITH_SUPPORT_GEMS 1
#else
#define DL_WITH_SUPPORT_GEMS 0
#endif

UDLGameplayAbility_Skill::UDLGameplayAbility_Skill()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ClientOrServer;
	// Key release must reach the server instance too (Charged release, early channel stop): the server delivers the
	// damage, so it can't wait for the client's EndAbility, which would end the server instance before delivery.
	bReplicateInputDirectly = true;

	FGameplayTagContainer AssetTags;
	AssetTags.AddTag(DLAbilityTags::Ability_Skill);
	SetAssetTags(AssetTags); // 5.5+: AbilityTags is behind SetAssetTags

	// The ONLY things that stop a skill (besides its own cooldown, mana and air rule):
	ActivationBlockedTags.AddTag(DLAbilityTags::State_Charging);
	ActivationBlockedTags.AddTag(DLTags::State_Channeling);
	ActivationBlockedTags.AddTag(DLAbilityTags::State_AnimLocked);
	ActivationBlockedTags.AddTag(DLAbilityTags::State_Drafting);
	ActivationBlockedTags.AddTag(DLTags::State_Downed);
	ActivationBlockedTags.AddTag(DLTags::State_Dead);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Stun);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Freeze);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Silence);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Knockup);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Charm);
	ActivationBlockedTags.AddTag(DLAbilityTags::Status_Fear);
	// Deliberately NO Cooldown.* tags and no ActivationOwnedTags: lock tags are added per cast type at runtime.
}

// ------------------------------------------------------------------------------------------------ identity

FName UDLGameplayAbility_Skill::GetSkillName() const
{
	if (!CachedSkill.IsNone()) { return CachedSkill; }
	if (const FGameplayAbilitySpec* Spec = GetCurrentAbilitySpec())
	{
		CachedSkill = UDLSkillCombat::SkillFromTags(Spec->GetDynamicSpecSourceTags());
	}
	return CachedSkill;
}

UDLSkillComponent* UDLGameplayAbility_Skill::GetSkillComponent() const
{
	return UDLSkillComponent::FindFor(GetAvatarActorFromActorInfo());
}

float UDLGameplayAbility_Skill::GetSupportValue(FName Key) const
{
#if DL_WITH_SUPPORT_GEMS
	if (const AActor* Avatar = GetAvatarActorFromActorInfo())
	{
		if (const UDLSkillSupportComponent* Sup = Avatar->FindComponentByClass<UDLSkillSupportComponent>())
		{
			return Sup->GetModValue(GetSkillName(), Key);
		}
	}
#endif
	return 0.f;
}

bool UDLGameplayAbility_Skill::IsAuthority() const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	return Avatar && Avatar->HasAuthority();
}

// ------------------------------------------------------------------------------------------------ checks

bool UDLGameplayAbility_Skill::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	// Blink "Return Path": a recast inside the window ignores only cooldown and cost (CheckCooldown / CheckCost);
	// blocked tags (stun, downed, dead, drafting) still apply through Super.
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags)) { return false; }
	// R5 traversal: no skills while gliding (State.Gliding, a loose tag on every machine), except abilities tagged
	// Ability.Traversal.AllowedWhileGliding (ranged basic attacks). Not in ActivationBlockedTags so that exemption works.
	if (ActorInfo && ActorInfo->AbilitySystemComponent.IsValid() && ActorInfo->AbilitySystemComponent->HasMatchingGameplayTag(DLTraversalTags::State_Gliding)
		&& !GetAssetTags().HasTag(DLTraversalTags::Ability_AllowedWhileGliding))
	{
		if (OptionalRelevantTags) { OptionalRelevantTags->AddTag(DLTraversalTags::State_Gliding); }
		return false;
	}

	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(ActorInfo->AvatarActor.Get());
	const FGameplayAbilitySpec* Spec = ActorInfo->AbilitySystemComponent.IsValid() ? ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle) : nullptr;
	const FName Skill = Spec ? UDLSkillCombat::SkillFromTags(Spec->GetDynamicSpecSourceTags()) : NAME_None;
	const FDLSkillTuningRow* Row = Data ? Data->GetTuning(Skill) : nullptr;
	if (!Row) { return false; }

	if (!Row->bUsableInAir)
	{
		if (const ACharacter* C = Cast<ACharacter>(ActorInfo->AvatarActor.Get()))
		{
			if (C->GetCharacterMovement() && C->GetCharacterMovement()->IsFalling()) { return false; }
		}
	}
	return true;
}

bool UDLGameplayAbility_Skill::CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const
{
	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr);
	if (!ASC || !Skills) { return false; }
	const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(Handle);
	const FName Skill = Spec ? UDLSkillCombat::SkillFromTags(Spec->GetDynamicSpecSourceTags()) : NAME_None;
	if (Skills->IsFreeCast(Skill)) { return true; } // Mirror Dance: the dodge already paid
	if (IsInRecastWindow(ActorInfo)) { return true; } // Blink "Return Path" recast is free
	const float Cost = Skills->GetResolvedParams(Skill).ManaCost;
	if (const int32 GemCostCheck = FDLSupportGemRuntime::CheckCost(ASC, Skill, Cost); GemCostCheck >= 0) { return GemCostCheck > 0; } // R5: Blood Pact, Hunger
	const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();
	// Blood Magic: skills cost health instead of mana (never the last point of health).
	if (const float HpPerMana = DLCurses::GetHealthCostPerMana(ASC); HpPerMana > 0.f && Cost > 0.f) { return !Set || Set->GetHealth() - Cost * HpPerMana >= 1.f; }
	return !Set || Set->GetManaCurrent() >= Cost;
}

void UDLGameplayAbility_Skill::ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const
{
	if (!HasAuthorityOrPredictionKey(ActorInfo, &ActivationInfo) || Params.ManaCost <= 0.f) { return; }
	UAbilitySystemComponent* ASC = ActorInfo->AbilitySystemComponent.Get();
	if (const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(ActorInfo->AvatarActor.Get()); Skills && Skills->IsFreeCast(GetSkillName())) { return; }
	if (FDLSupportGemRuntime::ApplyCost(ASC, GetSkillName(), Params.ManaCost, ActorInfo->IsNetAuthority())) { return; } // R5: Blood Pact, Overload, Hunger
	if (const float HpPerMana = DLCurses::GetHealthCostPerMana(ASC); HpPerMana > 0.f)
	{
		// Blood Magic: pay in health (server only, not predicted; CheckCost already kept 1 HP back).
		const UDLAttributeSet* Set = ASC ? ASC->GetSet<UDLAttributeSet>() : nullptr;
		if (ActorInfo->IsNetAuthority() && Set)
		{
			const float Pay = FMath::Min(Params.ManaCost * HpPerMana, Set->GetHealth() - 1.f);
			// God cheat / can't-be-damaged caster pays nothing (ApplyModToAttribute skips the attribute set's God-mode guard).
			const AActor* BloodCostCaster = ActorInfo->AvatarActor.Get();
			if (Pay > 0.f && (!BloodCostCaster || BloodCostCaster->CanBeDamaged())) { ASC->ApplyModToAttribute(UDLAttributeSet::GetHealthAttribute(), EGameplayModOp::Additive, -Pay); }
		}
		return;
	}
	if (TSubclassOf<UGameplayEffect> GE = UDLAbilitySettings::Get()->CostEffect.LoadSynchronous())
	{
		FGameplayEffectSpecHandle Spec = MakeOutgoingGameplayEffectSpec(Handle, ActorInfo, ActivationInfo, GE, 1.f);
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Cost, -Params.ManaCost);
		ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, Spec);
	}
}

bool UDLGameplayAbility_Skill::IsInRecastWindow(const FGameplayAbilityActorInfo* ActorInfo) const
{
	return RecastUntil > 0.f && ActorInfo && ActorInfo->AvatarActor.IsValid() && ActorInfo->AvatarActor->GetWorld()
		&& ActorInfo->AvatarActor->GetWorld()->GetTimeSeconds() < RecastUntil;
}

bool UDLGameplayAbility_Skill::CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (IsInRecastWindow(ActorInfo)) { return true; } // Blink "Return Path" recast ignores the cooldown
	const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr);
	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	const FGameplayAbilitySpec* Spec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	const FName Skill = Spec ? UDLSkillCombat::SkillFromTags(Spec->GetDynamicSpecSourceTags()) : NAME_None;
	if (Skills && Skills->IsFreeCast(Skill)) { return true; } // Mirror Dance recast ignores the cooldown
	if (FDLSupportGemRuntime::IgnoresCooldown(ASC, Skill)) { return true; } // R5: Hunger (no cooldown below X% life)
	return Skills && Skills->HasChargeReady(Skill, Spec ? Spec->InputID : INDEX_NONE);
}

void UDLGameplayAbility_Skill::ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const
{
	if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr))
	{
		if (Skills->IsFreeCast(GetSkillName())) { return; } // Mirror Dance recast uses no charge
		if (FDLSupportGemRuntime::IgnoresCooldown(ActorInfo->AbilitySystemComponent.Get(), GetSkillName())) { return; } // R5: Hunger
		const FGameplayAbilitySpec* Spec = ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle);
		Skills->ConsumeCharge(GetSkillName(), Spec ? Spec->InputID : INDEX_NONE, Params.CooldownSec, Params.MaxCharges);
	}
}

void UDLGameplayAbility_Skill::GetCooldownTimeRemainingAndDuration(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, float& TimeRemaining, float& CooldownDuration) const
{
	TimeRemaining = 0.f; CooldownDuration = 0.f;
	if (const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr))
	{
		const FGameplayAbilitySpec* Spec = ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle);
		Skills->GetCooldown(GetSkillName(), Spec ? Spec->InputID : INDEX_NONE, TimeRemaining, CooldownDuration);
	}
}

// ------------------------------------------------------------------------------------------------ activation

void UDLGameplayAbility_Skill::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	CachedSkill = NAME_None;
	UDLSkillComponent* Skills = GetSkillComponent();
	if (!Skills) { EndAbility(Handle, ActorInfo, ActivationInfo, true, true); return; }
	Params = Skills->GetResolvedParams(GetSkillName());
	// Random element per cast: support gem RandomElementEachCast (every cast) and the Wild Magic curse (damaging casts).
	// One roll per activation, seeded by the prediction key so the predicting client and the server pick the same element
	// (a server-only activation has key 0 and rolls freely: nobody predicts it).
	const bool bWildMagic = (Params.WeaponDamagePct > 0.f || Params.FlatDamage > 0.f) && DLCurses::Has(ActorInfo->AbilitySystemComponent.Get(), EDLCurse::RandomElement);
	if (bWildMagic || GetSupportValue(TEXT("RandomElementEachCast")) > 0.f)
	{
		static const FName CastElements[] = { TEXT("fire"), TEXT("frost"), TEXT("storm"), TEXT("poison"), TEXT("shadow"), TEXT("holy"), TEXT("arcane") };
		const int32 PredKey = ActivationInfo.GetActivationPredictionKey().Current;
		FRandomStream CastRng(PredKey != 0 ? int32(HashCombine(GetTypeHash(GetSkillName()), GetTypeHash(PredKey))) : FMath::Rand());
		Params.Element = CastElements[CastRng.RandHelper(UE_ARRAY_COUNT(CastElements))];
	}
	bDelivered = false;
	bReleasedEarlyTap = false;
	ChannelTick = 0;
	ActivateTime = GetWorld()->GetTimeSeconds();

	// Blink recast (Return Path)
	if (RecastUntil > 0.f && ActivateTime < RecastUntil)
	{
		RecastUntil = 0.f;
		if (AActor* Avatar = GetAvatarActorFromActorInfo()) { Avatar->TeleportTo(RecastReturnLocation, Avatar->GetActorRotation()); }
		EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
		return;
	}

	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	if (const FGameplayAbilitySpec* CastSpec = GetCurrentAbilitySpec()) { Skills->NotifySkillCast(GetSkillName(), CastSpec->InputID); } // Mirror Dance remembers the last skill
	if (IsAuthority()) { OnCastProcs(); }
	if (IsAuthority()) { FDLSupportGemRuntime::OnSkillCast(MakeHitContext(1.f, 0), GetCurrentTarget(), GetAimPoint(FMath::Max(Params.RangeCm, 600.f)), Params.CastTimeSec); } // R5: Twin Soul, Mirror, Stormcaller, Cascade
	if (IsAuthority()) { FDLRedUltRuntime::OnSkillCast(MakeHitContext(1.f, 0), GetCurrentTarget(), GetAimPoint(FMath::Max(Params.RangeCm, 600.f)), GetAimDirection()); } // boss_ultimates: red signature + upgrades

	UDLSkillCombat::ExecuteCue(ActorInfo->AbilitySystemComponent.Get(), DLAbilityTags::GameplayCue_Skill_Cast, Params,
		GetAvatarActorFromActorInfo()->GetActorLocation(), FVector::UpVector, nullptr, Params.VisualScale);
	BeginCast();
}

void UDLGameplayAbility_Skill::SendHUDEvent(const TCHAR* EventTag, float Magnitude)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(EventTag), false);
	if (!Avatar || !Tag.IsValid() || !IsLocallyControlled()) { return; } // the cast bar is local UI
	FGameplayEventData Ev;
	Ev.EventTag = Tag;
	Ev.EventMagnitude = Magnitude;
	Ev.Instigator = Avatar;
	if (const FGameplayTag Id = UDLSkillCombat::AbilityIdTag(GetSkillName()); Id.IsValid()) { Ev.InstigatorTags.AddTag(Id); }
	UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Avatar, Tag, Ev);
	bCastBarOpen = (Magnitude > 0.f && FCString::Strcmp(EventTag, TEXT("Event.HUD.CastEnd")) != 0);
}

void UDLGameplayAbility_Skill::AddCastTag(const FGameplayTag& Tag)
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		ASC->AddLooseGameplayTag(Tag); // runs on server and predicting client, both remove it on end
		AddedCastTags.Add(Tag);
	}
}

void UDLGameplayAbility_Skill::RemoveCastTags()
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
	{
		for (const FGameplayTag& T : AddedCastTags) { ASC->RemoveLooseGameplayTag(T); }
	}
	AddedCastTags.Reset();
}

void UDLGameplayAbility_Skill::BeginCast()
{
	const bool bRoot = !Params.bMobileWhileCasting && Params.CastType != EDLCastType::Instant;
	if (bRoot) { AddCastTag(DLAbilityTags::State_Rooted); }
	if (Params.Flags.HasTag(DLAbilityTags::Card_Flag_Unstoppable)) { AddCastTag(DLAbilityTags::State_Unstoppable); }
	if (Params.GetExtra(EDLSkillStat::DamageTakenWhileCasting) > 0.f && IsAuthority())
	{
		ApplyAfterCastEffect(EDLSkillStat::DamageTakenWhileCasting, Params.GetExtra(EDLSkillStat::DamageTakenWhileCasting),
			FMath::Max(0.5f, Params.CastTimeSec + Params.ChannelSec));
	}

	float HitTime = 0.25f;
	UAnimMontage* Montage = FindMontage(HitTime);
	const float PlayRate = 1.f + FMath::Max(0.f, Params.CastType == EDLCastType::Instant ? 0.f : 0.f);

	switch (Params.CastType)
	{
	case EDLCastType::Instant:
	{
		// dash_direction: Dash / Leap turn to where the camera looks, play the clip fitted to wind-up + push + recovery,
		// and push when the clip's lunge starts (was: a fixed 0.4 s pause, then a 0.25 s shove while the clip played on).
		if (IsMoveKind())
		{
			FaceMoveDirection(GetMoveDirection());
			const float Windup = PlayMoveMontage(Montage, false);
			if (Montage)
			{
				UAbilityTask_WaitGameplayEvent* MoveHitTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, DLAbilityTags::Event_Skill_Hit, nullptr, true);
				MoveHitTask->EventReceived.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageHitEvent);
				MoveHitTask->ReadyForActivation();
			}
			if (Windup <= 0.01f) { FGameplayEventData E; OnMontageHitEvent(E); }
			else
			{
				GetWorld()->GetTimerManager().SetTimer(FallbackHitTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
				{
					if (!bDelivered) { FGameplayEventData E; OnMontageHitEvent(E); }
				}), Windup, false);
			}
			break;
		}
		// Instant skills combine with attacks/movement and lock nothing (Whitie).
		if (Montage)
		{
			MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, PlayRate);
			MontageTask->OnCompleted.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageDone);
			MontageTask->OnBlendOut.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageDone);
			MontageTask->OnInterrupted.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageDone);
			MontageTask->OnCancelled.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageDone);
			MontageTask->ReadyForActivation();
			UAbilityTask_WaitGameplayEvent* HitTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(this, DLAbilityTags::Event_Skill_Hit, nullptr, true);
			HitTask->EventReceived.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageHitEvent);
			HitTask->ReadyForActivation();
			GetWorld()->GetTimerManager().SetTimer(FallbackHitTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
			{
				if (!bDelivered) { FGameplayEventData E; OnMontageHitEvent(E); }
			}), FMath::Max(0.01f, HitTime), false);
		}
		else
		{
			FGameplayEventData E;
			OnMontageHitEvent(E);
			OnMontageDone();
		}
		break;
	}
	case EDLCastType::Rooted:
	{
		AddCastTag(DLAbilityTags::State_AnimLocked);
		if (Params.CastTimeSec >= 0.3f) { SendHUDEvent(TEXT("Event.HUD.ChargeStart"), Params.CastTimeSec); }
		if (Montage)
		{
			const float Rate = Montage->GetPlayLength() > 0.f && Params.CastTimeSec > 0.f ? Montage->GetPlayLength() / FMath::Max(0.1f, Params.CastTimeSec + 0.2f) : 1.f;
			MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, Rate);
			MontageTask->ReadyForActivation();
		}
		GetWorld()->GetTimerManager().SetTimer(CastTimer, this, &UDLGameplayAbility_Skill::OnRootedCastDone, FMath::Max(0.05f, Params.CastTimeSec), false);
		break;
	}
	case EDLCastType::Charged:
	{
		AddCastTag(DLAbilityTags::State_Charging);
		ChargeStartTime = GetWorld()->GetTimeSeconds();
		SendHUDEvent(TEXT("Event.HUD.ChargeStart"), FMath::Max(0.1f, Params.CastTimeSec));
		if (Montage && IsMoveKind())
		{
			// dash_direction: reach the clip's crouch (just before its lunge) at full charge; the lunge plays on release.
			FaceMoveDirection(GetMoveDirection());
			const float WindLen = Montage->GetPlayLength() * UDLSkillMoveSettings::Get()->GetMoveStartFrac(
				(Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0)
					? Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference().Get() : static_cast<UObject*>(Montage));
			const float WindRate = FMath::Max(0.05f, WindLen / FMath::Max(0.1f, Params.CastTimeSec));
			MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, WindRate);
			MontageTask->ReadyForActivation();
		}
		else if (Montage)
		{
			MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, 1.f, TEXT("Charge"));
			MontageTask->ReadyForActivation();
		}
		// Auto-release at 1.5x full charge so a held key can't keep the lock forever.
		GetWorld()->GetTimerManager().SetTimer(CastTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { ReleaseCharge(); }),
			FMath::Max(0.2f, Params.CastTimeSec * 1.5f), false);
		break;
	}
	case EDLCastType::Channeled:
	{
		StartChannel();
		if (Montage)
		{
			MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, 1.f);
			MontageTask->ReadyForActivation();
		}
		break;
	}
	}
}

void UDLGameplayAbility_Skill::OnMontageHitEvent(FGameplayEventData Payload)
{
	if (bDelivered) { return; }
	bDelivered = true;
	GetWorld()->GetTimerManager().ClearTimer(FallbackHitTimer);
	if (Params.Kind == EDLSkillKind::Dash || Params.Kind == EDLSkillKind::Leap || Params.Kind == EDLSkillKind::Blink)
	{
		StartMovement();
		return;
	}
	Deliver(1.f, 0);
}

void UDLGameplayAbility_Skill::OnMontageDone()
{
	if (!IsActive()) { return; }
	// Montage interrupted / blended out before its hit (another skill's montage, a hit reaction): deliver now,
	// otherwise the ability would never end and its key would stay dead (InstancedPerActor).
	if (!bDelivered) { FGameplayEventData E; OnMontageHitEvent(E); }
	if (!IsActive()) { return; } // Blink ends synchronously in OnMovementDone
	// Dash / Leap end when the movement ends (OnMovementDone); ending here would cancel the root motion task.
	if (Params.Kind == EDLSkillKind::Dash || Params.Kind == EDLSkillKind::Leap) { return; }
	if (!GetWorld()->GetTimerManager().IsTimerActive(ChannelTimer))
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
	}
}

void UDLGameplayAbility_Skill::OnRootedCastDone()
{
	bDelivered = true;
	if (Params.Kind == EDLSkillKind::Dash || Params.Kind == EDLSkillKind::Leap || Params.Kind == EDLSkillKind::Blink)
	{
		RemoveCastTags();
		if (IsMoveKind()) { float Unused = 0.f; PlayMoveMontage(FindMontage(Unused), true); } // dash_direction: the lunge, not a frozen pose
		StartMovement();
		return;
	}
	Deliver(1.f, 0);
	// Only the server tells the other side to end: a client end RPC could end the server instance before its own
	// timer delivers the damage.
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*bReplicateEndAbility*/ IsAuthority(), false);
}

void UDLGameplayAbility_Skill::InputReleased(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo)
{
	Super::InputReleased(Handle, ActorInfo, ActivationInfo);
	if (Params.CastType == EDLCastType::Charged) { ReleaseCharge(); }
	else if (Params.CastType == EDLCastType::Channeled)
	{
		// Tap = run the full channel; hold then release = stop early.
		if (GetWorld()->GetTimeSeconds() - ActivateTime < 0.2f) { bReleasedEarlyTap = true; }
		else if (IsActive()) { EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false); }
	}
}

void UDLGameplayAbility_Skill::ReleaseCharge()
{
	if (!IsActive() || bDelivered) { return; }
	bDelivered = true;
	GetWorld()->GetTimerManager().ClearTimer(CastTimer);
	const float Held = GetWorld()->GetTimeSeconds() - ChargeStartTime;
	const float Frac = Params.CastTimeSec > 0.f ? FMath::Clamp(Held / Params.CastTimeSec, 0.f, 1.f) : 1.f;
	const float Mult = FMath::Lerp(0.4f, 1.f, Frac); // tap = 40%, full charge = 100% (tuning already has the x1.7 charged bonus)
	RemoveCastTags();
	if (MontageTask) { MontageTask->EndTask(); MontageTask = nullptr; }
	if (Params.Kind == EDLSkillKind::Dash || Params.Kind == EDLSkillKind::Leap || Params.Kind == EDLSkillKind::Blink)
	{
		Params.RangeCm *= FMath::Lerp(0.5f, 1.f, Frac);
		if (IsMoveKind()) { float Unused = 0.f; PlayMoveMontage(FindMontage(Unused), true); } // dash_direction: the lunge plays on release
		StartMovement();
		return;
	}
	Deliver(Mult, 0);
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*bReplicateEndAbility*/ IsAuthority(), false); // server releases via bReplicateInputDirectly
}

void UDLGameplayAbility_Skill::StartChannel()
{
	AddCastTag(DLTags::State_Channeling);
	ChannelTicksTotal = FMath::Max(1, Params.Ticks);
	const float Length = FMath::Max(0.2f, Params.ChannelSec > 0.f ? Params.ChannelSec : Params.DurationSec);
	SendHUDEvent(TEXT("Event.HUD.ChannelStart"), Length);
	GetWorld()->GetTimerManager().SetTimer(ChannelTimer, this, &UDLGameplayAbility_Skill::OnChannelTick, Length / ChannelTicksTotal, true, 0.f);
}

void UDLGameplayAbility_Skill::OnChannelTick()
{
	if (!IsActive()) { return; }
	Deliver(1.f, ChannelTick);
	++ChannelTick;
	if (ChannelTick >= ChannelTicksTotal)
	{
		GetWorld()->GetTimerManager().ClearTimer(ChannelTimer);
		bDelivered = true;
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*bReplicateEndAbility*/ IsAuthority(), false); // server's last tick must still run
	}
}

void UDLGameplayAbility_Skill::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(ChannelTimer);
		W->GetTimerManager().ClearTimer(CastTimer);
		W->GetTimerManager().ClearTimer(FallbackHitTimer);
	}
	if (bCastBarOpen) { SendHUDEvent(TEXT("Event.HUD.CastEnd"), (bWasCancelled || !bDelivered) ? 0.f : 1.f); bCastBarOpen = false; }
	RemoveCastTags();
	MontageTask = nullptr;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

// ------------------------------------------------------------------------------------------------ helpers

FDLSkillHitContext UDLGameplayAbility_Skill::MakeHitContext(float DamageMult, int32 TickIndex) const
{
	FDLSkillHitContext C;
	C.SourceASC = GetAbilitySystemComponentFromActorInfo();
	C.SourceAvatar = GetAvatarActorFromActorInfo();
	C.Params = Params;
	C.DamageMult = DamageMult;
	C.TickIndex = TickIndex;
	C.Origin = C.SourceAvatar.IsValid() ? C.SourceAvatar->GetActorLocation() : FVector::ZeroVector;
	return C;
}

AActor* UDLGameplayAbility_Skill::GetCurrentTarget() const
{
	if (const UDLSkillComponent* Skills = GetSkillComponent())
	{
		if (AActor* T = Skills->GetCurrentTarget()) { return T; }
	}
	// Tab targeting lives on the hero (ADLHeroCharacter::CycleTarget / Server_SetTarget): use it on both machines.
	if (const ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetAvatarActorFromActorInfo())) { return Hero->GetCurrentTarget(); }
	return nullptr;
}

FVector UDLGameplayAbility_Skill::GetAimDirection() const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar) { return FVector::ForwardVector; }
	if (const AActor* T = GetCurrentTarget())
	{
		const FVector To = T->GetActorLocation() - Avatar->GetActorLocation();
		if (To.SizeSquared2D() > 1.f && To.Size() < FMath::Max(Params.RangeCm, Params.RadiusCm) * 1.5f + 300.f) { return To.GetSafeNormal2D(); }
	}
	if (const APawn* P = Cast<APawn>(Avatar))
	{
		// Third-person: skills go where the camera looks (Whitie, 5 Dec 2026), so turning the camera aims them.
		if (P->IsPlayerControlled())
		{
			const FVector CamDir = FRotator(0.f, P->GetControlRotation().Yaw, 0.f).Vector();
			if (!CamDir.IsNearlyZero()) { return CamDir; }
		}
		return P->GetActorForwardVector().GetSafeNormal2D();
	}
	return Avatar->GetActorForwardVector().GetSafeNormal2D();
}

FVector UDLGameplayAbility_Skill::GetAimPoint(float MaxRange) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar) { return FVector::ZeroVector; }
	if (const AActor* T = GetCurrentTarget())
	{
		if (FVector::Dist(T->GetActorLocation(), Avatar->GetActorLocation()) <= MaxRange + 150.f) { return T->GetActorLocation(); }
	}
	// Point in front, dropped onto the ground.
	FVector P = Avatar->GetActorLocation() + GetAimDirection() * MaxRange;
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(DLSkillAim), false, Avatar);
	if (GetWorld()->LineTraceSingleByChannel(Hit, P + FVector(0, 0, 500), P - FVector(0, 0, 2000), ECC_Visibility, Q)) { P = Hit.ImpactPoint; }
	return P;
}

UAnimMontage* UDLGameplayAbility_Skill::FindMontage(float& OutHitTime) const
{
	static TWeakObjectPtr<UDataTable> Table;
	if (!Table.IsValid()) { Table = UDLAbilitySettings::Get()->SkillMontagesTable.LoadSynchronous(); }
	if (!Table.IsValid()) { return nullptr; }
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(GetAvatarActorFromActorInfo());
	const FDLSkillTuningRow* Row = Data ? Data->GetTuning(GetSkillName()) : nullptr;
	if (!Row) { return nullptr; }
	const UDLSkillComponent* Skills = GetSkillComponent();
	const FName Weapon = Skills ? Skills->GetEquippedWeaponType() : Row->Weapon;
	// dash_direction: a weapon's own dash clip (spears lunge with a thrust) wins over the table's "Any" row.
	if (Params.Kind == EDLSkillKind::Dash)
	{
		if (const FSoftObjectPath* Own = UDLSkillMoveSettings::Get()->DashClipsByWeapon.Find(Weapon))
		{
			if (UAnimSequenceBase* OwnClip = Cast<UAnimSequenceBase>(Own->TryLoad()))
			{
				OutHitTime = 0.25f;
				if (UAnimMontage* OwnMontage = Cast<UAnimMontage>(OwnClip)) { return OwnMontage; }
				return UAnimMontage::CreateSlotAnimationAsDynamicMontage(OwnClip, TEXT("DefaultSlot"), 0.1f, 0.2f, 1.f);
			}
		}
	}

	const FDLSkillMontageRow* Best = nullptr;
	Table->ForeachRow<FDLSkillMontageRow>(TEXT("Montage"), [&](const FName&, const FDLSkillMontageRow& M)
	{
		if (M.MontageSlot != Row->MontageSlot) { return; }
		if (M.Weapon == Weapon) { Best = &M; }
		else if (M.Weapon.IsNone() && !Best) { Best = &M; }
	});
	if (!Best) { return nullptr; }
	OutHitTime = Best->HitTime;
	// Rows may name a montage or a plain clip (fix pack anims fills the table with retargeted sequences).
	UAnimSequenceBase* Asset = Best->Montage.LoadSynchronous();
	if (UAnimMontage* AsMontage = Cast<UAnimMontage>(Asset)) { return AsMontage; }
	return Asset ? UAnimMontage::CreateSlotAnimationAsDynamicMontage(Asset, TEXT("DefaultSlot"), 0.1f, 0.15f, 1.f) : nullptr;
}

void UDLGameplayAbility_Skill::ApplyTimedLooseTag(const FGameplayTag& Tag, float Seconds)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	if (!ASC || Seconds <= 0.f) { return; }
	ASC->AddLooseGameplayTag(Tag);
	FTimerHandle H;
	TWeakObjectPtr<UAbilitySystemComponent> Weak = ASC;
	GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(ASC, [Weak, Tag]()
	{
		if (Weak.IsValid()) { Weak->RemoveLooseGameplayTag(Tag); }
	}), Seconds, false);
}

void UDLGameplayAbility_Skill::ApplyAfterCastEffect(EDLSkillStat Stat, float Magnitude, float Duration, AActor* Target)
{
	if (Magnitude == 0.f || Duration <= 0.f) { return; }
	const TSoftClassPtr<UGameplayEffect>* Soft = UDLAbilitySettings::Get()->AfterCastEffects.Find(Stat);
	TSubclassOf<UGameplayEffect> GE = Soft ? Soft->LoadSynchronous() : nullptr;
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	UAbilitySystemComponent* TargetASC = Target ? UDLSkillCombat::GetASC(Target) : ASC;
	if (!GE || !ASC || !TargetASC) { return; }
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, 1.f, ASC->MakeEffectContext());
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Magnitude, Magnitude);
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Duration, Duration);
	Spec.Data->SetDuration(Duration, true);
	ASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
}

void UDLGameplayAbility_Skill::OnCastProcs()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	AActor* Avatar = GetAvatarActorFromActorInfo();
	const UDLAttributeSet* Set = ASC ? ASC->GetSet<UDLAttributeSet>() : nullptr;
	if (!Set) { return; }
	const bool bBuffKind = Params.Kind == EDLSkillKind::SelfBuff || Params.Kind == EDLSkillKind::PartyBuff || Params.Kind == EDLSkillKind::Form;
	const float BuffDur = bBuffKind ? FMath::Max(1.f, Params.DurationSec) : 0.f;

	if (const float H = Params.GetExtra(EDLSkillStat::HealOnCast)) { UDLSkillCombat::ApplyHeal(ASC, Avatar, Set->GetLife() * H / 100.f, Params.Flags); }
	if (const float M = Params.GetExtra(EDLSkillStat::ManaOnCast)) { UDLSkillCombat::RestoreMana(ASC, Set->GetMana() * M / 100.f); }
	if (const float Sh = Params.GetExtra(EDLSkillStat::ShieldOnCast)) { UDLSkillCombat::ApplyShield(ASC, Avatar, Set->GetLife() * Sh / 100.f); }
	ApplyAfterCastEffect(EDLSkillStat::AttackSpeedAfterCast, Params.GetExtra(EDLSkillStat::AttackSpeedAfterCast), bBuffKind ? BuffDur : 4.f);
	ApplyAfterCastEffect(EDLSkillStat::MoveSpeedAfterCast, Params.GetExtra(EDLSkillStat::MoveSpeedAfterCast), bBuffKind ? BuffDur : 3.f);
	ApplyAfterCastEffect(EDLSkillStat::CritAfterCast, Params.GetExtra(EDLSkillStat::CritAfterCast), 4.f);
	ApplyAfterCastEffect(EDLSkillStat::TenacityAfterCast, Params.GetExtra(EDLSkillStat::TenacityAfterCast), 5.f);
	ApplyAfterCastEffect(EDLSkillStat::DamageReduction, Params.GetExtra(EDLSkillStat::DamageReduction), bBuffKind ? BuffDur : 4.f);
	if (bBuffKind) { ApplyAfterCastEffect(EDLSkillStat::Lifesteal, Params.GetExtra(EDLSkillStat::Lifesteal), BuffDur); }

	if (Params.Flags.HasTag(DLAbilityTags::Card_Flag_Cleanse))
	{
		FGameplayTagContainer Bad;
		for (const TCHAR* S : { TEXT("Burn"), TEXT("Bleed"), TEXT("Poison"), TEXT("Chill"), TEXT("Slow"), TEXT("Root"), TEXT("Weaken") })
		{
			if (const FGameplayTag T = DLAbilityTags::StatusTag(FName(S)); T.IsValid()) { Bad.AddTag(T); }
		}
		ASC->RemoveActiveEffectsWithGrantedTags(Bad);
	}
}

void UDLGameplayAbility_Skill::ScheduleEndBurst(float Delay)
{
	if (!Params.Flags.HasTag(DLAbilityTags::Card_Flag_EndBurst) || !IsAuthority()) { return; }
	FDLSkillHitContext Ctx = MakeHitContext(1.f, 0);
	Ctx.Params.WeaponDamagePct = FMath::Max(Params.WeaponDamagePct, 100.f + Params.GetExtra(EDLSkillStat::Damage));
	TWeakObjectPtr<AActor> Avatar = GetAvatarActorFromActorInfo();
	FTimerHandle H;
	GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [Ctx, Avatar]() mutable
	{
		if (!Avatar.IsValid()) { return; }
		Ctx.Origin = Avatar->GetActorLocation();
		TArray<AActor*> Targets;
		UDLSkillCombat::GatherTargets(Avatar.Get(), Avatar.Get(), Ctx.Origin, 400.f * Ctx.Params.VisualScale, Targets);
		for (AActor* T : Targets) { UDLSkillCombat::ApplySkillHit(Ctx, T, T->GetActorLocation()); }
		UDLSkillCombat::ExecuteCue(Ctx.SourceASC.Get(), DLAbilityTags::GameplayCue_Skill_Area, Ctx.Params, Ctx.Origin);
	}), FMath::Max(0.1f, Delay), false);
}

// ------------------------------------------------------------------------------------------------ delivery

void UDLGameplayAbility_Skill::Deliver(float DamageMult, int32 TickIndex, bool bEcho)
{
	if (K2_Deliver(DamageMult, TickIndex)) { return; }
	AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar) { return; }
	const bool bAuth = IsAuthority();
	const FVector Loc = Avatar->GetActorLocation();
	const FVector Fwd = GetAimDirection();

	switch (Params.Kind)
	{
	case EDLSkillKind::MeleeStrike:
		if (bAuth) { DeliverHitsAt(Loc + Fwd * Params.RangeCm * 0.5f, Params.RangeCm * 0.6f, 70.f, DamageMult, TickIndex, 1 + Params.Pierce); }
		// Slash arc in front of the hero, facing the swing (size follows the reach; 300 cm = scale 1).
		UDLSkillCombat::ExecuteCue(GetAbilitySystemComponentFromActorInfo(), DLAbilityTags::GameplayCue_Skill_Trail, Params,
			Loc + Fwd * 60.f + FVector(0, 0, 40.f), Fwd, nullptr, Params.VisualScale * FMath::Clamp(Params.RangeCm / 300.f, 0.6f, 2.f));
		break;
	case EDLSkillKind::MeleeArc:
		if (bAuth) { DeliverHitsAt(Loc, FMath::Max(Params.RangeCm, Params.RadiusCm), FMath::Max(30.f, Params.AngleDeg), DamageMult, TickIndex); }
		UDLSkillCombat::ExecuteCue(GetAbilitySystemComponentFromActorInfo(), DLAbilityTags::GameplayCue_Skill_Trail, Params,
			Loc + FVector(0, 0, 40.f), Fwd, nullptr, Params.VisualScale * FMath::Clamp(FMath::Max(Params.RangeCm, Params.RadiusCm) / 300.f, 0.6f, 2.5f));
		break;
	case EDLSkillKind::Nova:
	case EDLSkillKind::Channel:
		if (bAuth) { DeliverHitsAt(Loc, Params.RadiusCm, 360.f, DamageMult, TickIndex); }
		UDLSkillCombat::ExecuteCue(GetAbilitySystemComponentFromActorInfo(), DLAbilityTags::GameplayCue_Skill_Area, Params, Loc, FVector::UpVector, nullptr, Params.VisualScale);
		break;
	case EDLSkillKind::Beam:
	{
		const FVector End = Loc + Fwd * Params.RangeCm;
		if (bAuth)
		{
			TArray<AActor*> Targets; TArray<FVector> Points;
			UDLSkillCombat::GatherTargetsAlongLine(Avatar, Avatar, Loc, End, FMath::Max(60.f, Params.RadiusCm), Targets, &Points);
			FDLSkillHitContext Ctx = MakeHitContext(DamageMult, TickIndex);
			const int32 Max = Params.Pierce > 0 ? Targets.Num() : FMath::Min(Targets.Num(), 1 + Params.Chain + 2);
			for (int32 i = 0; i < Max; ++i) { UDLSkillCombat::ApplySkillHit(Ctx, Targets[i], Points[i]); }
		}
		UDLSkillCombat::ExecuteCue(GetAbilitySystemComponentFromActorInfo(), DLAbilityTags::GameplayCue_Skill_Beam, Params, End, -Fwd, nullptr, Params.VisualScale);
		break;
	}
	case EDLSkillKind::Projectile:
		if (bAuth) { DeliverProjectiles(DamageMult); }
		break;
	case EDLSkillKind::GroundAoE:
	{
		const FVector P = GetAimPoint(Params.RangeCm);
		if (bAuth)
		{
			if (Params.DurationSec > 0.f) { SpawnArea(P, Params.RadiusCm, Params.DurationSec, Params.Ticks, Params.WeaponDamagePct * DamageMult, false, Params.Flags.HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Card.Flag.FollowTarget"), false)) ? GetCurrentTarget() : nullptr); }
			else { DeliverHitsAt(P, Params.RadiusCm, 360.f, DamageMult, TickIndex); }
		}
		break;
	}
	case EDLSkillKind::Trap:
		if (bAuth)
		{
			const int32 Count = 1 + FMath::RoundToInt(Params.GetExtra(EDLSkillStat::SummonCount));
			const FVector Base = GetAimPoint(FMath::Min(Params.RangeCm, 600.f));
			for (int32 i = 0; i < Count; ++i)
			{
				const FVector Off = i == 0 ? FVector::ZeroVector : FRotator(0, 360.f * i / Count, 0).RotateVector(FVector(Params.RadiusCm, 0, 0));
				SpawnArea(Base + Off, Params.RadiusCm, FMath::Max(5.f, Params.DurationSec), 1, Params.WeaponDamagePct * DamageMult, true, nullptr);
			}
		}
		break;
	case EDLSkillKind::Wall:
		if (bAuth)
		{
			const FVector P = Loc + Fwd * FMath::Max(300.f, Params.RangeCm * 0.5f);
			SpawnArea(P, Params.RadiusCm, Params.DurationSec, Params.Ticks, Params.WeaponDamagePct * DamageMult, false, nullptr, Fwd.Rotation() + FRotator(0, 90, 0));
		}
		break;
	case EDLSkillKind::Pull:
		if (bAuth)
		{
			TArray<AActor*> Targets; TArray<FVector> Points;
			UDLSkillCombat::GatherTargetsAlongLine(Avatar, Avatar, Loc, Loc + Fwd * Params.RangeCm, 80.f, Targets, &Points);
			FDLSkillHitContext Ctx = MakeHitContext(DamageMult, TickIndex);
			if (!Ctx.Params.Statuses.Contains(TEXT("Pull"))) { Ctx.Params.Statuses.Add(TEXT("Pull"), 100.f); }
			for (int32 i = 0; i < FMath::Min(Targets.Num(), 1 + Params.Pierce); ++i) { UDLSkillCombat::ApplySkillHit(Ctx, Targets[i], Points[i]); }
		}
		break;
	case EDLSkillKind::Debuff:
		if (bAuth)
		{
			AActor* T = GetCurrentTarget();
			// The tab target can be anywhere on the map: only use it inside the skill's range, else fall back to the cone.
			if (T && FVector::Dist(T->GetActorLocation(), Loc) > Params.RangeCm + 150.f) { T = nullptr; }
			if (!T)
			{
				TArray<AActor*> Cone;
				UDLSkillCombat::GatherTargets(Avatar, Avatar, Loc, Params.RangeCm, Cone, Fwd, 60.f);
				T = Cone.Num() ? Cone[0] : nullptr;
			}
			if (T)
			{
				if (Params.Flags.HasTag(DLAbilityTags::Card_Flag_ApplyInArea)) { DeliverHitsAt(T->GetActorLocation(), 500.f, 360.f, DamageMult, TickIndex); }
				else { UDLSkillCombat::ApplySkillHit(MakeHitContext(DamageMult, TickIndex), T, T->GetActorLocation()); }
			}
		}
		break;
	case EDLSkillKind::SelfBuff:
	case EDLSkillKind::Form:
		if (bAuth) { DeliverBuff(false); }
		break;
	case EDLSkillKind::PartyBuff:
		if (bAuth) { DeliverBuff(true); }
		break;
	case EDLSkillKind::Heal:
		if (bAuth) { DeliverHeal(DamageMult); }
		break;
	case EDLSkillKind::Shield:
		if (bAuth) { DeliverShield(); }
		break;
	case EDLSkillKind::Guard:
		if (bAuth) { DeliverGuard(); }
		break;
	case EDLSkillKind::Summon:
		if (bAuth) { DeliverSummon(); }
		break;
	case EDLSkillKind::Dash:
	case EDLSkillKind::Leap:
	case EDLSkillKind::Blink:
		// Arrival hits (called from OnMovementDone).
		if (bAuth && Params.Kind != EDLSkillKind::Blink)
		{
			if (Params.Kind == EDLSkillKind::Dash)
			{
				TArray<AActor*> Targets; TArray<FVector> Points;
				UDLSkillCombat::GatherTargetsAlongLine(Avatar, Avatar, MoveStart, Loc, FMath::Max(100.f, Params.RadiusCm), Targets, &Points);
				FDLSkillHitContext Ctx = MakeHitContext(DamageMult, TickIndex);
				for (int32 i = 0; i < Targets.Num(); ++i) { UDLSkillCombat::ApplySkillHit(Ctx, Targets[i], Points[i]); }
			}
			else { DeliverHitsAt(Loc, Params.RadiusCm, 360.f, DamageMult, TickIndex); }
		}
		if (bAuth && Params.Flags.HasTag(DLAbilityTags::Card_Flag_ArrivalBurst)) { DeliverHitsAt(Loc, 300.f * Params.VisualScale, 360.f, DamageMult * 0.6f, TickIndex); }
		break;
	}

	if (!bAuth) { return; }

	// Card follow-ups (server)
	const bool bAttack = Params.WeaponDamagePct > 0.f;
	if (bAttack && Params.Flags.HasTag(DLAbilityTags::Card_Flag_LeavesGround) && Params.Kind != EDLSkillKind::Projectile)
	{
		SpawnArea(Loc + Fwd * FMath::Min(Params.RangeCm, 300.f), FMath::Max(250.f, Params.RadiusCm * 0.7f), 4.f, 4,
			FMath::Max(10.f, Params.GetExtra(EDLSkillStat::GroundDamage)), false, nullptr);
	}
	if (bAttack && Params.Flags.HasTag(DLAbilityTags::Card_Flag_Aftershock) && TickIndex == 0 && !bEcho)
	{
		const FVector Center = (Params.Kind == EDLSkillKind::GroundAoE) ? GetAimPoint(Params.RangeCm) : Loc;
		FTimerHandle H;
		GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, Center, DamageMult]()
		{
			DeliverHitsAt(Center, Params.RadiusCm * 0.7f, 360.f, DamageMult * 0.5f, 0);
		}), 0.6f, false);
	}
	// Echo: free recast 0.4 s later (>= 100% = guaranteed, every full 100% is one more echo).
	const float Echo = Params.GetExtra(EDLSkillStat::EchoChance);
	if (!bEcho && TickIndex == 0 && Echo > 0.f && Params.Kind != EDLSkillKind::Dash && Params.Kind != EDLSkillKind::Leap && Params.Kind != EDLSkillKind::Blink)
	{
		int32 Echoes = FMath::FloorToInt(Echo / 100.f) + (FMath::FRand() * 100.f < FMath::Fmod(Echo, 100.f) ? 1 : 0);
		for (int32 i = 0; i < Echoes; ++i)
		{
			FTimerHandle H;
			GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, DamageMult]()
			{
				Deliver(DamageMult * FDLSupportGemRuntime::EchoMult(GetAvatarActorFromActorInfo(), GetSkillName()), 0, true); // R5: Echo EchoDamagePct
			}), 0.4f * (i + 1), false);
		}
	}
	// Echoes curse: every skill repeats once at 40% damage.
	if (!bEcho && TickIndex == 0 && Params.Kind != EDLSkillKind::Dash && Params.Kind != EDLSkillKind::Leap && Params.Kind != EDLSkillKind::Blink
		&& DLCurses::Has(GetAbilitySystemComponentFromActorInfo(), EDLCurse::Echo))
	{
		FTimerHandle H;
		GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [this, DamageMult]()
		{
			Deliver(DamageMult * 0.4f, 0, true);
		}), 0.5f, false);
	}
}

void UDLGameplayAbility_Skill::DeliverHitsAt(const FVector& Center, float Radius, float ConeDeg, float DamageMult, int32 TickIndex, int32 MaxTargets)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	TArray<AActor*> Targets;
	UDLSkillCombat::GatherTargets(Avatar, Avatar, Center, Radius, Targets, GetAimDirection(), ConeDeg);
	if (Targets.Num() == 0) { return; }
	Targets.Sort([&Center](const AActor& A, const AActor& B)
	{
		return FVector::DistSquared(A.GetActorLocation(), Center) < FVector::DistSquared(B.GetActorLocation(), Center);
	});
	if (Params.Flags.HasTag(DLAbilityTags::Card_Flag_PullIn) && TickIndex == 0)
	{
		for (AActor* T : Targets) { UDLSkillCombat::Displace(T, Center, FMath::Min(Radius, FVector::Dist2D(T->GetActorLocation(), Center)) * 0.7f, 80.f, true); }
	}
	FDLSkillHitContext Ctx = MakeHitContext(DamageMult, TickIndex);
	Ctx.Origin = Center;
	// Inner-third bonus (Sweet Spot / Epicentre cards are plain +Damage, so this is only the base shape).
	const int32 Count = MaxTargets > 0 ? FMath::Min(MaxTargets, Targets.Num()) : Targets.Num();
	for (int32 i = 0; i < Count; ++i) { UDLSkillCombat::ApplySkillHit(Ctx, Targets[i], Targets[i]->GetActorLocation()); }
}

void UDLGameplayAbility_Skill::DeliverProjectiles(float DamageMult)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	TSubclassOf<ADLSkillProjectile> Class = UDLAbilitySettings::Get()->DefaultProjectileClass.LoadSynchronous();
	if (!Class) { Class = ADLSkillProjectile::StaticClass(); }

	// A VFX pack's own projectile BP can replace the class per element (DT_VFXSlots.ProjectileClass).
	if (const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(Avatar))
	{
		const FName Slot(*FString::Printf(TEXT("Projectile.%s"), *Params.Element.ToString()));
		if (const FDLVFXSlotRow* Row = Data->GetVFXSlot(Slot))
		{
			if (UClass* C = Row->ProjectileClass.LoadSynchronous()) { if (C->IsChildOf(ADLSkillProjectile::StaticClass())) { Class = C; } }
		}
	}

	const int32 Count = FMath::Max(1, Params.ProjectileCount);
	const float Spread = Count > 1 ? FMath::Min(60.f, 8.f * (Count - 1)) : 0.f;
	const FVector Fwd = GetAimDirection();
	const FVector Start = Avatar->GetActorLocation() + Fwd * 60.f + FVector(0, 0, 40.f);
	AActor* Target = GetCurrentTarget();
	// No homing on a tab target far outside the skill's reach (same limit GetAimDirection uses).
	if (Target && FVector::Dist(Target->GetActorLocation(), Avatar->GetActorLocation()) > FMath::Max(Params.RangeCm, Params.RadiusCm) * 1.5f + 300.f) { Target = nullptr; }
	for (int32 i = 0; i < Count; ++i)
	{
		const float Yaw = Count > 1 ? -Spread * 0.5f + Spread * i / (Count - 1) : 0.f;
		const FVector Dir = FRotator(0, Yaw, 0).RotateVector(Fwd);
		FActorSpawnParameters SP;
		SP.Owner = Avatar;
		SP.Instigator = Cast<APawn>(Avatar);
		SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ADLSkillProjectile* Proj = GetWorld()->SpawnActorDeferred<ADLSkillProjectile>(Class, FTransform(Dir.Rotation(), Start), Avatar, Cast<APawn>(Avatar)))
		{
			Proj->InitProjectile(MakeHitContext(DamageMult, 0), Dir, Target);
			Proj->FinishSpawning(FTransform(Dir.Rotation(), Start));
		}
	}
}

void UDLGameplayAbility_Skill::SpawnArea(const FVector& Location, float Radius, float Duration, int32 Ticks, float DamagePct, bool bTrap, AActor* Follow, FRotator Rotation)
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	TSubclassOf<ADLSkillAreaActor> Class = UDLAbilitySettings::Get()->DefaultAreaClass.LoadSynchronous();
	if (!Class) { Class = ADLSkillAreaActor::StaticClass(); }
	if (ADLSkillAreaActor* Area = GetWorld()->SpawnActorDeferred<ADLSkillAreaActor>(Class, FTransform(Rotation, Location), Avatar, Cast<APawn>(Avatar)))
	{
		FDLSkillHitContext Ctx = MakeHitContext(1.f, 0);
		Ctx.Params.WeaponDamagePct = DamagePct;
		Area->InitArea(Ctx, Radius, Duration, Ticks, bTrap, Follow);
		Area->FinishSpawning(FTransform(Rotation, Location));
	}
}

void UDLGameplayAbility_Skill::DeliverBuff(bool bParty)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	AActor* Avatar = GetAvatarActorFromActorInfo();
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(Avatar);
	const FDLSkillTuningRow* Row = Data ? Data->GetTuning(GetSkillName()) : nullptr;
	const float Duration = FMath::Max(1.f, Params.DurationSec);
	const float Magnitude = S->BuffBaseMagnitude * (1.f + Params.GetExtra(EDLSkillStat::BuffPotency) / 100.f);

	TSubclassOf<UGameplayEffect> GE;
	if (Row && !Row->BuffEffect.IsNone())
	{
		const FGameplayTag BuffTag = FGameplayTag::RequestGameplayTag(Row->BuffEffect, false);
		if (const TSoftClassPtr<UGameplayEffect>* Soft = S->SkillBuffEffects.Find(BuffTag)) { GE = Soft->LoadSynchronous(); }
	}
	if (!GE) { GE = S->GenericSkillBuffEffect.LoadSynchronous(); }

	TArray<AActor*> Targets;
	if (bParty || Params.Flags.HasTag(DLAbilityTags::Card_Flag_ShareWithParty))
	{
		UDLSkillCombat::GatherTargets(Avatar, Avatar, Avatar->GetActorLocation(), bParty ? FMath::Max(1000.f, Params.RadiusCm) : 1000.f, Targets, FVector::ZeroVector, 360.f, true);
	}
	Targets.AddUnique(Avatar);

	for (AActor* T : Targets)
	{
		UAbilitySystemComponent* TASC = UDLSkillCombat::GetASC(T);
		if (!GE || !TASC) { continue; }
		const float Share = (T == Avatar || bParty) ? 1.f : 0.5f;
		FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, 1.f, ASC->MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Magnitude, Magnitude * Share);
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Duration, Duration);
		Spec.Data->SetDuration(Duration, true);
		if (Row && !Row->BuffEffect.IsNone()) { Spec.Data->AddDynamicAssetTag(FGameplayTag::RequestGameplayTag(Row->BuffEffect, false)); }
		if (const FGameplayTag Active = UDLSkillCombat::ActiveTag(GetSkillName()); Active.IsValid()) { Spec.Data->DynamicGrantedTags.AddTag(Active); } // HUD green frame
		ASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TASC);
		if (T != Avatar)
		{
			ApplyAfterCastEffect(EDLSkillStat::MoveSpeedAfterCast, Params.GetExtra(EDLSkillStat::MoveSpeedAfterCast) * Share, Duration, T);
			ApplyAfterCastEffect(EDLSkillStat::AttackSpeedAfterCast, Params.GetExtra(EDLSkillStat::AttackSpeedAfterCast) * Share, Duration, T);
		}
	}

	if (Params.Flags.HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Card.Flag.CCImmune"), false))) { ApplyTimedLooseTag(DLAbilityTags::State_Unstoppable, Duration); }
	if (Params.Flags.HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Card.Flag.DamageAura"), false)))
	{
		SpawnArea(Avatar->GetActorLocation(), 400.f * Params.VisualScale, Duration, FMath::RoundToInt(Duration),
			FMath::Max(10.f, 20.f * (1.f + Params.GetExtra(EDLSkillStat::BuffPotency) / 100.f)), false, Avatar);
	}
	UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Area, Params, Avatar->GetActorLocation(), FVector::UpVector, Avatar, Params.VisualScale);
	ScheduleEndBurst(Duration);
}

void UDLGameplayAbility_Skill::DeliverHeal(float DamageMult)
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	AActor* Avatar = GetAvatarActorFromActorInfo();
	const UDLAttributeSet* Set = ASC ? ASC->GetSet<UDLAttributeSet>() : nullptr;
	if (!Set) { return; }
	const float Total = Set->GetLife() * UDLAbilitySettings::Get()->HealBasePctOfLife / 100.f * (1.f + Params.GetExtra(EDLSkillStat::HealPower) / 100.f) * DamageMult;

	TArray<AActor*> Targets;
	if (Params.RadiusCm > 0.f) { UDLSkillCombat::GatherTargets(Avatar, Avatar, Avatar->GetActorLocation(), Params.RadiusCm, Targets, FVector::ZeroVector, 360.f, true); }
	Targets.AddUnique(Avatar);

	const int32 Ticks = Params.DurationSec > 0.f ? FMath::Max(1, Params.Ticks) : 1;
	const FGameplayTagContainer Flags = Params.Flags;
	// Delayed ticks hold weak pointers: an ally can leave or be destroyed (and collected) before a later tick.
	TArray<TWeakObjectPtr<AActor>> WeakTargets;
	for (AActor* T : Targets) { WeakTargets.Add(T); }
	for (int32 t = 0; t < Ticks; ++t)
	{
		const float Delay = Ticks > 1 ? Params.DurationSec * t / Ticks : 0.f;
		if (Delay <= 0.f)
		{
			for (AActor* T : Targets) { if (IsValid(T)) { UDLSkillCombat::ApplyHeal(ASC, T, Total / Ticks, Flags); } }
			continue;
		}
		auto DoHeal = [ASC, WeakTargets, Total, Ticks, Flags]()
		{
			for (const TWeakObjectPtr<AActor>& W : WeakTargets) { if (AActor* T = W.Get()) { UDLSkillCombat::ApplyHeal(ASC, T, Total / Ticks, Flags); } }
		};
		FTimerHandle H; GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(ASC, DoHeal), Delay, false);
	}
	if (Params.Flags.HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Card.Flag.HealOverTime"), false)))
	{
		for (int32 t = 1; t <= 4; ++t)
		{
			FTimerHandle H;
			GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(ASC, [ASC, WeakTargets, Total, Flags]()
			{
				for (const TWeakObjectPtr<AActor>& W : WeakTargets) { if (AActor* T = W.Get()) { UDLSkillCombat::ApplyHeal(ASC, T, Total * 0.125f, Flags); } }
			}), float(t), false);
		}
	}
	UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Area, Params, Avatar->GetActorLocation(), FVector::UpVector, Avatar, Params.VisualScale);
}

void UDLGameplayAbility_Skill::DeliverShield()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	AActor* Avatar = GetAvatarActorFromActorInfo();
	const UDLAttributeSet* Set = ASC ? ASC->GetSet<UDLAttributeSet>() : nullptr;
	if (!Set) { return; }
	const float Amount = Set->GetLife() * UDLAbilitySettings::Get()->ShieldBasePctOfLife / 100.f * (1.f + Params.GetExtra(EDLSkillStat::ShieldPower) / 100.f);
	TArray<AActor*> Targets;
	if (Params.Flags.HasTag(DLAbilityTags::Card_Flag_ShareWithParty))
	{
		UDLSkillCombat::GatherTargets(Avatar, Avatar, Avatar->GetActorLocation(), 1000.f, Targets, FVector::ZeroVector, 360.f, true);
	}
	Targets.AddUnique(Avatar);
	for (AActor* T : Targets) { UDLSkillCombat::ApplyShield(ASC, T, T == Avatar ? Amount : Amount * 0.5f); }
	// Damaging shields (Blade Barrier, Spiked Ward): pulse damage around you while it lasts.
	if (Params.WeaponDamagePct > 0.f || Params.GetExtra(EDLSkillStat::Reflect) > 0.f)
	{
		SpawnArea(Avatar->GetActorLocation(), FMath::Max(300.f, Params.RadiusCm), FMath::Max(1.f, Params.DurationSec),
			FMath::Max(1, FMath::RoundToInt(Params.DurationSec)), FMath::Max(Params.WeaponDamagePct, 15.f), false, Avatar);
	}
	if (Params.Flags.HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Card.Flag.ShieldRegen"), false)))
	{
		OnCardFlagAction(FGameplayTag::RequestGameplayTag(TEXT("Card.Flag.ShieldRegen"), false), Avatar->GetActorLocation());
	}
	UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Area, Params, Avatar->GetActorLocation(), FVector::UpVector, Avatar, Params.VisualScale);
	ScheduleEndBurst(FMath::Max(1.f, Params.DurationSec));
}

void UDLGameplayAbility_Skill::DeliverGuard()
{
	UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo();
	AActor* Avatar = GetAvatarActorFromActorInfo();
	const float Duration = FMath::Max(0.4f, Params.DurationSec);
	ApplyTimedLooseTag(DLAbilityTags::State_Guarding, Duration);

	// Counter-attack every blocked hit while guarding (Riposte, Parry...). Listener removed when the guard ends.
	TWeakObjectPtr<UDLGameplayAbility_Skill> WeakThis = this;
	FDLSkillHitContext Ctx = MakeHitContext(1.f, 0);
	const float Reflect = Params.GetExtra(EDLSkillStat::Reflect);
	TWeakObjectPtr<AActor> WeakAvatar = Avatar;
	FDelegateHandle Handle = ASC->GenericGameplayEventCallbacks.FindOrAdd(DLAbilityTags::Event_Skill_Blocked).AddLambda(
		[Ctx, Reflect, WeakAvatar](const FGameplayEventData* Ev)
		{
			AActor* Attacker = Ev ? const_cast<AActor*>(Ev->Instigator.Get()) : nullptr;
			const AActor* Guarder = WeakAvatar.Get();
			if (!Attacker || !Guarder) { return; }
			FDLSkillHitContext C = Ctx;
			C.Origin = Guarder->GetActorLocation();
			C.Params.FlatDamage += Ev->EventMagnitude * Reflect / 100.f;
			if (FVector::Dist(Attacker->GetActorLocation(), C.Origin) <= FMath::Max(400.f, Ctx.Params.RangeCm * 1.5f) || Reflect > 0.f)
			{
				UDLSkillCombat::ApplySkillHit(C, Attacker, Attacker->GetActorLocation());
			}
		});
	TWeakObjectPtr<UAbilitySystemComponent> WeakASC = ASC;
	FTimerHandle H;
	GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(ASC, [WeakASC, Handle]()
	{
		if (WeakASC.IsValid())
		{
			if (FGameplayEventMulticastDelegate* D = WeakASC->GenericGameplayEventCallbacks.Find(DLAbilityTags::Event_Skill_Blocked)) { D->Remove(Handle); }
		}
	}), Duration, false);
	UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Area, Params, Avatar->GetActorLocation(), FVector::UpVector, Avatar, Params.VisualScale);
}

void UDLGameplayAbility_Skill::DeliverSummon()
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	TSubclassOf<APawn> Class = UDLAbilitySettings::Get()->DefaultSummonClass.LoadSynchronous();
	if (!Class || !Avatar) { UE_LOG(LogDLAbilities, Warning, TEXT("%s: no DefaultSummonClass set"), *GetSkillName().ToString()); return; }
	const int32 Count = FMath::Max(1, Params.ProjectileCount) + FMath::RoundToInt(Params.GetExtra(EDLSkillStat::SummonCount));
	const float Life = FMath::Max(3.f, Params.DurationSec * (1.f + Params.GetExtra(EDLSkillStat::SummonDuration) / 100.f));
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector Loc = Avatar->GetActorLocation() + FRotator(0, 360.f * i / Count, 0).RotateVector(FVector(200, 0, 0));
		FActorSpawnParameters SP;
		SP.Owner = Avatar; // team: owner chain leads to the player, so the summon is friendly
		SP.Instigator = Cast<APawn>(Avatar);
		SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		if (APawn* Summon = GetWorld()->SpawnActor<APawn>(Class, Loc, Avatar->GetActorRotation(), SP))
		{
			Summon->SpawnDefaultController();
			Summon->SetLifeSpan(Life);
			OnSummonSpawned(Summon);
		}
	}
	ScheduleEndBurst(Life);
}

void UDLGameplayAbility_Skill::StartMovement()
{
	AActor* Avatar = GetAvatarActorFromActorInfo();
	ACharacter* Char = Cast<ACharacter>(Avatar);
	if (!Avatar) { return; }
	MoveStart = Avatar->GetActorLocation();
	// dash_direction: where the camera looks (a tab target in front of the camera and in reach still pulls the push).
	const AActor* AssistTarget = nullptr;
	const FVector Dir = Params.Kind == EDLSkillKind::Blink ? GetAimDirection() : GetMoveDirection(&AssistTarget);
	if (Params.Kind != EDLSkillKind::Blink) { FaceMoveDirection(Dir); }
	// Body trail that rides on the hero while it dashes / leaps (Blink: a burst at the start point).
	UDLSkillCombat::ExecuteCue(GetAbilitySystemComponentFromActorInfo(), DLAbilityTags::GameplayCue_Skill_Trail, Params,
		MoveStart, Dir, nullptr, Params.VisualScale);
	if (Params.Flags.HasTag(DLAbilityTags::Card_Flag_ImmuneDuringMove)) { AddCastTag(DLAbilityTags::State_Invulnerable); }

	if (Params.Kind == EDLSkillKind::Blink)
	{
		FVector Dest = GetAimPoint(Params.RangeCm);
		if (const AActor* T = GetCurrentTarget())
		{
			if (FVector::Dist(T->GetActorLocation(), MoveStart) <= Params.RangeCm + 150.f)
			{
				Dest = T->GetActorLocation() - T->GetActorForwardVector() * 150.f; // behind the target
			}
		}
		if (Params.Flags.HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Card.Flag.Recast"), false)))
		{
			RecastReturnLocation = MoveStart;
			RecastUntil = GetWorld()->GetTimeSeconds() + 3.f;
		}
		if (IsAuthority() || IsLocallyControlled()) { Avatar->TeleportTo(Dest + FVector(0, 0, 50), Dir.Rotation()); }
		for (const TCHAR* F : { TEXT("Card.Flag.Decoy"), TEXT("Card.Flag.Stealth") })
		{
			const FGameplayTag T = FGameplayTag::RequestGameplayTag(F, false);
			if (IsAuthority() && T.IsValid() && Params.Flags.HasTagExact(T)) { OnCardFlagAction(T, MoveStart); }
		}
		OnMovementDone();
		return;
	}

	// Momentum: the speed already carried along the aim direction (running, jumping) is kept and added on top.
	const FVector CarryVel = Char ? Char->GetVelocity() : FVector::ZeroVector;
	const float Carry = FMath::Max(0.f, FVector::DotProduct(FVector(CarryVel.X, CarryVel.Y, 0.f), Dir));

	if (Params.Kind == EDLSkillKind::Dash)
	{
		const float Duration = GetMoveDuration();
		if (UDLCharacterMovementComponent* DLMove = Char ? Cast<UDLCharacterMovementComponent>(Char->GetCharacterMovement()) : nullptr)
		{
			if (UDLSkillMoveSettings::Get()->bFaceMoveDirection) { DLMove->LockFacing(Duration + 0.05f); }
		}
		UAbilityTask_ApplyRootMotionConstantForce* Task = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
			this, TEXT("SkillDash"), Dir, Params.RangeCm / Duration + Carry, Duration, false, nullptr,
			ERootMotionFinishVelocityMode::SetVelocity, Dir * FMath::Max(Carry, 300.f), 0.f, true);
		Task->OnFinish.AddDynamic(this, &UDLGameplayAbility_Skill::OnMovementDone);
		Task->ReadyForActivation();
		return;
	}

	// Leap: arc to the aim point (bounded by range). Without a locked target the leap goes where the camera looks:
	// run speed adds distance, rising speed (a jump) and looking up add height, and the run speed is kept on landing.
	const float LeapTime = GetMoveDuration();
	const FVector Dest = GetMovePoint(Params.RangeCm);
	float Dist = FVector::Dist2D(Dest, MoveStart);
	float Height = FMath::Clamp(Dist * 0.35f, 150.f, 450.f);
	if (UDLCharacterMovementComponent* DLMove = Char ? Cast<UDLCharacterMovementComponent>(Char->GetCharacterMovement()) : nullptr)
	{
		if (UDLSkillMoveSettings::Get()->bFaceMoveDirection) { DLMove->LockFacing(LeapTime + 0.05f); }
	}
	const APawn* LeapPawn = Cast<APawn>(Avatar);
	const bool bLeapAtTarget = AssistTarget || ((!LeapPawn || !LeapPawn->IsPlayerControlled()) && GetCurrentTarget()); // enemies: old rule
	if (!bLeapAtTarget)
	{
		Dist += Carry * LeapTime;
		Height += FMath::Max(0.f, CarryVel.Z) * 0.3f;
		if (const APawn* P = Cast<APawn>(Avatar))
		{
			const float Pitch = FRotator::NormalizeAxis(P->GetControlRotation().Pitch);
			Height *= 1.f + FMath::Clamp(Pitch, 0.f, 45.f) / 45.f;
		}
	}
	UAbilityTask_ApplyRootMotionJumpForce* Jump = UAbilityTask_ApplyRootMotionJumpForce::ApplyRootMotionJumpForce(
		this, TEXT("SkillLeap"), Dir.Rotation(), Dist, Height, LeapTime, 0.f, true,
		ERootMotionFinishVelocityMode::SetVelocity, Dir * Carry, 0.f, nullptr, nullptr);
	Jump->OnFinish.AddDynamic(this, &UDLGameplayAbility_Skill::OnMovementDone);
	Jump->ReadyForActivation();
}

void UDLGameplayAbility_Skill::OnMovementDone()
{
	if (!IsActive()) { return; }
	if (Params.Flags.HasTag(DLAbilityTags::Card_Flag_LeavesGround) && IsAuthority() && Params.Kind != EDLSkillKind::Blink)
	{
		// Burning wake along the path: three patches from start to end.
		const FVector End = GetAvatarActorFromActorInfo()->GetActorLocation();
		for (int32 i = 0; i < 3; ++i)
		{
			SpawnArea(FMath::Lerp(MoveStart, End, (i + 0.5f) / 3.f), 220.f, 4.f, 4, FMath::Max(10.f, Params.GetExtra(EDLSkillStat::GroundDamage)), false, nullptr);
		}
	}
	Deliver(1.f, 0);
	bDelivered = true;
	// dash_direction: Dash / Leap let the clip's recovery play, then end (ending stops the montage with its blend out).
	const float Recover = UDLSkillMoveSettings::Get()->RecoverSec;
	if (IsMoveKind() && Recover > 0.01f && MontageTask && IsActive())
	{
		GetWorld()->GetTimerManager().SetTimer(CastTimer, this, &UDLGameplayAbility_Skill::OnMoveRecoverDone, Recover, false);
		return;
	}
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*bReplicateEndAbility*/ IsAuthority(), false); // server delivers the arrival hits
}

void UDLGameplayAbility_Skill::OnMoveRecoverDone()
{
	if (!IsActive()) { return; }
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, /*bReplicateEndAbility*/ IsAuthority(), false);
}

// ------------------------------------------------------------------------------------------------ dash_direction

bool UDLGameplayAbility_Skill::IsMoveKind() const
{
	return Params.Kind == EDLSkillKind::Dash || Params.Kind == EDLSkillKind::Leap;
}

float UDLGameplayAbility_Skill::GetMoveDuration() const
{
	const UDLSkillMoveSettings* S = UDLSkillMoveSettings::Get();
	if (Params.Kind == EDLSkillKind::Leap) { return FMath::Max(0.2f, S->LeapTime); }
	const float MinT = FMath::Max(0.05f, S->DashMinTime);
	return FMath::Clamp(Params.RangeCm / FMath::Max(100.f, S->DashSpeedCmPerSec), MinT, FMath::Max(MinT, S->DashMaxTime));
}

FVector UDLGameplayAbility_Skill::GetMoveDirection(const AActor** OutAssistTarget) const
{
	if (OutAssistTarget) { *OutAssistTarget = nullptr; }
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	const APawn* Pawn = Cast<APawn>(Avatar);
	// Enemies and summons keep the old rule (towards their target).
	if (!Pawn || !Pawn->IsPlayerControlled()) { return GetAimDirection(); }

	const FVector Look = FRotator(0.f, Pawn->GetControlRotation().Yaw, 0.f).Vector();
	const UDLSkillMoveSettings* S = UDLSkillMoveSettings::Get();
	if (S->TargetAssistAngleDeg > 0.f)
	{
		const AActor* T = GetCurrentTarget();
		if (T && UDLSkillCombat::IsAlive(T))
		{
			const FVector To = T->GetActorLocation() - Avatar->GetActorLocation();
			const float Reach = FMath::Max(Params.RangeCm, 300.f) + S->TargetAssistExtraCm;
			const FVector ToDir = To.GetSafeNormal2D();
			if (!ToDir.IsNearlyZero() && To.Size2D() <= Reach
				&& FVector::DotProduct(ToDir, Look) >= FMath::Cos(FMath::DegreesToRadians(S->TargetAssistAngleDeg)))
			{
				if (OutAssistTarget) { *OutAssistTarget = T; }
				return ToDir;
			}
		}
	}
	return Look;
}

FVector UDLGameplayAbility_Skill::GetMovePoint(float MaxRange) const
{
	const AActor* Avatar = GetAvatarActorFromActorInfo();
	if (!Avatar) { return FVector::ZeroVector; }
	const APawn* Pawn = Cast<APawn>(Avatar);
	if (!Pawn || !Pawn->IsPlayerControlled()) { return GetAimPoint(MaxRange); }
	const AActor* Assist = nullptr;
	const FVector Dir = GetMoveDirection(&Assist);
	if (Assist) { return Assist->GetActorLocation(); }
	FVector P = Avatar->GetActorLocation() + Dir * MaxRange;
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(DLSkillMovePoint), false, Avatar);
	if (GetWorld()->LineTraceSingleByChannel(Hit, P + FVector(0, 0, 500), P - FVector(0, 0, 2000), ECC_Visibility, Q)) { P = Hit.ImpactPoint; }
	return P;
}

void UDLGameplayAbility_Skill::FaceMoveDirection(const FVector& Dir) const
{
	if (!UDLSkillMoveSettings::Get()->bFaceMoveDirection) { return; }
	ACharacter* Char = Cast<ACharacter>(GetAvatarActorFromActorInfo());
	const FVector Flat(Dir.X, Dir.Y, 0.f);
	if (!Char || Flat.IsNearlyZero()) { return; }
	// Server and predicting client both turn (the ability runs on both); simulated proxies get the server's rotation.
	Char->SetActorRotation(FRotator(0.f, Flat.Rotation().Yaw, 0.f));
	if (UDLCharacterMovementComponent* DLMove = Cast<UDLCharacterMovementComponent>(Char->GetCharacterMovement()))
	{
		DLMove->LockFacing(UDLSkillMoveSettings::Get()->MaxWindupSec + 0.05f); // no turning back to the run direction during the wind-up
	}
}

float UDLGameplayAbility_Skill::PlayMoveMontage(UAnimMontage* Montage, bool bFromMoveStart)
{
	if (!Montage) { return 0.f; }
	const UDLSkillMoveSettings* S = UDLSkillMoveSettings::Get();
	const UObject* Clip = (Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0)
		? Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference().Get() : static_cast<const UObject*>(Montage);
	const float Len = FMath::Max(0.05f, Montage->GetPlayLength());
	const float Frac = S->GetMoveStartFrac(Clip);
	// The part of the clip from its lunge on covers the push and the recovery.
	const float Covered = FMath::Max(0.1f, GetMoveDuration() + FMath::Max(0.f, S->RecoverSec));
	const float Rate = FMath::Clamp(Len * (1.f - Frac) / Covered, FMath::Max(0.1f, S->MinPlayRate), FMath::Max(S->MinPlayRate, S->MaxPlayRate));
	float StartTime = 0.f;
	float Windup = 0.f;
	if (bFromMoveStart) { StartTime = Frac * Len; }
	else
	{
		Windup = Frac * Len / Rate;
		const float MaxWindup = FMath::Max(0.f, S->MaxWindupSec);
		if (Windup > MaxWindup) { StartTime = (Windup - MaxWindup) * Rate; Windup = MaxWindup; } // skip the slow start, push on time
	}
	if (MontageTask) { MontageTask->EndTask(); MontageTask = nullptr; }
	MontageTask = UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, Montage, Rate, NAME_None,
		/*bStopWhenAbilityEnds*/ true, 1.f, StartTime);
	MontageTask->OnCompleted.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageDone);
	MontageTask->OnBlendOut.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageDone);
	MontageTask->OnInterrupted.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageDone);
	MontageTask->OnCancelled.AddDynamic(this, &UDLGameplayAbility_Skill::OnMontageDone);
	MontageTask->ReadyForActivation();
	return Windup;
}
