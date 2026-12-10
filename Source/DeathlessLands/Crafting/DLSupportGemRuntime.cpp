// DeathlessLands - see header. R5 group 5.
#include "Crafting/DLSupportGemRuntime.h"
#include "Crafting/DLSkillSupportComponent.h"
#include "Abilities/DLAbilityEffects.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLSkillAreaActor.h"
#include "Abilities/DLSkillCombat.h"
#include "Abilities/DLSkillComponent.h"

#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

namespace DLSupportGemRuntimePrivate
{
	struct FGemSkillState
	{
		int32 CastCount = 0;
		int32 KillsThisCast = 0;
		bool bRefunded = false;
		double CastTime = -100.0;
		double LastDodgeTrigger = -100.0;
		double LastCritTrigger = -100.0;
		double LastRecast = -100.0;
	};
	struct FGemAvatarState
	{
		TMap<FName, FGemSkillState> Skills;
		double LastFortify = -100.0;
		FActiveGameplayEffectHandle FortifyHandle;   // refreshed, never stacked
		double LastAllyHeal = -100.0;
	};

	TMap<TWeakObjectPtr<const AActor>, FGemAvatarState>& GemRuntimeStates()
	{
		static TMap<TWeakObjectPtr<const AActor>, FGemAvatarState> States;
		return States;
	}

	FGemAvatarState& GemRuntimeStateFor(const AActor* Avatar)
	{
		TMap<TWeakObjectPtr<const AActor>, FGemAvatarState>& States = GemRuntimeStates();
		if (States.Num() > 64)
		{
			for (auto It = States.CreateIterator(); It; ++It) { if (!It.Key().IsValid()) It.RemoveCurrent(); }
		}
		return States.FindOrAdd(Avatar);
	}

	const UDLSkillSupportComponent* GemRuntimeSupports(const AActor* Avatar)
	{
		return Avatar ? Avatar->FindComponentByClass<UDLSkillSupportComponent>() : nullptr;
	}

	double GemRuntimeNow(const UObject* Ctx)
	{
		const UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
		return W ? W->GetTimeSeconds() : 0.0;
	}

	/** Nearest other living hero within RangeCm of Avatar (not hostile to it). */
	AActor* GemRuntimeNearestAlly(const AActor* Avatar, float RangeCm)
	{
		const UWorld* W = Avatar ? Avatar->GetWorld() : nullptr;
		const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
		if (!GS) return nullptr;
		AActor* Best = nullptr;
		float BestSq = FMath::Square(RangeCm);
		for (const APlayerState* PS : GS->PlayerArray)
		{
			APawn* P = PS ? PS->GetPawn() : nullptr;
			if (!P || P == Avatar || !UDLSkillCombat::IsAlive(P) || UDLSkillCombat::IsHostile(Avatar, P)) continue;
			const float D = FVector::DistSquared(P->GetActorLocation(), Avatar->GetActorLocation());
			if (D <= BestSq) { BestSq = D; Best = P; }
		}
		return Best;
	}

	/** Secondary hits around Center (never primary, so no proc loops). Returns the number of targets hit. */
	int32 GemRuntimeHitAround(FDLSkillHitContext Ctx, const FVector& Center, float Radius, int32 MaxTargets, float DamageShare, const FVector& Origin)
	{
		AActor* Avatar = Ctx.SourceAvatar.Get();
		if (!Avatar || DamageShare <= 0.f) return 0;
		TArray<AActor*> Targets;
		UDLSkillCombat::GatherTargets(Avatar, Avatar, Center, Radius, Targets);
		Targets.Sort([&Center](const AActor& A, const AActor& B) { return FVector::DistSquared(A.GetActorLocation(), Center) < FVector::DistSquared(B.GetActorLocation(), Center); });
		Ctx.bPrimary = false;
		Ctx.DamageMult *= DamageShare;
		Ctx.Origin = Origin;
		const int32 N = MaxTargets > 0 ? FMath::Min(MaxTargets, Targets.Num()) : Targets.Num();
		for (int32 i = 0; i < N; ++i) UDLSkillCombat::ApplySkillHit(Ctx, Targets[i], Targets[i]->GetActorLocation());
		return N;
	}

