#include "DLNav/DLNavAreas.h"

UDLNavArea_Water::UDLNavArea_Water(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 4.f;
	FixedAreaEnteringCost = 300.f;	// a 3 m detour is worth staying dry
	DrawColor = FColor(40, 120, 255);
}

UDLNavArea_Hazard::UDLNavArea_Hazard(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 15.f;
	FixedAreaEnteringCost = 1000.f;
	DrawColor = FColor(255, 70, 20);
}

UDLNavArea_Steep::UDLNavArea_Steep(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DefaultCost = 3.f;
	DrawColor = FColor(150, 110, 70);
}
