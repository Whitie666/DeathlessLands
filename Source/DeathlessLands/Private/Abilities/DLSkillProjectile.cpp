#include "Abilities/DLSkillProjectile.h"
#include "Crafting/DLSupportGemRuntime.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/DLSkillCueLibrary.h"
#include "Components/SphereComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Particles/ParticleSystemComponent.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"
#include "TimerManager.h"

ADLSkillProjectile::ADLSkillProjectile()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f; // homing / range checks only
	SetNetUpdateFrequency(30.f);

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(30.f);
	Collision->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Collision->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Collision->SetGenerateOverlapEvents(true);
	RootComponent = Collision;

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->ProjectileGravityScale = 0.f;
	Movement->bRotationFollowsVelocity = true;
	Movement->InitialSpeed = 3000.f;
	Movement->MaxSpeed = 8000.f;
	InitialLifeSpan = 6.f;
}

void ADLSkillProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ADLSkillProjectile, VisualSkill, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLSkillProjectile, VisualElement, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLSkillProjectile, VisualScale, COND_InitialOnly);
	DOREPLIFETIME(ADLSkillProjectile, bFading);
}

void ADLSkillProjectile::InitProjectile(const FDLSkillHitContext& InCtx, const FVector& Direction, AActor* HomingTarget)
{
	Ctx = InCtx;
	const FDLSkillParams& P = Ctx.Params;
	PierceLeft = P.Pierce;
	ChainLeft = P.Chain;
	bReturns = P.Flags.HasTag(DLAbilityTags::Card_Flag_Returns);
	MaxDistance = FMath::Max(300.f, P.RangeCm);
	VisualSkill = P.Skill;
	VisualElement = P.Element;
	VisualScale = P.VisualScale;
	Collision->SetSphereRadius(FMath::Clamp(P.RadiusCm > 0.f ? P.RadiusCm : 30.f, 15.f, 150.f) * FMath::Min(P.VisualScale, 2.f));
	Movement->InitialSpeed = P.ProjectileSpeed > 0.f ? P.ProjectileSpeed : 3000.f;
	Movement->MaxSpeed = Movement->InitialSpeed * 1.5f;
	Movement->Velocity = Direction.GetSafeNormal() * Movement->InitialSpeed;
	if (HomingTarget && P.Flags.HasTag(DLAbilityTags::Card_Flag_Homing))
	{
		Homing = HomingTarget;
		Movement->bIsHomingProjectile = true;
		Movement->HomingTargetComponent = HomingTarget->GetRootComponent();
		Movement->HomingAccelerationMagnitude = Movement->InitialSpeed * 3.f;
	}
	SetLifeSpan(MaxDistance / Movement->InitialSpeed * (bReturns ? 2.4f : 1.2f) + 0.5f);
}

void ADLSkillProjectile::BeginPlay()
{
	Super::BeginPlay();
	StartLocation = GetActorLocation();
	if (HasAuthority())
	{
		Collision->OnComponentBeginOverlap.AddDynamic(this, &ADLSkillProjectile::OnOverlap);
		Collision->OnComponentHit.AddDynamic(this, &ADLSkillProjectile::OnBlocked);
		if (AActor* Src = Ctx.SourceAvatar.Get()) { Collision->IgnoreActorWhenMoving(Src, true); }
	}
	else
	{
		SetActorTickEnabled(false);
	}
	if (GetNetMode() != NM_DedicatedServer) { SpawnVisual(); }
}

void ADLSkillProjectile::OnRep_Visual()
{
	if (!TrailFX) { SpawnVisual(); }
}

void ADLSkillProjectile::SpawnVisual()
{
	if (VisualSkill.IsNone() || TrailFX) { return; }
	TrailFX = UDLSkillCueLibrary::SpawnSlotAttached(this, VisualSkill, TEXT("Projectile"), VisualElement, RootComponent, VisualScale);
}

void ADLSkillProjectile::StopVisual()
{
	// Stop spawning new particles; the ones already alive finish their own lifetime.
	if (TrailFX) { TrailFX->Deactivate(); }
}

