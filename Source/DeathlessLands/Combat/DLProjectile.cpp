#include "Combat/DLProjectile.h"
#include "Characters/DLEnemyCharacter.h"
#include "Characters/DLCharacterBase.h"
#include "Breach/DLBreachActors.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "Net/UnrealNetwork.h"
#include "Abilities/DLSkillCueLibrary.h"
#include "Particles/ParticleSystemComponent.h"
#include "NiagaraComponent.h"

ADLProjectile::ADLProjectile()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = false;

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(18.f);
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Collision->SetCollisionObjectType(ECC_WorldDynamic);
	Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
	Collision->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Collision->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	SetRootComponent(Collision);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Collision);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetRelativeScale3D(FVector(0.3f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded())
	{
		Mesh->SetStaticMesh(Sphere.Object);
	}

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Collision);
	Light->SetIntensity(6000.f);
	Light->SetAttenuationRadius(450.f);
	Light->SetCastShadows(false);

	Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
	Movement->InitialSpeed = 2400.f;
	Movement->MaxSpeed = 2400.f;
	Movement->ProjectileGravityScale = 0.f;
	Movement->bRotationFollowsVelocity = true;
}

ADLProjectile* ADLProjectile::Launch(ADLCharacterBase* InSource, const FVector& From, const FVector& Direction, float InDamage, bool bInCrit,
	float InRadius, float InLeechPct, EDLElement InElement, FName InSkillId, float Range, float InKnockback, float Speed)
{
	if (!InSource || !InSource->HasAuthority())
	{
		return nullptr;
	}
	const FTransform Transform(Direction.Rotation(), From);
	ADLProjectile* P = InSource->GetWorld()->SpawnActorDeferred<ADLProjectile>(ADLProjectile::StaticClass(), Transform, InSource, InSource,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!P)
	{
		return nullptr;
	}
	P->Source = InSource;
	P->Damage = InDamage;
	P->bCrit = bInCrit;
	P->Radius = InRadius;
	P->LeechPct = InLeechPct;
	P->Element = InElement;
	P->SkillId = InSkillId;
	P->Knockback = InKnockback;
	P->Movement->InitialSpeed = Speed;
	P->Movement->MaxSpeed = Speed;
	P->SetLifeSpan(FMath::Max(0.2f, Range / FMath::Max(100.f, Speed)));
	P->Collision->IgnoreActorWhenMoving(InSource, true);
	P->FinishSpawning(Transform);
	return P;
}

void ADLProjectile::BeginPlay()
{
	Super::BeginPlay();
	ApplyLook();
	if (HasAuthority())
	{
		Collision->OnComponentBeginOverlap.AddDynamic(this, &ADLProjectile::OnOverlap);
		Movement->OnProjectileStop.AddDynamic(this, &ADLProjectile::OnStop);
	}
}

void ADLProjectile::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLProjectile, Element);
	DOREPLIFETIME(ADLProjectile, SkillId);
	DOREPLIFETIME(ADLProjectile, Radius);
}

void ADLProjectile::OnRep_Element()
{
	ApplyLook();
}

void ADLProjectile::ApplyLook()
{
	const FLinearColor Color = DLUtil::ElementColor(Element);
	Light->SetLightColor(Color);
	DLUtil::TintMesh(Mesh, Color);

	// Fix pack "melee_vfx": a real spell body (Projectile.<element> slot or the spell's own look) instead of a bare sphere.
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (LookFX && LookElement == Element)
	{
		return;
	}
	if (LookFX)
	{
		LookFX->Deactivate();
		LookFX = nullptr;
	}
	LookElement = Element;
	LookFX = UDLSkillCueLibrary::SpawnSlotAttached(this, KitSkill(), TEXT("Projectile"), KitElement(), Collision, 1.f);
	Mesh->SetVisibility(LookFX == nullptr);
}

FName ADLProjectile::KitSkill() const
{
	FString Out;
	for (const TCHAR C : SkillId.ToString()) { if (FChar::IsAlnum(C)) { Out.AppendChar(C); } }
	return FName(*Out);
}

FName ADLProjectile::KitElement() const
{
	switch (Element)
	{
	case EDLElement::Fire:      return TEXT("fire");
	case EDLElement::Cold:      return TEXT("frost");
	case EDLElement::Lightning: return TEXT("storm");
	case EDLElement::Poison:    return TEXT("poison");
	case EDLElement::Shadow:    return TEXT("shadow");
	case EDLElement::Holy:      return TEXT("holy");
	default:                    return TEXT("phys");
	}
}

void ADLProjectile::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Fix pack "melee_vfx": the hit burst plays where the shot ends (clients and listen server; the server destroys the
	// actor on impact, so this runs on every machine that shows it). Area shots also get their Area cue from Explode().
	if (EndPlayReason == EEndPlayReason::Destroyed && GetNetMode() != NM_DedicatedServer && GetWorld())
	{
		UDLSkillCueLibrary::SpawnSlotAtLocation(this, KitSkill(), TEXT("Impact"), KitElement(), GetActorLocation(),
			GetActorRotation(), FMath::Clamp(Radius > 1.f ? Radius / 300.f : 0.6f, 0.4f, 2.5f));
	}
	if (LookFX)
	{
		LookFX->Deactivate();
		LookFX = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void ADLProjectile::OnOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	ADLCharacterBase* Hit = Cast<ADLCharacterBase>(OtherActor);
	if (!Hit || !Source.IsValid() || !Source->IsHostileTo(Hit) || Hit->IsDead())
	{
		return;
	}
	Explode(GetActorLocation(), Hit);
}

void ADLProjectile::OnStop(const FHitResult& ImpactResult)
{
	Explode(ImpactResult.ImpactPoint, nullptr);
}

void ADLProjectile::Explode(const FVector& Location, ADLCharacterBase* DirectHit)
{
	if (bExploded || !HasAuthority())
	{
		return;
	}
	bExploded = true;

	if (ADLCharacterBase* Caster = Source.Get())
	{
		TArray<ADLCharacterBase*> Targets;
		if (Radius > 0.f)
		{
			Targets = Caster->FindHostilesInRadius(Location, Radius);
		}
		if (DirectHit)
		{
			Targets.AddUnique(DirectHit);
		}
		for (ADLCharacterBase* Target : Targets)
		{
			Caster->DealDamageTo(Target, Damage, bCrit, LeechPct, Knockback);
		}
		// Hero shots also hit a Breach Heart (a plain actor): the Heart blocks like WorldStatic, so the shot stops on it.
		if (!Cast<ADLEnemyCharacter>(Caster))
		{
			ADLBreachHeart::DamageHeartsNear(Caster, Location, FVector::ForwardVector, FMath::Max(Radius, 100.f), -1.f, Damage);
		}
		// Ranged enemies: a landed shot resets their 20 s leash clock.
		if (Targets.Num() > 0)
		{
			if (ADLEnemyCharacter* EnemyCaster = Cast<ADLEnemyCharacter>(Caster))
			{
				EnemyCaster->NoteHitLanded();
			}
		}

		if (Radius > 0.f)
		{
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
	}
	Destroy();
}
