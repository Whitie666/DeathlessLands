#include "GAS/DLRangedAbilities.h"
#include "Combat/DLArrowProjectile.h"
#include "Combat/DLRangedComponent.h"
#include "Abilities/DLAbilityTags.h"
#include "Core/DLGameData.h"
#include "Core/DLGameplayTags.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "DeathlessLands.h"
#include "Engine/World.h"
#include "TimerManager.h"

UDLGA_ArrowShot::UDLGA_ArrowShot()
{
	// Same tags as a swing: one attack at a time, and the hero's hold-to-attack loop waits for this one to end.
	ActivationOwnedTags.AddTag(DLTags::State_Attacking);
	ActivationBlockedTags.AddTag(DLTags::State_Attacking);
	// The release of the button reaches the server's copy of the ability (same switch as the pack's charged skills).
	bReplicateInputDirectly = true;
}

UDLGA_ArrowLightShot::UDLGA_ArrowLightShot()
{
	bPowerShot = false;
}

UDLGA_ArrowPowerShot::UDLGA_ArrowPowerShot()
{
	bPowerShot = true;
}

bool UDLGA_ArrowShot::CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
	{
		return false;
	}
	const ADLHeroCharacter* Hero = GetHeroFrom(ActorInfo);
	return Hero && Hero->CanStartAttack() && UDLRangedComponent::Get(Hero) && DLRanged::IsArrowWeapon(Hero->GetAttackHand().Type);
}

void UDLGA_ArrowShot::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	ADLHeroCharacter* Hero = GetHero();
	UDLRangedComponent* Ranged = UDLRangedComponent::Get(Hero);
	if (!Hero || !Ranged || !Hero->GetWorld() || !CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();

	Hand = Hero->GetAttackHand();
	Kind = DLRanged::KindOf(Hand.Type);
	Interval = (bPowerShot ? FMath::Max(1.f, Set->PowerShotIntervalMult) : 1.f) / FMath::Max(0.05f, Hero->GetAttacksPerSecond());
	Hero->ConsumeAttack(Interval);

	bCameraAim = bPowerShot || !Set->bLightShotsAimAtTarget;
	bHoldsDraw = bPowerShot || Kind == EDLArrowWeaponKind::Bow;
	bReleased = false;
	bLoosed = false;
	Charge = 1.f;
	DrawStartTime = Hero->GetWorld()->GetTimeSeconds();

	UE_LOG(LogDeathless, Verbose, TEXT("[%s] %s starts %s arrow shot"), Hero->HasAuthority() ? TEXT("server") : TEXT("client"), *Hero->GetDisplayName(), bPowerShot ? TEXT("power") : TEXT("light"));

	// Face the shot, not the run direction, until the arrow is away.
	Hero->FaceDirection(Ranged->GetFacingDirection(bCameraAim));
	bChangedOrient = false;
	if (UCharacterMovementComponent* Move = Hero->GetCharacterMovement())
	{
		bOrientBefore = Move->bOrientRotationToMovement;
		Move->bOrientRotationToMovement = false;
		bChangedOrient = true;
	}

	if (bHoldsDraw)
	{
		const float Fraction = bPowerShot ? Set->DrawFractionHeavy : Set->DrawFractionLight;
		FullDrawSeconds = FMath::Clamp(Interval * Fraction, 0.2f, FMath::Max(0.2f, Set->MaxFullDrawSeconds));
		bDrawing = true;
		Hero->PlayAction(bPowerShot ? UDLRangedComponent::ActionAim : UDLRangedComponent::ActionDraw, FullDrawSeconds);
		WaitThen(0.05f, GET_FUNCTION_NAME_CHECKED(UDLGA_ArrowShot, OnDrawPoll));
	}
	else
	{
		// Crossbow left click: the bolt leaves at once. Fix pack "crossbow_aim": the shoulder-fire clip (Loose with no
		// draw); without it UDLRangedComponent falls back to the Bow family's light attack, as before.
		bDrawing = false;
		bReleased = true;
		Hero->PlayAction(UDLRangedComponent::ActionLoose, FMath::Clamp(Interval * 0.8f, 0.3f, 1.1f));
		WaitThen(FMath::Min(0.3f, Interval * 0.35f), GET_FUNCTION_NAME_CHECKED(UDLGA_ArrowShot, OnLoose));
	}
}

void UDLGA_ArrowShot::InputReleased(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo)
{
	ReleaseString();
}

