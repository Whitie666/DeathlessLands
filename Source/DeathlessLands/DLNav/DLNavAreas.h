// Navigation area classes for the open world (navmesh pack, 6 Dec 2026).
// Costs are path costs per cm relative to normal ground (1.0); EnteringCost is added once when a path steps into the area.
// Recast's A* needs every cost >= 1, so "preferred" ground is expressed by making the rest dearer, never cheaper.
//
//  UDLNavArea_Water   rivers and fords (the river bed under a WaterBody River). Walkable but avoided.
//  UDLNavArea_Hazard  lava, void blight, fire fields, traps: only when there is no other way.
//  UDLNavArea_Steep   cliff paths / scree marked by hand (Recast has no per-slope cost; floors above AgentMaxSlope are
//                     never walkable anyway).
// Deep water (lakes, ocean) uses the engine's UNavArea_Null: no navmesh there, enemies do not walk lake beds.
// Actors get an area by the tag DLNav:Water / DLNav:Hazard / DLNav:Steep / DLNav:Block (UDLNavigationSubsystem).
#pragma once

#include "CoreMinimal.h"
#include "NavAreas/NavArea.h"
#include "DLNavAreas.generated.h"

UCLASS(Config = Engine, meta = (DisplayName = "DL Water (river bed)"))
class DEATHLESSLANDS_API UDLNavArea_Water : public UNavArea
{
	GENERATED_BODY()

public:
	UDLNavArea_Water(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

UCLASS(Config = Engine, meta = (DisplayName = "DL Hazard (lava, blight)"))
class DEATHLESSLANDS_API UDLNavArea_Hazard : public UNavArea
{
	GENERATED_BODY()

public:
	UDLNavArea_Hazard(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};

UCLASS(Config = Engine, meta = (DisplayName = "DL Steep (marked cliff path)"))
class DEATHLESSLANDS_API UDLNavArea_Steep : public UNavArea
{
	GENERATED_BODY()

public:
	UDLNavArea_Steep(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};
