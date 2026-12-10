// DeathlessLands - cursed-card behaviours (see DLCurses.h for where each one is hooked).
// The UDLSkillComponent members at the bottom are the runtime part (ticks, kills, dodge, body changes).
#include "Abilities/DLCurses.h"
#include "Crafting/DLSupportGemRuntime.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLAbilitySettings.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAbilityEffects.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLSkillCombat.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameplayEffect.h"
#include "GameplayEffectExtension.h"
#include "Abilities/GameplayAbilityTypes.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "CoreSystems/DLCoreTypes.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "Online/DLPartyComponent.h"
#include "HUD/DLCombatMeter.h"
#include "Traversal/DLMountComponent.h"
#include "Characters/DLEnemyCharacter.h"
#include "Loot/DLLootGenerator.h"
#include "Loot/DLLootPickup.h"
#include "Loot/DLLootSubsystem.h"
#include "Inventory/DLLootDistributionSubsystem.h"
#include "Inventory/DLInventoryComponent.h"
#include "RedUltimates/DLRedUltimateRuntime.h"   // boss_ultimates

namespace DLCursesPrivate
{
	const TCHAR* CurseTagName(EDLCurse C)
	{
		switch (C)
		{
		case EDLCurse::DodgeRecast:   return TEXT("Curse.DodgeRecast");
		case EDLCurse::BloodMagic:    return TEXT("Curse.BloodMagic");
		case EDLCurse::Eruption:      return TEXT("Curse.Eruption");
		case EDLCurse::Giant:         return TEXT("Curse.Giant");
		case EDLCurse::Tiny:          return TEXT("Curse.Tiny");
		case EDLCurse::Moonstruck:    return TEXT("Curse.Moonstruck");
		case EDLCurse::Sunkissed:     return TEXT("Curse.Sunkissed");
		case EDLCurse::AggroRange:    return TEXT("Curse.AggroRange");
		case EDLCurse::RedMist:       return TEXT("Curse.RedMist");
		case EDLCurse::RandomElement: return TEXT("Curse.RandomElement");
		case EDLCurse::Hollow:        return TEXT("Curse.Hollow");
		case EDLCurse::Echo:          return TEXT("Curse.Echo");
		case EDLCurse::Fragile:       return TEXT("Curse.Fragile");
		case EDLCurse::Hunger:        return TEXT("Curse.Hunger");
		case EDLCurse::LightningRod:  return TEXT("Curse.LightningRod");
		case EDLCurse::Frenzy:        return TEXT("Curse.Frenzy");
		case EDLCurse::Feather:       return TEXT("Curse.Feather");
		case EDLCurse::Vampire:       return TEXT("Curse.Vampire");
		case EDLCurse::Gamble:        return TEXT("Curse.Gamble");
		case EDLCurse::LoneWolf:      return TEXT("Curse.LoneWolf");
		case EDLCurse::SlowBurn:      return TEXT("Curse.SlowBurn");
		case EDLCurse::MirrorImage:   return TEXT("Curse.MirrorImage");
		case EDLCurse::Overcharge:    return TEXT("Curse.Overcharge");
		case EDLCurse::Jinx:          return TEXT("Curse.Jinx");
		case EDLCurse::Dancer:        return TEXT("Curse.Dancer");
		default:                      return TEXT("");
		}
	}

	const FGameplayTag& CurseRootTag()
	{
		static const FGameplayTag Root = FGameplayTag::RequestGameplayTag(FName(TEXT("Curse")), false);
		return Root;
	}

	/** Numbers from the card texts (DT_CursedCards Description). */
	constexpr float NightBonus = 1.30f, DayPenalty = 0.85f;      // Moonstruck / Sunkissed
	constexpr float LoneWolfAlone = 1.25f, LoneWolfNear = 0.75f;
	constexpr float GambleMin = 0.5f, GambleMax = 1.8f;
	constexpr float SlowBurnDoT = 1.6f, SlowBurnDirect = 0.8f;
	constexpr float FrenzyPerStack = 0.05f, FrenzySeconds = 10.f;
	constexpr int32 FrenzyMaxStacks = 10;
	constexpr float MirrorShadowShare = 0.30f, MirrorDamageTaken = 1.10f;
	constexpr float ChaosBonus = 1.20f;
	constexpr float FragileCritTaken = 2.f;
	constexpr float JinxHealChance = 0.05f, JinxItemChance = 0.15f;
	constexpr float HungerKillRestore = 0.05f, HungerDrainPerSec = 0.01f;
	constexpr float VampireBurnPerSec = 0.005f;                   // 1% per 2 s
	constexpr float OverchargeManaFraction = 0.9f, OverchargeDrainPerSec = 0.02f;
	constexpr float RedMistHealthFraction = 0.4f, RedMistAttackSpeed = 40.f;
	constexpr float VampireNightLifesteal = 20.f;
	constexpr float AggroRangeMult = 1.5f;
	constexpr float FeatherKnockbackMult = 2.f, FeatherJumpMult = 1.3f;
	constexpr float GiantScale = 1.25f, TinyScale = 0.75f;
	constexpr float EchoShare = 0.4f;

