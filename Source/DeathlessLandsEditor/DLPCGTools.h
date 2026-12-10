// Editor helpers for Tools/place_biomes.py: PCG Biome Core keeps its settings in Blueprint structs and PCG components,
// which Python cannot reach well. These set any property from text (the same text the Details panel copies) and set up
// a PCG component for baking by the PCG world partition builder.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DLPCGTools.generated.h"

class UPCGComponent;

UCLASS()
class UDLPCGTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Sets a property (a Blueprint variable too, by its name) from exported text, e.g. "((Mesh=...,Weight=2.0))". */
	UFUNCTION(BlueprintCallable, Category = "Deathless|PCG")
	static bool SetPropertyText(UObject* Object, const FString& PropertyName, const FString& Text);

	/** The property as exported text, or empty if the object has no such property. */
	UFUNCTION(BlueprintCallable, Category = "Deathless|PCG")
	static FString GetPropertyText(UObject* Object, const FString& PropertyName);

	/** "Name (Type) = value" for every property the object's own Blueprint classes add (not the native base classes). */
	UFUNCTION(BlueprintCallable, Category = "Deathless|PCG")
	static TArray<FString> ListBlueprintProperties(UObject* Object);

	/**
	 * Merges every static mesh component (instanced too) of the actors into one new static mesh asset at PackageName
	 * (pivot at the first actor's location, materials kept). Returns the number of components merged, 0 on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "Deathless|PCG")
	static int32 MergeActorsToMesh(const TArray<AActor*>& Actors, const FString& PackageName);

	/** Re-runs an actor's construction script after its Blueprint variables were set from Python. */
	UFUNCTION(BlueprintCallable, Category = "Deathless|PCG")
	static void RefreshActor(AActor* Actor);

	/**
	 * Partitioned (one generation per grid cell, streamed with World Partition) or not, seed, and the Normal editing mode,
	 * so that what the builder generates is saved with the map and shipped, not regenerated on load.
	 */
	UFUNCTION(BlueprintCallable, Category = "Deathless|PCG")
	static bool SetupComponent(UPCGComponent* Component, bool bPartitioned, int32 Seed);
};
