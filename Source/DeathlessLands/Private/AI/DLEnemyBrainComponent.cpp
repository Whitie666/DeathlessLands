#include "AI/DLEnemyBrainComponent.h"

#include "AI/DLEnemyAISettings.h"
#include "Abilities/DLCurses.h"
#include "Abilities/DLAbilityTags.h"
#include "AI/DLEnemyAITags.h"
#include "AI/DLEnemyDirectorSubsystem.h"
#include "AI/DLEnemySpawner.h"
#include "AI/DLThreatCueComponent.h"
#include "Characters/DLEnemyCharacter.h"
#include "Quests/DLQuestEvents.h"
#include "Inventory/DLLootDistributionSubsystem.h"
#include "Social/DLSocialEvents.h"
#include "World/WorldTypes.h"   // FNightModifiersRow (world/cpp/WorldTypes.h)

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "AIController.h"
#include "Components/StateTreeComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

UDLEnemyBrainComponent::UDLEnemyBrainComponent()
{
	PrimaryComponentTick.bCanEverTick = false;   // the director drives us; no per-mob tick
	SetIsReplicatedByDefault(true);
}

void UDLEnemyBrainComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLEnemyBrainComponent, AIState);
	DOREPLIFETIME(UDLEnemyBrainComponent, Disposition);
	DOREPLIFETIME_CONDITION(UDLEnemyBrainComponent, Rank, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UDLEnemyBrainComponent, Stars, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UDLEnemyBrainComponent, Level, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UDLEnemyBrainComponent, DisplayName, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(UDLEnemyBrainComponent, NameColour, COND_InitialOnly);
	DOREPLIFETIME(UDLEnemyBrainComponent, bEnraged);
	DOREPLIFETIME(UDLEnemyBrainComponent, bHiddenAmbush);
	DOREPLIFETIME(UDLEnemyBrainComponent, CurrentTarget);
	DOREPLIFETIME(UDLEnemyBrainComponent, RingRadiusCm);
	DOREPLIFETIME(UDLEnemyBrainComponent, RingHalfAngle);
}

// ---------------------------------------------------------------------------------------------
// Lifetime
// ---------------------------------------------------------------------------------------------

void UDLEnemyBrainComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!GetOwner()->HasAuthority())
	{
		return;
	}

	Director = UDLEnemyDirectorSubsystem::Get(this);
	if (Director.IsValid())
	{
		Director->RegisterBrain(this);
	}
	BindASC();

	// Hand-placed pawn (no spawner): give it a minimal identity next frame. Spawner-made pawns are
	// initialised by ADLEnemySpawner right after FinishSpawning, before this timer fires.
	GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (bInitialized || !GetOwner())
		{
			return;
		}
		FDLEnemySpawnInit Init;
		Init.EnemyId = PlacedEnemyId;
		Init.AggroProfile = PlacedAggroProfile;
		Init.DisplayName = GetOwner()->GetName();
		Init.HomeLocation = GetOwner()->GetActorLocation();
		Init.HomeRotation = GetOwner()->GetActorRotation();
		if (const ACharacter* Char = Cast<ACharacter>(GetOwner()))
		{
			Init.MoveSpeed_cms = Char->GetCharacterMovement()->MaxWalkSpeed;
		}
		InitFromSpawn(Init, nullptr);
	}));
}

void UDLEnemyBrainComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		if (Director.IsValid())
		{
			Director->ReleaseAttackToken(this);
			Director->UnregisterBrain(this);
		}
		UnbindASC();
	}
	Threat.Reset();
	QueuedAssists.Reset();
	LastCueTime.Reset();
	Super::EndPlay(Reason);
}

void UDLEnemyBrainComponent::InitFromSpawn(const FDLEnemySpawnInit& Init, ADLEnemySpawner* InSpawner)
{
	check(GetOwner()->HasAuthority());
	bInitialized = true;
	SpawnInit = Init;
	Spawner = InSpawner;
	if (!Director.IsValid())
	{
		Director = UDLEnemyDirectorSubsystem::Get(this);
	}

	Level = Init.Level;
	Stars = static_cast<uint8>(FMath::Clamp(Init.Stars, 0, 5));   // 4 = Champion, 5 = Legend (balance 4 Dec); rank stays Boss
	Rank = Init.Rank;
	DisplayName = Init.DisplayName;
	NameColour = Init.NameColour;

	if (const FDLEnemyArchetypeRow* Row = Director.IsValid() ? Director->FindArchetype(Init.EnemyId) : nullptr)
	{
		Archetype = *Row;
	}
	if (Archetype.AssistGroup.IsNone())
	{
		Archetype.AssistGroup = FName(*Init.Family);
	}

	BaseProfileName = Init.AggroProfile.IsNone() ? FName(TEXT("AP_Normal")) : Init.AggroProfile;
	LoadProfile(BaseProfileName);
	Disposition = Init.bPassive ? EDLEnemyDisposition::Passive : Profile.Disposition;

	FamilyTags.Reset();
	if (!Init.Family.IsEmpty())
	{
		const FGameplayTag FamilyTag = FGameplayTag::RequestGameplayTag(FName(*(TEXT("Enemy.") + Init.Family)), /*ErrorIfNotFound*/ false);
		FamilyTags.AddTag(FamilyTag.IsValid() ? FamilyTag : DLEnemyTags::Enemy.GetTag());
	}
	else
	{
		FamilyTags.AddTag(DLEnemyTags::Enemy);
	}

	if (!FMath::IsNearlyEqual(Init.Scale, 1.f))
	{
		GetOwner()->SetActorScale3D(FVector(Init.Scale));   // "same model, but bigger" (capsule scales too)
	}

	BaseMoveSpeed = Init.MoveSpeed_cms > 0.f ? Init.MoveSpeed_cms : BaseMoveSpeed;
	ApplyMoveSpeed();

	const UDLEnemyAISettings* Settings = UDLEnemyAISettings::Get();
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		ASC->AddLooseGameplayTags(FamilyTags);
		if (!Init.NamedId.IsNone()) { ASC->AddLooseGameplayTag(DLEnemyTags::State_Named); }
		if (!Init.PrefixId.IsNone()) { ASC->AddLooseGameplayTag(DLEnemyTags::State_Prefixed); }
		// Rank tags read by UDLAbilitySettings::EliteOrBossTags (damage vs elite/boss, boss CC rules; server-side checks).
		{
			const FName RankTagName = (Init.Rank == EDLEnemyRank::Boss) ? FName(TEXT("Enemy.Boss"))
				: (Init.Rank == EDLEnemyRank::Elite || Init.Rank == EDLEnemyRank::Named) ? FName(TEXT("Enemy.Rank.Elite")) : NAME_None;
			const FGameplayTag RankTag = RankTagName.IsNone() ? FGameplayTag() : FGameplayTag::RequestGameplayTag(RankTagName, false);
			if (RankTag.IsValid() && !ASC->HasMatchingGameplayTag(RankTag))
			{
				ASC->AddLooseGameplayTag(RankTag);
			}
		}

		if (TSubclassOf<UGameplayEffect> InitGE = Settings->SpawnInitEffect.LoadSynchronous())
		{
			FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(InitGE, Init.Level, ASC->MakeEffectContext());
			if (Spec.IsValid())
			{
				Spec.Data->SetSetByCallerMagnitude(DLEnemyTags::Data_Enemy_Level, Init.Level);
				Spec.Data->SetSetByCallerMagnitude(DLEnemyTags::Data_Enemy_HPMult, Init.HPMult);
				Spec.Data->SetSetByCallerMagnitude(DLEnemyTags::Data_Enemy_DamageMult, Init.DamageMult);
				ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
			}
		}
		GrantAbilities();
	}

	if (Profile.StartsHidden)
	{
		bHiddenAmbush = true;
		if (UAbilitySystemComponent* ASC = GetASC()) { ASC->AddLooseGameplayTag(DLEnemyTags::State_Hidden); }
	}

	if (Director.IsValid() && Director->IsNight())
	{
		ApplyNight(Director->GetNightRuleForRegion(Init.RegionId), Director->GetNightExtraMult());
	}

	SetAIState(EDLEnemyAIState::Idle);
	OnRep_Visuals();
}

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------

