// Gameplay Effects defined in C++ so the prototype needs no editor assets.
#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "DLGameplayEffects.generated.h"

// Instant damage. Amount comes from SetByCaller DL.Damage; crit flag from DL.Crit.
UCLASS()
class DEATHLESSLANDS_API UDLGE_Damage : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UDLGE_Damage();
};

// Instant mana change. Amount (negative to spend) comes from SetByCaller DL.ManaCost.
UCLASS()
class DEATHLESSLANDS_API UDLGE_ManaCost : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UDLGE_ManaCost();
};
