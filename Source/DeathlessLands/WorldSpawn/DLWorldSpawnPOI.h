// A quest place made from a world spawn point (Kind:Objective) when the quest pack has no position for its target.
// The quest pack has no POI actor class, only UDLQuestPOIComponent, which registers itself with
// UDLQuestWorldSubsystem in OnRegister using its Id. A component added at runtime on the server would not exist on
// clients (quest markers resolve positions on the client), and its Id is not replicated. So this tiny replicated actor
// carries the Id and hands it to its POI component on every machine, registering it by hand once the Id is known.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLWorldSpawnPOI.generated.h"

class UDLQuestPOIComponent;

UCLASS(NotPlaceable)
class DEATHLESSLANDS_API ADLWorldSpawnPOI : public AActor
{
	GENERATED_BODY()

public:
	ADLWorldSpawnPOI();

	/** Server, between SpawnActorDeferred and FinishSpawning. */
	void InitPOI(FName InPoiId, float InRadius_m, FName InObjectiveType, FName InSourceRow);

	UFUNCTION(BlueprintPure, Category = "Quest POI") FName GetPoiId() const { return PoiId; }
	/** The objective row (Q_G_HM_05_O2) this place came from. */
	UFUNCTION(BlueprintPure, Category = "Quest POI") FName GetSourceRow() const { return SourceRow; }
	UFUNCTION(BlueprintPure, Category = "Quest POI") UDLQuestPOIComponent* GetPOI() const { return POI; }

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

	UFUNCTION() void OnRep_PoiId();

private:
	void ApplyPoi();

	UPROPERTY(VisibleAnywhere, Category = "Quest POI") TObjectPtr<UDLQuestPOIComponent> POI;

	UPROPERTY(ReplicatedUsing = OnRep_PoiId) FName PoiId;
	UPROPERTY(ReplicatedUsing = OnRep_PoiId) float PoiRadius_m = 0.f;
	UPROPERTY(ReplicatedUsing = OnRep_PoiId) FName ObjectiveType;
	UPROPERTY(Replicated) FName SourceRow;
};