APawn* UDLEnemyBrainComponent::GetPawn() const
{
	return Cast<APawn>(GetOwner());
}

UAbilitySystemComponent* UDLEnemyBrainComponent::GetASC() const
{
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
}

float UDLEnemyBrainComponent::GetHealthFraction() const
{
	const UDLEnemyAISettings* Settings = UDLEnemyAISettings::Get();
	const UAbilitySystemComponent* ASC = GetASC();
	const FGameplayAttribute HealthAttr = Settings->GetHealthAttribute();
	const FGameplayAttribute MaxHealthAttr = Settings->GetMaxHealthAttribute();
	if (!ASC || !HealthAttr.IsValid() || !MaxHealthAttr.IsValid() || !ASC->HasAttributeSetForAttribute(MaxHealthAttr))
	{
		return 1.f;
	}
	const float Max = ASC->GetNumericAttribute(MaxHealthAttr);
	return Max > 0.f ? ASC->GetNumericAttribute(HealthAttr) / Max : 1.f;
}

bool UDLEnemyBrainComponent::IsActorDead(const AActor* Actor) const
{
	if (!IsValid(Actor))
	{
		return true;
	}
	const FGameplayTag DeadTag = UDLEnemyAISettings::Get()->GetDeadTag();
	if (!DeadTag.IsValid())
	{
		return false;
	}
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor);
	return ASC && ASC->HasMatchingGameplayTag(DeadTag);
}

void UDLEnemyBrainComponent::LoadProfile(FName ProfileName)
{
	const FDLEnemyAggroProfileRow* Row = Director.IsValid() ? Director->FindAggroProfile(ProfileName) : nullptr;
	if (!Row && Director.IsValid())
	{
		Row = Director->FindAggroProfile(TEXT("AP_Normal"));
	}
	Profile = Row ? *Row : FDLEnemyAggroProfileRow();
	RingRadiusCm = Profile.SightRange_m * 100.f;
	RingHalfAngle = Profile.Omni ? 180.f : Profile.ConeHalfAngle_deg;
}

void UDLEnemyBrainComponent::GetAggroRing(float& OutRadiusCm, float& OutConeHalfAngleDeg) const
{
	OutRadiusCm = RingRadiusCm;
	OutConeHalfAngleDeg = RingHalfAngle;
}

void UDLEnemyBrainComponent::SetAIState(EDLEnemyAIState NewState)
{
	if (AIState == NewState)
	{
		return;
	}
	const EDLEnemyAIState Old = AIState;
	AIState = NewState;
	ApplyMoveSpeed();
	OnAIStateChanged.Broadcast(this, Old, NewState);
}

void UDLEnemyBrainComponent::OnRep_AIState(EDLEnemyAIState OldState)
{
	OnAIStateChanged.Broadcast(this, OldState, AIState);
	OnVisualsChanged.Broadcast(this);
}

void UDLEnemyBrainComponent::OnRep_Visuals()
{
	OnVisualsChanged.Broadcast(this);
}

void UDLEnemyBrainComponent::SendStateTreeEvent(const FGameplayTag& Tag) const
{
	const APawn* Pawn = GetPawn();
	const AAIController* AIC = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
	if (UStateTreeComponent* ST = AIC ? Cast<UStateTreeComponent>(AIC->GetBrainComponent()) : nullptr)
	{
		ST->SendStateTreeEvent(Tag);
	}
}

void UDLEnemyBrainComponent::SendCue(AActor* Player, EDLEnemyCue Cue) const
{
	const APawn* PlayerPawn = Cast<APawn>(Player);
	APlayerController* PC = PlayerPawn ? Cast<APlayerController>(PlayerPawn->GetController()) : nullptr;
	UDLThreatCueComponent* CueComp = PC ? PC->FindComponentByClass<UDLThreatCueComponent>() : nullptr;
	if (!CueComp)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const TPair<TWeakObjectPtr<AActor>, uint8> Key(Player, static_cast<uint8>(Cue));
	if (const double* Last = LastCueTime.Find(Key); Last && Now - *Last < UDLEnemyAISettings::Get()->CueCooldown_s)
	{
		return;
	}
	LastCueTime.Add(Key, Now);
	CueComp->ClientEnemyCue(GetOwner(), Cue);
}

