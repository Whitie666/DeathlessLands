// Prototype -> pack stat bridge. The prototype's gear rolls EDLStat values; the packs' UDLAttributeSet
// names them differently. This maps one to the other so the prototype hero keeps working on the pack set.
#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "Core/DLTypes.h"

class UDLAttributeSet;

namespace DLProtoStats
{
	/** Pack attribute for a prototype gear stat (invalid for AttackSpeedPct/SpellLevel, which the hero folds in). */
	DEATHLESSLANDS_API FGameplayAttribute AttributeFor(EDLStat Stat);
	/** Flat elemental damage = all five element flats (the prototype had one "ElementalDamage" stat, now stored as Fire). */
	DEATHLESSLANDS_API float ElementalFlat(const UDLAttributeSet* Set);
	/** Apply the prototype's base values (the pack set's constructor defaults differ). Call in the owner's constructor. */
	DEATHLESSLANDS_API void InitPrototypeDefaults(UDLAttributeSet* Set);
}