void ADLSkillProjectile::OnRep_Fading()
{
	if (!bFading) { return; }
	StopVisual();
	if (Movement) { Movement->StopMovementImmediately(); Movement->Deactivate(); }
	if (Collision) { Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
}

void ADLSkillProjectile::BeginFade()
{
	if (bFading || IsActorBeingDestroyed()) { return; }
	bFading = true;
	Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Movement->StopMovementImmediately();
	Movement->Deactivate();
	SetActorTickEnabled(false);
	StopVisual();
	ForceNetUpdate();
	SetLifeSpan(FadeSeconds);
}

void ADLSkillProjectile::EndPlay(const EEndPlayReason::Type Reason)
{
	if (TrailFX) { TrailFX->Deactivate(); TrailFX = nullptr; } // pooled systems return to the pool
	AlreadyHit.Empty();
	Super::EndPlay(Reason);
}

void ADLSkillProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority()) { return; }
	const float Travelled = FVector::Dist(StartLocation, GetActorLocation());
	if (!bReturning && Travelled >= MaxDistance)
	{
		if (bReturns)
		{
			StartReturn();
		}
		else
		{
			Expire(GetActorLocation());
		}
	}
	else if (bReturning)
	{
		const AActor* Src = Ctx.SourceAvatar.Get();
		if (!Src || FVector::DistSquared(Src->GetActorLocation(), GetActorLocation()) < FMath::Square(120.f)) { BeginFade(); }
	}
}

void ADLSkillProjectile::OnOverlap(UPrimitiveComponent*, AActor* Other, UPrimitiveComponent*, int32, bool, const FHitResult& Sweep)
{
	if (bFading) { return; }
	if (!Other || Other == Ctx.SourceAvatar.Get() || AlreadyHit.Contains(Other)) { return; }
	if (!UDLSkillCombat::IsHostile(Ctx.SourceAvatar.Get(), Other) || !UDLSkillCombat::IsAlive(Other)) { return; }
	HandleHit(Other, Sweep.bBlockingHit ? FVector(Sweep.ImpactPoint) : Other->GetActorLocation());
}

void ADLSkillProjectile::OnBlocked(UPrimitiveComponent*, AActor* Other, UPrimitiveComponent*, FVector, const FHitResult& Hit)
{
	// Walls and ground: explode cards still go off, then stop (or turn back for boomerangs).
	if (Ctx.Params.Flags.HasTag(DLAbilityTags::Card_Flag_ExplodeOnHit)) { SplitAt(Hit.ImpactPoint, nullptr); }
	if (bReturns && !bReturning)
	{
		// The movement component stops simulating right after this hit event (clears its UpdatedComponent),
		// so turn back on the next tick, once it has stopped.
		bReturning = true;
		GetWorldTimerManager().SetTimerForNextTick(this, &ADLSkillProjectile::StartReturn);
		return;
	}
	Expire(Hit.ImpactPoint);
}

void ADLSkillProjectile::StartReturn()
{
	bReturning = true;
	AlreadyHit.Empty(); // can hit everything again on the way back
	AActor* Src = Ctx.SourceAvatar.Get();
	if (!Src) { Expire(GetActorLocation()); return; }
	if (!Movement->UpdatedComponent) { Movement->SetUpdatedComponent(RootComponent); } // after a wall hit
	Movement->Velocity = (Src->GetActorLocation() - GetActorLocation()).GetSafeNormal() * Movement->InitialSpeed;
	Movement->bIsHomingProjectile = true;
	Movement->HomingTargetComponent = Src->GetRootComponent();
	Movement->HomingAccelerationMagnitude = Movement->InitialSpeed * 6.f;
}

