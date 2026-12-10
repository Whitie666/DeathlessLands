#include "Characters/DLCharacterBase.h"
#include "Combat/DLHitFeel.h"
#include "Net/UnrealNetwork.h"
#include "Characters/DLRagdollSubsystem.h"
#include "AbilitySystemComponent.h"
#include "Abilities/DLAttributeSet.h"
#include "Abilities/DLCurses.h"
#include "GAS/DLGameplayEffects.h"
#include "Core/DLGameplayTags.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "Traversal/DLFallDamageComponent.h"
#include "VFX/DLSpellFX.h"
#include "VFX/DLHitImpact.h"   // hit_impacts
#include "UI/DLHUD.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimMontage.h"
#include "UObject/ConstructorHelpers.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "Net/UnrealNetwork.h"
#include "DeathlessLands.h"
#include "GAS/DLProtoStats.h"
#include "Abilities/DLAbilityTags.h"
#include "AI/DLEnemyAITags.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "Social/DLDuelSubsystem.h"
#include "Audio/DLSoundLibrary.h"
#include "Audio/DLAudioAnimNotifies.h"
#include "PairedUltimate/DLPairedSettings.h"
#include "PairedUltimate/DLPairedTypes.h"
#include "Abilities/DLSkillDataSubsystem.h"

bool ADLCharacterBase::IsDowned() const
{
	const UDLDeathComponent* Death = UDLDeathComponent::FindFor(this);
	return Death && Death->IsDowned();
}

void ADLCharacterBase::TeleportSucceeded(bool bIsATest)
{
	Super::TeleportSucceeded(bIsATest);
	if (bIsATest)
	{
		return;
	}
	const UCharacterMovementComponent* TeleportMove = GetCharacterMovement();
	if (TeleportMove && TeleportMove->IsFalling())
	{
		if (UDLFallDamageComponent* Fall = UDLFallDamageComponent::FindFor(this))
		{
			Fall->ResetFallStart();
		}
	}
}

bool ADLCharacterBase::IsHostileTo(const ADLCharacterBase* Other) const
{
	if (!Other || Other == this)
	{
		return false;
	}
	if (IsHero() && Other->IsHero())
	{
		// PvP only inside a duel's Fighting phase (duels end at 1 HP, UDLDuelSubsystem::HandleDuelDamage).
		return UDLDuelSubsystem::AreDuelOpponents(this, Other);
	}
	return Other->IsHero() != IsHero();
}

// Heroes override this with UDLTraversalMovementComponent (ADLHeroCharacter's constructor; the more derived class
// asked for first wins because it derives from UDLCharacterMovementComponent). Enemies keep the prototype component.
ADLCharacterBase::ADLCharacterBase(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UDLCharacterMovementComponent>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetNetUpdateFrequency(60.f);

	AbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
	AbilitySystem->SetIsReplicated(true);
	AbilitySystem->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);

	// Created as a default subobject so the ability system finds and registers it automatically.
	Attributes = CreateDefaultSubobject<UDLAttributeSet>(TEXT("Attributes"));
	DLProtoStats::InitPrototypeDefaults(Attributes);

	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;

	GetCapsuleComponent()->InitCapsuleSize(38.f, 92.f);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	GetMesh()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

	// Placeholder body until MetaHumans (players) and Paragons/marketplace monsters (enemies) go in.
	static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshFinder(TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP"));
	static ConstructorHelpers::FClassFinder<UAnimInstance> AnimFinder(TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP_AnimBlueprint"));
	if (MeshFinder.Succeeded())
	{
		GetMesh()->SetSkeletalMesh(MeshFinder.Object);
		GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -92.f), FRotator(0.f, -90.f, 0.f));
	}
	if (AnimFinder.Succeeded())
	{
		GetMesh()->SetAnimInstanceClass(AnimFinder.Class);
	}
}

UAbilitySystemComponent* ADLCharacterBase::GetAbilitySystemComponent() const
{
	return AbilitySystem;
}

