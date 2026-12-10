#include "Abilities/DLSkillCombat.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLCurses.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/DLSkillComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameplayEffect.h"
#include "GenericTeamAgentInterface.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerState.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "CoreSystems/DLCoreTypes.h"
#include "Crafting/DLSupportGemRuntime.h"   // R5: support-gem hit / status hooks
#include "RedUltimates/DLRedUltimateRuntime.h"   // boss_ultimates
#include "Social/DLDuelSubsystem.h"

namespace
{
	// 0 = heroes and their summons, 1 = enemies. Uses IGenericTeamAgentInterface first if the actor has a team.
	int32 TeamOf(const AActor* Actor)
	{
		if (!Actor) { return -1; }
		if (const IGenericTeamAgentInterface* Team = Cast<const IGenericTeamAgentInterface>(Actor))
		{
			const FGenericTeamId Id = Team->GetGenericTeamId();
			if (Id != FGenericTeamId::NoTeam) { return Id.GetId(); }
		}
		for (const AActor* A = Actor; A; A = A->GetOwner())
		{
			if (const APawn* P = Cast<APawn>(A)) { if (P->IsPlayerControlled()) { return 0; } }
			if (Cast<APlayerState>(A) || Cast<APlayerController>(A)) { return 0; }
		}
		return 1;
	}

	TMap<FName, TSubclassOf<UGameplayEffect>>& StatusClassCache()
	{
		static TMap<FName, TSubclassOf<UGameplayEffect>> Cache;
		return Cache;
	}
}

UAbilitySystemComponent* UDLSkillCombat::GetASC(const AActor* Actor)
{
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor);
}

bool UDLSkillCombat::IsHostile(const AActor* A, const AActor* B)
{
	if (!A || !B || A == B) { return false; }
	// Social pack: the two sides of a fighting duel may hit each other with skills and projectiles.
	if (UDLDuelSubsystem::AreDuelOpponents(A, B)) { return true; }
	// Duels (to 1 HP) and other PvP: give both heroes the same "State.Dueling.<id>" handling in your duel code
	// and return true here. Kept simple on purpose (no friendly fire in co-op).
	return TeamOf(A) != TeamOf(B);
}

bool UDLSkillCombat::IsAlive(const AActor* Actor)
{
	const UAbilitySystemComponent* ASC = GetASC(Actor);
	if (!ASC) { return false; }
	if (ASC->HasMatchingGameplayTag(DLTags::State_Dead) || ASC->HasMatchingGameplayTag(DLTags::State_Downed)) { return false; }
	const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();
	return !Set || Set->GetHealth() > 0.f;
}

bool UDLSkillCombat::IsEliteOrBoss(const AActor* Actor)
{
	const UAbilitySystemComponent* ASC = GetASC(Actor);
	return ASC && ASC->HasAnyMatchingGameplayTags(UDLAbilitySettings::Get()->EliteOrBossTags);
}

FGameplayTag UDLSkillCombat::SkillTag(FName Skill)
{
	static TMap<FName, FGameplayTag> Cache;
	if (const FGameplayTag* T = Cache.Find(Skill)) { return *T; }
	const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*(TEXT("Skill.") + Skill.ToString())), false);
	Cache.Add(Skill, Tag);
	return Tag;
}

FGameplayTag UDLSkillCombat::AbilityIdTag(FName Skill)
{
	static TMap<FName, FGameplayTag> Cache;
	if (const FGameplayTag* T = Cache.Find(Skill)) { return *T; }
	FString S = Skill.ToString();
	FString Tag;
	if (S.RemoveFromStart(TEXT("Relic_"))) { Tag = TEXT("Ability.Relic.") + S; }
	else if (S == TEXT("PairedUltimate")) { Tag = TEXT("Ability.Ultimate.PairedUltimate"); }
	else { Tag = TEXT("Ability.Skill.") + S; }
	const FGameplayTag Result = FGameplayTag::RequestGameplayTag(FName(*Tag), false);
	Cache.Add(Skill, Result);
	return Result;
}

FGameplayTag UDLSkillCombat::ActiveTag(FName Skill)
{
	static TMap<FName, FGameplayTag> Cache;
	if (const FGameplayTag* T = Cache.Find(Skill)) { return *T; }
	FString S = Skill.ToString();
	S.RemoveFromStart(TEXT("Relic_"));
	const FGameplayTag Result = FGameplayTag::RequestGameplayTag(FName(*(TEXT("Active.") + S)), false);
	Cache.Add(Skill, Result);
	return Result;
}

