#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DLLandscapeBuild.generated.h"

class UMaterialInterface;

/** One painted landscape layer and the 8-bit mask it is imported from. */
USTRUCT(BlueprintType)
struct FDLLayerSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World") FName LayerName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World") FString MaskPngPath;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World") bool bWeightBlended = true;
};

/** Builds the world map's landscape from code. Callable from the commandlet below and from editor Python. */
UCLASS()
class UDLLandscapeBuildLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Creates a new World Partition map, imports the 16-bit heightmap and the layer masks, splits the landscape
	 * into streaming proxies and saves everything. The landscape is centred on the world origin.
	 */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|World")
	static bool BuildLandscape(const FString& MapAssetPath, const FString& HeightmapPng, const TArray<FDLLayerSpec>& Layers,
		const FString& LayerInfoFolder, UMaterialInterface* Material, FVector Scale, float CentreZ, int32 GridSizeInComponents = 2);

	/** Region masks (RegionMask_<Name>.png, weight blended) plus VoidBlightMask.png (overlay) found in a folder. */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|World")
	static TArray<FDLLayerSpec> FindLayerMasks(const FString& MaskFolder);
};

/**
 * UnrealEditor-Cmd.exe <project> -run=DLLandscapeBuild -AllowCommandletRendering -unattended
 *   -Map=/Game/World/L_DeathlessLands -Heightmap=<png> -Masks=<folder> [-Grid=2] [-ScaleXY=196.85] [-ScaleZ=300] [-CentreZ=50000]
 */
UCLASS()
class UDLLandscapeBuildCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