	bool IsHeroInactive(const UAbilitySystemComponent* ASC)
	{
		return !ASC || ASC->HasMatchingGameplayTag(DLAbilityTags::State_Drafting)
			|| ASC->HasMatchingGameplayTag(DLTags::State_Downed) || ASC->HasMatchingGameplayTag(DLTags::State_Dead);
	}

	FDLSkillParams CurseHitParams(FName Element, float WeaponDamagePct, float RadiusCm)
	{
		FDLSkillParams P;
		P.Skill = NAME_None;   // no Skill.* tag: not a skill hit (no Wild Magic bonus, no per-skill meter row)
		P.Element = Element;
		P.Kind = EDLSkillKind::Nova;
		P.WeaponDamagePct = WeaponDamagePct;
		P.RadiusCm = RadiusCm;
		P.VisualScale = FMath::Max(0.5f, RadiusCm / 300.f);
		return P;
	}
}

// ================================================================================================ queries

FGameplayTag DLCurses::Tag(EDLCurse Curse)
{
	static FGameplayTag Cache[int32(EDLCurse::Count)];
	static bool bInit = false;
	if (!bInit)
	{
		for (int32 i = 0; i < int32(EDLCurse::Count); ++i)
		{
			Cache[i] = FGameplayTag::RequestGameplayTag(FName(DLCursesPrivate::CurseTagName(EDLCurse(i))), false);
		}
		bInit = true;
	}
	return int32(Curse) < int32(EDLCurse::Count) ? Cache[int32(Curse)] : FGameplayTag();
}

bool DLCurses::Has(const UAbilitySystemComponent* ASC, EDLCurse Curse)
{
	const FGameplayTag T = Tag(Curse);
	return ASC && T.IsValid() && ASC->HasMatchingGameplayTag(T);
}

bool DLCurses::HasOn(const AActor* Actor, EDLCurse Curse)
{
	return Actor && Has(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor), Curse);
}

bool DLCurses::HasAny(const UAbilitySystemComponent* ASC)
{
	const FGameplayTag& Root = DLCursesPrivate::CurseRootTag();
	return ASC && Root.IsValid() && ASC->HasMatchingGameplayTag(Root);
}

const TArray<TPair<FString, float>>& DLCurses::GetExtraCardAttributes(FName CurseTag)
{
	// Card text vs table: the table has one benefit and one drawback column. Same attribute rules as general cards.
	static const TMap<FName, TArray<TPair<FString, float>>> Extra = {
		{ FName(TEXT("Curse.AggroRange")), { TPair<FString, float>(TEXT("DLAttributeSet.GoldFind"), 40.f) } },      // "+40% gold and magic find"
		{ FName(TEXT("Curse.Giant")),      { TPair<FString, float>(TEXT("DLAttributeSet.AreaOfEffect"), 20.f) } },  // "+20% area"
		{ FName(TEXT("Curse.Tiny")),       { TPair<FString, float>(TEXT("DLAttributeSet.DodgeDistance"), 15.f) } }, // "+15% ... dodge distance"
	};
	static const TArray<TPair<FString, float>> None;
	const TArray<TPair<FString, float>>* Found = Extra.Find(CurseTag);
	return Found ? *Found : None;
}

bool DLCurses::IsNight(const UObject* WorldContext)
{
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(WorldContext);
	return Env && Env->IsNight();
}

bool DLCurses::IsThunderstormAt(const UObject* WorldContext, const FVector& Location)
{
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(WorldContext);
	if (!Env) { return false; }
	// The weather row's Thunder flag (W_Thunderstorm, W_SeaStorm ...), not a hard-coded list of names.
	return Env->GetRegionVisual(Env->GetRegionAt(Location)).Thunder > 0.5f;
}

bool DLCurses::IsPartyMemberNear(const AActor* Hero)
{
	const APawn* Pawn = Cast<APawn>(Hero);
	APlayerState* PS = Pawn ? Pawn->GetPlayerState() : nullptr;
	const UDLPartyComponent* Parties = UDLPartyComponent::Get(Hero);
	if (!PS || !Parties) { return false; }
	const float RangeSq = FMath::Square(UDLAbilitySettings::Get()->LoneWolfRangeCm);
	for (APlayerState* Member : Parties->GetGroupMembers(PS, false))
	{
		const APawn* Other = (Member && Member != PS) ? Member->GetPawn() : nullptr;
		if (Other && UDLSkillCombat::IsAlive(Other) && FVector::DistSquared(Other->GetActorLocation(), Pawn->GetActorLocation()) <= RangeSq)
		{
			return true;
		}
	}
	return false;
}

