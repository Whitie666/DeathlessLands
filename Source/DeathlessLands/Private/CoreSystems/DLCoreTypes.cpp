#include "CoreSystems/DLCoreTypes.h"

DEFINE_LOG_CATEGORY(LogDLCore);

namespace DLTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Downed, "State.Downed", "Hero is down and can be revived (free revive or Revive skill).");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Dead, "State.Dead", "Hero is permanently dead.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Channeling, "State.Channeling", "Casting lock while channeling.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_ReviveProtection, "State.ReviveProtection", "Takes no damage for a few seconds after a revive (UDLCoreSystemsSettings::ReviveProtectionSeconds).");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Weather_Protected, "State.Weather.Protected", "Protected outdoors during an extreme weather event.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Weather_Exposed, "State.Weather.Exposed", "Max Freezing/Overheating stacks, losing HP.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Equipment_Hand_Torch, "Equipment.Hand.Torch", "A torch (Item.Torch) is held in a hand.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Equipment_Slot_Chest, "Equipment.Slot.Chest", "Chest armor is equipped.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Equipment_Slot_Coat, "Equipment.Slot.Coat", "A coat is equipped.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Trait_Warm, "Trait.Warm", "Gear with the Warm (cold) trait.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_ReviveHealthFraction, "Data.ReviveHealthFraction", "SetByCaller: fraction of max HP restored on revive.");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Downed, "Event.Life.Downed", "Sent to the hero's ASC when downed.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Revived, "Event.Life.Revived", "Sent to the hero's ASC when revived.");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_Permadeath, "Event.Life.Permadeath", "Sent to the hero's ASC on permadeath.");
}