	/** Server: cast a skill the hero has on the bar (trigger gems). Normal cost and cooldown rules apply. */
	void GemRuntimeTriggerSkill(UAbilitySystemComponent* ASC, FName Skill)
	{
		if (!ASC || Skill.IsNone()) return;
		for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
		{
			if (UDLSkillCombat::SkillFromTags(Spec.GetDynamicSpecSourceTags()) == Skill)
			{
				ASC->TryActivateAbility(Spec.Handle);
				return;
			}
		}
	}

	bool GemRuntimeFreeBelowLife(const UAbilitySystemComponent* ASC, FName Skill)
	{
		const float Pct = ASC ? FDLSupportGemRuntime::Get(ASC->GetAvatarActor(), Skill, TEXT("FreeBelowLifePct")) : 0.f;
		const UDLAttributeSet* Set = Pct > 0.f ? ASC->GetSet<UDLAttributeSet>() : nullptr;
		return Set && Set->GetLife() > 0.f && Set->GetHealth() / Set->GetLife() * 100.f < Pct;
	}

	void GemRuntimePayLife(UAbilitySystemComponent* ASC, float Amount)
	{
		const UDLAttributeSet* Set = ASC ? ASC->GetSet<UDLAttributeSet>() : nullptr;
		const AActor* Caster = ASC ? ASC->GetAvatarActor() : nullptr;
		if (!Set || Amount <= 0.f || (Caster && !Caster->CanBeDamaged())) return;   // god cheat pays nothing (same as Blood Magic)
		const float Pay = FMath::Min(Amount, Set->GetHealth() - 1.f);   // never the last point of health
		if (Pay > 0.f) ASC->ApplyModToAttribute(UDLAttributeSet::GetHealthAttribute(), EGameplayModOp::Additive, -Pay);
	}
}

// ------------------------------------------------------------------------------------------------ lookups

float FDLSupportGemRuntime::Get(const AActor* Avatar, FName Skill, const TCHAR* Key)
{
	const UDLSkillSupportComponent* Sup = DLSupportGemRuntimePrivate::GemRuntimeSupports(Avatar);
	return Sup && !Skill.IsNone() ? Sup->GetModValue(Skill, FName(Key)) : 0.f;
}

// ------------------------------------------------------------------------------------------------ hit

float FDLSupportGemRuntime::HitBonusPct(const FDLSkillHitContext& Ctx, const AActor* Target)
{
	using namespace DLSupportGemRuntimePrivate;
	const AActor* Avatar = Ctx.SourceAvatar.Get();
	const FName Skill = Ctx.Params.Skill;
	if (!GemRuntimeSupports(Avatar)) return 0.f;
	float Bonus = 0.f;
	if (const float NearAlly = Get(Avatar, Skill, TEXT("NearAllyDamagePct")); NearAlly > 0.f && GemRuntimeNearestAlly(Avatar, 500.f))
	{
		Bonus += NearAlly;
	}
	if (const float Third = Get(Avatar, Skill, TEXT("EveryThirdHitDamagePct")); Third > 0.f)
	{
		const FGemSkillState* St = GemRuntimeStateFor(Avatar).Skills.Find(Skill);
		if (St && St->CastCount > 0 && St->CastCount % 3 == 0) Bonus += Third;   // every third use of the skill
	}
	return Bonus;
}

float FDLSupportGemRuntime::ExtraHitMult(const FDLSkillHitContext& Ctx, float Default)
{
	const float R = Get(Ctx.SourceAvatar.Get(), Ctx.Params.Skill, TEXT("RepeatDamagePct"));
	return R != 0.f ? FMath::Clamp(1.f + R / 100.f, 0.1f, 2.f) : Default;
}

float FDLSupportGemRuntime::ForkMult(const FDLSkillHitContext& Ctx, float Default)
{
	const float F = Get(Ctx.SourceAvatar.Get(), Ctx.Params.Skill, TEXT("ForkDamagePct"));
	return F > 0.f ? F / 100.f : Default;
}

float FDLSupportGemRuntime::EchoMult(const AActor* Avatar, FName Skill)
{
	const float E = Get(Avatar, Skill, TEXT("EchoDamagePct"));
	return E > 0.f ? E / 100.f : 1.f;
}

