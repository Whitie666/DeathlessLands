#include "CharacterCreator/DLMirrorActor.h"
#include "Localization/DLLoc.h"   // localization_sk
#include "Characters/DLHeroCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

ADLMirrorActor::ADLMirrorActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.f;
	bReplicates = true;
	SetReplicateMovement(false);
	// A handful per world: always there for every player, whatever their camera does (the creator room is 300 m up).
	bAlwaysRelevant = true;
	bNetLoadOnClient = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	// Forward (+X) is the glass side. The engine cube is 100 cm a side, centred.
	Frame = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Frame"));
	Frame->SetupAttachment(Root);
	Frame->SetRelativeLocation(FVector(0.f, 0.f, 105.f));
	Frame->SetRelativeScale3D(FVector(0.12f, 1.0f, 2.1f));
	Frame->SetCollisionProfileName(TEXT("BlockAll"));

	Glass = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Glass"));
	Glass->SetupAttachment(Root);
	Glass->SetRelativeLocation(FVector(6.6f, 0.f, 110.f));
	Glass->SetRelativeScale3D(FVector(0.01f, 0.84f, 1.86f));
	Glass->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Glass->SetCastShadow(false);

	if (CubeMesh.Succeeded())
	{
		Frame->SetStaticMesh(CubeMesh.Object);
		Glass->SetStaticMesh(CubeMesh.Object);
	}
	if (ShapeMat.Succeeded())
	{
		Frame->SetMaterial(0, ShapeMat.Object);
		Glass->SetMaterial(0, ShapeMat.Object);
	}

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Root);
	Label->SetRelativeLocation(FVector(0.f, 0.f, 240.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextBottom);
	Label->SetWorldSize(16.f);
	Label->SetTextRenderColor(FColor(242, 184, 72));
	Label->SetText(DLLoc::T(TEXT("MIRROR\n[F] change your look")));   // localization_sk
	Label->SetHiddenInGame(true);
	Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ADLMirrorActor::BeginPlay()
{
	Super::BeginPlay();
	// Tint the plain engine material (parameter "Color"): a dark wood frame, pale silvery glass.
	if (UMaterialInstanceDynamic* FrameMID = Frame ? Frame->CreateAndSetMaterialInstanceDynamic(0) : nullptr)
	{
		FrameMID->SetVectorParameterValue(TEXT("Color"), FrameColor);
	}
	if (UMaterialInstanceDynamic* GlassMID = Glass ? Glass->CreateAndSetMaterialInstanceDynamic(0) : nullptr)
	{
		GlassMID->SetVectorParameterValue(TEXT("Color"), GlassColor);
	}
	if (GetNetMode() == NM_DedicatedServer)
	{
		SetActorTickEnabled(false); // the label is for players' screens only
	}
}

ADLMirrorActor* ADLMirrorActor::FindNear(const AActor* From, float Range)
{
	UWorld* World = From ? From->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}
	const FVector At = From->GetActorLocation();
	ADLMirrorActor* Best = nullptr;
	float BestDistSq = FMath::Square(Range);
	for (TActorIterator<ADLMirrorActor> It(World); It; ++It)
	{
		if (It->IsActorBeingDestroyed())
		{
			continue;
		}
		const float DistSq = FVector::DistSquared(At, It->GetActorLocation() + FVector(0.f, 0.f, 90.f));
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			Best = *It;
		}
	}
	return Best;
}

void ADLMirrorActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const ADLHeroCharacter* Hero = PC ? Cast<ADLHeroCharacter>(PC->GetPawn()) : nullptr;
	if (!Label)
	{
		return;
	}
	const bool bShow = Hero && !Hero->IsDead() && FVector::DistSquared(Hero->GetActorLocation(), GetActorLocation()) < FMath::Square(900.f);
	Label->SetHiddenInGame(!bShow);
	if (!bShow)
	{
		return;
	}
	// Face the camera, and name the key the hero actually has bound (refreshed now and then).
	if (PC->PlayerCameraManager)
	{
		const FVector ToCam = PC->PlayerCameraManager->GetCameraLocation() - Label->GetComponentLocation();
		Label->SetWorldRotation(FRotator(0.f, ToCam.Rotation().Yaw, 0.f));
	}
	LabelRefresh -= DeltaSeconds;
	if (LabelRefresh <= 0.f)
	{
		LabelRefresh = 1.f;
		Label->SetText(DLLoc::T(FString::Printf(TEXT("MIRROR\n[%s] change your look"), *Hero->GetPickupKeyLabel())));   // localization_sk
	}
}
