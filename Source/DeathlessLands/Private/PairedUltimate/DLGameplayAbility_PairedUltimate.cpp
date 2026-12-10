#include "PairedUltimate/DLGameplayAbility_PairedUltimate.h"
#include "PairedUltimate/DLPairedSettings.h"
#include "PairedUltimate/DLPairedLibrary.h"
#include "PairedUltimate/DLPairedScene.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAbilityEffects.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLSkillAreaActor.h"
#include "Abilities/DLSkillCombat.h"
#include "Abilities/DLSkillComponent.h"
#include "AbilitySystemComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

TMap<FString, FName> UDLGameplayAbility_PairedUltimate::LastSceneByPair;

UDLGameplayAbility_PairedUltimate::UDLGameplayAbility_PairedUltimate()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	NetSecurityPolicy = EGameplayAbilityNetSecurityPolicy::ServerOnly; // clients can never start it directly
	FGameplayTagContainer Tags;
	Tags.AddTag(DLAbilityTags::Ability_Ultimate);
	Tags.AddTag(DLAbilityTags::Ability_PairedUltimate);
	SetAssetTags(Tags); // UE 5.5+; older: AbilityTags = Tags;
	ActivationOwnedTags.AddTag(DLPairedTags::State_Paired);
}

bool UDLGameplayAbility_PairedUltimate::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags)) { return false; }
	const UDLPairedUltimateComponent* Paired = UDLPairedUltimateComponent::FindFor(ActorInfo->OwnerActor.Get());
	// Only the consent flow can start it: there must be an accepted partner, still valid.
	return Paired && Paired->GetAcceptedPartner() && Paired->ValidatePair(Paired->GetAcceptedPartner(), /*bCheckMeter*/ true);
}