void FDLSupportGemRuntime::DecorateDamageSpec(const FDLSkillHitContext& Ctx, const FGameplayEffectSpecHandle& Spec)
{
	if (const UDLSkillSupportComponent* Sup = DLSupportGemRuntimePrivate::GemRuntimeSupports(Ctx.SourceAvatar.Get()))
	{
		Sup->ApplyToSpec(Spec, Ctx.Params.Skill);
	}
}

void FDLSupportGemRuntime::TweakStatus(const FDLSkillHitContext& Ctx, FName Status, float& InOutMagnitude, float& InOutDuration)
{
	const AActor* Avatar = Ctx.SourceAvatar.Get();
	if (!DLSupportGemRuntimePrivate::GemRuntimeSupports(Avatar)) return;
	static const FName BleedName(TEXT("Bleed")), StunName(TEXT("Stun"));
	if (Status == BleedName)
	{
		if (const float B = Get(Avatar, Ctx.Params.Skill, TEXT("BleedDamagePct")); B > 0.f) InOutMagnitude *= 1.f + B / 100.f;
	}
	else if (Status == StunName)
	{
		if (const float Sec = Get(Avatar, Ctx.Params.Skill, TEXT("StunDurationSec")); Sec > 0.f) InOutDuration += Sec;   // before boss / Tenacity scaling (ApplyStatus)
	}
}

// ------------------------------------------------------------------------------------------------ cost / cooldown

int32 FDLSupportGemRuntime::CheckCost(const UAbilitySystemComponent* ASC, FName Skill, float ManaCost)
{
	using namespace DLSupportGemRuntimePrivate;
	if (!ASC || !GemRuntimeSupports(ASC->GetAvatarActor())) return -1;
	if (GemRuntimeFreeBelowLife(ASC, Skill)) return 1;
	if (Get(ASC->GetAvatarActor(), Skill, TEXT("CostsLifeInsteadOfMana")) > 0.f && ManaCost > 0.f)
	{
		const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();
		return (!Set || Set->GetHealth() - ManaCost >= 1.f) ? 1 : 0;
	}
	return -1;
}

bool FDLSupportGemRuntime::ApplyCost(UAbilitySystemComponent* ASC, FName Skill, float ManaCost, bool bAuthority)
{
	using namespace DLSupportGemRuntimePrivate;
	const AActor* Avatar = ASC ? ASC->GetAvatarActor() : nullptr;
	if (!GemRuntimeSupports(Avatar)) return false;
	if (GemRuntimeFreeBelowLife(ASC, Skill)) return true;   // Hunger: free below X% life
	const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();
	if (const float LifePct = Get(Avatar, Skill, TEXT("LifeCostPctOfMax")); LifePct > 0.f && bAuthority && Set)
	{
		GemRuntimePayLife(ASC, Set->GetLife() * LifePct / 100.f);   // Overload: on top of the mana cost
	}
	if (Get(Avatar, Skill, TEXT("CostsLifeInsteadOfMana")) > 0.f)
	{
		if (bAuthority) GemRuntimePayLife(ASC, ManaCost);   // Blood Pact (server only, not predicted)
		return true;
	}
	return false;
}

bool FDLSupportGemRuntime::IgnoresCooldown(const UAbilitySystemComponent* ASC, FName Skill)
{
	return DLSupportGemRuntimePrivate::GemRuntimeFreeBelowLife(ASC, Skill);
}

// ------------------------------------------------------------------------------------------------ cast