float DLCurses::ModifyIncomingDamage(const FGameplayEffectModCallbackData& Data, bool bCrit, float& InOutDamage)
{
	using namespace DLCursesPrivate;
	if (InOutDamage <= 0.f) { return 0.f; }
	const UAbilitySystemComponent* Target = &Data.Target;
	const UAbilitySystemComponent* Source = Data.EffectSpec.GetContext().GetOriginalInstigatorAbilitySystemComponent();
	const bool bSourceCursed = Source && Source != Target && HasAny(Source);   // self damage is never scaled
	const bool bTargetCursed = HasAny(Target) && Source != Target;
	if (!bSourceCursed && !bTargetCursed) { return 0.f; }

	const FGameplayTagContainer& SpecTags = Data.EffectSpec.GetDynamicAssetTags();
	const bool bDoT = SpecTags.HasTag(DLAbilityTags::Damage_DoT);
	float Mult = 1.f;

	if (bSourceCursed)
	{
		const AActor* Attacker = Source->GetAvatarActor();
		if (Has(Source, EDLCurse::Moonstruck) || Has(Source, EDLCurse::Sunkissed))
		{
			const bool bNight = IsNight(Attacker);
			if (Has(Source, EDLCurse::Moonstruck)) { Mult *= bNight ? NightBonus : DayPenalty; }
			if (Has(Source, EDLCurse::Sunkissed)) { Mult *= bNight ? DayPenalty : NightBonus; }
		}
		if (Has(Source, EDLCurse::LoneWolf)) { Mult *= IsPartyMemberNear(Attacker) ? LoneWolfNear : LoneWolfAlone; }
		if (Has(Source, EDLCurse::SlowBurn)) { Mult *= bDoT ? SlowBurnDoT : SlowBurnDirect; }
		if (Has(Source, EDLCurse::Frenzy))
		{
			const UDLSkillComponent* Skills = UDLSkillComponent::FindFor(Attacker);
			Mult *= 1.f + FrenzyPerStack * (Skills ? Skills->GetFrenzyStacks() : 0);
		}
		if (!bDoT)
		{
			if (Has(Source, EDLCurse::Gamble)) { Mult *= FMath::FRandRange(GambleMin, GambleMax); }
			// Mirror Image: the shadow copy repeats every attack at 30% (the visual copy is a BP on the Curse tag).
			if (Has(Source, EDLCurse::MirrorImage)) { Mult *= 1.f + MirrorShadowShare; }
			// Wild Magic: +20% on skill hits (they carry Skill.<Name>; the element was rolled at cast time).
			if (Has(Source, EDLCurse::RandomElement) && !UDLSkillCombat::SkillFromTags(SpecTags).IsNone()) { Mult *= ChaosBonus; }
		}
	}
	if (bTargetCursed)
	{
		if (bCrit && Has(Target, EDLCurse::Fragile)) { Mult *= FragileCritTaken; }
		if (Has(Target, EDLCurse::MirrorImage)) { Mult *= MirrorDamageTaken; }
	}
	InOutDamage *= FMath::Max(0.f, Mult);

	// Jinx: 5% of direct hits heal the enemy instead.
	if (bSourceCursed && !bDoT && Has(Source, EDLCurse::Jinx) && FMath::FRand() < JinxHealChance)
	{
		const float Heal = InOutDamage;
		InOutDamage = 0.f;
		return Heal;
	}
	return 0.f;
}

float DLCurses::GetNoticeRangeMult(const AActor* Hero)
{
	return HasOn(Hero, EDLCurse::AggroRange) ? DLCursesPrivate::AggroRangeMult : 1.f;
}

float DLCurses::GetKnockbackMult(const AActor* Target)
{
	return HasOn(Target, EDLCurse::Feather) ? DLCursesPrivate::FeatherKnockbackMult : 1.f;
}

bool DLCurses::IgnoresFallDamage(const AActor* Hero)
{
	return HasOn(Hero, EDLCurse::Feather);
}

bool DLCurses::ArePotionsBlocked(const UAbilitySystemComponent* ASC)
{
	if (!Has(ASC, EDLCurse::RedMist)) { return false; }
	const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();
	return Set && Set->GetHealth() < Set->GetLife() * DLCursesPrivate::RedMistHealthFraction;
}

bool DLCurses::IsBlockingDisabled(const UAbilitySystemComponent& ASC)
{
	return Has(&ASC, EDLCurse::Dancer);
}