UDLCharacterMovementComponent* ADLCharacterBase::GetDLMovement() const
{
	return Cast<UDLCharacterMovementComponent>(GetCharacterMovement());
}

void ADLCharacterBase::BeginPlay()
{
	Super::BeginPlay();

	if (HasAuthority())
	{
		GetWorldTimerManager().SetTimer(RegenTimer, this, &ADLCharacterBase::RegenTick, 0.25f, true);
		if (Attributes)
		{
			Attributes->OnDamageApplied.AddUObject(this, &ADLCharacterBase::OnAttrDamageApplied);
			Attributes->OnOutOfHealth.AddUObject(this, &ADLCharacterBase::OnAttrOutOfHealth);
		}
		if (UDLDeathComponent* Death = FindComponentByClass<UDLDeathComponent>())
		{
			Death->OnPermadeath.AddDynamic(this, &ADLCharacterBase::OnHeroPermadeath);
		}
	}
}

void ADLCharacterBase::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(RegenTimer);
	GetWorldTimerManager().ClearTimer(InvulnerableTimer);
	GetWorldTimerManager().ClearTimer(ActionStopTimer);
	Super::EndPlay(EndPlayReason);
}

void ADLCharacterBase::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLCharacterBase, bBlocking);
	DOREPLIFETIME(ADLCharacterBase, CharacterLevel);
	DOREPLIFETIME(ADLCharacterBase, bDead);
	DOREPLIFETIME(ADLCharacterBase, DeathImpulse);
}

void ADLCharacterBase::InitAbilityActorInfo()
{
	if (AbilitySystem)
	{
		AbilitySystem->InitAbilityActorInfo(this, this);
	}
}

void ADLCharacterBase::SetAttributeBase(const FGameplayAttribute& Attribute, float Value)
{
	if (AbilitySystem && Attribute.IsValid())
	{
		AbilitySystem->SetNumericAttributeBase(Attribute, Value);
	}
}

float ADLCharacterBase::GetHealth() const    { return Attributes ? Attributes->GetHealth() : 0.f; }
float ADLCharacterBase::GetMaxHealth() const { return Attributes ? FMath::Max(1.f, Attributes->GetLife()) : 1.f; }
float ADLCharacterBase::GetMana() const      { return Attributes ? Attributes->GetManaCurrent() : 0.f; }
float ADLCharacterBase::GetMaxMana() const   { return Attributes ? FMath::Max(1.f, Attributes->GetMana()) : 1.f; }

float ADLCharacterBase::GetMoveSpeedMultiplier() const
{
	// Move speed bonus is capped at +60% (loot doc).
	const float Pct = Attributes ? FMath::Clamp(Attributes->GetMoveSpeed(), -90.f, 60.f) : 0.f;
	return 1.f + Pct / 100.f;
}

float ADLCharacterBase::GetAttacksPerSecond() const
{
	return Attributes ? FMath::Clamp(Attributes->GetAttacksPerSecond(), 0.1f, 3.f) : 0.5f;
}

float ADLCharacterBase::GetAreaMultiplier() const
{
	return Attributes ? FMath::Max(0.25f, 1.f + Attributes->GetAreaOfEffect() / 100.f) : 1.f;
}

void ADLCharacterBase::RegenTick()
{
	// Downed heroes do not regenerate: only a revive (free revive button, Revive skill) brings them back.
	if (bDead || !Attributes || IsDowned())
	{
		return;
	}
	const float Step = 0.25f;
	if (Attributes->GetManaCurrent() < Attributes->GetMana())
	{
		SetAttributeBase(UDLAttributeSet::GetManaCurrentAttribute(), FMath::Min(Attributes->GetMana(), Attributes->GetManaCurrent() + Attributes->GetManaRegen() * Step));
	}
	if (Attributes->GetHealth() < Attributes->GetLife() && Attributes->GetLifeRegen() > 0.f)
	{
		SetAttributeBase(UDLAttributeSet::GetHealthAttribute(), FMath::Min(Attributes->GetLife(), Attributes->GetHealth() + Attributes->GetLifeRegen() * Step));
	}
}