void UDLGameplayAbility_PairedUltimate::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	UDLPairedUltimateComponent* Paired = UDLPairedUltimateComponent::FindFor(ActorInfo->OwnerActor.Get());
	UDLSkillComponent* Skills = UDLSkillComponent::FindFor(ActorInfo->OwnerActor.Get());
	Me = Cast<APawn>(ActorInfo->AvatarActor.Get());
	PartnerPS = Paired ? Paired->GetAcceptedPartner() : nullptr;
	Partner = PartnerPS.IsValid() ? PartnerPS->GetPawn() : nullptr;
	bBurstDone = false;
	bEnding = false;
	if (!Me.IsValid() || !Partner.IsValid() || !Skills || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	// Meter: the initiator always pays; the partner only if the project setting says so.
	const FName PairedSkill = UDLAbilitySettings::Get()->PairedUltimateSkill;
	Skills->ConsumeCharge(PairedSkill, UDLSkillComponent::UltimateInput, 0.f, 1);
	if (S->bPartnerSpendsMeter)
	{
		if (UDLSkillComponent* PSkills = UDLSkillComponent::FindFor(PartnerPS.Get())) { PSkills->ConsumeCharge(PairedSkill, UDLSkillComponent::UltimateInput, 0.f, 1); }
	}

	// Combo from the two ultimate themes; scene from bodies, touch limits and free ground.
	const FDLPairedComboRow* Combo = UDLPairedLibrary::FindCombo(Me.Get(), UDLPairedLibrary::GetUltimateTheme(Me->GetPlayerState()),
		UDLPairedLibrary::GetUltimateTheme(PartnerPS.Get()), &ComboRow);
	const UDLPairedUltimateComponent* OtherPaired = UDLPairedUltimateComponent::FindFor(PartnerPS.Get());
	const EDLTouchLevel Touch = static_cast<EDLTouchLevel>(FMath::Min(
		static_cast<uint8>(Paired->GetPrefs().MaxTouch), static_cast<uint8>(OtherPaired ? OtherPaired->GetPrefs().MaxTouch : EDLTouchLevel::Sweet)));
	const FString PairKey = UDLPairedUltimateComponent::HeroKey(Me->GetPlayerState()) + TEXT("+") + UDLPairedUltimateComponent::HeroKey(PartnerPS.Get());
	FRandomStream Rng(FMath::Rand());
	bool bSwap = false;
	SceneRow = UDLPairedLibrary::PickScene(Me.Get(), Me.Get(), Partner.Get(), Touch, LastSceneByPair.FindRef(PairKey), Rng, bSwap);
	LastSceneByPair.Add(PairKey, SceneRow);
	const FDLPairedSceneRow* Row = UDLPairedLibrary::FindScene(SceneRow);
	if (!Row || !Combo)
	{
		UE_LOG(LogDLPaired, Warning, TEXT("Paired ultimate: missing scene (%s) or combo (%s) row."), *SceneRow.ToString(), *ComboRow.ToString());
		if (Paired) { Paired->NotifySceneFinished(PartnerPS.Get(), false); }
		Skills->AddUltimateCharge(100.f); // full refund, nothing happened (AddUltimateCharge takes percent; clamped to a full meter)
		EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
		return;
	}

	APawn* Lead = bSwap ? Partner.Get() : Me.Get();
	APawn* Follow = bSwap ? Me.Get() : Partner.Get();

	// Both entwined: damage reduction + CC immune + skills locked, and watch for death / downed to abort.
	ApplyEntwined(UDLSkillCombat::GetASC(Me.Get()), true);
	ApplyEntwined(UDLSkillCombat::GetASC(Partner.Get()), true);
	for (APawn* P : { Me.Get(), Partner.Get() })
	{
		if (UAbilitySystemComponent* ASC = UDLSkillCombat::GetASC(P))
		{
			for (const TCHAR* TagName : { TEXT("State.Downed"), TEXT("State.Dead") })
			{
				const FGameplayTag T = FGameplayTag::RequestGameplayTag(TagName, false);
				if (!T.IsValid()) { continue; }
				FDelegateHandle H = ASC->RegisterGameplayTagEvent(T, EGameplayTagEventType::NewOrRemoved).AddUObject(this, &UDLGameplayAbility_PairedUltimate::OnLifeTagChanged);
				TagWatches.Add({ ASC, H });
			}
		}
	}

	// Scene actor (presentation everywhere).
	FDLPairedSceneSpec Spec;
	Spec.Lead = Lead;
	Spec.Follow = Follow;
	Spec.SceneRow = SceneRow;
	Spec.ComboRow = ComboRow;
	const FTransform Origin = UDLPairedLibrary::ComputeOrigin(Lead, Follow, *Row);
	Spec.OriginLocation = Origin.GetLocation();
	Spec.OriginYaw = Origin.Rotator().Yaw;
	Spec.SweetFallbackRow = S->FallbackScene;
	const AGameStateBase* GS = GetWorld()->GetGameState();
	Spec.StartServerTime = GS ? GS->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	Center = Origin.TransformPosition(FVector(Row->FollowOffsetCm * 0.5f, 0.f, 0.f));

	TSubclassOf<ADLPairedScene> SceneClass = S->SceneClass.IsNull() ? ADLPairedScene::StaticClass() : S->SceneClass.LoadSynchronous();
	if (!SceneClass) { SceneClass = ADLPairedScene::StaticClass(); }
	if (ADLPairedScene* NewScene = GetWorld()->SpawnActorDeferred<ADLPairedScene>(SceneClass, Origin, Me.Get(), Me.Get()))
	{
		NewScene->InitScene(Spec);
		NewScene->FinishSpawning(Origin);
		Scene = NewScene;
	}

	ShoveEnemies(Center);
	FDLSkillParams CueParams;
	CueParams.Skill = PairedSkill;
	CueParams.Element = Combo->Element;
	UDLSkillCombat::ExecuteCue(UDLSkillCombat::GetASC(Me.Get()), DLPairedTags::GameplayCue_Paired_Start, CueParams, Center);

	GetWorld()->GetTimerManager().SetTimer(ImpactTimer, this, &UDLGameplayAbility_PairedUltimate::OnImpact, FMath::Max(0.1f, Row->ImpactTimeSec), false);
	GetWorld()->GetTimerManager().SetTimer(EndTimer, this, &UDLGameplayAbility_PairedUltimate::OnSceneEnd, FMath::Max(Row->ImpactTimeSec + 0.05f, Row->DurationSec), false);
}

