// Put on campfires, braziers, forges, hot springs, the Everforge, Frost Clan fires...
// Heroes within Radius are safe from Freezing. Registers itself in a per-world list (no overlap queries, no ticking).
#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLHeatSourceComponent.generated.h"

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLHeatSourceComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UDLHeatSourceComponent();

	/** cm. 0 = settings DefaultHeatRadius (8 m). Everforge: 3000, 5000 after SS_EV_ForgeRoars (set from a story listener). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Heat")
	float Radius = 0.f;

	/** Unlit campfires etc. can be switched off. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Heat")
	bool bLit = true;

	UFUNCTION(BlueprintCallable, Category = "Heat") void SetLit(bool bNewLit) { bLit = bNewLit; }
	UFUNCTION(BlueprintCallable, Category = "Heat") void SetRadius(float NewRadius) { Radius = NewRadius; }

	float GetEffectiveRadius() const;

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
};

/** Registry of heat sources. Server and client (cheap). */
UCLASS()
class DEATHLESSLANDS_API UDLHeatSourceSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Register(UDLHeatSourceComponent* C) { Sources.AddUnique(C); }
	void Unregister(UDLHeatSourceComponent* C) { Sources.RemoveSwap(C); }

	/** True if Location is inside any lit heat source's radius. */
	bool IsNearHeat(const FVector& Location) const;

	virtual void Deinitialize() override { Sources.Empty(); Super::Deinitialize(); }

private:
	TArray<TWeakObjectPtr<UDLHeatSourceComponent>> Sources;
};
