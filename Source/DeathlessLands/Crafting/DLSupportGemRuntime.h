// DeathlessLands - R5 group 5: the support-gem mod keys that UDLSkillDataSubsystem::ResolveParams cannot fold into the
// skill params (they need the hit, the cost, the cast, the dodge or the kill). Server-authoritative; every function is
// a no-op when the hero has no UDLSkillSupportComponent or the skill has no linked gem with that key.
//
//   Hit (UDLSkillCombat::ApplySkillHit)   NearAllyDamagePct, EveryThirdHitDamagePct (+% bonus), RepeatDamagePct
//                                         (extra-hit share), ManaOnHitPctOfMax, NearAllyHealPctPerHit, FortifyDRPct,
//                                         TriggerOnCritChancePct (melee crit casts the linked skill), KillGoldFindPct /
//                                         KillMagicFindPct / KillMaterialFindPct (find bonus for the killing blow),
//                                         ApplyToSpec (Support.<Key> SetByCaller + Support.Gem.* tags on the damage spec)
//   Status (UDLSkillCombat::ApplyStatus)  BleedDamagePct (Bleed DoT), StunDurationSec (Stun length)
//   Projectile split                      ForkDamagePct
//   Echo (Deliver)                        EchoDamagePct
//   Cost / cooldown                       CostsLifeInsteadOfMana, LifeCostPctOfMax, FreeBelowLifePct
//   Cast (ActivateAbility)                TwinSoulCount/DamagePct, MirrorCount/DamagePct, StormStrikeTargets/DamagePct,
//                                         CascadeCount, EveryThirdHit counter
//   Dodge (UDLSkillComponent::NotifyDodge) TriggerOnDodgeCooldownSec
//   Kill (UDLSkillComponent::OnKillEvent) RecastOnKillChancePct, CooldownRefundOnMultiKill, BurnGroundSec
//   Params (ResolveParams)                NoElementalDamage (drops the Added* element share, element -> phys)
#pragma once

#include "CoreMinimal.h"
#include "GameplayEffectTypes.h"

class AActor;
class UAbilitySystemComponent;
struct FDLSkillHitContext;
struct FGameplayEventData;

struct DEATHLESSLANDS_API FDLSupportGemRuntime
{
	/** Value of a linked gem key for this hero's skill (0 without). */
	static float Get(const AActor* Avatar, FName Skill, const TCHAR* Key);

	// ---- hit
	static float HitBonusPct(const FDLSkillHitContext& Ctx, const AActor* Target);
	static float ExtraHitMult(const FDLSkillHitContext& Ctx, float Default);
	static float ForkMult(const FDLSkillHitContext& Ctx, float Default);
	static float EchoMult(const AActor* Avatar, FName Skill);
	static void DecorateDamageSpec(const FDLSkillHitContext& Ctx, const FGameplayEffectSpecHandle& Spec);
	static void TweakStatus(const FDLSkillHitContext& Ctx, FName Status, float& InOutMagnitude, float& InOutDuration);

	// ---- cost / cooldown (UDLGameplayAbility_Skill)
	/** -1 = no gem rule, 0 = cannot pay, 1 = can pay. */
	static int32 CheckCost(const UAbilitySystemComponent* ASC, FName Skill, float ManaCost);
	/** True when the gem paid the cost itself (life) or made it free; false = pay mana as usual. Life costs are server only. */
	static bool ApplyCost(UAbilitySystemComponent* ASC, FName Skill, float ManaCost, bool bAuthority);
	static bool IgnoresCooldown(const UAbilitySystemComponent* ASC, FName Skill);

	// ---- cast, dodge, kill (server)
	static void OnSkillCast(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint, float DeliverDelay);
	static void OnDodge(UAbilitySystemComponent* ASC);
	static void OnSkillKill(UAbilitySystemComponent* ASC, FName Skill, const FGameplayEventData* Payload);
};

/** Around the damage spec of one skill hit (server): kill-find bonus, crit capture and the on-hit gem procs. */
struct DEATHLESSLANDS_API FDLSupportGemHitScope
{
	FDLSupportGemHitScope(const FDLSkillHitContext& InCtx, AActor* InTarget);
	~FDLSupportGemHitScope();

private:
	const FDLSkillHitContext& Ctx;
	TWeakObjectPtr<AActor> Target;
	TWeakObjectPtr<UAbilitySystemComponent> SourceASC;
	FDelegateHandle CritHandle;
	TWeakObjectPtr<UObject> TargetSet;
	float GoldBump = 0.f, MagicBump = 0.f, MaterialBump = 0.f;
	bool bActive = false;
	bool bCrit = false;
};