void UDLGameplayAbility_PairedUltimate::OnImpact()
{
	if (bBurstDone || bEnding) { return; }
	// A hero left (disconnect) before the burst: abort = 50% refund, no cooldowns (README 5), not a finished scene.
	if (!Me.IsValid() || !Partner.IsValid()) { Abort(); return; }
	bBurstDone = true;
	const FDLPairedComboRow* Combo = nullptr;
	if (const UDLPairedSettings* S = UDLPairedSettings::Get(); !S->ComboTable.IsNull())
	{
		if (UDataTable* T = S->ComboTable.LoadSynchronous()) { Combo = T->FindRow<FDLPairedComboRow>(ComboRow, TEXT("Paired"), false); }
	}
	if (!Combo || !Me.IsValid() || !Partner.IsValid()) { return; }
	DeliverCombo(*Combo, Center);
}

void UDLGameplayAbility_PairedUltimate::DeliverCombo(const FDLPairedComboRow& Combo, const FVector& InCenter)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	APawn* A = Me.Get();
	APawn* B = Partner.Get();
	const bool bHandled = K2_DeliverCombo(ComboRow, InCenter, A, B);

	if (!bHandled)
	{
		switch (Combo.Delivery)
		{
		case EDLPairedDelivery::GroundZone:
		{
			TSubclassOf<ADLSkillAreaActor> Class = UDLAbilitySettings::Get()->DefaultAreaClass.LoadSynchronous();
			if (!Class) { Class = ADLSkillAreaActor::StaticClass(); }
			for (APawn* Src : { A, B })
			{
				FDLSkillHitContext Ctx;
				Ctx.SourceASC = UDLSkillCombat::GetASC(Src);
				Ctx.SourceAvatar = Src;
				Ctx.Origin = InCenter;
				Ctx.Params.Skill = UDLAbilitySettings::Get()->PairedUltimateSkill;
				Ctx.Params.Element = Combo.Element;
				Ctx.Params.Kind = EDLSkillKind::GroundAoE;
				// Per tick, per hero: total / 2 / ticks.
				Ctx.Params.WeaponDamagePct = Combo.WeaponDamagePctTotal * 0.5f / FMath::Max(1, Combo.Ticks);
				Ctx.Params.RadiusCm = Combo.RadiusCm;
				if (!Combo.Status1.IsNone()) { Ctx.Params.Statuses.Add(Combo.Status1, Combo.Status1Chance); }
				if (!Combo.Status2.IsNone()) { Ctx.Params.Statuses.Add(Combo.Status2, Combo.Status2Chance); }
				const FTransform T(FRotator::ZeroRotator, InCenter);
				if (ADLSkillAreaActor* Area = GetWorld()->SpawnActorDeferred<ADLSkillAreaActor>(Class, T, Src, Src))
				{
					Area->InitArea(Ctx, Combo.RadiusCm, FMath::Max(1.f, Combo.DurationSec), FMath::Max(1, Combo.Ticks), false, nullptr);
					Area->FinishSpawning(T);
				}
			}
			break;
		}
		case EDLPairedDelivery::Pull:
			HitFrom(A, Combo, InCenter, 0.5f, true);
			HitFrom(B, Combo, InCenter, 0.5f, false);
			break;
		case EDLPairedDelivery::Barrier:
		case EDLPairedDelivery::Shards:
		case EDLPairedDelivery::Summon:
			if (UClass* Cls = Combo.SpawnClass.IsNull() ? nullptr : Combo.SpawnClass.LoadSynchronous())
			{
				FActorSpawnParameters P;
				P.Owner = A;
				P.Instigator = A;
				P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
				GetWorld()->SpawnActor<AActor>(Cls, FTransform(FRotator(0.f, A->GetActorRotation().Yaw, 0.f), InCenter), P);
				// The spawned BP deals its own damage; the burst still hits at 40% so it always feels like an explosion.
				HitFrom(A, Combo, InCenter, 0.2f, true);
				HitFrom(B, Combo, InCenter, 0.2f, false);
				break;
			}
			// No BP yet (path empty or the asset does not load): plain nova with the full numbers.
			[[fallthrough]];
		case EDLPairedDelivery::Nova:
		default:
			HitFrom(A, Combo, InCenter, 0.5f, true);
			HitFrom(B, Combo, InCenter, 0.5f, false);
			break;
		}
	}

	ApplyBuffs(Combo, A, A);
	ApplyBuffs(Combo, A, B);
	if (UDLPairedUltimateComponent* Paired = UDLPairedUltimateComponent::FindFor(A))
	{
		Paired->StartHeartLink(PartnerPS.Get(), S->HeartboundSec);
	}

	FDLSkillParams CueParams;
	CueParams.Skill = UDLAbilitySettings::Get()->PairedUltimateSkill;
	CueParams.Element = Combo.Element;
	CueParams.RadiusCm = Combo.RadiusCm;
	CueParams.VisualScale = FMath::Max(1.f, Combo.RadiusCm / 600.f);
	UAbilitySystemComponent* ASC = UDLSkillCombat::GetASC(A);
	UDLSkillCombat::ExecuteCue(ASC, DLPairedTags::GameplayCue_Paired_Burst, CueParams, InCenter, FVector::UpVector, nullptr, CueParams.VisualScale);
	UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Area, CueParams, InCenter, FVector::UpVector, nullptr, CueParams.VisualScale); // element VFX slot
}