void UDLEnemyBrainComponent::ApplyMoveSpeed()
{
	if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
		const float StateMult = AIState == EDLEnemyAIState::Evading ? S->EvadeSpeedMult
			: (AIState == EDLEnemyAIState::Idle ? S->IdleMoveSpeedFrac : 1.f);
		Char->GetCharacterMovement()->MaxWalkSpeed = BaseMoveSpeed * NightMoveMult * StateMult;
	}
}

bool UDLEnemyBrainComponent::HasFamilyTag(const FGameplayTagContainer& Tags) const
{
	return FamilyTags.HasAny(Tags);
}

bool UDLEnemyBrainComponent::IsInCombatWith(const AActor* Actor) const
{
	return Threat.ContainsByPredicate([Actor](const FDLThreatEntry& E) { return E.Actor.Get() == Actor; });
}

// ---------------------------------------------------------------------------------------------
// GAS binding: hits landed (leash clock) and damage taken (aggro + threat)
// ---------------------------------------------------------------------------------------------

void UDLEnemyBrainComponent::BindASC()
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC)
	{
		return;
	}
	SelfAppliedHandle = ASC->OnGameplayEffectAppliedDelegateToSelf.AddUObject(this, &ThisClass::HandleEffectAppliedToSelf);
	TargetAppliedHandle = ASC->OnGameplayEffectAppliedDelegateToTarget.AddUObject(this, &ThisClass::HandleEffectAppliedToTarget);
	const FGameplayTag DeadTag = UDLEnemyAISettings::Get()->GetDeadTag();
	if (DeadTag.IsValid())
	{
		DeadTagHandle = ASC->RegisterGameplayTagEvent(DeadTag, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &ThisClass::HandleDeadTagChanged);
	}
}

void UDLEnemyBrainComponent::UnbindASC()
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC)
	{
		return;
	}
	ASC->OnGameplayEffectAppliedDelegateToSelf.Remove(SelfAppliedHandle);
	ASC->OnGameplayEffectAppliedDelegateToTarget.Remove(TargetAppliedHandle);
	const FGameplayTag DeadTag = UDLEnemyAISettings::Get()->GetDeadTag();
	if (DeadTag.IsValid())
	{
		ASC->RegisterGameplayTagEvent(DeadTag, EGameplayTagEventType::NewOrRemoved).Remove(DeadTagHandle);
	}
}

static bool DL_IsDamageSpec(const FGameplayEffectSpec& Spec)
{
	const FGameplayTag DamageTag = UDLEnemyAISettings::Get()->DamageEffectTag;
	if (!DamageTag.IsValid())
	{
		return true;
	}
	FGameplayTagContainer AssetTags;
	Spec.GetAllAssetTags(AssetTags);
	return AssetTags.HasTag(DamageTag);
}

void UDLEnemyBrainComponent::HandleEffectAppliedToSelf(UAbilitySystemComponent* Source, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle)
{
	AActor* Instigator = Source ? Source->GetAvatarActor() : Spec.GetContext().GetInstigator();
	if (!Instigator || Instigator == GetOwner() || Instigator->FindComponentByClass<UDLEnemyBrainComponent>())
	{
		return;   // own effects, ally heals/buffs
	}
	if (!DL_IsDamageSpec(Spec))
	{
		return;
	}
	const FGameplayTag AmountTag = UDLEnemyAISettings::Get()->DamageSetByCallerTag;
	const float Amount = AmountTag.IsValid() ? FMath::Abs(Spec.GetSetByCallerMagnitude(AmountTag, false, 1.f)) : 1.f;
	NotifyDamagedBy(Instigator, Amount);
}

void UDLEnemyBrainComponent::HandleEffectAppliedToTarget(UAbilitySystemComponent* Target, const FGameplayEffectSpec& Spec, FActiveGameplayEffectHandle Handle)
{
	if (Target && DL_IsDamageSpec(Spec))
	{
		NotifyHitLanded(Target->GetAvatarActor());
	}
}

void UDLEnemyBrainComponent::HandleDeadTagChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (NewCount > 0)
	{
		HandleDeath(LastDamager.Get());
	}
}

// ---------------------------------------------------------------------------------------------
// Perception (called by the director, which owns the budget and the LOS traces)
// ---------------------------------------------------------------------------------------------

bool UDLEnemyBrainComponent::WantsLOSTo(const AActor* Player, const FVector& PlayerLoc) const
{
	if (AIState != EDLEnemyAIState::Idle || Disposition != EDLEnemyDisposition::Hostile)
	{
		return false;   // Neutral and Passive never aggro on sight
	}
	const FVector MyLoc = GetOwner()->GetActorLocation();
	const float DistSq = FVector::DistSquared(MyLoc, PlayerLoc);

	if (bHiddenAmbush)
	{
		return DistSq <= FMath::Square(Profile.RevealRange_m * 100.f);
	}
	const float NoticeMult = DLCurses::GetNoticeRangeMult(Player); // Loot Magnet curse: noticed from further away
	if (Profile.CloseSense_m > 0.f && DistSq <= FMath::Square(Profile.CloseSense_m * 100.f * NoticeMult))
	{
		return true;
	}
	if (DistSq > FMath::Square(Profile.SightRange_m * 100.f * NoticeMult))
	{
		return false;
	}
	if (Profile.Omni || Profile.ConeHalfAngle_deg >= 180.f)
	{
		return true;
	}
	const FVector ToPlayer = (PlayerLoc - MyLoc).GetSafeNormal2D();
	const FVector Forward = GetOwner()->GetActorForwardVector().GetSafeNormal2D();
	return FVector::DotProduct(Forward, ToPlayer) >= FMath::Cos(FMath::DegreesToRadians(Profile.ConeHalfAngle_deg));
}

