// DeathlessLands - one-line wiring of every pack component onto the four host actors.
// Integration pack (4 Dec 2026). Call each function from the matching class's C++ constructor:
//   AMyHero::AMyHero(const FObjectInitializer& OI) : Super(OI.SetDefaultSubobjectClass<UDLTraversalMovementComponent>(ACharacter::CharacterMovementComponentName))
//   { DLHosts::AddHeroComponents(this); }
//   AMyPlayerState::AMyPlayerState()       { DLHosts::AddPlayerStateComponents(this); }   // ASC + UDLAttributeSet stay in your own code
//   AMyPlayerController::AMyPlayerController() { DLHosts::AddPlayerControllerComponents(this); }
//   AMyGameState::AMyGameState()           { DLHosts::AddGameStateComponents(this); }
//   AMyEnemyBase::AMyEnemyBase()           { DLHosts::AddEnemyComponents(this); }
// If a Blueprint child already added one of these components in its Components panel, delete it there
// (two of the same component would both run). Every pack finds its component with FindComponentByClass.
#pragma once

#include "CoreMinimal.h"

class ACharacter;
class APawn;
class APlayerState;
class APlayerController;
class AGameStateBase;

namespace DLHosts
{
	DEATHLESSLANDS_API void AddHeroComponents(ACharacter* Self);
	DEATHLESSLANDS_API void AddPlayerStateComponents(APlayerState* Self);
	DEATHLESSLANDS_API void AddPlayerControllerComponents(APlayerController* Self);
	DEATHLESSLANDS_API void AddGameStateComponents(AGameStateBase* Self);
	DEATHLESSLANDS_API void AddEnemyComponents(APawn* Self);
}