void UDLGameplayAbility_PairedUltimate::HitFrom(APawn* Source, const FDLPairedComboRow& Combo, const FVector& InCenter, float DamageShare, bool bDisplace)
{
	if (!Source) { return; }
	FDLSkillHitContext Ctx;
	Ctx.SourceASC = UDLSkillCombat::GetASC(Source);
	Ctx.SourceAvatar = Source;
	Ctx.Origin = InCenter;
	Ctx.Params.Skill = UDLAbilitySettings::Get()->PairedUltimateSkill; // DPS meter: Ability.Ultimate.PairedUltimate
	Ctx.Params.Element = Combo.Element;
	Ctx.Params.Kind = EDLSkillKind::Nova;
	Ctx.Params.WeaponDamagePct = Combo.WeaponDamagePctTotal * DamageShare;
	Ctx.Params.RadiusCm = Combo.RadiusCm;
	if (!Combo.Status1.IsNone()) { Ctx.Params.Statuses.Add(Combo.Status1, Combo.Status1Chance); }
	if (!Combo.Status2.IsNone()) { Ctx.Params.Statuses.Add(Combo.Status2, Combo.Status2Chance); }

	TArray<AActor*> Targets;
	UDLSkillCombat::GatherTargets(Source, Source, InCenter, Combo.RadiusCm, Targets);
	for (AActor* T : Targets)
	{
		if (bDisplace)
		{
			if (Combo.Delivery == EDLPairedDelivery::Pull) { UDLSkillCombat::Displace(T, InCenter, FMath::Max(600.f, Combo.KnockbackStrength), 0.f, true); }
			else if (Combo.KnockbackStrength > 0.f || Combo.KnockupStrength > 0.f) { UDLSkillCombat::Displace(T, InCenter, Combo.KnockbackStrength, Combo.KnockupStrength, false); }
		}
		UDLSkillCombat::ApplySkillHit(Ctx, T, T->GetActorLocation());
	}
}