void FDLSupportGemRuntime::OnSkillCast(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint, float DeliverDelay)
{
	using namespace DLSupportGemRuntimePrivate;
	AActor* Avatar = Ctx.SourceAvatar.Get();
	const UDLSkillSupportComponent* Sup = GemRuntimeSupports(Avatar);
	FDLSkillSupportMods Mods;
	if (!Sup || !Avatar->HasAuthority() || !Sup->GetSupports(Ctx.Params.Skill, Mods)) return;
	FGemSkillState& St = GemRuntimeStateFor(Avatar).Skills.FindOrAdd(Ctx.Params.Skill);
	++St.CastCount;
	St.KillsThisCast = 0;
	St.bRefunded = false;
	St.CastTime = GemRuntimeNow(Avatar);

	if (Ctx.Params.WeaponDamagePct <= 0.f && Ctx.Params.FlatDamage <= 0.f) return;   // the copies below only make sense for damage
	const float Storm = Mods.Get(TEXT("StormStrikeTargets")), Twin = Mods.Get(TEXT("TwinSoulCount"));
	const float Mirror = Mods.Get(TEXT("MirrorCount")), Cascade = Mods.Get(TEXT("CascadeCount"));
	if (Storm <= 0.f && Twin <= 0.f && Mirror <= 0.f && Cascade <= 0.f) return;

	UWorld* World = Avatar->GetWorld();
	if (!World) return;
	const FDLSkillHitContext CtxCopy = Ctx;
	const TWeakObjectPtr<AActor> WeakTarget(Target);
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([CtxCopy, WeakTarget, AimPoint, Mods]()
	{
		AActor* Av = CtxCopy.SourceAvatar.Get();
		UAbilitySystemComponent* ASC = CtxCopy.SourceASC.Get();
		if (!Av || !ASC || !UDLSkillCombat::IsAlive(Av)) return;
		const FDLSkillParams& P = CtxCopy.Params;
		const FVector Center = WeakTarget.IsValid() ? WeakTarget->GetActorLocation() : AimPoint;
		const float Radius = FMath::Max(P.RadiusCm, 300.f);

		// Stormcaller: lightning on N nearby enemies.
		if (const int32 N = FMath::RoundToInt(Mods.Get(TEXT("StormStrikeTargets"))); N > 0)
		{
			FDLSkillHitContext StormCtx = CtxCopy;
			StormCtx.Params.Element = TEXT("storm");
			StormCtx.Params.Statuses.Empty();
			TArray<AActor*> Near;
			UDLSkillCombat::GatherTargets(Av, Av, Av->GetActorLocation(), 1200.f, Near);
			const float Share = Mods.Get(TEXT("StormStrikeDamagePct")) / 100.f;
			for (int32 i = 0; i < Near.Num() && i < N; ++i)
			{
				GemRuntimeHitAround(StormCtx, Near[i]->GetActorLocation(), 60.f, 1, Share, Near[i]->GetActorLocation() + FVector(0, 0, 800.f));
				UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Impact, StormCtx.Params, Near[i]->GetActorLocation(), FVector::UpVector, Near[i], 1.f);
			}
		}
		// Twin Soul: the nearest ally within 20 m casts it too.
		if (Mods.Get(TEXT("TwinSoulCount")) > 0.f)
		{
			if (AActor* Ally = GemRuntimeNearestAlly(Av, 2000.f))
			{
				UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Cast, P, Ally->GetActorLocation(), FVector::UpVector, nullptr, P.VisualScale);
				GemRuntimeHitAround(CtxCopy, Center, Radius, 6, Mods.Get(TEXT("TwinSoulDamagePct")) / 100.f, Ally->GetActorLocation());
				UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Impact, P, Center, FVector::UpVector, nullptr, P.VisualScale);
			}
		}
		// Mirror: an image of the hero repeats it.
		if (const int32 Images = FMath::RoundToInt(Mods.Get(TEXT("MirrorCount"))); Images > 0)
		{
			for (int32 i = 0; i < Images; ++i)
			{
				GemRuntimeHitAround(CtxCopy, Center, Radius, 6, Mods.Get(TEXT("MirrorDamagePct")) / 100.f, Av->GetActorLocation());
			}
			UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Impact, P, Center, FVector::UpVector, nullptr, P.VisualScale * 0.8f);
		}
		// Spell Cascade: extra areas beside the target (area skills only; AreaDamagePct is already in the params).
		if (const int32 Extra = FMath::RoundToInt(Mods.Get(TEXT("CascadeCount"))); Extra > 0 && P.RadiusCm > 0.f)
		{
			const FVector Dir = (Center - Av->GetActorLocation()).GetSafeNormal2D();
			const FVector Side = FVector(-Dir.Y, Dir.X, 0.f).IsNearlyZero() ? FVector::RightVector : FVector(-Dir.Y, Dir.X, 0.f);
			for (int32 i = 0; i < Extra; ++i)
			{
				const float Sign = (i % 2 == 0) ? 1.f : -1.f;
				const FVector At = Center + Side * Sign * P.RadiusCm * 1.6f * (1 + i / 2);
				GemRuntimeHitAround(CtxCopy, At, P.RadiusCm, 0, 1.f, At);
				UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Area, P, At, FVector::UpVector, nullptr, P.VisualScale);
			}
		}
	}), FMath::Max(0.05f, DeliverDelay + 0.15f), false);
}