bool DLCurses::CanDodge(const AActor* Hero)
{
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Hero);
	if (!Has(ASC, EDLCurse::DodgeRecast)) { return true; }
	const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();
	return !Set || Set->GetManaCurrent() >= UDLAbilitySettings::Get()->MirrorDanceManaCost;
}

float DLCurses::GetHealthCostPerMana(const UAbilitySystemComponent* ASC)
{
	return Has(ASC, EDLCurse::BloodMagic) ? FMath::Max(0.01f, UDLAbilitySettings::Get()->BloodMagicHealthPerMana) : 0.f;
}

FName DLCurses::RollChaosElement()
{
	static const FName Elements[] = { TEXT("fire"), TEXT("frost"), TEXT("storm"), TEXT("poison"), TEXT("shadow"), TEXT("holy"), TEXT("arcane") };
	return Elements[FMath::RandHelper(UE_ARRAY_COUNT(Elements))];
}

void DLCurses::ApplySelfDamage(UAbilitySystemComponent* ASC, float Amount)
{
	if (!ASC || Amount <= 0.f || !ASC->GetOwnerActor() || !ASC->GetOwnerActor()->HasAuthority()) { return; }
	if (DLCursesPrivate::IsHeroInactive(ASC) || ASC->HasMatchingGameplayTag(DLAbilityTags::State_Invulnerable)) { return; }
	// God cheat / can't-be-damaged: ApplyModToAttribute below skips UDLAttributeSet::PreGameplayEffectExecute's guard.
	if (const AActor* CurseSelfAvatar = ASC->GetAvatarActor(); CurseSelfAvatar && !CurseSelfAvatar->CanBeDamaged()) { return; }
	// Post-revive protection (UDLDeathComponent): no curse self-damage either.
	if (ASC->HasMatchingGameplayTag(DLTags::State_ReviveProtection)) { return; }
	const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();
	if (!Set || Set->GetHealth() <= 0.f) { return; }
	const float Room = UDLAbilitySettings::Get()->bCurseSelfDamageCanKill ? Set->GetHealth() : Set->GetHealth() - 1.f;
	const float Damage = FMath::Min(Amount, Room);
	if (Damage <= 0.f) { return; }
	// A direct Health modifier: self-applied, so a lethal one (bCurseSelfDamageCanKill) has no killer and goes through
	// UDLAttributeSet::HandleZeroHealth -> the death component (free revive, Revive window) like fall damage.
	ASC->ApplyModToAttribute(UDLAttributeSet::GetHealthAttribute(), EGameplayModOp::Additive, -Damage);
}

// ================================================================================================ skill component runtime

void UDLSkillComponent::RefreshCurseRuntime()
{
	UWorld* W = GetWorld();
	if (!W || !GetOwner() || !GetOwner()->HasAuthority()) { return; }
	if (AppliedCurses.Num() > 0)
	{
		if (!W->GetTimerManager().IsTimerActive(CurseTimer))
		{
			EruptionClock = 0.f;
			LightningClock = 0.f;
			W->GetTimerManager().SetTimer(CurseTimer, this, &UDLSkillComponent::CurseTick, 0.5f, true);
		}
		CurseTick(); // conditional attributes right away (a Red Mist pick at low health)
		return;
	}
	// No curse left (new life, trainer swap does not remove curses, but a reset does): stop everything.
	W->GetTimerManager().ClearTimer(CurseTimer);
	FrenzyStacks = 0;
	FrenzyExpireTime = 0.f;
	if (bFrenzyHoldsCombat)
	{
		bFrenzyHoldsCombat = false;
		UDLCombatMeterComponent* Meter = UDLCombatMeterComponent::FindFor(GetPlayerState());
		if (Meter && !Meter->IsInCombat()) { Meter->Server_SetCombatTag(false); }
	}
	if (UAbilitySystemComponent* ASC = GetASC()) { UpdateCurseConditionalAttributes(ASC, 0); }
	LastCastSkill = NAME_None;
	LastCastInput = INDEX_NONE;
	FreeCastSkill = NAME_None;
}

