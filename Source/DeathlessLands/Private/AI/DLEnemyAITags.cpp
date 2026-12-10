#include "AI/DLEnemyAITags.h"
#include "AI/DLEnemyAISettings.h"
#include "Abilities/DLAttributeSet.h"
#include "CoreSystems/DLCoreTypes.h"

namespace DLEnemyTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Noticed, "Enemy.Event.Noticed", "Enemy spotted a player (alert beat)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_EnterCombat, "Enemy.Event.EnterCombat", "Enemy entered combat");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_TargetChanged, "Enemy.Event.TargetChanged", "Enemy switched target");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Evade, "Enemy.Event.Evade", "Leash broke, go home");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_EvadeDone, "Enemy.Event.EvadeDone", "Back home, healed");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Revealed, "Enemy.Event.Revealed", "Ambusher popped out");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Died, "Enemy.Event.Died", "Enemy died");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Evading, "State.Enemy.Evading", "Running home after leash; immune to damage");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Hidden, "State.Enemy.Hidden", "Hidden ambusher; untargetable");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Enraged, "State.Enemy.Enraged", "Night rage");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Named, "State.Enemy.Named", "Named monster");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Prefixed, "State.Enemy.Prefixed", "Prefixed mob");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_Enemy_Level, "Data.Enemy.Level", "SetByCaller: level");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_Enemy_HPMult, "Data.Enemy.HPMult", "SetByCaller: HP multiplier");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_Enemy_DamageMult, "Data.Enemy.DamageMult", "SetByCaller: damage multiplier");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_Night_DamageMult, "Data.Night.DamageMult", "SetByCaller: night damage multiplier");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_Night_HPMult, "Data.Night.HPMult", "SetByCaller: night max HP multiplier");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_Night_MoveSpeedMult, "Data.Night.MoveSpeedMult", "SetByCaller: night move speed multiplier");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Enemy, "Enemy", "Enemy family root");
}

// ---- UDLEnemyAISettings fallbacks (kept here: the settings class has no .cpp of its own) ----

FGameplayTag UDLEnemyAISettings::GetDeadTag() const
{
	return DeadTag.IsValid() ? DeadTag : DLTags::State_Dead.GetTag();
}

FGameplayAttribute UDLEnemyAISettings::GetHealthAttribute() const
{
	return HealthAttribute.IsValid() ? HealthAttribute : UDLAttributeSet::GetHealthAttribute();
}

FGameplayAttribute UDLEnemyAISettings::GetMaxHealthAttribute() const
{
	return MaxHealthAttribute.IsValid() ? MaxHealthAttribute : UDLAttributeSet::GetLifeAttribute();
}