void UDLGameplayAbility_PairedUltimate::ApplyBuffs(const FDLPairedComboRow& Combo, APawn* Source, APawn* Target)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	UAbilitySystemComponent* Src = UDLSkillCombat::GetASC(Source);
	UAbilitySystemComponent* Dst = UDLSkillCombat::GetASC(Target);
	if (!Src || !Dst) { return; }

	auto Apply = [&](TSubclassOf<UGameplayEffect> GE, float Magnitude, float Duration, const FGameplayTag& Granted)
	{
		if (!GE || Magnitude == 0.f || Duration <= 0.f) { return; }
		FGameplayEffectSpecHandle Spec = Src->MakeOutgoingSpec(GE, 1.f, Src->MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Magnitude, Magnitude);
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Duration, Duration);
		Spec.Data->SetDuration(Duration, true);
		if (Granted.IsValid()) { Spec.Data->DynamicGrantedTags.AddTag(Granted); } // HUD buff row
		Src->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), Dst);
	};

	// Heartbound (always).
	Apply(UDLGE_SkillBuff::StaticClass(), S->HeartboundDamagePct, S->HeartboundSec, DLPairedTags::Buff_Paired_Heartbound);
	Apply(UDLGE_AfterCast_Lifesteal::StaticClass(), S->HeartboundLifestealPct, S->HeartboundSec, FGameplayTag());

	// Combo buff.
	static const TMap<FName, UClass*> BuffGE = {
		{ TEXT("AttackSpeedAfterCast"), UDLGE_AfterCast_AttackSpeed::StaticClass() },
		{ TEXT("MoveSpeedAfterCast"), UDLGE_AfterCast_MoveSpeed::StaticClass() },
		{ TEXT("CritAfterCast"), UDLGE_AfterCast_Crit::StaticClass() },
		{ TEXT("TenacityAfterCast"), UDLGE_AfterCast_Tenacity::StaticClass() },
		{ TEXT("DamageReduction"), UDLGE_AfterCast_DamageReduction::StaticClass() },
		{ TEXT("Lifesteal"), UDLGE_AfterCast_Lifesteal::StaticClass() },
		{ TEXT("Damage"), UDLGE_SkillBuff::StaticClass() },
	};
	if (UClass* const* GE = BuffGE.Find(Combo.BuffStat)) { Apply(*GE, Combo.BuffMagnitude, Combo.BuffDurationSec, FGameplayTag()); }

	// Shield / heal as % of the target's max Life.
	const float MaxLife = Dst->GetNumericAttribute(UDLAttributeSet::GetLifeAttribute());
	if (Combo.ShieldPctMaxLife > 0.f) { UDLSkillCombat::ApplyShield(Src, Target, MaxLife * Combo.ShieldPctMaxLife / 100.f); }
	if (Combo.HealPctMaxLife > 0.f) { UDLSkillCombat::ApplyHeal(Src, Target, MaxLife * Combo.HealPctMaxLife / 100.f, FGameplayTagContainer()); }
}

void UDLGameplayAbility_PairedUltimate::ApplyEntwined(UAbilitySystemComponent* ASC, bool bOn)
{
	if (!ASC) { return; }
	static const FGameplayTag Locks[] = { DLPairedTags::State_Paired, DLAbilityTags::State_AnimLocked, DLAbilityTags::State_Unstoppable };
	if (bOn)
	{
		FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UDLGE_AfterCast_DamageReduction::StaticClass(), 1.f, ASC->MakeEffectContext());
		// Magnitude 0: the GE only grants Buff.Paired.Entwined for the duration. The 80% is applied as its own multiplier in
		// DLDamageExecution and ADLCharacterBase::DealDamageTo (through DamageReduction it was clamped to 60 / 50).
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Magnitude, 0.f);
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Duration, 10.f);
		Spec.Data->SetDuration(10.f, true); // removed at the end; 10 s is only a safety cap
		Spec.Data->DynamicGrantedTags.AddTag(DLPairedTags::Buff_Paired_Entwined);
		EntwinedHandles.Add(ASC, ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get()));
		for (const FGameplayTag& T : Locks) { ASC->AddLooseGameplayTag(T, 1, EGameplayTagReplicationState::TagAndCountToAll); }
	}
	else
	{
		// Only undo what this ability added: early exits (commit failed, no scene/combo row) never entwined anyone,
		// and must not strip a partner's own AnimLocked / Unstoppable counts.
		FActiveGameplayEffectHandle* H = EntwinedHandles.Find(ASC);
		if (!H) { return; }
		ASC->RemoveActiveGameplayEffect(*H);
		EntwinedHandles.Remove(ASC);
		for (const FGameplayTag& T : Locks) { ASC->RemoveLooseGameplayTag(T, 1, EGameplayTagReplicationState::TagAndCountToAll); }
	}
}