void UDLGA_ArrowShot::OnDrawPoll()
{
	if (!bDrawing || bReleased)
	{
		return;
	}
	ADLHeroCharacter* Hero = GetHero();
	UDLRangedComponent* Ranged = UDLRangedComponent::Get(Hero);
	const UAbilitySystemComponent* ASC = Hero ? Hero->GetAbilitySystemComponent() : nullptr;
	const UWorld* World = Hero ? Hero->GetWorld() : nullptr;
	if (!Ranged || !ASC || !World)
	{
		EndSelf(true);
		return;
	}
	// Dead or downed, a dodge / jump / committed cast took over, or the bow was unequipped: the draw is lost.
	const FDLItem* Main = Hero->GetEquippedInSlot(EDLEquipSlot::MainHand);
	const FDLItem* Off = Hero->GetEquippedInSlot(EDLEquipSlot::OffHand);
	const bool bStillHeld = (Main && Main->WeaponType == Hand.Type) || (Off && Off->WeaponType == Hand.Type);
	if (Hero->IsDead() || Hero->IsDowned() || !bStillHeld || ASC->HasMatchingGameplayTag(DLAbilityTags::State_AnimLocked))
	{
		EndSelf(true);
		return;
	}
	// The owning client turns the hero every frame (UDLRangedComponent); the server follows here.
	if (!Hero->IsLocallyControlled())
	{
		Hero->FaceDirection(Ranged->GetFacingDirection(bCameraAim));
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	if (World->GetTimeSeconds() - DrawStartTime >= FullDrawSeconds + FMath::Max(0.f, Set->MaxHoldSeconds))
	{
		ReleaseString();   // held too long: the arrow goes
		return;
	}
	WaitThen(0.05f, GET_FUNCTION_NAME_CHECKED(UDLGA_ArrowShot, OnDrawPoll));
}

void UDLGA_ArrowShot::ReleaseString()
{
	const ADLHeroCharacter* Hero = GetHero();
	if (!bDrawing || bReleased || !Hero || !Hero->GetWorld())
	{
		return;
	}
	bReleased = true;
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	const float Held = Hero->GetWorld()->GetTimeSeconds() - DrawStartTime;
	// A crossbow is loaded, not drawn: holding only gives time to aim.
	Charge = Kind == EDLArrowWeaponKind::Crossbow ? 1.f : FMath::Clamp(Held / FMath::Max(0.05f, FullDrawSeconds), 0.f, 1.f);
	WaitThen(FMath::Max(0.03f, Set->MinDrawSeconds - Held), GET_FUNCTION_NAME_CHECKED(UDLGA_ArrowShot, OnLoose));
}

void UDLGA_ArrowShot::OnLoose()
{
	ADLHeroCharacter* Hero = GetHero();
	UDLRangedComponent* Ranged = UDLRangedComponent::Get(Hero);
	if (!Hero || !Ranged || Hero->IsDead() || bLoosed)
	{
		EndSelf(true);
		return;
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	bDrawing = false;
	bLoosed = true;
	if (bHoldsDraw)
	{
		Hero->PlayAction(UDLRangedComponent::ActionLoose, 0.5f);
	}

	if (Hero->HasAuthority())
	{
		const FDLArrowWeaponTuning* Found = Set->FindWeapon(Hand.Type);
		const FDLArrowWeaponTuning Tuning = Found ? *Found : FDLArrowWeaponTuning();

		const float BaseMult = bPowerShot ? Set->PowerShotDamageMult : Set->LightDamageMult;
		bool bCrit = false;
		FDLArrowShot Shot;
		Shot.Damage = Hero->RollDamage(BaseMult * FMath::Lerp(Set->MinChargeDamage, 1.f, Charge), Hand.bSpell, Hand.CritChance, bCrit, Hand.WeaponDamage);
		Shot.bCrit = bCrit;
		Shot.Speed = Tuning.Speed * FMath::Lerp(Set->MinChargeSpeed, 1.f, Charge);
		Shot.GravityScale = Tuning.GravityScale;
		Shot.Range = Hand.Reach * FMath::Max(1.f, Set->RangeSlack) * (bPowerShot ? 1.25f : 1.f);
		Shot.Pierce = bPowerShot ? Tuning.PowerShotPierce : 0;
		Shot.Element = Hand.Element;
		Shot.SkillId = bPowerShot ? FName(TEXT("HeavyAttack")) : FName(TEXT("LightAttack"));
		Shot.Scale = Tuning.ArrowScale;
		Ranged->ComputeShot(bCameraAim, Shot.Speed, Shot.GravityScale, Shot.Range, Shot.From, Shot.Direction);
		Hero->FaceDirection(Shot.Direction);
		ADLArrowProjectile::Launch(Hero, Shot);
	}

	WaitThen(FMath::Max(0.05f, Set->ReleaseRecovery), GET_FUNCTION_NAME_CHECKED(UDLGA_ArrowShot, OnShotDone));
}

void UDLGA_ArrowShot::OnShotDone()
{
	// The server's copy decides when the shot is over (it spawns the arrow); a client only ends its own copy,
	// so a fast client can never cut the server's shot short.
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, HasAuthority(&CurrentActivationInfo), false);
}

void UDLGA_ArrowShot::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (IsEndAbilityValid(Handle, ActorInfo))
	{
		if (ADLHeroCharacter* Hero = GetHeroFrom(ActorInfo))
		{
			if (bChangedOrient)
			{
				if (UCharacterMovementComponent* Move = Hero->GetCharacterMovement())
				{
					Move->bOrientRotationToMovement = bOrientBefore;
				}
				bChangedOrient = false;
			}
			// Broken off before the arrow left: lower the bow on every machine.
			if (bHoldsDraw && !bLoosed)
			{
				Hero->PlayAction(UDLRangedComponent::ActionCancel, 0.2f);
			}
		}
		// One instance per hero: leave nothing behind for the next shot.
		bDrawing = false;
		bHoldsDraw = false;
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}

// ===================== Skills that shoot arrows =====================

namespace DLRangedSkills
{
	bool FireSkillArrows(ADLHeroCharacter* Hero, const FDLSkillDef& Def, float FinalMult, float FinalRadius, EDLElement Element, FDLSpellCue& InOutCue)
	{
		UDLRangedComponent* Ranged = UDLRangedComponent::Get(Hero);
		if (!Hero || !Ranged || !Hero->HasAuthority() || Def.Category != EDLSkillCategory::Weapon)
		{
			return false;
		}
		// Only the spells of a bow's or crossbow's own pool; that weapon type decides how the arrow flies.
		const UDLRangedSettings* Set = UDLRangedSettings::Get();
		const FDLArrowWeaponTuning* Tuning = nullptr;
		for (const FDLArrowWeaponTuning& Candidate : Set->Weapons)
		{
			if (Candidate.Weapon != EDLWeaponType::None && DLGameData::GetWeaponType(Candidate.Weapon).SpellPool.Contains(Def.Id))
			{
				Tuning = &Candidate;
				break;
			}
		}
		if (!Tuning)
		{
			return false;
		}
		const FDLSkillArrowTuning* Extra = Set->FindSkillArrow(Def.Id);
		const float Speed = Tuning->Speed * (Extra ? FMath::Max(0.2f, Extra->SpeedMult) : 1.f);
		const float Gravity = Tuning->GravityScale * (Extra ? FMath::Max(0.f, Extra->GravityMult) : 1.f);
		const float Range = Def.Range > 0.f ? Def.Range : 2500.f;

		FVector Muzzle, Centre;
		Ranged->ComputeShot(false, Speed, Gravity, Range, Muzzle, Centre);
		Hero->FaceDirection(Centre);

		const int32 Count = FMath::Max(1, Def.Projectiles);
		float Spread = Count > 1 ? FMath::Min(60.f, 10.f * (Count - 1)) : 0.f;
		if (Extra && Extra->SpreadDeg >= 0.f && Count > 1)
		{
			Spread = Extra->SpreadDeg;
		}
		// Fix pack "bows_effects": Rapid Fire and the like loose their arrows one after another, each aimed again.
		const float Sequence = Extra ? Extra->SequenceInterval : 0.f;
		for (int32 i = 0; i < Count; ++i)
		{
			const float Angle = Sequence > 0.f ? 0.f : (Count > 1 ? -Spread * 0.5f + Spread * i / (Count - 1) : 0.f);
			bool bCrit = false;
			FDLArrowShot Shot;
			Shot.From = Muzzle;
			Shot.Direction = Centre.RotateAngleAxis(Angle, FVector::UpVector);
			Shot.Speed = Speed;
			Shot.GravityScale = Gravity;
			Shot.Range = Range * 1.2f;
			Shot.Damage = Hero->RollDamage(FinalMult, Def.bSpell, 0.f, bCrit);
			Shot.bCrit = bCrit;
			Shot.Pierce = Extra ? Extra->Pierce : 0;
			Shot.Radius = FinalRadius;
			Shot.LeechPct = Def.LifeLeechPct;
			Shot.Knockback = Def.Knockback;
			Shot.Element = Element;
			Shot.SkillId = Def.Id;
			Shot.Scale = Tuning->ArrowScale;
			Shot.Status = Extra ? Extra->Status : NAME_None;
			Shot.StatusChance = Extra ? Extra->StatusChance : 100.f;
			if (Sequence > 0.f && i > 0)
			{
				// Later arrows: same damage roll, fresh aim from where the hero is then (it may have turned).
				TWeakObjectPtr<ADLHeroCharacter> WeakHero = Hero;
				FTimerHandle Handle;
				Hero->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakHero, Shot, Speed, Gravity, Range]()
				{
					ADLHeroCharacter* H = WeakHero.Get();
					UDLRangedComponent* R = UDLRangedComponent::Get(H);
					if (!H || !R || H->IsDead())
					{
						return;
					}
					FVector From, Dir;
					R->ComputeShot(false, Speed, Gravity, Range, From, Dir);
					FDLArrowShot Next = Shot;
					Next.From = From;
					Next.Direction = Dir;
					ADLArrowProjectile::Launch(H, Next);
				}), Sequence * i, false);
				continue;
			}
			ADLArrowProjectile::Launch(Hero, Shot);
		}
		InOutCue.Start = Muzzle;
		InOutCue.End = Muzzle + Centre * Range;
		return true;
	}
}
