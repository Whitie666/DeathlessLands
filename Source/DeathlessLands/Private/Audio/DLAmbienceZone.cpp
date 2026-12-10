#include "Audio/DLAmbienceZone.h"
#include "Components/BoxComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"

ADLAmbienceZone::ADLAmbienceZone()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetCanBeDamaged(false);

	Sphere = CreateDefaultSubobject<USphereComponent>(TEXT("Sphere"));
	Sphere->SetSphereRadius(5000.f);
	Sphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);   // queried by math, no overlaps (cheap)
	Sphere->ShapeColor = FColor(80, 200, 255);
	RootComponent = Sphere;

	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->SetupAttachment(Sphere);
	Box->SetBoxExtent(FVector(2000.f, 2000.f, 1000.f));
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->ShapeColor = FColor(80, 255, 160);
}

bool ADLAmbienceZone::ContainsPoint(const FVector& P) const
{
	if (bUseBox)
	{
		const FVector Local = Box->GetComponentTransform().InverseTransformPosition(P);
		const FVector E = Box->GetUnscaledBoxExtent();
		return FMath::Abs(Local.X) <= E.X && FMath::Abs(Local.Y) <= E.Y && FMath::Abs(Local.Z) <= E.Z;
	}
	return FVector::DistSquared(P, Sphere->GetComponentLocation()) <= FMath::Square(Sphere->GetScaledSphereRadius());
}

void ADLAmbienceZone::BeginPlay()
{
	Super::BeginPlay();
	if (UDLAmbienceZoneSubsystem* S = GetWorld()->GetSubsystem<UDLAmbienceZoneSubsystem>()) { S->Register(this); }
}

void ADLAmbienceZone::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UDLAmbienceZoneSubsystem* S = GetWorld()->GetSubsystem<UDLAmbienceZoneSubsystem>()) { S->Unregister(this); }
	Super::EndPlay(Reason);
}

ADLAmbienceZone* UDLAmbienceZoneSubsystem::FindZoneAt(const FVector& P) const
{
	ADLAmbienceZone* Best = nullptr;
	for (const TWeakObjectPtr<ADLAmbienceZone>& W : Zones)
	{
		ADLAmbienceZone* Z = W.Get();
		if (Z && (!Best || Z->Priority > Best->Priority) && Z->ContainsPoint(P)) { Best = Z; }
	}
	return Best;
}
