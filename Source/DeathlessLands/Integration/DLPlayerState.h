// DeathlessLands PlayerState: hosts the per-player pack components (skills, relics, quests, inventory...).
// The ability system stays on the hero pawn (prototype design, fine with permadeath); this PlayerState
// forwards IAbilitySystemInterface to it so pack code that asks the PlayerState still finds the ASC.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "AbilitySystemInterface.h"
#include "DLPlayerState.generated.h"

UCLASS()
class DEATHLESSLANDS_API ADLPlayerState : public APlayerState, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	ADLPlayerState();

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
};
