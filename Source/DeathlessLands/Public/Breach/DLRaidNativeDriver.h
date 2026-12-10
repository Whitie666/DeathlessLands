// DeathlessLands (g7 R5) - raiders work without the ST_Enemy_Raider StateTree asset.
// ADLTownRaid adds this to every raider when UDLBreachSettings::RaiderStateTree does not load. Server only. Every
// ThinkInterval it does what the DL Raid Advance / DL Raid Resume StateTree tasks do:
//   - brain Idle or Dormant: march with the boss / keep formation, walk to the gate, then smash buildings and defences
//   - brain Evading: raiders never run home: FinishEvade at once and keep the HP they had
// Alert and Combat are left to the enemy's own StateTree or, without one, the native enemy driver in ADLEnemyAIController
// (enemy_ai_fix): raiders fight players like any other enemy.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DLRaidNativeDriver.generated.h"

UCLASS(ClassGroup = (DeathlessLands))
class DEATHLESSLANDS_API UDLRaidNativeDriverComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLRaidNativeDriverComponent();

	/** Server: add the driver to a freshly spawned raider (no-op if it already has one). */
	static void AttachTo(APawn* Raider);

	UPROPERTY(EditAnywhere, Category = "Raid") float ThinkInterval_s = 0.4f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void Think();
	void Advance();
	void ResumeFromEvade();
	void MoveIfFar(const FVector& Goal, float Accept);

	FTimerHandle ThinkTimer;
	FVector LastGoal = FVector(TNumericLimits<float>::Max());
	bool bFocusSet = false;
};
