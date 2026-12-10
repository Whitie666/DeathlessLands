#include "Loot/DLLootPickup.h"
#include "Loot/DLWeaponModels.h"
#include "Characters/DLHeroCharacter.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Net/UnrealNetwork.h"
#include "Audio/DLSoundLibrary.h"

ADLLootPickup::ADLLootPickup()
{
	bReplicates = true;
	PrimaryActorTick.bCanEverTick = true;

	Trigger = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	Trigger->InitSphereRadius(90.f);
	Trigger->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Trigger->SetCollisionObjectType(ECC_WorldDynamic);
	Trigger->SetCollisionResponseToAllChannels(ECR_Ignore);
	Trigger->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	SetRootComponent(Trigger);

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Trigger);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetRelativeScale3D(FVector(0.3f));
	Mesh->SetRelativeRotation(FRotator(45.f, 0.f, 45.f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube.Succeeded())
	{
		Mesh->SetStaticMesh(Cube.Object);
	}

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Trigger);
	Light->SetRelativeLocation(FVector(0.f, 0.f, 40.f));
	Light->SetAttenuationRadius(350.f);
	Light->SetCastShadows(false);

	// Loot left on the ground disappears after 3 minutes.
	InitialLifeSpan = 180.f;
}

ADLLootPickup* ADLLootPickup::SpawnLoot(UWorld* World, const FDLItem& InItem, const FVector& NearLocation)
{
	if (!World || !InItem.IsValid())
	{
		return nullptr;
	}

	// Drop to the ground under the point.
	FVector Location = NearLocation;
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, NearLocation + FVector(0.f, 0.f, 150.f), NearLocation - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic))
	{
		Location = Hit.ImpactPoint;
	}
	Location.Z += 60.f;

	const FTransform Transform(FRotator::ZeroRotator, Location);
	ADLLootPickup* Pickup = World->SpawnActorDeferred<ADLLootPickup>(ADLLootPickup::StaticClass(), Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Pickup)
	{
		Pickup->Item = InItem;
		Pickup->FinishSpawning(Transform);
	}
	return Pickup;
}

void ADLLootPickup::BeginPlay()
{
	Super::BeginPlay();
	ApplyLook();
	UDLSoundLibrary::PlayLootDropped(this, (int32)Item.Rarity); // g3 (R5): Loot.Drop.<Rarity> + legendary ground loop
	if (HasAuthority())
	{
		Trigger->OnComponentBeginOverlap.AddDynamic(this, &ADLLootPickup::OnOverlap);
		// Short delay so loot is seen before it is vacuumed up.
		GetWorldTimerManager().SetTimer(EnableTimer, this, &ADLLootPickup::EnablePickup, 0.6f, false);
	}
}

void ADLLootPickup::EnablePickup()
{
	Trigger->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
}

void ADLLootPickup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	BobTime += DeltaSeconds;
	Mesh->SetRelativeLocation(FVector(0.f, 0.f, FMath::Sin(BobTime * 2.5f) * 10.f));
	if (bShowsModel)
	{
		// Turn the leaning weapon about the world's up axis so it shows from every side.
		Mesh->AddWorldRotation(FRotator(0.f, 70.f * DeltaSeconds, 0.f));
	}
	else
	{
		Mesh->AddLocalRotation(FRotator(0.f, 90.f * DeltaSeconds, 0.f));
	}
}

void ADLLootPickup::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLLootPickup, Item);
}

void ADLLootPickup::OnRep_Item()
{
	ApplyLook();
}

void ADLLootPickup::ApplyLook()
{
	const FLinearColor Color = DLUtil::RarityColor(Item.Rarity);
	Light->SetLightColor(Color);
	// Rarer items glow brighter, so a legendary is visible from across the arena.
	Light->SetIntensity(2500.f + 3500.f * (int32)Item.Rarity);
	Light->SetAttenuationRadius(300.f + 120.f * (int32)Item.Rarity);
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// Weapons lie there as themselves; everything else is a small box in its rarity colour.
	DLWeaponModels::FModel Model;
	if (Item.IsWeapon() && DLWeaponModels::Find(Item.WeaponType, Item.LookSeed, Model))
	{
		Mesh->SetStaticMesh(Model.Mesh);
		Mesh->EmptyOverrideMaterials();
		if (Model.Material)
		{
			Mesh->SetMaterial(0, Model.Material);
		}
		const float Longest = FMath::Max(1.f, (float)Model.Mesh->GetBoundingBox().GetSize().GetMax());
		Mesh->SetRelativeScale3D(FVector(FMath::Clamp(95.f / Longest, 0.35f, 1.3f)));
		Mesh->SetRelativeRotation(FRotator(0.f, 0.f, 28.f));
		bShowsModel = true;
		return;
	}
	const float Scale = 0.25f + 0.05f * (int32)Item.Rarity;
	Mesh->SetRelativeScale3D(FVector(Scale));
	DLUtil::TintMesh(Mesh, Color);
}

void ADLLootPickup::OnOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(OtherActor);
	if (!Hero || Hero->IsDead() || IsActorBeingDestroyed())
	{
		return;
	}
	if (Hero->AddItem(Item))
	{
		Destroy();
	}
}
