#include "Combat/DLArrowProjectile.h"
#include "Combat/DLRangedSettings.h"
#include "Characters/DLEnemyCharacter.h"
#include "Characters/DLCharacterBase.h"
#include "Breach/DLBreachActors.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Engine/StaticMesh.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Net/UnrealNetwork.h"
#include "Abilities/DLSkillCombat.h"
#include "AbilitySystemComponent.h"

ADLArrowProjectile::ADLArrowProjectile()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = false;

	// Same collision setup as ADLProjectile (stops on the world, overlaps pawns), with a smaller ball at the tip.
	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(10.f);
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Collision->SetCollisionObjectType(ECC_WorldDynamic);
	Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
	Collision->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Collision->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	SetRootComponent(Collision);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Collision);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->InitialSpeed = 5000.f;
	Movement->MaxSpeed = 5000.f;
	Movement->ProjectileGravityScale = 0.5f;
	Movement->bRotationFollowsVelocity = true;
	Movement->bShouldBounce = false;
}

ADLArrowProjectile* ADLArrowProjectile::Launch(ADLCharacterBase* InSource, const FDLArrowShot& Shot)
{
	if (!InSource || !InSource->HasAuthority() || !InSource->GetWorld())
	{
		return nullptr;
	}
	const FVector Dir = Shot.Direction.GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		return nullptr;
	}
	const FTransform Transform(Dir.Rotation(), Shot.From);
	ADLArrowProjectile* P = InSource->GetWorld()->SpawnActorDeferred<ADLArrowProjectile>(ADLArrowProjectile::StaticClass(), Transform, InSource, InSource,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!P)
	{
		return nullptr;
	}
	const float Speed = FMath::Max(300.f, Shot.Speed);
	P->Source = InSource;
	P->Damage = Shot.Damage;
	P->bCrit = Shot.bCrit;
	P->Radius = Shot.Radius;
	P->LeechPct = Shot.LeechPct;
	P->Knockback = Shot.Knockback;
	P->PierceLeft = FMath::Max(0, Shot.Pierce);
	P->Element = Shot.Element;
	P->SkillId = Shot.SkillId;
	P->Status = Shot.Status;
	P->StatusChance = Shot.StatusChance;
	P->ArrowScale = FMath::Clamp(Shot.Scale, 0.2f, 3.f);
	P->Movement->InitialSpeed = Speed;
	P->Movement->MaxSpeed = Speed * 1.5f;   // room to speed up on the way down
	P->Movement->ProjectileGravityScale = FMath::Max(0.f, Shot.GravityScale);
	P->SetLifeSpan(FMath::Max(0.3f, Shot.Range / Speed + 0.2f));
	P->Collision->IgnoreActorWhenMoving(InSource, true);
	P->FinishSpawning(Transform);
	return P;
}

void ADLArrowProjectile::BeginPlay()
{
	Super::BeginPlay();
	ApplyLook();
	if (HasAuthority())
	{
		Collision->OnComponentBeginOverlap.AddDynamic(this, &ADLArrowProjectile::OnArrowOverlap);
		Movement->OnProjectileStop.AddDynamic(this, &ADLArrowProjectile::OnArrowStop);
	}
}

void ADLArrowProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLArrowProjectile, Element);
	DOREPLIFETIME(ADLArrowProjectile, ArrowScale);
	DOREPLIFETIME(ADLArrowProjectile, bStuck);
}

void ADLArrowProjectile::OnRep_Look()
{
	ApplyLook();
}

void ADLArrowProjectile::OnRep_Stuck()
{
	if (!bStuck)
	{
		return;
	}
	if (Trail)
	{
		Trail->Deactivate();
	}
	if (!HasAuthority() && Movement)
	{
		// Stop the local flight; the stuck position arrives with the replicated movement.
		Movement->StopMovementImmediately();
		Movement->SetUpdatedComponent(nullptr);
	}
}

