// DeathlessLands (g7 R5) - loot sounds by rarity (audio pack slots Loot.Drop.<Rarity>, Loot.Pickup.<Rarity>, Loot.Beam.Legendary).
// Called from the ground drop (ADLLootDropActor::OnRep_Entry) and the bag (UDLInventoryComponent::ClientLooted).
// Never plays on a dedicated server.
#pragma once

#include "CoreMinimal.h"
#include "Loot/DLLootTypes.h"

class AActor;

namespace DLLootAudio
{
	/** A drop appeared on the ground: Loot.Drop.<Rarity> at its location (once per actor) and, for Legendary, the
	 *  Loot.Beam.Legendary loop attached to it (it dies with the actor). */
	DEATHLESSLANDS_API void OnDropShown(AActor* Drop, EDLRarity Rarity);
	/** The local player looted something: Loot.Pickup.<Rarity> (2D). */
	DEATHLESSLANDS_API void OnLooted(const UObject* WorldContext, EDLRarity Rarity);
}