void UDLEnemyBrainComponent::OnSightConfirmed(AActor* Player, EDLAggroReason Reason)
{
	if (AIState != EDLEnemyAIState::Idle)
	{
		return;
	}
	if (bHiddenAmbush)
	{
		Reveal();
	}
	Engage(Player, Reason);
}

void UDLEnemyBrainComponent::SetDormant(bool bInDormant)
{
	if (bInDormant == IsDormant())
	{
		return;
	}
	if (bInDormant && AIState != EDLEnemyAIState::Idle)
	{
		return;   // never sleep in combat, while evading, or dead
	}

	APawn* Pawn = GetPawn();
	AAIController* AIC = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
	UBrainComponent* Logic = AIC ? AIC->GetBrainComponent() : nullptr;
	ACharacter* Char = Cast<ACharacter>(Pawn);

	if (bInDormant)
	{
		StateBeforeDormant = AIState;
		SetAIState(EDLEnemyAIState::Dormant);
		if (Logic) { Logic->PauseLogic(TEXT("Dormant")); }
		if (AIC) { AIC->StopMovement(); }
		if (Char)
		{
			Char->GetCharacterMovement()->SetComponentTickEnabled(false);
			Char->GetMesh()->SetComponentTickEnabled(false);
		}
	}
	else
	{
		if (Char)
		{
			Char->GetCharacterMovement()->SetComponentTickEnabled(true);
			Char->GetMesh()->SetComponentTickEnabled(true);
		}
		if (Logic) { Logic->ResumeLogic(TEXT("Awake")); }
		SetAIState(EDLEnemyAIState::Idle);
	}
}

// ---------------------------------------------------------------------------------------------
// Aggro
// ---------------------------------------------------------------------------------------------

void UDLEnemyBrainComponent::Engage(AActor* Target, EDLAggroReason Reason, int32 InHopsLeft)
{
	if (!GetOwner()->HasAuthority() || !IsValid(Target) || IsActorDead(Target))
	{
		return;
	}
	if (AIState == EDLEnemyAIState::Dead || AIState == EDLEnemyAIState::Evading)
	{
		return;
	}
	if (IsDormant())
	{
		SetDormant(false);
	}
	if (bHiddenAmbush)
	{
		Reveal();
	}

	const double Now = GetWorld()->GetTimeSeconds();
	const int32 Hops = InHopsLeft < 0 ? Profile.AssistHops : InHopsLeft;
	AssistHopsLeft = FMath::Max(AssistHopsLeft, Hops);

	if (!IsInCombatWith(Target))
	{
		FDLThreatEntry& Entry = Threat.AddDefaulted_GetRef();
		Entry.Actor = Target;
		Entry.Threat = 1.f;
		Entry.LastHitLandedTime = Now;   // the 20 s leash clock starts now
	}

	const bool bWasFighting = AIState == EDLEnemyAIState::Combat || AIState == EDLEnemyAIState::Alert;
	if (!bWasFighting)
	{
		CombatStartTime = Now;
		LastCombatUpdate = Now;
		const bool bNoticeBeat = (Reason == EDLAggroReason::Sight || Reason == EDLAggroReason::CloseSense) && Profile.NoticeDelay_s > 0.f;
		if (bNoticeBeat)
		{
			AlertEndTime = Now + Profile.NoticeDelay_s;
			SetAIState(EDLEnemyAIState::Alert);
			SendStateTreeEvent(DLEnemyTags::Event_Noticed);
		}
		else
		{
			SetAIState(EDLEnemyAIState::Combat);
			SendStateTreeEvent(DLEnemyTags::Event_EnterCombat);
		}

		if (Reason != EDLAggroReason::Assist)   // assist joiners already warned the player when they queued
		{
			SendCue(Target, Rank == EDLEnemyRank::Named ? EDLEnemyCue::NamedSighted : EDLEnemyCue::Noticed);
		}

		if (Director.IsValid())
		{
			if (Profile.AlarmRadius_m > 0.f)
			{
				Director->RaiseAlarm(this, Target, Profile.AlarmRadius_m);
				SendCue(Target, EDLEnemyCue::AlarmRaised);
			}
			if (Profile.CallsForHelp && AssistHopsLeft > 0)
			{
				Director->BroadcastAssist(this, Target, AssistHopsLeft - 1);
			}
		}
		NextAssistPulse = Now + UDLEnemyAISettings::Get()->AssistPulse_s;
	}

	SelectTarget();
}

void UDLEnemyBrainComponent::AddThreat(AActor* Source, float Amount)
{
	if (!IsValid(Source) || AIState == EDLEnemyAIState::Dead || AIState == EDLEnemyAIState::Evading)
	{
		return;
	}
	for (FDLThreatEntry& Entry : Threat)
	{
		if (Entry.Actor.Get() == Source)
		{
			Entry.Threat += Amount;
			return;
		}
	}
	FDLThreatEntry& Entry = Threat.AddDefaulted_GetRef();
	Entry.Actor = Source;
	Entry.Threat = Amount;
	Entry.LastHitLandedTime = GetWorld()->GetTimeSeconds();
}

void UDLEnemyBrainComponent::NotifyHitLanded(AActor* Victim)
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (FDLThreatEntry& Entry : Threat)
	{
		if (Entry.Actor.Get() == Victim)
		{
			Entry.LastHitLandedTime = Now;
			return;
		}
	}
}

void UDLEnemyBrainComponent::NotifyDamagedBy(AActor* Instigator, float Amount)
{
	if (AIState == EDLEnemyAIState::Dead || AIState == EDLEnemyAIState::Evading)
	{
		return;
	}
	// Damage from a controller or a projectile: credit the pawn behind it.
	if (const AController* C = Cast<AController>(Instigator))
	{
		Instigator = C->GetPawn();
	}
	if (!IsValid(Instigator))
	{
		return;
	}
	LastDamager = Instigator;
	AddThreat(Instigator, FMath::Max(Amount, 1.f));
	if (AIState != EDLEnemyAIState::Combat && AIState != EDLEnemyAIState::Alert)
	{
		Engage(Instigator, EDLAggroReason::Damaged);   // Passive and Neutral fight back
	}
}

