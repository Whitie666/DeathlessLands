#include "Integration/DLGameState.h"
#include "Integration/DLComponentHosts.h"

ADLGameState::ADLGameState()
{
	DLHosts::AddGameStateComponents(this);
}