FName UDLSkillCombat::SkillFromTags(const FGameplayTagContainer& Tags)
{
	static const FString Prefix = TEXT("Skill.");
	for (const FGameplayTag& T : Tags)
	{
		const FString S = T.ToString();
		if (S.StartsWith(Prefix)) { return FName(*S.RightChop(Prefix.Len())); }
	}
	return NAME_None;
}

// ------------------------------------------------------------------------------------------------ targeting

void UDLSkillCombat::GatherTargets(const UObject* WorldContext, const AActor* Source, const FVector& Center, float Radius,
	TArray<AActor*>& Out, const FVector& Forward, float ConeDeg, bool bAllies)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || Radius <= 0.f) { return; }
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(DLSkillGather), false, Source);
	FCollisionObjectQueryParams Obj;
	Obj.AddObjectTypesToQuery(ECC_Pawn);
	World->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity, Obj, FCollisionShape::MakeSphere(Radius), Q);

	const float CosHalf = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(ConeDeg, 0.f, 360.f) * 0.5f));
	const FVector Fwd2D = Forward.GetSafeNormal2D();
	for (const FOverlapResult& O : Overlaps)
	{
		AActor* A = O.GetActor();
		if (!A || Out.Contains(A) || !IsAlive(A)) { continue; }
		const bool bHostile = IsHostile(Source, A);
		if (bAllies ? bHostile : !bHostile) { continue; }
		if (bAllies && UDLDuelSubsystem::ShouldBlockHelp(Source, A)) { continue; } // social: no outside buffs on a duelist
		if (ConeDeg < 359.f && !Fwd2D.IsNearlyZero())
		{
			const FVector To = (A->GetActorLocation() - Center).GetSafeNormal2D();
			if (FVector::DotProduct(Fwd2D, To) < CosHalf) { continue; }
		}
		Out.Add(A);
	}
	if (bAllies && Source && !Out.Contains(Source) && IsAlive(Source)
		&& FVector::DistSquared(Source->GetActorLocation(), Center) <= FMath::Square(Radius))
	{
		Out.Add(const_cast<AActor*>(Source));
	}
}

void UDLSkillCombat::GatherTargetsAlongLine(const UObject* WorldContext, const AActor* Source, const FVector& Start, const FVector& End,
	float Radius, TArray<AActor*>& Out, TArray<FVector>* OutHitPoints)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World) { return; }
	TArray<FHitResult> Hits;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(DLSkillLine), false, Source);
	FCollisionObjectQueryParams Obj;
	Obj.AddObjectTypesToQuery(ECC_Pawn);
	World->SweepMultiByObjectType(Hits, Start, End, FQuat::Identity, Obj, FCollisionShape::MakeSphere(FMath::Max(10.f, Radius)), Q);
	for (const FHitResult& H : Hits)
	{
		AActor* A = H.GetActor();
		if (!A || Out.Contains(A) || !IsAlive(A) || !IsHostile(Source, A)) { continue; }
		Out.Add(A);
		if (OutHitPoints) { OutHitPoints->Add(H.ImpactPoint); }
	}
}

// ------------------------------------------------------------------------------------------------ effects

void UDLSkillCombat::Displace(AActor* Target, const FVector& From, float Strength, float UpStrength, bool bTowards)
{
	ACharacter* C = Cast<ACharacter>(Target);
	if (!C || IsEliteOrBoss(Target)) { return; }
	if (const UAbilitySystemComponent* ASC = GetASC(Target))
	{
		if (ASC->HasMatchingGameplayTag(DLAbilityTags::State_Unstoppable)) { return; }
	}
	FVector Dir = (C->GetActorLocation() - From).GetSafeNormal2D();
	if (bTowards) { Dir *= -1.f; }
	else { Strength *= DLCurses::GetKnockbackMult(Target); } // Feather Bones: thrown twice as far
	// LaunchCharacter wants a velocity; ~1.6x distance gives roughly the distance on flat ground with default friction.
	C->LaunchCharacter(Dir * Strength * 1.6f + FVector(0, 0, UpStrength), true, UpStrength > 0.f);
}

