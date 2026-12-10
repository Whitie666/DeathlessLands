#include "Game/DLMenuGameMode.h"
#include "Game/DLPlayerController.h"
#include "GameFramework/HUD.h"
#include "Game/DLTestArena.h"
#include "Engine/World.h"

ADLMenuGameMode::ADLMenuGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = ADLPlayerController::StaticClass();
	HUDClass = AHUD::StaticClass();
}

void ADLMenuGameMode::StartPlay()
{
	// The test arena doubles as the menu backdrop until there is a real menu scene.
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	GetWorld()->SpawnActor<ADLTestArena>(ADLTestArena::StaticClass(), FVector(0.f, 0.f, ADLTestArena::GroundZ), FRotator::ZeroRotator, Params);
	Super::StartPlay();
}