void UDLSkillComponent::UpdateCurseConditionalAttributes(UAbilitySystemComponent* ASC, uint8 Mask)
{
	if (!ASC) { return; }
	if (Mask == CurseConditionalMask && (Mask == 0 || CurseConditionalHandle.IsValid())) { return; }
	if (CurseConditionalHandle.IsValid()) { ASC->RemoveActiveGameplayEffect(CurseConditionalHandle); }
	CurseConditionalHandle = FActiveGameplayEffectHandle();
	CurseConditionalMask = Mask;
	if (Mask == 0) { return; }

	TMap<FName, float> Sum;
	if (Mask & 1) { Sum.Add(FName(TEXT("Data.Attr.AttackSpeedPct")), DLCursesPrivate::RedMistAttackSpeed); } // Red Mist
	if (Mask & 2) { Sum.Add(FName(TEXT("Data.Attr.Lifesteal")), DLCursesPrivate::VampireNightLifesteal); }  // Nightborn at night
	TSubclassOf<UGameplayEffect> GE = UDLAbilitySettings::Get()->CardAttributesEffect.LoadSynchronous();
	if (!GE) { GE = UDLGE_CardAttributes::StaticClass(); }
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, 1.f, ASC->MakeEffectContext());
	if (!Spec.IsValid()) { return; }
	UDLGE_CardAttributes::FillSpec(*Spec.Data.Get(), Sum);
	CurseConditionalHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
}

void UDLSkillComponent::CurseTick()
{
	using namespace DLCursesPrivate;
	constexpr float Dt = 0.5f;
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	UAbilitySystemComponent* ASC = GetASC();
	APlayerState* PS = GetPlayerState();
	APawn* Pawn = PS ? PS->GetPawn() : nullptr;
	const float Now = ServerNow();

	// Frenzy: stacks fall off 10 s after the last kill; while they last the hero cannot leave combat.
	if (FrenzyStacks > 0 && Now >= FrenzyExpireTime) { FrenzyStacks = 0; }
	UDLCombatMeterComponent* Meter = UDLCombatMeterComponent::FindFor(PS);
	if (FrenzyStacks > 0 && DLCurses::Has(ASC, EDLCurse::Frenzy) && Meter)
	{
		Meter->LastPersonalCombatTime = Now;   // same clock as the meter subsystem (server world time)
		Meter->Server_SetCombatTag(true);
		bFrenzyHoldsCombat = true;
	}
	else if (bFrenzyHoldsCombat)
	{
		bFrenzyHoldsCombat = false;
		if (Meter && !Meter->IsInCombat()) { Meter->Server_SetCombatTag(false); } // inside a fight the meter's timeout drops it
	}

	if (!ASC || !Pawn) { return; }
	const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();
	if (!Set) { return; }
	const bool bInactive = IsHeroInactive(ASC) || Set->GetHealth() <= 0.f;
	const bool bNight = DLCurses::IsNight(Pawn);
	const float Life = FMath::Max(1.f, Set->GetLife());

	uint8 Mask = 0;
	if (!bInactive)
	{
		if (DLCurses::Has(ASC, EDLCurse::RedMist) && Set->GetHealth() < Life * RedMistHealthFraction) { Mask |= 1; }
		if (DLCurses::Has(ASC, EDLCurse::Vampire) && bNight) { Mask |= 2; }
	}
	UpdateCurseConditionalAttributes(ASC, Mask);
	if (bInactive) { return; }

	const bool bInCombat = ASC->HasMatchingGameplayTag(DLAbilityTags::State_InCombat);
	float Drain = 0.f;
	if (DLCurses::Has(ASC, EDLCurse::Hunger) && !bInCombat) { Drain += Life * HungerDrainPerSec * Dt; }
	if (DLCurses::Has(ASC, EDLCurse::Vampire) && !bNight) { Drain += Life * VampireBurnPerSec * Dt; }
	if (DLCurses::Has(ASC, EDLCurse::Overcharge) && Set->GetMana() > 0.f && Set->GetManaCurrent() > Set->GetMana() * OverchargeManaFraction)
	{
		Drain += Life * OverchargeDrainPerSec * Dt;
	}
	DLCurses::ApplySelfDamage(ASC, Drain);

	// Unstable Ground: only in a fight (guess), so a hero idling in town is not shaken every 10 s.
	if (DLCurses::Has(ASC, EDLCurse::Eruption) && bInCombat)
	{
		EruptionClock += Dt;
		if (EruptionClock >= FMath::Max(1.f, S->EruptionIntervalSec)) { EruptionClock = 0.f; StartEruption(); }
	}
	else { EruptionClock = 0.f; }

	if (DLCurses::Has(ASC, EDLCurse::LightningRod))
	{
		LightningClock += Dt;
		if (LightningClock >= FMath::Max(0.5f, S->LightningRodIntervalSec))
		{
			LightningClock = 0.f;
			LightningRodStrike(DLCurses::IsThunderstormAt(Pawn, Pawn->GetActorLocation()));
		}
	}
}