void ADLSkillProjectile::HandleHit(AActor* Target, const FVector& Location)
{
	AlreadyHit.Add(Target);
	UDLSkillCombat::ApplySkillHit(Ctx, Target, Location);

	if (Ctx.Params.Flags.HasTag(DLAbilityTags::Card_Flag_ExplodeOnHit))
	{
		TArray<AActor*> Around;
		UDLSkillCombat::GatherTargets(this, Ctx.SourceAvatar.Get(), Location, 300.f * Ctx.Params.VisualScale, Around);
		FDLSkillHitContext Blast = Ctx; Blast.bPrimary = false; Blast.DamageMult *= 0.5f; Blast.Params.Statuses.Empty();
		for (AActor* A : Around) { if (A != Target) { UDLSkillCombat::ApplySkillHit(Blast, A, A->GetActorLocation()); } }
		UDLSkillCombat::ExecuteCue(Ctx.SourceASC.Get(), DLAbilityTags::GameplayCue_Skill_Area, Ctx.Params, Location);
	}
	if (!bIsSplit && Ctx.Params.Split > 0) { SplitAt(Location, Target); }

	if (ChainLeft > 0) { --ChainLeft; Bounce(Target); return; }
	if (PierceLeft > 0) { --PierceLeft; return; }
	if (bReturns && !bReturning) { StartReturn(); return; }
	Expire(Location);
}

void ADLSkillProjectile::Bounce(AActor* From)
{
	TArray<AActor*> Near;
	UDLSkillCombat::GatherTargets(this, Ctx.SourceAvatar.Get(), From->GetActorLocation(), 900.f, Near);
	Near.RemoveAll([this](AActor* A) { return AlreadyHit.Contains(A); });
	if (Near.Num() == 0) { Expire(GetActorLocation()); return; }
	Near.Sort([From](const AActor& A, const AActor& B) { return FVector::DistSquared(A.GetActorLocation(), From->GetActorLocation()) < FVector::DistSquared(B.GetActorLocation(), From->GetActorLocation()); });
	const FVector Dir = (Near[0]->GetActorLocation() - GetActorLocation()).GetSafeNormal();
	Movement->Velocity = Dir * Movement->InitialSpeed;
	StartLocation = GetActorLocation(); // fresh range per bounce
}

void ADLSkillProjectile::SplitAt(const FVector& Location, AActor* Ignore)
{
	const int32 N = Ctx.Params.Split;
	for (int32 i = 0; i < N; ++i)
	{
		const FVector Dir = FRotator(0, -30.f + 60.f * (N > 1 ? float(i) / (N - 1) : 0.5f), 0).RotateVector(GetVelocity().GetSafeNormal2D());
		FTransform T(Dir.Rotation(), Location + Dir * 60.f);
		if (ADLSkillProjectile* P = GetWorld()->SpawnActorDeferred<ADLSkillProjectile>(GetClass(), T, GetOwner(), GetInstigator()))
		{
			FDLSkillHitContext Child = Ctx;
			Child.bPrimary = false;
			Child.DamageMult *= FDLSupportGemRuntime::ForkMult(Ctx, 0.4f); // R5: Fork ForkDamagePct (cards: 40%)
			Child.Params.Split = 0;
			Child.Params.Chain = 0;
			Child.Params.RangeCm = FMath::Min(Ctx.Params.RangeCm, 800.f);
			Child.Params.VisualScale *= 0.6f;
			P->bIsSplit = true;
			P->InitProjectile(Child, Dir, nullptr);
			if (Ignore) { P->AlreadyHit.Add(Ignore); }
			P->FinishSpawning(T);
		}
	}
}

void ADLSkillProjectile::Expire(const FVector& Location)
{
	if (IsActorBeingDestroyed() || bFading) { return; }
	UDLSkillCombat::ExecuteCue(Ctx.SourceASC.Get(), DLAbilityTags::GameplayCue_Skill_Impact, Ctx.Params, Location, -GetVelocity().GetSafeNormal(), nullptr, Ctx.Params.VisualScale * 0.8f);
	if (Ctx.Params.Flags.HasTag(DLAbilityTags::Card_Flag_LeavesGround))
	{
		// Projectile trail cards leave a small burning patch where it ends.
		// (Area actor spawn kept in the ability for melee; projectiles use the impact cue only to stay cheap.)
	}
	BeginFade(); // was Destroy(): the projectile's own effect now plays out instead of popping
}
