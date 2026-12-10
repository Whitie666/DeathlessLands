#include "GAS/DLAbilities.h"
#include "Abilities/DLAttributeSet.h"
#include "Core/DLGameData.h"
#include "Core/DLGameplayTags.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAbilitySettings.h"
#include "AbilitySystemComponent.h"
#include "Combat/DLProjectile.h"
#include "GAS/DLRangedAbilities.h"
#include "Breach/DLBreachActors.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "DeathlessLands.h"
#include "Traversal/DLTraversalTypes.h"
#include "Animation/DLHeroAnimSettings.h"   // heavy_charge
#include "Abilities/DLSkillMoveSettings.h"   // dash_direction
// dash_direction (8 Dec): direction of a prototype Dash-shape skill (see Abilities/DLSkillMoveSettings.h).
namespace DLDashDirectionPrivate
{
	static FVector DashDirection(const ADLHeroCharacter* Hero, float Distance)
	{
		const FVector Look = FRotator(0.f, Hero->GetControlRotation().Yaw, 0.f).Vector();
		const UDLSkillMoveSettings* S = UDLSkillMoveSettings::Get();
		const ADLCharacterBase* Target = Hero->GetCurrentTarget();
		if (Target && S->TargetAssistAngleDeg > 0.f)
		{
			const FVector To = Target->GetActorLocation() - Hero->GetActorLocation();
			const FVector ToDir = To.GetSafeNormal2D();
			if (!ToDir.IsNearlyZero() && To.Size2D() <= FMath::Max(Distance, 300.f) + S->TargetAssistExtraCm
				&& FVector::DotProduct(ToDir, Look) >= FMath::Cos(FMath::DegreesToRadians(S->TargetAssistAngleDeg)))
			{
				return ToDir;
			}
		}
		return Look;
	}
}

// ===================== Weapon attack =====================

UDLGA_WeaponAttack::UDLGA_WeaponAttack()
{
	ActivationOwnedTags.AddTag(DLTags::State_Attacking);
	ActivationBlockedTags.AddTag(DLTags::State_Attacking);
	// No State.Casting block: instant spells combine with swings (no global cooldown, Whitie 3 Dec). Committed casts
	// lock both through State.AnimLocked (UDLGameplayAbility base).
}

bool UDLGA_WeaponAttack::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}
	const ADLHeroCharacter* Hero = GetHeroFrom(ActorInfo);
	return Hero && Hero->CanStartAttack();
}

void UDLGA_WeaponAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	ADLHeroCharacter* Hero = GetHero();
	if (!Hero || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	UE_LOG(LogDeathless, Verbose, TEXT("[%s] %s starts %s attack"), Hero->HasAuthority() ? TEXT("server") : TEXT("client"), *Hero->GetDisplayName(), bHeavy ? TEXT("heavy") : TEXT("light"));
	Hand = Hero->GetAttackHand();
	const float Interval = IntervalMult / Hero->GetAttacksPerSecond();
	Hero->ConsumeAttack(Interval);
	Hero->FaceDirection(Hero->GetAimDirection());

	// The swing itself is quick; the rest of the interval you can move freely.
	SwingWindup = FMath::Min(bHeavy ? 0.5f : 0.3f, Interval * 0.35f);
	Hero->PlayAction(bHeavy ? FName(TEXT("HeavyAttack")) : FName(TEXT("LightAttack")), FMath::Clamp(Interval * 0.8f, 0.3f, bHeavy ? 1.4f : 1.1f));
	WaitThen(SwingWindup, GET_FUNCTION_NAME_CHECKED(UDLGA_WeaponAttack, OnSwingHit));
}

