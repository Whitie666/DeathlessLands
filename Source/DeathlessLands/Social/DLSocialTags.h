// Native gameplay tags owned by the social pack (also listed in Config/Tags/DLSocial.ini).
#pragma once

#include "NativeGameplayTags.h"

namespace DLSocialTags
{
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Dueling);        // both duelists, countdown to end (replicated loose tag)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_DuelCountdown);  // during the 3-2-1 only
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Duel_Start);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Duel_End);
}
