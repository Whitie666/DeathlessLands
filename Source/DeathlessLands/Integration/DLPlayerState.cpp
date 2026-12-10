#include "Integration/DLPlayerState.h"
#include "Integration/DLComponentHosts.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Pawn.h"

ADLPlayerState::ADLPlayerState()
{
	SetNetUpdateFrequency(30.f);
	DLHosts::AddPlayerStateComponents(this);
}

UAbilitySystemComponent* ADLPlayerState::GetAbilitySystemComponent() const
{
	APawn* Hero = GetPawn();
	return Hero ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Hero) : nullptr;
}