void UDLSkillCombat::ApplyStatus(const FDLSkillHitContext& Ctx, AActor* Target, FName Status, float ChancePct)
{
	UAbilitySystemComponent* Source = Ctx.SourceASC.Get();
	UAbilitySystemComponent* TargetASC = GetASC(Target);
	if (!Source || !TargetASC || Status.IsNone()) { return; }
	if (ChancePct < 100.f && FMath::FRand() * 100.f >= ChancePct) { return; }

	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(Target);
	const FDLStatusEffectRow* Row = Data ? Data->GetStatus(Status) : nullptr;
	if (!Row) { return; }

	const bool bBoss = IsEliteOrBoss(Target);
	if (Row->bIsControl && TargetASC->HasMatchingGameplayTag(DLAbilityTags::State_Unstoppable)) { return; }

	const float Potency = 1.f + Ctx.Params.GetExtra(EDLSkillStat::StatusPotency) / 100.f;
	float Duration = Row->BaseDurationSec * (1.f + Ctx.Params.GetExtra(EDLSkillStat::StatusDuration) / 100.f);
	float Magnitude = Row->BaseMagnitude * Potency;
	FDLSupportGemRuntime::TweakStatus(Ctx, Status, Magnitude, Duration); // R5 gems: BleedDamagePct (linear, survives the DoT conversion), StunDurationSec (before boss / Tenacity)

	// Displacement
	const FVector From = Ctx.SourceAvatar.IsValid() ? Ctx.SourceAvatar->GetActorLocation() : Ctx.Origin;
	const float Knock = 1.f + Ctx.Params.GetExtra(EDLSkillStat::Knockback) / 100.f;
	if (Status == TEXT("Knockback")) { Displace(Target, From, Magnitude * Knock, 150.f, false); }
	else if (Status == TEXT("Knockup")) { Displace(Target, From, 50.f, Magnitude * Knock * 2.f, false); }
	else if (Status == TEXT("Pull")) { Displace(Target, From, Magnitude * Knock, 120.f, true); }

	if (Row->bIsControl)
	{
		if (bBoss) { Duration *= Row->BossMagnitudeMult; }
		if (const UDLAttributeSet* TSet = TargetASC->GetSet<UDLAttributeSet>())
		{
			Duration *= 1.f - FMath::Clamp(TSet->GetTenacity(), 0.f, 80.f) / 100.f;
		}
	}
	if (Row->Kind == TEXT("DoT"))
	{
		// Precompute the per-second damage from the caster now (DoT exec only mitigates).
		const UDLAttributeSet* SSet = Source->GetSet<UDLAttributeSet>();
		Magnitude = (SSet ? SSet->GetWeaponDamage() : 10.f) * Magnitude / 100.f * Ctx.DamageMult;
	}

	TSubclassOf<UGameplayEffect>& GE = StatusClassCache().FindOrAdd(Status);
	if (!GE) { GE = Row->EffectClass.LoadSynchronous(); }
	if (!GE || Duration <= 0.f) { return; }

	FGameplayEffectContextHandle EffectCtx = Source->MakeEffectContext();
	EffectCtx.AddOrigin(From);
	FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(GE, 1.f, EffectCtx);
	if (!Spec.IsValid()) { return; }
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Status_Magnitude, Magnitude);
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Status_Duration, Duration);
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Flat, Row->Kind == TEXT("DoT") ? Magnitude : 0.f);
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_WeaponPct, 0.f);
	// Attribute statuses: Slow/Chill take -Magnitude % points off MoveSpeed / AttackSpeedPct; Sunder reads Data.Status.Magnitude.
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Magnitude, -Magnitude);
	Spec.Data->SetDuration(Duration, true);
	// The status tag rides on the spec, so every GE_Status_X asset can stay a plain child of its Kind class.
	if (const FGameplayTag ST = DLAbilityTags::StatusTag(Status); ST.IsValid()) { Spec.Data->DynamicGrantedTags.AddTag(ST); }
	if (Row->Kind == TEXT("DoT"))
	{
		Spec.Data->AddDynamicAssetTag(DLAbilityTags::Damage_DoT);
		const FName Elem = Status == TEXT("Burn") ? FName(TEXT("fire")) : Status == TEXT("Poison") ? FName(TEXT("poison")) : FName(TEXT("phys"));
		Spec.Data->AddDynamicAssetTag(DLAbilityTags::ElementTag(Elem));
	}
	Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
}