void UDLGameplayAbility_PairedUltimate::ShoveEnemies(const FVector& InCenter)
{
	const UDLPairedSettings* S = UDLPairedSettings::Get();
	TArray<AActor*> Targets;
	UDLSkillCombat::GatherTargets(Me.Get(), Me.Get(), InCenter, S->StartShoveRadiusCm, Targets);
	for (AActor* T : Targets) { UDLSkillCombat::Displace(T, InCenter, S->StartShoveStrength, 150.f, false); } // bosses: stagger
}

void UDLGameplayAbility_PairedUltimate::OnLifeTagChanged(const FGameplayTag Tag, int32 Count)
{
	if (Count > 0) { Abort(); }
}

void UDLGameplayAbility_PairedUltimate::Abort()
{
	if (bEnding) { return; }
	if (ADLPairedScene* S = Scene.Get()) { S->FinishScene(/*bAborted*/ true); }
	if (UDLPairedUltimateComponent* Paired = UDLPairedUltimateComponent::FindFor(Me.Get()))
	{
		Paired->NotifySceneFinished(PartnerPS.Get(), bBurstDone); // before the burst: 50% refund, no cooldowns
	}
	bEnding = true;
	K2_EndAbility();
}

void UDLGameplayAbility_PairedUltimate::OnSceneEnd()
{
	if (bEnding) { return; }
	if (!bBurstDone)
	{
		OnImpact();
		if (bEnding) { return; } // OnImpact aborted (a hero left)
	}
	if (ADLPairedScene* S = Scene.Get()) { S->FinishScene(false); }
	if (UDLPairedUltimateComponent* Paired = UDLPairedUltimateComponent::FindFor(Me.Get())) { Paired->NotifySceneFinished(PartnerPS.Get(), true); }
	bEnding = true;
	K2_EndAbility();
}

void UDLGameplayAbility_PairedUltimate::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(ImpactTimer);
		W->GetTimerManager().ClearTimer(EndTimer);
	}
	for (const TPair<TWeakObjectPtr<UAbilitySystemComponent>, FDelegateHandle>& W : TagWatches)
	{
		if (UAbilitySystemComponent* ASC = W.Key.Get())
		{
			for (const TCHAR* TagName : { TEXT("State.Downed"), TEXT("State.Dead") })
			{
				const FGameplayTag T = FGameplayTag::RequestGameplayTag(TagName, false);
				if (T.IsValid()) { ASC->RegisterGameplayTagEvent(T, EGameplayTagEventType::NewOrRemoved).Remove(W.Value); }
			}
		}
	}
	TagWatches.Reset();
	ApplyEntwined(UDLSkillCombat::GetASC(Me.Get()), false);
	ApplyEntwined(UDLSkillCombat::GetASC(Partner.Get()), false);
	// Cancelled from outside (e.g. ability system cleared) while the scene runs: abort it too.
	if (!bEnding && Scene.IsValid()) { Scene->FinishScene(true); if (UDLPairedUltimateComponent* P = UDLPairedUltimateComponent::FindFor(Me.Get())) { P->NotifySceneFinished(PartnerPS.Get(), bBurstDone); } }
	bEnding = true;
	Scene.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