// ------------------------------------------------------------------------------------------------ dodge + kill

void FDLSupportGemRuntime::OnDodge(UAbilitySystemComponent* ASC)
{
	using namespace DLSupportGemRuntimePrivate;
	const AActor* Avatar = ASC ? ASC->GetAvatarActor() : nullptr;
	const UDLSkillSupportComponent* Sup = GemRuntimeSupports(Avatar);
	if (!Sup || !Avatar->HasAuthority()) return;
	const double Now = GemRuntimeNow(Avatar);
	for (const FDLSkillSupportMods& M : Sup->GetAllSupports())
	{
		const float Cooldown = M.Get(TEXT("TriggerOnDodgeCooldownSec"));
		if (Cooldown <= 0.f) continue;
		FGemSkillState& St = GemRuntimeStateFor(Avatar).Skills.FindOrAdd(M.SkillId);
		if (Now - St.LastDodgeTrigger < Cooldown) continue;
		St.LastDodgeTrigger = Now;
		GemRuntimeTriggerSkill(ASC, M.SkillId);
	}
}

void FDLSupportGemRuntime::OnSkillKill(UAbilitySystemComponent* ASC, FName Skill, const FGameplayEventData* Payload)
{
	using namespace DLSupportGemRuntimePrivate;
	AActor* Avatar = ASC ? ASC->GetAvatarActor() : nullptr;
	const UDLSkillSupportComponent* Sup = GemRuntimeSupports(Avatar);
	FDLSkillSupportMods Mods;
	if (!Sup || !Payload || !Avatar->HasAuthority() || !Sup->GetSupports(Skill, Mods)) return;
	UDLSkillComponent* Skills = UDLSkillComponent::FindFor(Avatar);
	const AActor* Victim = Payload->Target.Get();
	const FVector Where = Victim ? Victim->GetActorLocation() : Avatar->GetActorLocation();
	const double Now = GemRuntimeNow(Avatar);
	FGemSkillState& St = GemRuntimeStateFor(Avatar).Skills.FindOrAdd(Skill);
	if (Now - St.CastTime < 4.0) ++St.KillsThisCast;

	// Phoenix: N kills with one use resets its cooldown.
	if (const int32 Need = FMath::RoundToInt(Mods.Get(TEXT("CooldownRefundOnMultiKill"))); Need > 0 && !St.bRefunded && St.KillsThisCast >= Need && Skills)
	{
		St.bRefunded = true;
		Skills->ResetCooldown(Skill);
	}

	FDLSkillHitContext Ctx;
	Ctx.SourceASC = ASC;
	Ctx.SourceAvatar = Avatar;
	Ctx.Params = Skills ? Skills->GetResolvedParams(Skill) : FDLSkillParams();
	Ctx.Origin = Where;

	// Avalanche: chance to recast from where the enemy died.
	if (const float Chance = Mods.Get(TEXT("RecastOnKillChancePct")); Chance > 0.f && Now - St.LastRecast > 0.25 && FMath::FRand() * 100.f < Chance)
	{
		St.LastRecast = Now;
		const float Radius = FMath::Max(Ctx.Params.RadiusCm, 300.f);
		GemRuntimeHitAround(Ctx, Where, Radius, 0, 1.f, Where);
		UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Area, Ctx.Params, Where, FVector::UpVector, nullptr, Ctx.Params.VisualScale);
	}

	// Phoenix: burning ground where it died.
	if (const float Sec = Mods.Get(TEXT("BurnGroundSec")); Sec > 0.f)
	{
		UWorld* World = Avatar->GetWorld();
		UClass* AreaClass = UDLAbilitySettings::Get()->DefaultAreaClass.LoadSynchronous();
		if (!AreaClass || !AreaClass->IsChildOf(ADLSkillAreaActor::StaticClass())) AreaClass = ADLSkillAreaActor::StaticClass();
		const FTransform T(FRotator::ZeroRotator, Where);
		if (ADLSkillAreaActor* Area = World ? World->SpawnActorDeferred<ADLSkillAreaActor>(AreaClass, T, Avatar, Cast<APawn>(Avatar)) : nullptr)
		{
			FDLSkillHitContext Ground = Ctx;
			Ground.bPrimary = false;
			Ground.Params.Element = TEXT("fire");
			Ground.Params.WeaponDamagePct = 15.f;
			Ground.Params.FlatDamage = 0.f;
			Ground.Params.Statuses.Empty();
			Area->InitArea(Ground, 250.f, Sec, FMath::Max(1, FMath::CeilToInt(Sec)), false, nullptr);
			Area->FinishSpawning(T);
		}
	}
}