void UDLSkillCombat::ApplyHeal(UAbilitySystemComponent* Source, AActor* Target, float Amount, const FGameplayTagContainer& Flags)
{
	UAbilitySystemComponent* TargetASC = GetASC(Target);
	if (!Source || !TargetASC || Amount <= 0.f) { return; }
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	const UDLAttributeSet* SSet = Source->GetSet<UDLAttributeSet>();
	const UDLAttributeSet* TSet = TargetASC->GetSet<UDLAttributeSet>();
	if (SSet) { Amount *= 1.f + SSet->GetHealingDone() / 100.f; }
	if (TSet && Flags.HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Card.Flag.Triage"), false))
		&& TSet->GetHealth() / FMath::Max(1.f, TSet->GetLife()) < 0.35f)
	{
		Amount *= 1.5f;
	}
	float Overheal = 0.f;
	if (TSet) { Overheal = FMath::Max(0.f, TSet->GetHealth() + Amount - TSet->GetLife()); }

	if (TSubclassOf<UGameplayEffect> GE = S->HealEffect.LoadSynchronous())
	{
		FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(GE, 1.f, Source->MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Heal, Amount);
		Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
	}
	if (Overheal > 0.f && TSet && Flags.HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Card.Flag.OverhealShield"), false)))
	{
		ApplyShield(Source, Target, FMath::Min(Overheal, TSet->GetLife() * 0.2f));
	}
}

void UDLSkillCombat::ApplyShield(UAbilitySystemComponent* Source, AActor* Target, float Amount)
{
	UAbilitySystemComponent* TargetASC = GetASC(Target);
	if (!Source || !TargetASC || Amount <= 0.f) { return; }
	if (TSubclassOf<UGameplayEffect> GE = UDLAbilitySettings::Get()->ShieldEffect.LoadSynchronous())
	{
		FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(GE, 1.f, Source->MakeEffectContext());
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Shield, Amount);
		Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
	}
}

void UDLSkillCombat::RestoreMana(UAbilitySystemComponent* Target, float Amount)
{
	if (!Target || Amount <= 0.f) { return; }
	if (const UDLAttributeSet* Set = Target->GetSet<UDLAttributeSet>())
	{
		Target->ApplyModToAttribute(UDLAttributeSet::GetManaCurrentAttribute(), EGameplayModOp::Additive,
			FMath::Min(Amount, Set->GetMana() - Set->GetManaCurrent()));
	}
}

// ------------------------------------------------------------------------------------------------ the hit

