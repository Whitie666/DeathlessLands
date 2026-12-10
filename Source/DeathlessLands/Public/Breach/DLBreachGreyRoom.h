// DeathlessLands (g7 R5) - C++ grey-box Breach rooms, so a Breach works before the Kit_Breach Packed Level Actors exist.
// ADLBreachRoom spawns these when DT_BreachRooms.VisualClass / DoorCapClass do not load:
//   ADLBreachGreyRoom     40 x 40 m floor (UDLBreachSettings::RoomCellSize_cm) + 6 m walls with a doorway at each edge centre
//                         whose bit is set in the room's door mask (bit 0 +X, 1 +Y, 2 -X, 3 -Y, world frame).
//   ADLBreachGreyDoorCap  a wall plug for an unused doorway (also the combat seal).
// Engine basic shapes only (/Engine/BasicShapes/Cube), no content needed. The real PLAs win as soon as they load.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLBreachGreyRoom.generated.h"

class UStaticMeshComponent;

UCLASS(NotBlueprintable)
class DEATHLESSLANDS_API ADLBreachGreyRoom : public AActor
{
	GENERATED_BODY()

public:
	ADLBreachGreyRoom();

	/** Loaded ? Loaded : the grey room class. */
	static UClass* OrGrey(UClass* Loaded);
	/** If Visual is a grey room: build it for this world-frame door mask (no-op for real PLAs). */
	static void BuildIfGrey(AActor* Visual, int32 DoorMask);

	void Build(int32 DoorMask);

	UPROPERTY(EditAnywhere, Category = "Grey Box", meta = (Units = "cm")) float WallHeight = 600.f;
	UPROPERTY(EditAnywhere, Category = "Grey Box", meta = (Units = "cm")) float WallThickness = 60.f;
	UPROPERTY(EditAnywhere, Category = "Grey Box", meta = (Units = "cm")) float DoorWidth = 600.f;

private:
	UStaticMeshComponent* AddBox(const FVector& Center, const FVector& SizeCm, const FLinearColor& Color);
	bool bBuilt = false;
};

UCLASS(NotBlueprintable)
class DEATHLESSLANDS_API ADLBreachGreyDoorCap : public AActor
{
	GENERATED_BODY()

public:
	ADLBreachGreyDoorCap();

	/** Loaded ? Loaded : the grey door cap class. */
	static UClass* OrGrey(UClass* Loaded);

	UPROPERTY(VisibleAnywhere, Category = "Grey Box") TObjectPtr<UStaticMeshComponent> Plug;
};
