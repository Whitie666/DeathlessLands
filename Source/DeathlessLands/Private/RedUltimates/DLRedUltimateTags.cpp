#include "RedUltimates/DLRedUltimateTags.h"

namespace DLRedUltTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_RedUlt_Vanished, "State.RedUlt.Vanished", "Void Step: hidden and untargetable");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Status_RedUlt_NoHeal, "Status.RedUlt.NoHeal", "Red ultimate upgrade: this enemy cannot heal");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Damage_RedUlt_Echo, "Damage.RedUlt.Echo", "Secondary hit made by a red ultimate effect (no procs)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_RedUlt_Special, "Event.RedUlt.Special", "Red ultimate special visual hook (decoy, thrall, wolves, turret, kit)");
}