float ADLCharacterBase::RollDamage(float Mult, bool bSpell, float ExtraCritChance, bool& bOutCrit, float WeaponDamageOverride) const
{
	bOutCrit = false;
	if (!Attributes)
	{
		return 0.f;
	}

	const float Weapon = WeaponDamageOverride >= 0.f ? WeaponDamageOverride : Attributes->GetWeaponDamage();
	float Base = 0.f;
	if (bSpell)
	{
		Base = (Weapon * 0.5f + Attributes->GetSpellPower()) * (1.f + Attributes->GetSpellDamagePct() / 100.f);
	}
	else
	{
		Base = (Weapon + Attributes->GetAttackPower()) * (1.f + Attributes->GetPhysicalDamagePct() / 100.f);
	}
	Base += DLProtoStats::ElementalFlat(Attributes);

	float Damage = Base * Mult * FMath::FRandRange(0.9f, 1.1f);

	const float Crit = FMath::Clamp(Attributes->GetCritChance() + ExtraCritChance, 0.f, 75.f);
	bOutCrit = FMath::FRand() * 100.f < Crit;
	if (bOutCrit)
	{
		Damage *= FMath::Max(100.f, Attributes->GetCritMultiplier()) / 100.f;
	}
	return FMath::Max(1.f, Damage);
}

