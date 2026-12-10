#include "Game/DLTestArena.h"
#include "Core/DLTypes.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

ADLTestArena::ADLTestArena()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Static);
	SetRootComponent(Root);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	CubeMesh = Cube.Succeeded() ? Cube.Object : nullptr;

	const FLinearColor Ground(0.035f, 0.04f, 0.035f);
	const FLinearColor Stone(0.10f, 0.10f, 0.12f);
	const FLinearColor DarkStone(0.05f, 0.05f, 0.065f);
	const FLinearColor Wood(0.16f, 0.08f, 0.035f);
	const FLinearColor Accent(0.30f, 0.03f, 0.025f);

	// All positions are relative to the arena actor; Z = 0 is the floor.
	// ---- Ground: 240 m x 240 m ----
	AddBlock(FVector(0, 0, -50), FVector(24000, 24000, 100), Ground);

	// ---- Slide ramp (west): run up the stairs, sprint and crouch down the slope ----
	AddBlock(FVector(-4200, 0, 190), FVector(3200, 900, 60), Wood, FRotator(-13.f, 0.f, 0.f)); // slope, high end to the west
	AddBlock(FVector(-6300, 0, 275), FVector(1100, 900, 550), Stone);                          // top platform
	for (int32 i = 0; i < 6; ++i)
	{
		// Steps up the back, each low enough to mantle.
		AddBlock(FVector(-6960 - i * 220, 0, (5 - i) * 45 + 22), FVector(220, 900, (5 - i) * 90 + 45), DarkStone);
	}

	// ---- Vault walls (south): sprint at them and hold Space ----
	for (int32 i = 0; i < 5; ++i)
	{
		const float Height = 80.f + i * 15.f;
		AddBlock(FVector(-1500 + i * 700, -3200, Height * 0.5f), FVector(60, 900, Height), Accent);
	}

	// ---- Stepping pillars (south-east): jumps and mantles of growing height ----
	for (int32 i = 0; i < 7; ++i)
	{
		const float Height = 120.f + i * 110.f;
		AddBlock(FVector(2600 + i * 430, -3200 + (i % 2) * 260, Height * 0.5f), FVector(260, 260, Height), Stone);
	}

	// ---- Parkour district (north): tall buildings to climb and run across ----
	FRandomStream Stream(1337); // fixed seed: identical on server and every client
	for (int32 Row = 0; Row < 4; ++Row)
	{
		for (int32 Col = 0; Col < 5; ++Col)
		{
			const float X = -3200.f + Col * 1600.f;
			const float Y = 4200.f + Row * 1700.f;
			const float W = Stream.FRandRange(800.f, 1150.f);
			const float D = Stream.FRandRange(800.f, 1150.f);
			const float H = 400.f + Stream.FRandRange(0.f, 1.f) * (500.f + Row * 700.f);
			const FLinearColor Color = (Row + Col) % 2 == 0 ? Stone : DarkStone;
			AddBlock(FVector(X, Y, H * 0.5f), FVector(W, D, H), Color);

			// Some buildings get a second, narrower tier.
			if (Stream.FRand() < 0.6f)
			{
				const float H2 = Stream.FRandRange(250.f, 700.f);
				AddBlock(FVector(X, Y, H + H2 * 0.5f), FVector(W * 0.55f, D * 0.55f, H2), Color * 1.3f);
			}
			// Planks between rooftops, to run across.
			if (Col < 4 && Stream.FRand() < 0.5f)
			{
				AddBlock(FVector(X + 800.f, Y, H - 15.f), FVector(900.f, 120.f, 30.f), Wood);
			}
		}
	}

	// ---- The great tower (far north): 45 m, with a ledge every 9 m ----
	const FVector TowerBase(0.f, 11500.f, 0.f);
	AddBlock(TowerBase + FVector(0, 0, 2250), FVector(1400, 1400, 4500), DarkStone);
	for (int32 i = 1; i <= 4; ++i)
	{
		AddBlock(TowerBase + FVector(0, 0, i * 900.f), FVector(1900, 1900, 40), Accent);
	}
	AddBlock(TowerBase + FVector(0, 0, 4520), FVector(1700, 1700, 40), Accent);

	// ---- Low cover around the enemy camps (east) ----
	AddBlock(FVector(3200, 600, 60), FVector(600, 120, 120), DarkStone);
	AddBlock(FVector(3900, -700, 60), FVector(120, 600, 120), DarkStone);
	AddBlock(FVector(6200, 0, 150), FVector(200, 1600, 300), DarkStone);
}

void ADLTestArena::AddBlock(const FVector& Center, const FVector& Size, const FLinearColor& Color, const FRotator& Rotation)
{
	const FName Name(*FString::Printf(TEXT("Block_%03d"), Blocks.Num()));
	UStaticMeshComponent* Block = CreateDefaultSubobject<UStaticMeshComponent>(Name);
	Block->SetupAttachment(Root);
	if (CubeMesh)
	{
		Block->SetStaticMesh(CubeMesh);
	}
	Block->SetRelativeLocation(Center);
	Block->SetRelativeRotation(Rotation);
	Block->SetRelativeScale3D(Size / 100.f); // the engine cube is 1 m
	Block->SetMobility(EComponentMobility::Static);
	Block->SetCollisionProfileName(TEXT("BlockAll"));
	Block->SetCanEverAffectNavigation(true);
	Blocks.Add(Block);
	BlockColors.Add(Color);
}

void ADLTestArena::BeginPlay()
{
	Super::BeginPlay();

	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	for (int32 i = 0; i < Blocks.Num(); ++i)
	{
		if (Blocks[i] && BlockColors.IsValidIndex(i))
		{
			DLUtil::TintMesh(Blocks[i], BlockColors[i]);
		}
	}
}
