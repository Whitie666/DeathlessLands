// Test scaffolding: -DLSwimTest drops the first player's hero into Witchlight Pool, then swims, dives, holds its breath
// and comes back up, logging what the movement does ("SwimTest:" lines) and saving two screenshots. Quits when done.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLSwimTest.generated.h"

UCLASS(NotPlaceable)
class DEATHLESSLANDS_API ADLSwimTest : public AActor
{
	GENERATED_BODY()

public:
	ADLSwimTest();
	virtual void Tick(float DeltaSeconds) override;

private:
	float Time = 0.f;
	float LogTime = 0.f;
	int32 Step = 0;
	bool bShotSurface = false;
	bool bShotUnder = false;
	bool bRolled = false;
	bool bShotRoll = false;
	bool bLoggedLife = false;
};
