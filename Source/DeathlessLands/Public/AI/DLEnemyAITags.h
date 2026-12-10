// Native gameplay tags used by the enemy AI. Family tags (Enemy.Beast, Enemy.Undead...) and ability tags
// live in Config/Tags/DLEnemyAI.ini so designers can add more without recompiling.
#pragma once

#include "NativeGameplayTags.h"

namespace DLEnemyTags
{
	// StateTree events (sent to the enemy's StateTree by the brain)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Noticed);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_EnterCombat);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_TargetChanged);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Evade);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_EvadeDone);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Revealed);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Died);

	// Loose state tags on the enemy ASC
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Evading);   // damage exec: ignore damage while present
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Hidden);    // untargetable ambusher
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Enraged);   // night rage (red aura)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Named);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Prefixed);

	// SetByCaller data
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Enemy_Level);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Enemy_HPMult);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Enemy_DamageMult);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Night_DamageMult);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Night_HPMult);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Night_MoveSpeedMult);

	// Root of family tags. "Enemy" in DT_NightModifiers.AffectedTags means every enemy.
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Enemy);
}