// ------------------------------------------------------------------------------------------------ hit scope

FDLSupportGemHitScope::FDLSupportGemHitScope(const FDLSkillHitContext& InCtx, AActor* InTarget)
	: Ctx(InCtx), Target(InTarget)
{
	using namespace DLSupportGemRuntimePrivate;
	AActor* Avatar = Ctx.SourceAvatar.Get();
	UAbilitySystemComponent* Source = Ctx.SourceASC.Get();
	const UDLSkillSupportComponent* Sup = GemRuntimeSupports(Avatar);
	if (!Sup || !Source || !Avatar->HasAuthority() || Sup->GetAllSupports().Num() == 0) return;
	SourceASC = Source;
	bActive = true;

	// Plunder / Dragon Hoard: the killing blow of this skill rolls its loot with more find (attributes are percent points).
	FDLSkillSupportMods Mods;
	if (Sup->GetSupports(Ctx.Params.Skill, Mods) && Source->GetSet<UDLAttributeSet>())
	{
		GoldBump = Mods.Get(TEXT("KillGoldFindPct"));
		MagicBump = Mods.Get(TEXT("KillMagicFindPct"));
		MaterialBump = Mods.Get(TEXT("KillMaterialFindPct"));
		if (GoldBump != 0.f) Source->ApplyModToAttribute(UDLAttributeSet::GetGoldFindAttribute(), EGameplayModOp::Additive, GoldBump);
		if (MagicBump != 0.f) Source->ApplyModToAttribute(UDLAttributeSet::GetMagicFindAttribute(), EGameplayModOp::Additive, MagicBump);
		if (MaterialBump != 0.f) Source->ApplyModToAttribute(UDLAttributeSet::GetMaterialFindAttribute(), EGameplayModOp::Additive, MaterialBump);
	}

	// Cast on Crit: watch this hit for a crit (only melee skill hits trigger, only when such a gem is linked anywhere).
	const bool bMelee = Ctx.Params.Kind == EDLSkillKind::MeleeStrike || Ctx.Params.Kind == EDLSkillKind::MeleeArc;
	bool bAnyCritGem = false;
	for (const FDLSkillSupportMods& M : Sup->GetAllSupports()) { if (M.Get(TEXT("TriggerOnCritChancePct")) > 0.f) { bAnyCritGem = true; break; } }
	if (bMelee && bAnyCritGem && Ctx.bPrimary)
	{
		UAbilitySystemComponent* TargetASC = UDLSkillCombat::GetASC(InTarget);
		if (UDLAttributeSet* Set = TargetASC ? const_cast<UDLAttributeSet*>(TargetASC->GetSet<UDLAttributeSet>()) : nullptr)
		{
			TargetSet = Set;
			CritHandle = Set->OnDamageApplied.AddLambda([this](AActor*, AActor*, float, bool bHitCrit) { bCrit = bCrit || bHitCrit; });
		}
	}
}

