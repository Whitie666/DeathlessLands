#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DLLandscapeMaterial.generated.h"

class UMaterial;

/** Builds the world's landscape material from a JSON description (Tools/landscape_layers.json). */
UCLASS()
class UDLLandscapeMaterialLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Creates or rebuilds the landscape master material in place (the asset path stays the same, so a landscape that
	 * already uses it picks the new graph up). One weight-blended layer per region, a shared slope rock per layer,
	 * one macro variation fetch, and a blight overlay with HDR-safe emissive.
	 */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|World")
	static UMaterial* BuildLandscapeMaterial(const FString& MaterialAssetPath, const FString& ConfigJsonPath);
};

/** UnrealEditor-Cmd.exe <project> -run=DLLandscapeMaterial -AllowCommandletRendering -Config=<json> [-Material=/Game/World/Landscape/M_DL_Landscape] */
UCLASS()
class UDLLandscapeMaterialCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	virtual int32 Main(const FString& Params) override;
};