void UDLEnemyBrainComponent::SelectTarget()
{
	const float Ratio = UDLEnemyAISettings::Get()->TargetSwitchThreatRatio;
	const FDLThreatEntry* Best = nullptr;
	const FDLThreatEntry* Current = nullptr;
	for (const FDLThreatEntry& Entry : Threat)
	{
		if (!Entry.Actor.IsValid())
		{
			continue;
		}
		if (!Best || Entry.Threat > Best->Threat)
		{
			Best = &Entry;
		}
		if (Entry.Actor.Get() == CurrentTarget)
		{
			Current = &Entry;
		}
	}
	AActor* NewTarget = CurrentTarget;
	if (!Current)
	{
		NewTarget = Best ? Best->Actor.Get() : nullptr;
	}
	else if (Best && Best != Current && Best->Threat > Current->Threat * Ratio)
	{
		NewTarget = Best->Actor.Get();
	}
	if (NewTarget != CurrentTarget)
	{
		if (Director.IsValid()) { Director->ReleaseAttackToken(this); }
		CurrentTarget = NewTarget;
		SendStateTreeEvent(DLEnemyTags::Event_TargetChanged);
		OnVisualsChanged.Broadcast(this);
	}
}

void UDLEnemyBrainComponent::DropTarget(AActor* Actor, bool bLeash)
{
	Threat.RemoveAll([Actor](const FDLThreatEntry& E) { return E.Actor.Get() == Actor || !E.Actor.IsValid(); });
	if (bLeash && Actor)
	{
		SendCue(Actor, EDLEnemyCue::LeashBroken);
	}
	if (Actor == CurrentTarget)
	{
		if (Director.IsValid()) { Director->ReleaseAttackToken(this); }
		CurrentTarget = nullptr;
	}
}

void UDLEnemyBrainComponent::CombatUpdate(double Now)
{
	const double Dt = Now - LastCombatUpdate;
	LastCombatUpdate = Now;

	if (AIState == EDLEnemyAIState::Alert && Now >= AlertEndTime)
	{
		SetAIState(EDLEnemyAIState::Combat);
		SendStateTreeEvent(DLEnemyTags::Event_EnterCombat);
	}
	if (AIState != EDLEnemyAIState::Combat && AIState != EDLEnemyAIState::Alert)
	{
		return;
	}

	const FVector MyLoc = GetOwner()->GetActorLocation();
	if (Profile.HardLeash_m > 0.f && FVector::DistSquared(MyLoc, SpawnInit.HomeLocation) > FMath::Square(Profile.HardLeash_m * 100.f))
	{
		for (const FDLThreatEntry& Entry : Threat) { if (Entry.Actor.IsValid()) { SendCue(Entry.Actor.Get(), EDLEnemyCue::LeashBroken); } }
		StartEvade();
		return;
	}

	// While the target is in reach the enemy is fighting, not chasing: the leash clock pauses.
	const float ReachCm = (GetMaxAbilityRange_m() + 1.5f) * 100.f;
	const float LoseSightCm = Profile.LoseSight_m * 100.f;
	const float Grace = UDLEnemyAISettings::Get()->LoseSightGrace_s;

	TArray<AActor*, TInlineAllocator<4>> ToDrop;
	TArray<AActor*, TInlineAllocator<4>> ToLeash;
	for (FDLThreatEntry& Entry : Threat)
	{
		AActor* Actor = Entry.Actor.Get();
		if (!Actor || IsActorDead(Actor))
		{
			ToDrop.Add(Actor);
			continue;
		}
		const float DistSq = FVector::DistSquared(MyLoc, Actor->GetActorLocation());
		if (DistSq <= FMath::Square(ReachCm))
		{
			Entry.LastHitLandedTime += Dt;
		}
		if (Profile.LeashNoHit_s > 0.f && Now - Entry.LastHitLandedTime > Profile.LeashNoHit_s)
		{
			ToLeash.Add(Actor);
			continue;
		}
		if (LoseSightCm > 0.f && DistSq > FMath::Square(LoseSightCm))
		{
			if (Entry.OutOfRangeSince <= 0.0) { Entry.OutOfRangeSince = Now; }
			else if (Now - Entry.OutOfRangeSince > Grace) { ToLeash.Add(Actor); }
		}
		else
		{
			Entry.OutOfRangeSince = 0.0;
		}
	}
	for (AActor* A : ToDrop) { DropTarget(A, false); }
	for (AActor* A : ToLeash) { DropTarget(A, true); }

	if (Threat.IsEmpty())
	{
		StartEvade();
		return;
	}
	SelectTarget();

	if (Profile.CallsForHelp && AssistHopsLeft > 0 && Now >= NextAssistPulse && Director.IsValid() && CurrentTarget)
	{
		Director->BroadcastAssist(this, CurrentTarget, AssistHopsLeft - 1);
		NextAssistPulse = Now + UDLEnemyAISettings::Get()->AssistPulse_s;
	}
}

// ---------------------------------------------------------------------------------------------
// Assist
// ---------------------------------------------------------------------------------------------

bool UDLEnemyBrainComponent::CanAnswerAssist() const
{
	return AIState == EDLEnemyAIState::Idle
		&& Profile.AnswersAssist
		&& Disposition != EDLEnemyDisposition::Passive;
}

void UDLEnemyBrainComponent::QueueAssist(AActor* Target, int32 HopsLeft, double JoinTime)
{
	for (const FQueuedAssist& Q : QueuedAssists)
	{
		if (Q.Target.Get() == Target) { return; }
	}
	QueuedAssists.Add({ Target, HopsLeft, JoinTime });
	SendCue(Target, EDLEnemyCue::AssistJoining);   // warning goes out at the start of the reaction delay
}