bool UDLSkillCombat::ApplySkillHit(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& HitLocation)
{
	UAbilitySystemComponent* Source = Ctx.SourceASC.Get();
	AActor* Avatar = Ctx.SourceAvatar.Get();
	UAbilitySystemComponent* TargetASC = GetASC(Target);
	if (!Source || !Avatar || !TargetASC || !Avatar->HasAuthority()) { return false; }
	if (!IsHostile(Avatar, Target) || !IsAlive(Target)) { return false; }

	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	const FDLSkillParams& P = Ctx.Params;

	if (P.WeaponDamagePct > 0.f || P.FlatDamage > 0.f)
	{
		TSubclassOf<UGameplayEffect> DamageGE = S->DamageEffect.LoadSynchronous();
		if (!DamageGE) { UE_LOG(LogDLAbilities, Error, TEXT("DamageEffect not set in Project Settings > DeathlessLands Abilities")); return false; }

		FGameplayEffectContextHandle EffectCtx = Source->MakeEffectContext();
		EffectCtx.AddOrigin(Ctx.Origin);
		FHitResult Hit; Hit.ImpactPoint = HitLocation; Hit.Location = HitLocation; Hit.HitObjectHandle = FActorInstanceHandle(Target);
		EffectCtx.AddHitResult(Hit);
		FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(DamageGE, 1.f, EffectCtx);

		const float Ramp = 1.f + P.GetExtra(EDLSkillStat::RampDamage) * Ctx.TickIndex / 100.f;
		float Bonus = 0.f;
		if (IsEliteOrBoss(Target)) { Bonus += P.GetExtra(EDLSkillStat::BonusVsElite); }
		if (TargetASC->HasAnyMatchingGameplayTags(S->ControlledTags)) { Bonus += P.GetExtra(EDLSkillStat::BonusVsControlled); }
		const FVector ToSource = (Avatar->GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D();
		if (FVector::DotProduct(Target->GetActorForwardVector().GetSafeNormal2D(), ToSource) < -0.3f)
		{
			Bonus += P.GetExtra(EDLSkillStat::BonusFromBehind);
		}
		if (const UDLAttributeSet* TSet = TargetASC->GetSet<UDLAttributeSet>())
		{
			if (TSet->GetHealth() / FMath::Max(1.f, TSet->GetLife()) * 100.f < P.GetExtra(EDLSkillStat::ExecuteThreshold))
			{
				Bonus += P.GetExtra(EDLSkillStat::ExecuteDamage);
			}
		}

		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_WeaponPct, P.WeaponDamagePct * Ctx.DamageMult * Ramp);
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Flat, P.FlatDamage * Ctx.DamageMult * Ramp);
		Bonus += FDLSupportGemRuntime::HitBonusPct(Ctx, Target); // R5 gems: NearAllyDamagePct, EveryThirdHitDamagePct
		Bonus += FDLRedUltRuntime::HitBonusPct(Ctx, Target);     // boss_ultimates: red upgrades (bosses, elites, Breach, range ...)
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Bonus, Bonus);
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_CritChance, P.GetExtra(EDLSkillStat::CritChance));
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_CritDamage, P.GetExtra(EDLSkillStat::CritDamage));
		Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Lifesteal, P.GetExtra(EDLSkillStat::Lifesteal));
		Spec.Data->AddDynamicAssetTag(DLAbilityTags::Damage_Skill);
		Spec.Data->AddDynamicAssetTag(DLAbilityTags::ElementTag(P.Element));
		if (const FGameplayTag ST = SkillTag(P.Skill); ST.IsValid()) { Spec.Data->AddDynamicAssetTag(ST); }
		if (const FGameplayTag Id = AbilityIdTag(P.Skill); Id.IsValid()) { Spec.Data->AddDynamicAssetTag(Id); } // DPS meter per skill
		FDLSupportGemRuntime::DecorateDamageSpec(Ctx, Spec); // R5: Support.<Key> SetByCaller + Support.Gem.* tags (ApplyToSpec)
		FDLRedUltRuntime::DecorateDamageSpec(Ctx, Target, Spec); // boss_ultimates: armor pen + echo tag
		FDLSupportGemHitScope GemHitScope(Ctx, Target);     // R5 gems: kill find, mana on hit, fortify, ally heal, cast on crit
		Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
	}

	for (const TPair<FName, float>& St : P.Statuses) { ApplyStatus(Ctx, Target, St.Key, St.Value); }

	if (Ctx.bPrimary)
	{
		// Extra hits at 50%
		const int32 Extra = FMath::RoundToInt(P.GetExtra(EDLSkillStat::ExtraHits));
		for (int32 i = 0; i < Extra; ++i)
		{
			FDLSkillHitContext Copy = Ctx;
			Copy.bPrimary = false;
			Copy.DamageMult *= FDLSupportGemRuntime::ExtraHitMult(Ctx, 0.5f); // R5: Multistrike RepeatDamagePct (cards: 50%)
			Copy.Params.Statuses.Empty();
			ApplySkillHit(Copy, Target, HitLocation);
		}
		// On-hit sustain
		if (const UDLAttributeSet* SSet = Source->GetSet<UDLAttributeSet>())
		{
			const float HealPct = P.GetExtra(EDLSkillStat::HealOnHit);
			if (HealPct > 0.f) { ApplyHeal(Source, Avatar, SSet->GetLife() * HealPct / 100.f, P.Flags); }
		}
		RestoreMana(Source, P.GetExtra(EDLSkillStat::ManaOnHit));
		// Ultimate meter
		if (UDLSkillComponent* Skills = UDLSkillComponent::FindFor(Avatar))
		{
			Skills->AddUltimateCharge(Skills->GetUltimateChargePerHit() * (1.f + P.GetExtra(EDLSkillStat::UltimateCharge) / 100.f));
		}
		FDLRedUltRuntime::OnSkillHit(Ctx, Target, HitLocation); // boss_ultimates: red on-hit rows, Pale Twin echoes
	}

	ExecuteCue(Source, DLAbilityTags::GameplayCue_Skill_Impact, P, HitLocation,
		(HitLocation - Ctx.Origin).GetSafeNormal(), Target, Ctx.bPrimary ? P.VisualScale : P.VisualScale * 0.6f);
	return true;
}

void UDLSkillCombat::ExecuteCue(UAbilitySystemComponent* ASC, const FGameplayTag& CueTag, const FDLSkillParams& Params,
	const FVector& Location, const FVector& Normal, AActor* Target, float Scale)
{
	if (!ASC || !CueTag.IsValid()) { return; }
	FGameplayCueParameters Cue;
	Cue.Location = Location;
	Cue.Normal = Normal;
	Cue.RawMagnitude = Scale;
	Cue.Instigator = ASC->GetAvatarActor();
	Cue.EffectCauser = Target;
	Cue.AggregatedSourceTags.AddTag(DLAbilityTags::ElementTag(Params.Element));
	if (const FGameplayTag ST = SkillTag(Params.Skill); ST.IsValid()) { Cue.AggregatedSourceTags.AddTag(ST); }
	// Kind travels as the abilty level slot (cheap, replicated): the notify maps it to Area/Nova/Beam visuals.
	Cue.AbilityLevel = int32(Params.Kind);
	ASC->ExecuteGameplayCue(CueTag, Cue);
}
