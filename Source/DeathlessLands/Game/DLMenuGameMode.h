#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "DLMenuGameMode.generated.h"

/** Game mode of the main menu: no hero, no enemies, just the menu over a backdrop. */
UCLASS()
class DEATHLESSLANDS_API ADLMenuGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ADLMenuGameMode();
	virtual void StartPlay() override;
};