void ADLCharacterBase::DealDamageTo(ADLCharacterBase* Target, float Amount, bool bCrit, float LeechPct, float Knockback)
{
	if (!HasAuthority() || !Target || Target->IsDead() || !AbilitySystem)
	{
		return;
	}
	UAbilitySystemComponent* TargetASC = Target->GetAbilitySystemComponent();
	if (!TargetASC)
	{
		return;
	}

	// Dodge i-frames (the pack set would silently zero the hit; keep the prototype's "Dodged" text).
	if (TargetASC->HasMatchingGameplayTag(DLAbilityTags::State_Invulnerable))
	{
		Target->ShowFloatingText(TEXT("Dodged"), FLinearColor(0.7f, 0.9f, 1.f));
		return;
	}
	// Enemy running home after a leash: immune (the attribute set zeroes it too); skip knockback and leech specs.
	// Hidden ambushers are not skipped here: the zeroed hit must still reach their brain so they engage.
	if (TargetASC->HasMatchingGameplayTag(DLEnemyTags::State_Evading))
	{
		Target->ShowFloatingText(TEXT("Immune"), FLinearColor(0.8f, 0.8f, 0.8f));
		return;
	}
	// Rebuild M1: shield block. Hits from the front lose 70% (and most knockback); a block raised in the last
	// 0.25 s is a perfect parry and stops the hit completely.
	if (Target->bBlocking)
	{
		const FVector ToAttacker = (GetActorLocation() - Target->GetActorLocation()).GetSafeNormal2D();
		if (FVector::DotProduct(Target->GetActorForwardVector().GetSafeNormal2D(), ToAttacker) > 0.25f)
		{
			if (GetWorld()->GetTimeSeconds() - Target->BlockStartTime < 0.25f)
			{
				Target->ShowFloatingText(TEXT("Parry"), FLinearColor(1.f, 0.85f, 0.3f));
				Multicast_HitFeel(Target, true);
				return;
			}
			Amount *= 0.3f;
			Knockback *= 0.2f;
			Target->ShowFloatingText(TEXT("Blocked"), FLinearColor(0.75f, 0.75f, 0.8f));
		}
	}
	// Prototype mitigation, moved here from its old attribute set: Defense curve, then capped Damage Reduction.
	if (const UDLAttributeSet* TA = Target->GetAttributes())
	{
		Amount *= 100.f / (100.f + FMath::Max(0.f, TA->GetDefense()));
		Amount *= 1.f - FMath::Clamp(TA->GetDamageReduction(), -100.f, 50.f) / 100.f; // < 0 = takes more damage (Glass card drawback)
		// Paired ultimate Entwined: its own multiplier after the capped DR (80% would be lost to the 50/60 caps).
		if (TargetASC->HasMatchingGameplayTag(DLPairedTags::Buff_Paired_Entwined))
		{
			Amount *= 1.f - FMath::Clamp(UDLPairedSettings::Get()->EntwinedDamageReductionPct, 0.f, 100.f) / 100.f;
		}
		Amount = FMath::Max(1.f, Amount);
	}

	// Fix pack "bows_effects": the status debuffs of DT_StatusEffects also count for weapon hits and arrows (the pack
	// damage execution already reads them for skill damage). Blind on the attacker: BaseMagnitude % to miss.
	// Vulnerable / Shock on the target and Weaken on the attacker: +/- BaseMagnitude % damage.
	if (const UDLSkillDataSubsystem* StatusData = UDLSkillDataSubsystem::Get(Target))
	{
		auto StatusPct = [StatusData](const TCHAR* Id) { const FDLStatusEffectRow* R = StatusData->GetStatus(FName(Id)); return R ? R->BaseMagnitude : 0.f; };
		if (AbilitySystem->HasMatchingGameplayTag(DLAbilityTags::StatusTag(TEXT("Blind"))) && FMath::FRand() * 100.f < StatusPct(TEXT("Blind")))
		{
			Target->ShowFloatingText(TEXT("Miss"), FLinearColor(0.8f, 0.8f, 0.8f));
			return;
		}
		float BonusPct = 0.f;
		if (TargetASC->HasMatchingGameplayTag(DLAbilityTags::StatusTag(TEXT("Vulnerable")))) { BonusPct += StatusPct(TEXT("Vulnerable")); }
		if (TargetASC->HasMatchingGameplayTag(DLAbilityTags::StatusTag(TEXT("Shock")))) { BonusPct += StatusPct(TEXT("Shock")); }
		if (AbilitySystem->HasMatchingGameplayTag(DLAbilityTags::StatusTag(TEXT("Weaken")))) { BonusPct -= StatusPct(TEXT("Weaken")); }
		Amount = FMath::Max(1.f, Amount * FMath::Max(0.f, 1.f + BonusPct / 100.f));
	}

	FGameplayEffectContextHandle Context = AbilitySystem->MakeEffectContext();
	Context.AddInstigator(this, this);
	FGameplayEffectSpecHandle Spec = AbilitySystem->MakeOutgoingSpec(UDLGE_Damage::StaticClass(), 1.f, Context);
	if (!Spec.IsValid())
	{
		return;
	}
	UE_LOG(LogDeathless, Verbose, TEXT("%s hits %s for %.0f%s"), *GetDisplayName(), *Target->GetDisplayName(), Amount, bCrit ? TEXT(" (crit)") : TEXT(""));
	Spec.Data->SetSetByCallerMagnitude(DLNames::Damage(), Amount);
	Spec.Data->SetSetByCallerMagnitude(DLNames::Crit(), bCrit ? 1.f : 0.f);
	// Skill leech rides on the hit; the pack set adds gear Lifesteal + Life on Hit and heals the attacker.
	Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Damage_Lifesteal, LeechPct);
	AbilitySystem->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
	Multicast_HitFeel(Target, bCrit || FMath::Abs(Knockback) > 1.f);   // rebuild M1 hit feel

	// Sustain (life on hit, gear lifesteal, skill leech) is applied by the pack attribute set now.

	// Knockback (negative pulls the target in, for whips and hooks).
	if (!FMath::IsNearlyZero(Knockback) && !Target->IsDead())
	{
		FVector Dir = (Target->GetActorLocation() - GetActorLocation());
		Dir.Z = 0.f;
		Dir = Dir.GetSafeNormal();
		const float KnockMult = Knockback > 0.f ? DLCurses::GetKnockbackMult(Target) : 1.f; // Feather Bones curse
		const FVector Launch = Dir * Knockback * KnockMult + FVector(0.f, 0.f, FMath::Abs(Knockback) * 0.3f * KnockMult);
		Target->LaunchCharacter(Launch, true, true);
	}
}

