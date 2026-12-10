// DeathlessLands - red ultimate native tags (Config/Tags/DLRedUltimates.ini lists the same names).
#pragma once

#include "NativeGameplayTags.h"

namespace DLRedUltTags
{
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_RedUlt_Vanished);   // Void Step: hidden + untargetable
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_RedUlt_NoHeal);    // Plague: cannot heal
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Damage_RedUlt_Echo);      // secondary hits made by this pack (no procs)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_RedUlt_Special);    // BP hook: decoy, thrall, wolves, turret, kit
}