void ADLArrowProjectile::SetupArrowMesh(UStaticMeshComponent* Comp, float Scale)
{
	if (!Comp)
	{
		return;
	}
	const UDLRangedSettings* Set = UDLRangedSettings::Get();
	const float WantLength = FMath::Max(10.f, (Set->ArrowLength > 0.f ? Set->ArrowLength : 80.f) * Scale);

	if (UStaticMesh* Arrow = UDLRangedSettings::LoadArrowMesh())
	{
		const FBoxSphereBounds Bounds = Arrow->GetBounds();
		const FVector Extent = Bounds.BoxExtent;
		// Turn the model's longest side onto +X, then the hand-set turn from the settings (for a tip that points back).
		FRotator Auto = FRotator::ZeroRotator;
		float Longest = Extent.X;
		if (Extent.Y > Longest && Extent.Y >= Extent.Z)
		{
			Auto = FRotator(0.f, -90.f, 0.f);
			Longest = Extent.Y;
		}
		else if (Extent.Z > Longest)
		{
			Auto = FRotator(-90.f, 0.f, 0.f);
			Longest = Extent.Z;
		}
		const FQuat Turn = Set->ArrowMeshRotation.Quaternion() * Auto.Quaternion();
		const float Size = Set->ArrowLength > 0.f && Longest > 0.5f ? WantLength / (Longest * 2.f) : Scale;
		Comp->SetStaticMesh(Arrow);
		Comp->SetRelativeScale3D(FVector(Size));
		Comp->SetRelativeRotation(Turn);
		Comp->SetRelativeLocation(-Turn.RotateVector(Bounds.Origin * Size));
		return;
	}

	// No arrow model in the project: a thin shaft from the engine's cylinder (it stands along Z).
	static TWeakObjectPtr<UStaticMesh> Cylinder;
	if (!Cylinder.IsValid())
	{
		Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	}
	if (Cylinder.IsValid())
	{
		Comp->SetStaticMesh(Cylinder.Get());
		Comp->SetRelativeScale3D(FVector(0.02f, 0.02f, WantLength / 100.f));
		Comp->SetRelativeRotation(FRotator(-90.f, 0.f, 0.f));
		Comp->SetRelativeLocation(FVector::ZeroVector);
	}
}

void ADLArrowProjectile::ApplyLook()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	SetupArrowMesh(Mesh, ArrowScale);
	// The ball is the arrow's tip: slide the model back so the shaft trails behind it.
	const float Length = FMath::Max(10.f, UDLRangedSettings::Get()->ArrowLength * ArrowScale);
	Mesh->AddRelativeLocation(FVector(-Length * 0.5f, 0.f, 0.f));

	if (bStuck)
	{
		return;
	}
	if (!Trail || TrailElement != Element)
	{
		if (Trail)
		{
			Trail->DestroyComponent();
			Trail = nullptr;
		}
		if (UNiagaraSystem* System = UDLRangedSettings::LoadTrail(Element))
		{
			Trail = UNiagaraFunctionLibrary::SpawnSystemAttached(System, Collision, NAME_None, FVector(-Length * 0.5f, 0.f, 0.f), FRotator::ZeroRotator,
				EAttachLocation::KeepRelativeOffset, true);
		}
		TrailElement = Element;
	}
}

void ADLArrowProjectile::OnArrowOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	ADLCharacterBase* Hit = Cast<ADLCharacterBase>(OtherActor);
	ADLCharacterBase* Caster = Source.Get();
	if (bDone || !HasAuthority() || !Hit || !Caster || !Caster->IsHostileTo(Hit) || Hit->IsDead() || AlreadyHit.Contains(Hit))
	{
		return;
	}
	AlreadyHit.Add(Hit);

	if (Radius > 0.f)
	{
		Burst(GetActorLocation(), Hit);
		return;
	}

	Caster->DealDamageTo(Hit, Damage, bCrit, LeechPct, Knockback);
	ApplyArrowStatus(Hit, GetActorLocation());
	// Ranged enemies: a landed shot resets their 20 s leash clock.
	if (ADLEnemyCharacter* EnemyCaster = Cast<ADLEnemyCharacter>(Caster))
	{
		EnemyCaster->NoteHitLanded();
	}

	if (PierceLeft > 0)
	{
		--PierceLeft;
		Damage *= UDLRangedSettings::Get()->PierceDamageFalloff;
		return;
	}
	bDone = true;
	Destroy();
}