void ADLCharacterBase::Heal(float Amount)
{
	if (!HasAuthority() || bDead || Amount <= 0.f || !Attributes || IsDowned())
	{
		return;
	}
	SetAttributeBase(UDLAttributeSet::GetHealthAttribute(), FMath::Min(Attributes->GetLife(), Attributes->GetHealth() + Amount));
}

TArray<ADLCharacterBase*> ADLCharacterBase::FindHostilesInRadius(const FVector& Center, float Radius) const
{
	TArray<ADLCharacterBase*> Result;
	for (TActorIterator<ADLCharacterBase> It(GetWorld()); It; ++It)
	{
		ADLCharacterBase* Other = *It;
		// Downed heroes are out of the fight: enemies stop hitting them (the revive window decides).
		if (!IsHostileTo(Other) || Other->IsDead() || Other->IsDowned())
		{
			continue;
		}
		const FVector Delta = Other->GetActorLocation() - Center;
		const float OtherRadius = Other->GetCapsuleComponent()->GetScaledCapsuleRadius();
		if (Delta.Size2D() - OtherRadius <= Radius && FMath::Abs(Delta.Z) < Radius + 250.f)
		{
			Result.Add(Other);
		}
	}
	return Result;
}

TArray<ADLCharacterBase*> ADLCharacterBase::FindHostilesInArc(float Range, float MinDot) const
{
	TArray<ADLCharacterBase*> Result;
	const FVector Origin = GetActorLocation();
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	for (ADLCharacterBase* Other : FindHostilesInRadius(Origin, Range))
	{
		FVector Delta = Other->GetActorLocation() - Origin;
		Delta.Z = 0.f;
		const float Dist = Delta.Size();
		if (Dist < 80.f || FVector::DotProduct(Forward, Delta / FMath::Max(Dist, 1.f)) >= MinDot)
		{
			Result.Add(Other);
		}
	}
	return Result;
}

TArray<ADLCharacterBase*> ADLCharacterBase::FindHostilesAlongSegment(const FVector& Start, const FVector& End, float Radius) const
{
	TArray<ADLCharacterBase*> Result;
	for (TActorIterator<ADLCharacterBase> It(GetWorld()); It; ++It)
	{
		ADLCharacterBase* Other = *It;
		// Downed heroes are out of the fight: enemies stop hitting them (the revive window decides).
		if (!IsHostileTo(Other) || Other->IsDead() || Other->IsDowned())
		{
			continue;
		}
		const FVector P = Other->GetActorLocation();
		const FVector Closest = FMath::ClosestPointOnSegment(P, Start, End);
		const float OtherRadius = Other->GetCapsuleComponent()->GetScaledCapsuleRadius();
		if (FVector::Dist2D(P, Closest) - OtherRadius <= Radius && FMath::Abs(P.Z - Closest.Z) < 250.f)
		{
			Result.Add(Other);
		}
	}
	return Result;
}

void ADLCharacterBase::StartInvulnerability(float Duration)
{
	if (!HasAuthority() || !AbilitySystem)
	{
		return;
	}
	AbilitySystem->SetLooseGameplayTagCount(DLTags::State_Invulnerable, 1);
	TWeakObjectPtr<ADLCharacterBase> WeakThis(this);
	GetWorldTimerManager().SetTimer(InvulnerableTimer, FTimerDelegate::CreateLambda([WeakThis]()
	{
		if (WeakThis.IsValid() && WeakThis->AbilitySystem)
		{
			WeakThis->AbilitySystem->SetLooseGameplayTagCount(DLTags::State_Invulnerable, 0);
		}
	}), Duration, false);
}

void ADLCharacterBase::OnDodgeExecuted()
{
	// Dodge i-frames (server decides hits).
	StartInvulnerability(0.35f);
}

