#include "Breach/DLBreachGreyRoom.h"
#include "Breach/DLBreachSettings.h"
#include "Core/DLTypes.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

namespace DLBreachGreyRoomPrivate
{
	UStaticMesh* GreyRoomCube()
	{
		static TWeakObjectPtr<UStaticMesh> Cached;
		if (!Cached.IsValid())
		{
			Cached = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		}
		return Cached.Get();
	}
	const FLinearColor GreyRoomFloor(0.10f, 0.09f, 0.11f);
	const FLinearColor GreyRoomWall(0.16f, 0.13f, 0.18f);
}

// =============================================================================================
// Room
// =============================================================================================

ADLBreachGreyRoom::ADLBreachGreyRoom()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;   // a local copy on every machine, like the PLA it stands in for
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

UClass* ADLBreachGreyRoom::OrGrey(UClass* Loaded)
{
	return Loaded ? Loaded : ADLBreachGreyRoom::StaticClass();
}

void ADLBreachGreyRoom::BuildIfGrey(AActor* Visual, int32 DoorMask)
{
	if (ADLBreachGreyRoom* Grey = Cast<ADLBreachGreyRoom>(Visual))
	{
		Grey->Build(DoorMask);
	}
}

UStaticMeshComponent* ADLBreachGreyRoom::AddBox(const FVector& Center, const FVector& SizeCm, const FLinearColor& Color)
{
	UStaticMesh* Cube = DLBreachGreyRoomPrivate::GreyRoomCube();
	if (!Cube) { return nullptr; }
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(Cube);
	C->SetupAttachment(RootComponent);
	C->SetRelativeLocation(Center);
	C->SetRelativeScale3D(SizeCm / 100.f);   // the engine cube is 100 cm
	C->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	C->SetCanEverAffectNavigation(true);
	C->RegisterComponent();
	DLUtil::TintMesh(C, Color);
	AddInstanceComponent(C);
	return C;
}

void ADLBreachGreyRoom::Build(int32 DoorMask)
{
	if (bBuilt) { return; }
	bBuilt = true;
	// Door bits are world-frame (ADLBreachRoom places caps the same way), so the box is not turned with the room.
	SetActorRotation(FRotator::ZeroRotator);

	const float Cell = UDLBreachSettings::Get()->RoomCellSize_cm;
	const float Half = Cell * 0.5f;
	const float T = WallThickness;
	const float H = WallHeight;
	const float Door = FMath::Clamp(DoorWidth, 100.f, Cell - 2.f * T);
	using namespace DLBreachGreyRoomPrivate;

	// Floor: top face at the room origin.
	AddBox(FVector(0.f, 0.f, -25.f), FVector(Cell, Cell, 50.f), GreyRoomFloor);

	for (int32 Bit = 0; Bit < 4; ++Bit)
	{
		// Edge direction (bit 0 +X, 1 +Y, 2 -X, 3 -Y) and the axis the wall runs along.
		const FVector Out = Bit == 0 ? FVector(1, 0, 0) : Bit == 1 ? FVector(0, 1, 0) : Bit == 2 ? FVector(-1, 0, 0) : FVector(0, -1, 0);
		const FVector Along(FMath::Abs(Out.Y), FMath::Abs(Out.X), 0.f);
		const FVector EdgeCenter = Out * (Half - T * 0.5f) + FVector(0.f, 0.f, H * 0.5f);
		auto WallSize = [&](float Length) { return Along * Length + FVector(FMath::Abs(Out.X), FMath::Abs(Out.Y), 0.f) * T + FVector(0.f, 0.f, H); };
		if (DoorMask & (1 << Bit))
		{
			const float Seg = (Cell - Door) * 0.5f;
			const float Offset = Door * 0.5f + Seg * 0.5f;
			AddBox(EdgeCenter + Along * Offset, WallSize(Seg), GreyRoomWall);
			AddBox(EdgeCenter - Along * Offset, WallSize(Seg), GreyRoomWall);
			// Lintel over the doorway so the opening reads as a door.
			AddBox(Out * (Half - T * 0.5f) + FVector(0.f, 0.f, H - 75.f), WallSize(Door) * FVector(1, 1, 0) + FVector(0, 0, 150.f), GreyRoomWall);
		}
		else
		{
			AddBox(EdgeCenter, WallSize(Cell), GreyRoomWall);
		}
	}
}

// =============================================================================================
// Door cap
// =============================================================================================

ADLBreachGreyDoorCap::ADLBreachGreyDoorCap()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Plug = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Plug"));
	Plug->SetupAttachment(RootComponent);
	Plug->SetRelativeLocation(FVector(0.f, 0.f, 300.f));   // stands on the floor
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (CubeFinder.Succeeded()) { Plug->SetStaticMesh(CubeFinder.Object); }
	// Spawned at the edge centre with yaw = bit * 90: local X points out of the room, so the plug spans local Y.
	Plug->SetRelativeScale3D(FVector(0.8f, 7.f, 6.f));
	Plug->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Plug->SetCanEverAffectNavigation(true);
}

UClass* ADLBreachGreyDoorCap::OrGrey(UClass* Loaded)
{
	return Loaded ? Loaded : ADLBreachGreyDoorCap::StaticClass();
}