void ADLArrowProjectile::OnArrowStop(const FHitResult& ImpactResult)
{
	if (bDone || !HasAuthority())
	{
		return;
	}
	if (Radius > 0.f)
	{
		Burst(ImpactResult.ImpactPoint, nullptr);
		return;
	}
	bDone = true;
	DamageHearts(ImpactResult.ImpactPoint);

	// Stay stuck in what was hit, with most of the shaft showing.
	const float Stay = UDLRangedSettings::Get()->StuckSeconds;
	if (Stay <= 0.f)
	{
		Destroy();
		return;
	}
	bStuck = true;
	Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Movement->StopMovementImmediately();
	SetActorLocation(ImpactResult.ImpactPoint - GetActorForwardVector() * 6.f);
	SetLifeSpan(Stay);
	ForceNetUpdate();
	OnRep_Stuck();
}

void ADLArrowProjectile::DamageHearts(const FVector& Location)
{
	// Hero shots also hit a Breach Heart (a plain actor that blocks like the world, so the arrow stops on it).
	ADLCharacterBase* Caster = Source.Get();
	if (Caster && !Cast<ADLEnemyCharacter>(Caster))
	{
		ADLBreachHeart::DamageHeartsNear(Caster, Location, FVector::ForwardVector, FMath::Max(Radius, 100.f), -1.f, Damage);
	}
}

void ADLArrowProjectile::Burst(const FVector& Location, ADLCharacterBase* DirectHit)
{
	if (bDone || !HasAuthority())
	{
		return;
	}
	bDone = true;

	if (ADLCharacterBase* Caster = Source.Get())
	{
		TArray<ADLCharacterBase*> Targets = Caster->FindHostilesInRadius(Location, Radius);
		if (DirectHit)
		{
			Targets.AddUnique(DirectHit);
		}
		for (ADLCharacterBase* Target : Targets)
		{
			Caster->DealDamageTo(Target, Damage, bCrit, LeechPct, Knockback);
			ApplyArrowStatus(Target, Location);
		}
		DamageHearts(Location);
		if (Targets.Num() > 0)
		{
			if (ADLEnemyCharacter* EnemyCaster = Cast<ADLEnemyCharacter>(Caster))
			{
				EnemyCaster->NoteHitLanded();
			}
		}

		FDLSpellCue Cue;
		Cue.SkillId = SkillId;
		Cue.Shape = EDLSkillShape::SelfAoE;
		Cue.Element = Element;
		Cue.Start = Location;
		Cue.End = Location;
		Cue.Radius = Radius;
		Cue.Duration = 0.3f;
		Caster->Multicast_SpellCue(Cue);
	}
	Destroy();
}

void ADLArrowProjectile::ApplyArrowStatus(ADLCharacterBase* Target, const FVector& Where)
{
	ADLCharacterBase* Caster = Source.Get();
	if (Status.IsNone() || !Caster || !Target || Target->IsDead() || !HasAuthority())
	{
		return;
	}
	// Same path as the pack skills: DT_StatusEffects row, tenacity, boss scaling, unstoppable.
	FDLSkillHitContext Ctx;
	Ctx.SourceASC = Caster->GetAbilitySystemComponent();
	Ctx.SourceAvatar = Caster;
	Ctx.Origin = Where;
	Ctx.bPrimary = true;
	UDLSkillCombat::ApplyStatus(Ctx, Target, Status, StatusChance);
}