void UDLSkillComponent::StartEruption()
{
	UAbilitySystemComponent* ASC = GetASC();
	AActor* Avatar = ASC ? ASC->GetAvatarActor() : nullptr;
	if (!Avatar || !GetWorld()) { return; }
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	const FVector Center = Avatar->GetActorLocation();
	const FDLSkillParams P = DLCursesPrivate::CurseHitParams(TEXT("earth"), S->EruptionWeaponDamagePct, S->EruptionRadiusCm);
	// Warning first (small area cue on the spot), then the eruption: stepping away dodges the self hit.
	UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Area, P, Center, FVector::UpVector, nullptr, P.VisualScale * 0.5f);
	TWeakObjectPtr<UAbilitySystemComponent> WeakASC = ASC;
	TWeakObjectPtr<AActor> WeakAvatar = Avatar;
	FTimerHandle H;
	GetWorld()->GetTimerManager().SetTimer(H, FTimerDelegate::CreateWeakLambda(this, [WeakASC, WeakAvatar, Center, P]()
	{
		UAbilitySystemComponent* A = WeakASC.Get();
		AActor* Hero = WeakAvatar.Get();
		if (!A || !Hero || !Hero->HasAuthority()) { return; }
		FDLSkillHitContext Ctx;
		Ctx.SourceASC = A;
		Ctx.SourceAvatar = Hero;
		Ctx.Params = P;
		Ctx.bPrimary = false;   // no on-hit procs or ultimate meter from a curse
		Ctx.Origin = Center;
		TArray<AActor*> Targets;
		UDLSkillCombat::GatherTargets(Hero, Hero, Center, P.RadiusCm, Targets);
		for (AActor* T : Targets) { UDLSkillCombat::ApplySkillHit(Ctx, T, T->GetActorLocation()); }
		UDLSkillCombat::ExecuteCue(A, DLAbilityTags::GameplayCue_Skill_Area, P, Center, FVector::UpVector, nullptr, P.VisualScale);
		// "It can hit you too": the hero still standing on the spot takes the same 300% weapon damage.
		if (FVector::DistSquared2D(Hero->GetActorLocation(), Center) <= FMath::Square(P.RadiusCm))
		{
			if (const UDLAttributeSet* Set = A->GetSet<UDLAttributeSet>())
			{
				DLCurses::ApplySelfDamage(A, Set->GetWeaponDamage() * P.WeaponDamagePct / 100.f);
			}
		}
	}), FMath::Max(0.1f, S->EruptionWarningSec), false);
}

void UDLSkillComponent::LightningRodStrike(bool bThunderstorm)
{
	UAbilitySystemComponent* ASC = GetASC();
	AActor* Avatar = ASC ? ASC->GetAvatarActor() : nullptr;
	if (!Avatar) { return; }
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	const FDLSkillParams P = DLCursesPrivate::CurseHitParams(TEXT("storm"), S->LightningRodWeaponDamagePct, 150.f);
	TArray<AActor*> Targets;
	UDLSkillCombat::GatherTargets(this, Avatar, Avatar->GetActorLocation(), S->LightningRodRangeCm, Targets);
	if (Targets.Num() > 0)
	{
		AActor* T = Targets[FMath::RandHelper(Targets.Num())];
		FDLSkillHitContext Ctx;
		Ctx.SourceASC = ASC;
		Ctx.SourceAvatar = Avatar;
		Ctx.Params = P;
		Ctx.bPrimary = false;
		Ctx.Origin = T->GetActorLocation() + FVector(0.f, 0.f, 1500.f); // from the sky
		UDLSkillCombat::ApplySkillHit(Ctx, T, T->GetActorLocation());   // impact cue included
	}
	if (bThunderstorm)
	{
		UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Impact, P, Avatar->GetActorLocation(), FVector::UpVector, Avatar, 1.f);
		if (const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>())
		{
			DLCurses::ApplySelfDamage(ASC, Set->GetWeaponDamage() * P.WeaponDamagePct / 100.f);
		}
	}
}

