#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "DLWorldScatter.generated.h"

/**
 * Bakes trees, bushes, rocks and logs into the world map from the design masks (forest, water, blight, regions) and
 * the heightmap, as streamed squares of instanced meshes (ADLScatterCell). What grows where is in Tools/scatter.json.
 *
 * UnrealEditor-Cmd.exe <project> -run=DLWorldScatter -AllowCommandletRendering -unattended
 *   -Map=/Game/World/L_DeathlessLands -Config=<scatter.json> -Heightmap=<png> -Masks=<folder>
 *   [-ScaleXY=196.85] [-ScaleZ=300] [-CentreZ=50000]
 *
 * Run it through Tools/rebuild_world.ps1: the script deletes the squares of the previous run first
 * (Saved/WorldBake/scatter_packages.txt lists them). The commandlet refuses to run while they still exist.
 */
UCLASS()
class UDLWorldScatterCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