void ADLCharacterBase::OnDamageTaken(float Amount, bool bCrit, AActor* DamageInstigator)
{
	FLinearColor Color = IsHero() ? FLinearColor(1.f, 0.25f, 0.2f) : (bCrit ? FLinearColor(1.f, 0.85f, 0.1f) : FLinearColor::White);
	ShowFloatingText(bCrit ? FString::Printf(TEXT("%d!"), FMath::RoundToInt(Amount)) : FString::FromInt(FMath::RoundToInt(Amount)), Color);
	if (Amount > 0.f)
	{
		Multicast_HitSound(DamageInstigator, bCrit);
	}
}

void ADLCharacterBase::Multicast_HitSound_Implementation(AActor* HitInstigator, bool bCrit)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	// Projectiles and other damage sources: the weapon belongs to their owner.
	const AActor* Wielder = HitInstigator;
	if (Wielder && !Wielder->IsA<APawn>() && Wielder->GetOwner())
	{
		Wielder = Wielder->GetOwner();
	}
	FName HitWeaponType = NAME_None;
	if (Wielder && Wielder->GetClass()->ImplementsInterface(UDLAudioActorInterface::StaticClass()))
	{
		HitWeaponType = IDLAudioActorInterface::Execute_GetMainWeaponType(Wielder);
	}
	const APawn* WielderPawn = Cast<APawn>(Wielder);
	const bool bLocalInstigator = WielderPawn && WielderPawn->IsLocallyControlled() && WielderPawn->IsPlayerControlled();
	UDLSoundLibrary::PlayWeaponHit(this, HitWeaponType, UDLSoundLibrary::GetHitMaterial(this), GetActorLocation(), bCrit, bLocalInstigator);

	// hit_impacts: blood / ichor / sparks ... on the body part facing the attacker, plus a short hit flash (same multicast).
	if (UDLHitImpactSubsystem* Impacts = UDLHitImpactSubsystem::Get(this))
	{
		Impacts->PlayHit(this, HitInstigator, bCrit);
	}
}

void ADLCharacterBase::ShowFloatingText(const FString& Text, FLinearColor Color)
{
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	Multicast_FloatingText(Text, Color, GetActorLocation() + FVector(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-30.f, 30.f), HalfHeight + 20.f));
}

void ADLCharacterBase::Multicast_FloatingText_Implementation(const FString& Text, FLinearColor Color, FVector_NetQuantize WorldLocation)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (PC && PC->IsLocalController())
		{
			if (ADLHUD* HUD = Cast<ADLHUD>(PC->GetHUD()))
			{
				HUD->AddFloatingText(Text, Color, WorldLocation);
			}
		}
	}
}

void ADLCharacterBase::Multicast_SpellCue_Implementation(const FDLSpellCue& Cue)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	DLSpellFX::PlayCue(this, Cue);
}

void ADLCharacterBase::PlayAction(FName ActionId, float Duration)
{
	if (IsPlayerControlled() && IsLocallyControlled() && GetNetMode() != NM_DedicatedServer)
	{
		PlayActionLocal(ActionId, Duration);
	}
	if (HasAuthority())
	{
		Multicast_Action(ActionId, Duration);
	}
}

void ADLCharacterBase::Multicast_Action_Implementation(FName ActionId, float Duration)
{
	// The owning player already played it when they pressed the button.
	if (GetNetMode() == NM_DedicatedServer || (IsLocallyControlled() && IsPlayerControlled()))
	{
		return;
	}
	PlayActionLocal(ActionId, Duration);
}