void UDLGA_WeaponAttack::OnSwingHit()
{
	ADLHeroCharacter* Hero = GetHero();
	if (!Hero || Hero->IsDead())
	{
		EndSelf(true);
		return;
	}

	if (Hero->HasAuthority())
	{
		const FVector Origin = Hero->GetActorLocation();
		const FVector Forward = Hero->GetActorForwardVector().GetSafeNormal2D();

		if (Hand.bRanged)
		{
			bool bCrit = false;
			const float Damage = Hero->RollDamage(DamageMult, Hand.bSpell, Hand.CritChance, bCrit, Hand.WeaponDamage);
			const FVector Dir = Hero->GetAimDirection();
			ADLProjectile::Launch(Hero, Origin + Dir * 60.f + FVector(0.f, 0.f, 40.f), Dir, Damage, bCrit, bHeavy ? 150.f : 0.f, 0.f,
				Hand.Element, bHeavy ? FName(TEXT("HeavyAttack")) : FName(TEXT("LightAttack")), Hand.Reach * 1.5f, 0.f);
		}
		else
		{
			const float Reach = Hand.Reach * (bHeavy ? 1.15f : 1.f) * ReachMult + 40.f;   // heavy_charge: ReachMult
			for (ADLCharacterBase* Target : Hero->FindHostilesInArc(Reach, bHeavy ? 0.2f : 0.35f))
			{
				bool bCrit = false;
				const float Damage = Hero->RollDamage(DamageMult, Hand.bSpell, Hand.CritChance, bCrit, Hand.WeaponDamage);
				Hero->DealDamageTo(Target, Damage, bCrit, 0.f, bHeavy ? 350.f : 0.f);
			}
			{
				// Breach Hearts are plain actors, not ADLCharacterBase: the same swing hits them here.
				bool bHeartCrit = false;
				const float HeartDamage = Hero->RollDamage(DamageMult, Hand.bSpell, Hand.CritChance, bHeartCrit, Hand.WeaponDamage);
				ADLBreachHeart::DamageHeartsNear(Hero, Origin, Forward, Reach, bHeavy ? 0.2f : 0.35f, HeartDamage);
			}

			FDLSpellCue Cue;
			Cue.SkillId = bHeavy ? FName(TEXT("HeavyAttack")) : FName(TEXT("LightAttack"));
			Cue.Shape = EDLSkillShape::MeleeArc;
			Cue.Element = Hand.Element;
			Cue.Start = Origin;
			Cue.End = Origin + Forward * Reach;
			Cue.Radius = Reach;
			Cue.Duration = 0.2f;
			Hero->Multicast_SpellCue(Cue);
		}
	}

	WaitThen(SwingWindup * 0.6f, GET_FUNCTION_NAME_CHECKED(UDLGA_WeaponAttack, OnSwingDone));
}

void UDLGA_WeaponAttack::OnSwingDone()
{
	EndSelf(false);
}

UDLGA_LightAttack::UDLGA_LightAttack()
{
	bHeavy = false;
	DamageMult = 1.f;
	IntervalMult = 1.f;
}

UDLGA_HeavyAttack::UDLGA_HeavyAttack()
{
	bHeavy = true;
	DamageMult = 2.5f;
	IntervalMult = 2.f;
}

// ---- heavy_charge (Whitie 8 Dec): hold right click to charge, let go to strike ----

void UDLGA_HeavyAttack::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	// Per-actor instance: start every press from the class defaults.
	const UDLGA_HeavyAttack* Defaults = GetDefault<UDLGA_HeavyAttack>();
	DamageMult = Defaults->DamageMult;
	ReachMult = 1.f;
	bCharging = false;
	bAddedRoot = false;

	ADLHeroCharacter* Hero = GetHero();
	const UDLHeroAnimSettings* Set = UDLHeroAnimSettings::Get();
	const FDLAttackHand H = Hero ? Hero->GetAttackHand() : FDLAttackHand();
	// Wands, chakrams, bows...: the old instant heavy (bows charge in the ranged component).
	// Rebuild: the magic staff charges like a melee heavy, then fires a bigger bolt (OnSwingHit takes the ranged path).
	const bool bChargedCaster = H.Type == EDLWeaponType::MagicStaff;
	if (!Hero || (H.bRanged && !bChargedCaster) || Set->HeavyMaxChargeSec <= 0.f)
	{
		Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
		return;
	}
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	Hand = H;
	bCharging = true;
	ChargeStartTime = Hero->GetWorld()->GetTimeSeconds();
	Hero->FaceDirection(Hero->GetAimDirection());
	if (Set->bHeavyChargeRoots)
	{
		if (UAbilitySystemComponent* ASC = Hero->GetAbilitySystemComponent())
		{
			ASC->AddLooseGameplayTag(DLAbilityTags::State_Rooted);
			bAddedRoot = true;
		}
	}
	Hero->PlayAction(FName(TEXT("HeavyCharge")), Set->HeavyMaxChargeSec);
	// Holding on past full charge strikes by itself.
	WaitThen(Set->HeavyMaxChargeSec + 1.f, GET_FUNCTION_NAME_CHECKED(UDLGA_HeavyAttack, OnChargeTimeout));

	// Server: the client's release can arrive before the activation.
	float Pending = 0.f;
	if (Hero->HasAuthority() && Hero->ConsumePendingHeavyRelease(Pending))
	{
		ReleaseCharge(Pending);
	}
	// Owning client: the button may already be up (a very quick tap).
	else if (Hero->IsLocallyControlled() && !Hero->IsHeavyHeld())
	{
		Hero->ReleaseHeavyChargeLocal();
	}
}