FDLSupportGemHitScope::~FDLSupportGemHitScope()
{
	using namespace DLSupportGemRuntimePrivate;
	if (!bActive) return;
	UAbilitySystemComponent* Source = SourceASC.Get();
	if (UDLAttributeSet* Set = Cast<UDLAttributeSet>(TargetSet.Get())) Set->OnDamageApplied.Remove(CritHandle);
	if (!Source) return;
	if (GoldBump != 0.f) Source->ApplyModToAttribute(UDLAttributeSet::GetGoldFindAttribute(), EGameplayModOp::Additive, -GoldBump);
	if (MagicBump != 0.f) Source->ApplyModToAttribute(UDLAttributeSet::GetMagicFindAttribute(), EGameplayModOp::Additive, -MagicBump);
	if (MaterialBump != 0.f) Source->ApplyModToAttribute(UDLAttributeSet::GetMaterialFindAttribute(), EGameplayModOp::Additive, -MaterialBump);
	if (!Ctx.bPrimary) return;

	AActor* Avatar = Ctx.SourceAvatar.Get();
	const UDLSkillSupportComponent* Sup = GemRuntimeSupports(Avatar);
	const UDLAttributeSet* SSet = Source->GetSet<UDLAttributeSet>();
	if (!Avatar || !Sup || !SSet) return;
	const FName Skill = Ctx.Params.Skill;
	const double Now = GemRuntimeNow(Avatar);
	FGemAvatarState& AvState = GemRuntimeStateFor(Avatar);
	FDLSkillSupportMods Mods;
	const bool bHasMods = Sup->GetSupports(Skill, Mods);

	if (bHasMods)
	{
		// Glutton: mana per enemy hit.
		if (const float ManaPct = Mods.Get(TEXT("ManaOnHitPctOfMax")); ManaPct > 0.f)
		{
			UDLSkillCombat::RestoreMana(Source, SSet->GetMana() * ManaPct / 100.f);
		}
		// Fortify: damage reduction for 4 s (refreshed at most twice a second).
		if (const float DR = Mods.Get(TEXT("FortifyDRPct")); DR > 0.f && Now - AvState.LastFortify > 0.5)
		{
			AvState.LastFortify = Now;
			FGameplayEffectSpecHandle Spec = Source->MakeOutgoingSpec(UDLGE_AfterCast_DamageReduction::StaticClass(), 1.f, Source->MakeEffectContext());
			if (Spec.IsValid())
			{
				Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Magnitude, DR);
				Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Duration, 4.f);
				Spec.Data->SetDuration(4.f, true);
				if (AvState.FortifyHandle.IsValid()) { Source->RemoveActiveGameplayEffect(AvState.FortifyHandle); }
				AvState.FortifyHandle = Source->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
			}
		}
		// Lovers' Bond: both heroes heal per hit while within 5 m (at most 5 times a second, AoE skills hit many).
		if (const float HealPct = Mods.Get(TEXT("NearAllyHealPctPerHit")); HealPct > 0.f && Now - AvState.LastAllyHeal > 0.2)
		{
			if (AActor* Ally = GemRuntimeNearestAlly(Avatar, 500.f))
			{
				AvState.LastAllyHeal = Now;
				UDLSkillCombat::ApplyHeal(Source, Avatar, SSet->GetLife() * HealPct / 100.f, Ctx.Params.Flags);
				const UAbilitySystemComponent* AllyASC = UDLSkillCombat::GetASC(Ally);
				const UDLAttributeSet* ASet = AllyASC ? AllyASC->GetSet<UDLAttributeSet>() : nullptr;
				UDLSkillCombat::ApplyHeal(Source, Ally, (ASet ? ASet->GetLife() : SSet->GetLife()) * HealPct / 100.f, Ctx.Params.Flags);
			}
		}
	}

	// Cast on Crit: a melee crit casts every skill linked with the gem (rolled per skill, 0.5 s apart).
	if (bCrit)
	{
		for (const FDLSkillSupportMods& M : Sup->GetAllSupports())
		{
			const float Chance = M.Get(TEXT("TriggerOnCritChancePct"));
			if (Chance <= 0.f) continue;
			FGemSkillState& St = AvState.Skills.FindOrAdd(M.SkillId);
			if (Now - St.LastCritTrigger < 0.5 || FMath::FRand() * 100.f >= Chance) continue;
			St.LastCritTrigger = Now;
			GemRuntimeTriggerSkill(Source, M.SkillId);
		}
	}
}
