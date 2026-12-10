#include "Social/DLSocialTags.h"

namespace DLSocialTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Dueling, "State.Dueling", "Hero is in a duel (blocks glider, paired ultimate, Return Spell, trading)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_DuelCountdown, "State.DuelCountdown", "Duel 3-2-1 countdown");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Duel_Start, "Event.Duel.Start", "Sent to both duelists when the fight starts");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Duel_End, "Event.Duel.End", "Sent to both duelists when the duel ends (EventMagnitude 1 = won, 0 = lost/draw)");
}