void ADLCharacterBase::PlaySequenceFitted(UAnimSequenceBase* Sequence, float Duration, float MinRate, float MaxRate)
{
	UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (!Sequence || !Anim || bDead)
	{
		return;
	}
	const float Length = FMath::Max(0.05f, Sequence->GetPlayLength());
	Duration = FMath::Max(0.1f, Duration);
	const float Rate = FMath::Clamp(Length / Duration, MinRate, MaxRate);

	UAnimMontage* Montage = Anim->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"), 0.08f, 0.15f, Rate);

	// If the clip is still too long at the fastest rate, blend out when the action ends.
	GetWorldTimerManager().ClearTimer(ActionStopTimer);
	if (Montage && Length / Rate > Duration * 1.15f)
	{
		TWeakObjectPtr<ADLCharacterBase> WeakThis(this);
		TWeakObjectPtr<UAnimMontage> WeakMontage(Montage);
		GetWorldTimerManager().SetTimer(ActionStopTimer, FTimerDelegate::CreateLambda([WeakThis, WeakMontage]()
		{
			if (WeakThis.IsValid() && WeakMontage.IsValid())
			{
				if (UAnimInstance* Instance = WeakThis->GetMesh()->GetAnimInstance())
				{
					Instance->Montage_Stop(0.2f, WeakMontage.Get());
				}
			}
		}), Duration, false);
	}
}

FVector ADLCharacterBase::GetAimDirection() const
{
	return GetActorForwardVector();
}

void ADLCharacterBase::FaceDirection(const FVector& Direction)
{
	const FVector Flat(Direction.X, Direction.Y, 0.f);
	if (!Flat.IsNearlyZero())
	{
		SetActorRotation(FRotator(0.f, Flat.Rotation().Yaw, 0.f));
	}
}

void ADLCharacterBase::HandleDeath(AActor* Killer)
{
	if (!HasAuthority() || bDead)
	{
		return;
	}
	DeathImpulse = UDLRagdollSubsystem::ComputeDeathImpulse(this, Killer);
	bDead = true;
	UE_LOG(LogDeathless, Log, TEXT("%s (level %d) died. Killer: %s"), *GetDisplayName(), CharacterLevel, *GetNameSafe(Killer));

	if (AbilitySystem)
	{
		AbilitySystem->CancelAllAbilities();
		AbilitySystem->SetLooseGameplayTagCount(DLTags::State_Dead, 1);
	}
	GetWorldTimerManager().ClearTimer(RegenTimer);
	OnDeathVisuals();
}

void ADLCharacterBase::OnRep_Dead()
{
	if (bDead)
	{
		OnDeathVisuals();
	}
}

void ADLCharacterBase::OnDeathVisuals()
{
	if (bDeathVisualsPlayed)
	{
		return;
	}
	bDeathVisualsPlayed = true;

	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->StopMovementImmediately();
		Move->DisableMovement();
	}
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	// Ragdoll (budgeted, impulse from the killing blow) or, for bodies without a physics asset and far deaths, a
	// collapse. See UDLRagdollSubsystem. Nothing simulates on a dedicated server.
	if (WantsRagdoll())
	{
		if (UDLRagdollSubsystem* Ragdolls = UDLRagdollSubsystem::Get(this))
		{
			Ragdolls->StartDeath(this, FVector(DeathImpulse), HasDeathAnimation(), IsHero());
		}
	}
}

// ---------- pack attribute set hooks (prototype port, 4 Dec 2026) ----------
void ADLCharacterBase::OnAttrDamageApplied(AActor* Victim, AActor* DamageInstigator, float Amount, bool bCrit)
{
	if (bDead) { return; }
	LastDamageInstigator = DamageInstigator;
	OnDamageTaken(Amount, bCrit, DamageInstigator);
}

void ADLCharacterBase::OnAttrOutOfHealth(AActor* Victim, AActor* DamageInstigator, float Amount)
{
	if (!bDead) { HandleDeath(DamageInstigator); }
}

void ADLCharacterBase::OnHeroPermadeath(AActor* DeadHero, ADLGraveActor* Grave)
{
	if (!bDead) { HandleDeath(LastDamageInstigator.Get()); }
}

void ADLCharacterBase::Multicast_HitFeel_Implementation(ADLCharacterBase* HitTarget, bool bHeavy)
{
	DLHitFeel::Play(this, HitTarget, bHeavy);
}

void ADLCharacterBase::SetBlocking(bool bNew)
{
	if (!HasAuthority() || bBlocking == bNew)
	{
		return;
	}
	bBlocking = bNew;
	if (bNew)
	{
		BlockStartTime = GetWorld()->GetTimeSeconds();
	}
}