void UDLEnemyBrainComponent::ProcessQueuedAssist(double Now)
{
	for (int32 i = QueuedAssists.Num() - 1; i >= 0; --i)
	{
		if (QueuedAssists[i].JoinTime > Now)
		{
			continue;
		}
		const FQueuedAssist Q = QueuedAssists[i];
		QueuedAssists.RemoveAtSwap(i);
		if (AActor* Target = Q.Target.Get(); Target && (CanAnswerAssist() || AIState == EDLEnemyAIState::Combat))
		{
			Engage(Target, EDLAggroReason::Assist, Q.Hops);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Evade, reveal, death
// ---------------------------------------------------------------------------------------------

void UDLEnemyBrainComponent::StartEvade()
{
	if (AIState == EDLEnemyAIState::Dead || AIState == EDLEnemyAIState::Evading)
	{
		return;
	}
	if (Director.IsValid()) { Director->ReleaseAttackToken(this); }
	Threat.Reset();
	QueuedAssists.Reset();
	CurrentTarget = nullptr;
	AssistHopsLeft = 0;
	SetAIState(EDLEnemyAIState::Evading);
	EvadeStartTime = GetWorld()->GetTimeSeconds();
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		ASC->CancelAllAbilities();
		ASC->AddLooseGameplayTag(DLEnemyTags::State_Evading);
	}
	ApplyMoveSpeed();
	SendStateTreeEvent(DLEnemyTags::Event_Evade);
	OnVisualsChanged.Broadcast(this);
}

void UDLEnemyBrainComponent::FinishEvade()
{
	if (AIState != EDLEnemyAIState::Evading)
	{
		return;
	}
	const UDLEnemyAISettings* Settings = UDLEnemyAISettings::Get();
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		const FGameplayAttribute HealthAttr = Settings->GetHealthAttribute();
		const FGameplayAttribute MaxHealthAttr = Settings->GetMaxHealthAttribute();
		if (HealthAttr.IsValid() && MaxHealthAttr.IsValid() && ASC->HasAttributeSetForAttribute(HealthAttr))
		{
			ASC->SetNumericAttributeBase(HealthAttr, ASC->GetNumericAttribute(MaxHealthAttr));
		}
		ASC->RemoveLooseGameplayTag(DLEnemyTags::State_Evading);
		if (Profile.StartsHidden)
		{
			bHiddenAmbush = true;
			ASC->AddLooseGameplayTag(DLEnemyTags::State_Hidden);
		}
	}
	SetAIState(EDLEnemyAIState::Idle);
	ApplyMoveSpeed();
	GetOwner()->SetActorRotation(SpawnInit.HomeRotation);
	SendStateTreeEvent(DLEnemyTags::Event_EvadeDone);
	OnVisualsChanged.Broadcast(this);
}

void UDLEnemyBrainComponent::Reveal()
{
	if (!bHiddenAmbush)
	{
		return;
	}
	bHiddenAmbush = false;
	if (UAbilitySystemComponent* ASC = GetASC())
	{
		ASC->RemoveLooseGameplayTag(DLEnemyTags::State_Hidden);
	}
	SendStateTreeEvent(DLEnemyTags::Event_Revealed);
	OnVisualsChanged.Broadcast(this);
}

void UDLEnemyBrainComponent::HandleDeath(AActor* Killer)
{
	if (AIState == EDLEnemyAIState::Dead)
	{
		return;
	}
	if (Director.IsValid()) { Director->ReleaseAttackToken(this); }
	Threat.Reset();
	QueuedAssists.Reset();
	CurrentTarget = nullptr;
	SetAIState(EDLEnemyAIState::Dead);
	SendStateTreeEvent(DLEnemyTags::Event_Died);
	OnDied.Broadcast(this, Killer);
	OnVisualsChanged.Broadcast(this);

	// Quest and social kill credit for pack pawns. A prototype ADLEnemyCharacter reports its own kill from
	// ADLEnemyCharacter::HandleDeath (with its real killer), so skip it here to avoid counting the kill twice.
	if (GetOwner() && GetOwner()->HasAuthority() && !GetOwner()->IsA<ADLEnemyCharacter>())
	{
		UDLQuestEvents::ReportEnemyKilled(this, Killer);
		UDLSocialEvents::ReportEnemyKilled(this, Killer);

		// Kill loot for pack pawns, the same single roll an ADLEnemyCharacter makes in its own HandleDeath (gear split by
		// rarity, gold, materials, personal bonus, the named monster's unique item from SpawnInit).
		if (UDLLootDistributionSubsystem* LootDist = GetWorld() ? GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>() : nullptr)
		{
			LootDist->DistributeEnemyKill(UDLQuestEvents::ResolveHero(Killer), GetOwner()->GetActorLocation(), SpawnInit, FText::FromString(SpawnInit.DisplayName), nullptr, GetOwner());
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Night
// ---------------------------------------------------------------------------------------------

void UDLEnemyBrainComponent::ApplyNight(const FNightModifiersRow* Rule, float ExtraMult)
{
	UAbilitySystemComponent* ASC = GetASC();
	if (ASC && NightEffectHandle.IsValid())
	{
		ASC->RemoveActiveGameplayEffect(NightEffectHandle);
		NightEffectHandle.Invalidate();
	}
	const bool bWasEnraged = bEnraged;
	if (bEnraged && ASC) { ASC->RemoveLooseGameplayTag(DLEnemyTags::State_Enraged); }
	bEnraged = false;
	NightMoveMult = 1.f;
	LoadProfile(BaseProfileName);   // undo a night ForceAggro swap

	if (Rule && !Rule->AffectedTags.IsEmpty())
	{
		FGameplayTagContainer Affected;
		TArray<FString> Parts;
		Rule->AffectedTags.ParseIntoArray(Parts, TEXT(";"));
		for (const FString& P : Parts)
		{
			const FGameplayTag T = FGameplayTag::RequestGameplayTag(FName(*P.TrimStartAndEnd()), false);
			if (T.IsValid()) { Affected.AddTag(T); }
		}

		if (HasFamilyTag(Affected))
		{
			const float DamageMult = Rule->DamageMult * ExtraMult;
			const float HPMult = Rule->HPMult * ExtraMult;
			NightMoveMult = Rule->MoveSpeedMult > 0.f ? Rule->MoveSpeedMult : 1.f;

			if (ASC)
			{
				if (TSubclassOf<UGameplayEffect> NightGE = UDLEnemyAISettings::Get()->NightEmpowerEffect.LoadSynchronous())
				{
					FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(NightGE, Level, ASC->MakeEffectContext());
					if (Spec.IsValid())
					{
						Spec.Data->SetSetByCallerMagnitude(DLEnemyTags::Data_Night_DamageMult, DamageMult);
						Spec.Data->SetSetByCallerMagnitude(DLEnemyTags::Data_Night_HPMult, HPMult);
						Spec.Data->SetSetByCallerMagnitude(DLEnemyTags::Data_Night_MoveSpeedMult, NightMoveMult);
						NightEffectHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
					}
				}
			}

			// Enraged = forced 360 aggro (spirits) or a big damage boost. Red aura on the pawn BP.
			if (!Rule->ForceAggro.IsNone())
			{
				LoadProfile(Rule->ForceAggro);
			}
			bEnraged = !Rule->ForceAggro.IsNone() || DamageMult >= 1.3f;
			if (bEnraged && ASC) { ASC->AddLooseGameplayTag(DLEnemyTags::State_Enraged); }
			if (bEnraged && !bWasEnraged && CurrentTarget)
			{
				SendCue(CurrentTarget, EDLEnemyCue::Enraged);
			}
		}
	}
	ApplyMoveSpeed();
	OnVisualsChanged.Broadcast(this);
}

// ---------------------------------------------------------------------------------------------
// Abilities
// ---------------------------------------------------------------------------------------------

void UDLEnemyBrainComponent::GrantAbilities()
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC || !Director.IsValid())
	{
		return;
	}
	const UDLEnemyAISettings* Settings = UDLEnemyAISettings::Get();
	for (const FName& Id : SpawnInit.Abilities)
	{
		const FDLEnemyAbilityRow* Row = Director->FindAbility(Id);
		if (!Row || Row->Kind == EDLEnemyAbilityKind::Passive)
		{
			continue;
		}
		TSubclassOf<UGameplayAbility> Class = Row->AbilityClass.LoadSynchronous();
		if (!Class)
		{
			if (const TSoftClassPtr<UGameplayAbility>* Fallback = Settings->FallbackAbilities.Find(Row->Kind))
			{
				Class = Fallback->LoadSynchronous();
			}
		}
		if (Class)
		{
			AbilityHandles.Add(Id, ASC->GiveAbility(FGameplayAbilitySpec(Class, Level, INDEX_NONE, GetOwner())));
		}
	}
}

const FDLEnemyAbilityRow* UDLEnemyBrainComponent::FindAbilityRow(FName AbilityId) const
{
	return Director.IsValid() ? Director->FindAbility(AbilityId) : nullptr;
}

float UDLEnemyBrainComponent::GetMaxAbilityRange_m() const
{
	float Range = Archetype.PreferredRange_m;
	for (const TPair<FName, FGameplayAbilitySpecHandle>& Pair : AbilityHandles)
	{
		if (const FDLEnemyAbilityRow* Row = FindAbilityRow(Pair.Key))
		{
			if (Row->Kind == EDLEnemyAbilityKind::Melee || Row->Kind == EDLEnemyAbilityKind::Ranged || Row->Kind == EDLEnemyAbilityKind::AoE)
			{
				Range = FMath::Max(Range, Row->MaxRange_m);
			}
		}
	}
	return Range;
}

FName UDLEnemyBrainComponent::PickAbility(float DistanceToTarget_m) const
{
	const double Now = GetWorld()->GetTimeSeconds();
	const float HP = GetHealthFraction();
	TArray<TPair<FName, float>, TInlineAllocator<8>> Candidates;
	float Total = 0.f;
	for (const TPair<FName, FGameplayAbilitySpecHandle>& Pair : AbilityHandles)
	{
		const FDLEnemyAbilityRow* Row = FindAbilityRow(Pair.Key);
		if (!Row || DistanceToTarget_m < Row->MinRange_m || DistanceToTarget_m > Row->MaxRange_m || HP > Row->UseBelowHPFrac)
		{
			continue;
		}
		if (const double* Ready = AbilityReadyTime.Find(Pair.Key); Ready && *Ready > Now)
		{
			continue;
		}
		Candidates.Add({ Pair.Key, Row->Weight });
		Total += Row->Weight;
	}
	if (Candidates.IsEmpty() || Total <= 0.f)
	{
		return NAME_None;
	}
	float Roll = FMath::FRand() * Total;
	for (const TPair<FName, float>& C : Candidates)
	{
		Roll -= C.Value;
		if (Roll <= 0.f) { return C.Key; }
	}
	return Candidates.Last().Key;
}

bool UDLEnemyBrainComponent::TryActivateAbility(FName AbilityId)
{
	UAbilitySystemComponent* ASC = GetASC();
	const FGameplayAbilitySpecHandle* Handle = AbilityHandles.Find(AbilityId);
	if (!ASC || !Handle)
	{
		return false;
	}
	// Hard crowd control (Status.Stun/Freeze/Knockup/Charm/Fear from pack skills): no ability starts, whatever its class.
	if (DLAbilityTags::HasHardControl(ASC))
	{
		return false;
	}
	const FName Previous = CurrentAbility;
	CurrentAbility = AbilityId;   // set first: the generic GA reads it in ActivateAbility
	if (!ASC->TryActivateAbility(*Handle))
	{
		CurrentAbility = Previous;
		return false;
	}
	const FDLEnemyAbilityRow* Row = FindAbilityRow(AbilityId);
	const float Interval = FMath::Max(SpawnInit.AttackInterval_s, 0.f);
	AbilityReadyTime.Add(AbilityId, GetWorld()->GetTimeSeconds() + FMath::Max(Row ? Row->Cooldown_s : 0.f, Interval));
	return true;
}

bool UDLEnemyBrainComponent::IsAbilityActive(FName AbilityId) const
{
	const UAbilitySystemComponent* ASC = GetASC();
	const FGameplayAbilitySpecHandle* Handle = AbilityHandles.Find(AbilityId);
	if (!ASC || !Handle)
	{
		return false;
	}
	const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(*Handle);
	return Spec && Spec->IsActive();
}

// ---------------------------------------------------------------------------------------------
// enemy_ai_fix: native attacks (no GA assets) and the evade watchdog
// ---------------------------------------------------------------------------------------------

FName UDLEnemyBrainComponent::PickNativeAbility(float DistanceToTarget_m, float MeleeReach_m, bool bCanShoot, bool bCanMove) const
{
	const double Now = GetWorld()->GetTimeSeconds();
	const float HP = GetHealthFraction();
	TArray<TPair<FName, float>, TInlineAllocator<8>> Candidates;
	float Total = 0.f;
	for (const FName& Id : SpawnInit.Abilities)
	{
		if (AbilityHandles.Contains(Id))
		{
			continue;   // a GA plays this one (PickAbility)
		}
		const FDLEnemyAbilityRow* Row = FindAbilityRow(Id);
		if (!Row || Row->Weight <= 0.f || HP > Row->UseBelowHPFrac)
		{
			continue;
		}
		if (DistanceToTarget_m < Row->MinRange_m || DistanceToTarget_m > Row->MaxRange_m)
		{
			continue;
		}
		bool bPlayable = false;
		switch (Row->Kind)
		{
		case EDLEnemyAbilityKind::Melee:
			bPlayable = DistanceToTarget_m <= MeleeReach_m + 0.3f;
			break;
		case EDLEnemyAbilityKind::Charge:
			// v2: a real lunge from the row's range (4-12 m); already in reach it is a hard swing.
			bPlayable = bCanMove || DistanceToTarget_m <= MeleeReach_m + 0.3f;
			break;
		case EDLEnemyAbilityKind::Ranged:
			bPlayable = bCanShoot;
			break;
		case EDLEnemyAbilityKind::AoE:
			bPlayable = DistanceToTarget_m <= FMath::Max(MeleeReach_m + 0.3f, FMath::Min(Row->MaxRange_m, 14.f));
			break;
		case EDLEnemyAbilityKind::Control:
		case EDLEnemyAbilityKind::Buff:
			bPlayable = true;   // row range already checked above
			break;
		case EDLEnemyAbilityKind::Summon:
			bPlayable = !bSummonedAdd && NumLiveSummons() < GetSummonCap();
			break;
		case EDLEnemyAbilityKind::Movement:
			bPlayable = bCanMove;
			break;
		default:
			break;   // Passive: an aura or trait, never "used"
		}
		if (!bPlayable)
		{
			continue;
		}
		if (const double* Ready = AbilityReadyTime.Find(Id); Ready && *Ready > Now)
		{
			continue;
		}
		Candidates.Add({ Id, Row->Weight });
		Total += Row->Weight;
	}
	if (Candidates.IsEmpty() || Total <= 0.f)
	{
		return NAME_None;
	}
	float Roll = FMath::FRand() * Total;
	for (const TPair<FName, float>& C : Candidates)
	{
		Roll -= C.Value;
		if (Roll <= 0.f) { return C.Key; }
	}
	return Candidates.Last().Key;
}

void UDLEnemyBrainComponent::NoteNativeAbilityUsed(FName AbilityId)
{
	CurrentAbility = AbilityId;
	if (AbilityId.IsNone())
	{
		return;
	}
	const FDLEnemyAbilityRow* Row = FindAbilityRow(AbilityId);
	const float Interval = FMath::Max(SpawnInit.AttackInterval_s, 0.f);
	// A row with no cooldown still waits one telegraph + recovery, so one strong row does not repeat back to back.
	const float Cooldown = FMath::Max3(Row ? Row->Cooldown_s : 0.f, Interval, (Row ? Row->Telegraph_s : 0.5f) + 1.f);
	AbilityReadyTime.Add(AbilityId, GetWorld()->GetTimeSeconds() + Cooldown);
}

void UDLEnemyBrainComponent::CheckEvadeWatchdog(double Now)
{
	if (AIState != EDLEnemyAIState::Evading || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	const float Limit = UDLEnemyAISettings::Get()->EvadeWatchdog_s;
	if (Limit <= 0.f || Now - EvadeStartTime < Limit)
	{
		return;
	}
	// Nothing brought it home (no driver, stuck behind a wall): teleport, heal and drop the immunity. Without this a
	// leashed enemy stayed "Immune" for good.
	if (APawn* Pawn = GetPawn())
	{
		if (AController* C = Pawn->GetController()) { C->StopMovement(); }
		Pawn->TeleportTo(SpawnInit.HomeLocation, SpawnInit.HomeRotation);
	}
	FinishEvade();
}

// ---------------------------------------------------------------------------------------------
// enemy_ai_fix v2: summoned adds
// ---------------------------------------------------------------------------------------------

int32 UDLEnemyBrainComponent::NumLiveSummons() const
{
	SummonedAdds.RemoveAll([](const TWeakObjectPtr<APawn>& P)
	{
		const ADLEnemyCharacter* E = Cast<ADLEnemyCharacter>(P.Get());
		return !P.IsValid() || (E && E->IsDead());
	});
	return SummonedAdds.Num();
}

int32 UDLEnemyBrainComponent::GetSummonCap() const
{
	switch (SpawnInit.Rank)
	{
	case EDLEnemyRank::Boss:  return 6;
	case EDLEnemyRank::Elite:
	case EDLEnemyRank::Named: return 4;
	default:                  return 2;
	}
}

void UDLEnemyBrainComponent::DespawnSummons()
{
	for (const TWeakObjectPtr<APawn>& P : SummonedAdds)
	{
		if (APawn* Add = P.Get())
		{
			Add->SetLifeSpan(0.2f);   // after this frame's death handling, never inside it
		}
	}
	SummonedAdds.Reset();
}