float UDLGA_HeavyAttack::ReleaseCharge(float Frac)
{
	ADLHeroCharacter* Hero = GetHero();
	if (!bCharging || !Hero || Hero->IsDead())
	{
		return 0.f;
	}
	bCharging = false;
	const UDLHeroAnimSettings* Set = UDLHeroAnimSettings::Get();
	const float Held = (float)(Hero->GetWorld()->GetTimeSeconds() - ChargeStartTime);
	const float MaxSec = FMath::Max(0.05f, Set->HeavyMaxChargeSec);
	if (Frac < 0.f)
	{
		Frac = Held < Set->HeavyTapSec ? 0.f : Held / MaxSec;
	}
	if (Hero->HasAuthority() && !Hero->IsLocallyControlled())
	{
		Frac = FMath::Min(Frac, (Held + 0.25f) / MaxSec);   // the client's number, but never more than it held here
	}
	Frac = FMath::Clamp(Frac, 0.f, 1.f);

	if (bAddedRoot)
	{
		if (UAbilitySystemComponent* ASC = Hero->GetAbilitySystemComponent())
		{
			ASC->RemoveLooseGameplayTag(DLAbilityTags::State_Rooted);
		}
		bAddedRoot = false;
	}

	DamageMult = GetDefault<UDLGA_HeavyAttack>()->DamageMult * (1.f + Set->HeavyChargeDamageBonus * Frac);
	ReachMult = 1.f + Set->HeavyChargeReachBonus * Frac;
	const float Interval = IntervalMult / FMath::Max(0.05f, Hero->GetAttacksPerSecond());
	Hero->ConsumeAttack(Interval);
	Hero->FaceDirection(Hero->GetAimDirection());
	// A charged swing is already wound up: the blow lands quickly after letting go.
	SwingWindup = Frac > 0.f ? FMath::Min(0.25f, Interval * 0.25f) : FMath::Min(0.5f, Interval * 0.35f);
	Hero->PlayAction(FName(TEXT("HeavyAttack")), FMath::Clamp(Interval * 0.8f, 0.3f, 1.4f));
	UE_LOG(LogDeathless, Verbose, TEXT("%s heavy released, charge %.2f, damage x%.2f"), *Hero->GetDisplayName(), Frac, DamageMult);
	WaitThen(SwingWindup, GET_FUNCTION_NAME_CHECKED(UDLGA_HeavyAttack, OnSwingHit));   // inherited UFUNCTION
	return Frac;
}

void UDLGA_HeavyAttack::OnChargeTimeout()
{
	if (bCharging)
	{
		ReleaseCharge(1.f);
	}
}

void UDLGA_HeavyAttack::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	ADLHeroCharacter* Hero = GetHero();
	if (bAddedRoot && Hero)
	{
		if (UAbilitySystemComponent* ASC = Hero->GetAbilitySystemComponent())
		{
			ASC->RemoveLooseGameplayTag(DLAbilityTags::State_Rooted);
		}
	}
	bAddedRoot = false;
	if (bCharging && Hero)
	{
		// Cancelled while winding up (dodge, stun, death): drop the held pose.
		Hero->PlayAction(FName(TEXT("HeavyChargeCancel")), 0.2f);
	}
	bCharging = false;
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

// ===================== Skills =====================

UDLGA_Skill::UDLGA_Skill()
{
	// State.Casting stays as an owned tag (HUD cast state) but blocks nothing: no global cooldown, instant skills combine
	// with swings and with each other (Whitie 3 Dec). Committed casts add State.AnimLocked in ActivateAbility instead.
	ActivationOwnedTags.AddTag(DLTags::State_Casting);
	ActivationBlockedTags.AddTag(DLTraversalTags::State_Gliding); // R5 traversal: no skills while gliding
}