void UDLSkillComponent::CurseOnKill(const FGameplayEventData* Payload)
{
	using namespace DLCursesPrivate;
	UAbilitySystemComponent* ASC = GetASC();
	if (!Payload || !DLCurses::HasAny(ASC) || IsHeroInactive(ASC)) { return; }
	const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>();

	if (DLCurses::Has(ASC, EDLCurse::Hunger) && Set && Set->GetHealth() > 0.f)
	{
		const float Heal = FMath::Min(Set->GetLife() * HungerKillRestore, Set->GetLife() - Set->GetHealth());
		if (Heal > 0.f) { ASC->ApplyModToAttribute(UDLAttributeSet::GetHealthAttribute(), EGameplayModOp::Additive, Heal); }
		UDLSkillCombat::RestoreMana(ASC, Set->GetMana() * HungerKillRestore);
	}
	if (DLCurses::Has(ASC, EDLCurse::Frenzy))
	{
		FrenzyStacks = FMath::Min(FrenzyMaxStacks, FrenzyStacks + 1);
		FrenzyExpireTime = ServerNow() + FrenzySeconds;
	}
	if (DLCurses::Has(ASC, EDLCurse::Jinx) && FMath::FRand() < JinxItemChance)
	{
		// One extra gear item. It follows the kill loot path (owner decision 3): with the pack item tables loaded it is a
		// pack item handed to this hero through the loot distribution rules (bag below the Need/Greed threshold, else
		// reserved on the ground for him); otherwise the prototype roller the enemy's fallback drops use (DLLoot).
		const ADLEnemyCharacter* Victim = Cast<ADLEnemyCharacter>(Payload->Target.Get());
		UWorld* World = GetWorld();
		if (Victim && World)
		{
			FRandomStream LootStream(FMath::Rand());
			const float MagicFind = Set ? Set->GetMagicFind() : 0.f;
			const EDLRarity Rarity = DLLoot::RollRarity(LootStream, MagicFind, 1.f);
			const int32 ItemLevel = FMath::Max(1, Victim->GetCharacterLevel());
			const float Angle = LootStream.FRandRange(0.f, 2.f * PI);
			const FVector DropAt = Victim->GetActorLocation() + FVector(FMath::Cos(Angle) * 80.f, FMath::Sin(Angle) * 80.f, 0.f);
			UDLLootSubsystem* PackLoot = World->GetSubsystem<UDLLootSubsystem>();
			UDLLootDistributionSubsystem* PackDist = World->GetSubsystem<UDLLootDistributionSubsystem>();
			APlayerState* HeroPS = GetPlayerState();
			bool bPackDropped = false;
			if (PackLoot && PackDist && HeroPS && PackLoot->HasItemTables() && UDLInventoryComponent::FindFor(HeroPS))
			{
				const FDLItemInstance PackItem = PackLoot->RollItem(Rarity, ItemLevel);
				if (PackItem.IsValid())
				{
					FDLLootResult Extra;
					Extra.Items.Add(PackItem);
					Extra.bPersonal = true; // the curse's extra item is this hero's
					PackDist->DistributeResult(HeroPS, DropAt, Extra, FText::FromString(Victim->GetDisplayName()));
					bPackDropped = true;
				}
			}
			if (!bPackDropped)
			{
				const FDLItem Item = DLLoot::RollItem(LootStream, ItemLevel, Rarity);
				ADLLootPickup::SpawnLoot(World, Item, DropAt);
			}
		}
	}
}

// ------------------------------------------------------------------------------------------------ dodge / casts

void UDLSkillComponent::NotifySkillCast(FName Skill, int32 InputID)
{
	if (Skill.IsNone() || InputID == UltimateInput || Skill == UDLAbilitySettings::Get()->PairedUltimateSkill) { return; }
	if (Skill == FreeCastSkill) { FreeCastSkill = NAME_None; FreeCastUntil = 0.f; } // the dodge's free recast is used up
	LastCastSkill = Skill;
	LastCastInput = InputID;
}

bool UDLSkillComponent::IsFreeCast(FName Skill) const
{
	const UWorld* W = GetWorld();
	return W && !Skill.IsNone() && Skill == FreeCastSkill && W->GetTimeSeconds() <= FreeCastUntil;
}

void UDLSkillComponent::NotifyDodge()
{
	UAbilitySystemComponent* ASC = GetASC();
	UWorld* W = GetWorld();
	if (ASC && GetOwner()->HasAuthority()) { FDLSupportGemRuntime::OnDodge(ASC); } // R5: Cast on Dodge gem (server)
	if (ASC && GetOwner()->HasAuthority()) { FDLRedUltRuntime::OnDodge(ASC); }     // boss_ultimates: dodge counter, dodge i-frames
	if (!ASC || !W || !DLCurses::HasAny(ASC)) { return; }
	const UDLAbilitySettings* S = UDLAbilitySettings::Get();
	const bool bAuth = GetOwner()->HasAuthority();
	AActor* Avatar = ASC->GetAvatarActor();

	if (DLCurses::Has(ASC, EDLCurse::DodgeRecast))
	{
		if (bAuth)
		{
			if (const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>())
			{
				const float Cost = FMath::Min(S->MirrorDanceManaCost, Set->GetManaCurrent());
				if (Cost > 0.f) { ASC->ApplyModToAttribute(UDLAttributeSet::GetManaCurrentAttribute(), EGameplayModOp::Additive, -Cost); }
			}
		}
		if (!LastCastSkill.IsNone())
		{
			// Server and client each open the window on their own dodge; the owning client casts (the skill is
			// LocalPredicted), a little later so the dodge move reaches the server before the activation does.
			FreeCastSkill = LastCastSkill;
			FreeCastUntil = W->GetTimeSeconds() + FMath::Max(0.2f, S->MirrorDanceWindowSec);
			const APawn* Pawn = Cast<APawn>(Avatar);
			if (Pawn && Pawn->IsLocallyControlled())
			{
				W->GetTimerManager().SetTimer(MirrorDanceTimer, this, &UDLSkillComponent::MirrorDanceRecast, 0.1f, false);
			}
		}
	}

	if (bAuth && Avatar && DLCurses::Has(ASC, EDLCurse::Dancer) && !DLCursesPrivate::IsHeroInactive(ASC))
	{
		// Death Dancer: the dodge itself hits everything around the start point.
		const FDLSkillParams P = DLCursesPrivate::CurseHitParams(TEXT("phys"), S->DancerDodgeWeaponDamagePct, S->DancerDodgeRadiusCm);
		FDLSkillHitContext Ctx;
		Ctx.SourceASC = ASC;
		Ctx.SourceAvatar = Avatar;
		Ctx.Params = P;
		Ctx.bPrimary = false;
		Ctx.Origin = Avatar->GetActorLocation();
		TArray<AActor*> Targets;
		UDLSkillCombat::GatherTargets(this, Avatar, Ctx.Origin, P.RadiusCm, Targets);
		for (AActor* T : Targets) { UDLSkillCombat::ApplySkillHit(Ctx, T, T->GetActorLocation()); }
		UDLSkillCombat::ExecuteCue(ASC, DLAbilityTags::GameplayCue_Skill_Area, P, Ctx.Origin, FVector::UpVector, nullptr, P.VisualScale);
	}
}

void UDLSkillComponent::MirrorDanceRecast()
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC || !IsFreeCast(FreeCastSkill)) { return; }
	const FGameplayTag SkillTag = UDLSkillCombat::SkillTag(FreeCastSkill);
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.InputID == LastCastInput && Spec.GetDynamicSpecSourceTags().HasTagExact(SkillTag))
		{
			ASC->TryActivateAbility(Spec.Handle);
			return;
		}
	}
}

// ------------------------------------------------------------------------------------------------ body (every machine)

void UDLSkillComponent::CurseBodyTick()
{
	using namespace DLCursesPrivate;
	APlayerState* PS = GetPlayerState();
	APawn* Pawn = PS ? PS->GetPawn() : nullptr;
	ACharacter* C = Cast<ACharacter>(Pawn);
	if (!C) { return; }
	if (C != CurseBodyPawn.Get())
	{
		// New pawn (respawn, possession): its own defaults are the base.
		CurseBodyPawn = C;
		CurseBodyBaseScale = C->GetActorScale3D();
		CurseBodyBaseJumpZ = C->GetCharacterMovement() ? C->GetCharacterMovement()->JumpZVelocity : 0.f;
		CurseBodyScaleMult = 1.f;
		CurseBodyJumpMult = 1.f;
	}
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(C);
	const bool bAny = DLCurses::HasAny(ASC);
	if (!bAny && FMath::IsNearlyEqual(CurseBodyScaleMult, 1.f) && FMath::IsNearlyEqual(CurseBodyJumpMult, 1.f)) { return; }

	float Scale = 1.f;
	if (DLCurses::Has(ASC, EDLCurse::Giant)) { Scale *= GiantScale; }
	if (DLCurses::Has(ASC, EDLCurse::Tiny)) { Scale *= TinyScale; }
	if (!FMath::IsNearlyEqual(Scale, CurseBodyScaleMult))
	{
		UCapsuleComponent* Capsule = C->GetCapsuleComponent();
		const float OldHalf = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f;
		C->SetActorScale3D(CurseBodyBaseScale * Scale);
		const float NewHalf = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f;
		if (NewHalf > OldHalf) { C->AddActorWorldOffset(FVector(0.f, 0.f, NewHalf - OldHalf)); } // keep the feet on the ground
		CurseBodyScaleMult = Scale;
	}

	const float Jump = DLCurses::Has(ASC, EDLCurse::Feather) ? FeatherJumpMult : 1.f;
	UCharacterMovementComponent* Move = C->GetCharacterMovement();
	const UDLMountComponent* Mount = UDLMountComponent::FindFor(C);
	// The mount owns the jump while riding (it sets and resets JumpZVelocity itself); re-applied after dismounting.
	if (Move && CurseBodyBaseJumpZ > 0.f && !(Mount && Mount->IsMounted()) && (!FMath::IsNearlyEqual(Jump, 1.f) || !FMath::IsNearlyEqual(CurseBodyJumpMult, 1.f)))
	{
		Move->JumpZVelocity = CurseBodyBaseJumpZ * Jump;
		CurseBodyJumpMult = Jump;
	}
}