const FDLSkillDef* UDLGA_Skill::GetDefFor(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const
{
	const ADLHeroCharacter* Hero = GetHeroFrom(ActorInfo);
	const int32 Slot = GetSlotIndex(Handle, ActorInfo);
	return (Hero && Slot != INDEX_NONE) ? Hero->GetSkillDefForSlot(Slot) : nullptr;
}

bool UDLGA_Skill::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	return GetDefFor(Handle, ActorInfo) != nullptr && Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

float UDLGA_Skill::GetManaCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const
{
	const FDLSkillDef* SkillDef = GetDefFor(Handle, ActorInfo);
	return SkillDef ? SkillDef->ManaCost : 0.f;
}

float UDLGA_Skill::GetCooldownDuration(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const
{
	const FDLSkillDef* SkillDef = GetDefFor(Handle, ActorInfo);
	const ADLCharacterBase* Character = GetCharacterFrom(ActorInfo);
	if (!SkillDef || !Character || !Character->GetAttributes())
	{
		return 0.f;
	}
	// Pack meaning of CooldownRecovery (same as UDLSkillDataSubsystem): diminishing, CD = Base / (1 + Recovery/100);
	// negative recovery (curses) lengthens it. Never below UDLAbilitySettings::MinCooldownSec.
	const float Recovery = Character->GetAttributes()->GetCooldownRecovery();
	float Cooldown = Recovery >= 0.f ? SkillDef->Cooldown / (1.f + Recovery / 100.f) : SkillDef->Cooldown * (1.f - Recovery / 100.f);
	if (SkillDef->Cooldown > 0.f)
	{
		Cooldown = FMath::Max(Cooldown, FMath::Min(SkillDef->Cooldown, UDLAbilitySettings::Get()->MinCooldownSec));
	}
	return Cooldown;
}

void UDLGA_Skill::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	ADLHeroCharacter* Hero = GetHero();
	const FDLSkillDef* SkillDef = GetDefFor(Handle, ActorInfo);
	if (!Hero || !SkillDef || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	const int32 Slot = GetSlotIndex(Handle, ActorInfo);
	UE_LOG(LogDeathless, Verbose, TEXT("[%s] %s casts %s (slot %d)"), Hero->HasAuthority() ? TEXT("server") : TEXT("client"), *Hero->GetDisplayName(), *SkillDef->DisplayName, Slot);
	Def = *SkillDef;
	SkillLevel = Hero->GetSkillLevelForSlot(Slot);
	Element = Hero->GetSkillElementForSlot(Slot);

	// Area bonuses grow both the hit area and the effect drawn for it.
	FinalRadius = Def.Radius * Hero->GetAreaMultiplier();
	// Each spell level adds +10% damage (loot doc).
	FinalMult = Def.DamageMult * (1.f + 0.1f * (SkillLevel - 1));

	AimDir = Hero->GetAimDirection();
	if (Def.Shape == EDLSkillShape::Dash)
	{
		// dash_direction (8 Dec): rush where the camera looks; the tab target only steers it when it is in front of the
		// camera and in reach (it used to win anywhere within 30 m, so every rush went the same way).
		AimDir = DLDashDirectionPrivate::DashDirection(Hero, Def.DashDistance);
	}
	CastStart = Hero->GetActorLocation();
	Hero->FaceDirection(AimDir);

	if (Def.Shape == EDLSkillShape::GroundAoE)
	{
		TargetPoint = Hero->GetGroundTargetPoint(Def.Range);
	}
	if (Def.Shape == EDLSkillShape::Dash)
	{
		// Run on both the predicting client and the server so the rush feels instant.
		if (UDLCharacterMovementComponent* Move = Hero->GetDLMovement())
		{
			Move->StartAbilityDash(AimDir, Def.DashDistance * FMath::Sqrt(Hero->GetMoveSpeedMultiplier()), Def.Windup);
		}
	}

	const bool bSpellTiming = Def.bSpell;
	const float Windup = bSpellTiming ? Def.Windup : Def.Windup / FMath::Max(0.5f, Hero->GetAttacksPerSecond() * 2.f);
	Hero->PlayAction(Def.Id, FMath::Max(0.05f, Windup) + 0.5f);

	// Committed casts (ground-targeted, dashes, long windups) lock other skills and swings until they end; key presses
	// during the lock are ignored (no buffering). Instant skills lock nothing. Runs on the predicting client and the server.
	if (Def.Shape == EDLSkillShape::GroundAoE || Def.Shape == EDLSkillShape::Dash || Windup >= 0.5f)
	{
		if (UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr)
		{
			ASC->AddLooseGameplayTag(DLAbilityTags::State_AnimLocked);
			bHoldsAnimLock = true;
		}
	}
	WaitThen(FMath::Max(0.05f, Windup), GET_FUNCTION_NAME_CHECKED(UDLGA_Skill, OnSkillFire));
}

void UDLGA_Skill::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (bHoldsAnimLock)
	{
		bHoldsAnimLock = false;
		if (UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr)
		{
			ASC->RemoveLooseGameplayTag(DLAbilityTags::State_AnimLocked);
		}
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

void UDLGA_Skill::OnSkillFire()
{
	ADLHeroCharacter* Hero = GetHero();
	if (!Hero || Hero->IsDead())
	{
		EndSelf(true);
		return;
	}

	if (Hero->HasAuthority())
	{
		const FVector Here = Hero->GetActorLocation();
		const FVector Forward = Hero->GetActorForwardVector().GetSafeNormal2D();

		FDLSpellCue Cue;
		Cue.SkillId = Def.Id;
		Cue.Shape = Def.Shape;
		Cue.Element = Element;
		Cue.Radius = FinalRadius;
		Cue.Duration = 0.35f;
		Cue.Start = Here;
		Cue.End = Here;

		auto HitAll = [this, Hero](const TArray<ADLCharacterBase*>& Targets)
		{
			for (ADLCharacterBase* Target : Targets)
			{
				bool bCrit = false;
				const float Damage = Hero->RollDamage(FinalMult, Def.bSpell, 0.f, bCrit);
				Hero->DealDamageTo(Target, Damage, bCrit, Def.LifeLeechPct, Def.Knockback);
			}
		};
		// Breach Hearts are plain actors (not ADLCharacterBase): same shape, one roll.
		auto HitHearts = [this, Hero, &Forward](const FVector& Center, float Reach, float MinDot)
		{
			bool bHeartCrit = false;
			const float HeartDamage = Hero->RollDamage(FinalMult, Def.bSpell, 0.f, bHeartCrit);
			ADLBreachHeart::DamageHeartsNear(Hero, Center, Forward, Reach, MinDot, HeartDamage);
		};

		switch (Def.Shape)
		{
		case EDLSkillShape::MeleeArc:
		{
			const float Reach = Def.Range > 0.f ? Def.Range * Hero->GetAreaMultiplier() : FinalRadius;
			HitAll(Hero->FindHostilesInArc(Reach, 0.25f));
			HitHearts(Here, Reach, 0.25f);
			Cue.End = Here + Forward * Reach;
			Cue.Radius = Reach;
			break;
		}
		case EDLSkillShape::SelfAoE:
			HitAll(Hero->FindHostilesInRadius(Here, FinalRadius));
			HitHearts(Here, FinalRadius, -1.f);
			break;
		case EDLSkillShape::GroundAoE:
			HitAll(Hero->FindHostilesInRadius(TargetPoint, FinalRadius));
			HitHearts(TargetPoint, FinalRadius, -1.f);
			Cue.Start = Here;
			Cue.End = TargetPoint;
			break;
		case EDLSkillShape::Dash:
			HitAll(Hero->FindHostilesAlongSegment(CastStart, Here, FinalRadius));
			HitHearts(Here, FinalRadius, -1.f);
			Cue.Start = CastStart;
			Cue.End = Here;
			break;
		case EDLSkillShape::Projectile:
		{
			// Fix pack "bows": the spells of a bow or crossbow fly as real arrows (drop, pierce, stick in walls).
			if (DLRangedSkills::FireSkillArrows(Hero, Def, FinalMult, FinalRadius, Element, Cue))
			{
				break;
			}
			const int32 Count = FMath::Max(1, Def.Projectiles);
			const float Spread = Count > 1 ? FMath::Min(60.f, 10.f * (Count - 1)) : 0.f;
			const FVector Muzzle = Here + AimDir.GetSafeNormal2D() * 60.f + FVector(0.f, 0.f, 40.f);
			for (int32 i = 0; i < Count; ++i)
			{
				const float Angle = Count > 1 ? -Spread * 0.5f + Spread * i / (Count - 1) : 0.f;
				const FVector Dir = AimDir.GetSafeNormal2D().RotateAngleAxis(Angle, FVector::UpVector);
				bool bCrit = false;
				const float Damage = Hero->RollDamage(FinalMult, Def.bSpell, 0.f, bCrit);
				ADLProjectile::Launch(Hero, Muzzle, Dir, Damage, bCrit, FinalRadius, Def.LifeLeechPct, Element, Def.Id, Def.Range, Def.Knockback);
			}
			Cue.Start = Muzzle;
			Cue.End = Muzzle + AimDir * Def.Range;
			break;
		}
		}

		Hero->Multicast_SpellCue(Cue);
	}

	WaitThen(0.15f, GET_FUNCTION_NAME_CHECKED(UDLGA_Skill, OnSkillDone));
}

void UDLGA_Skill::OnSkillDone()
{
	EndSelf(false);
}
