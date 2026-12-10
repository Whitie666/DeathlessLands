#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"
#include "CoreSystems/DLCoreTypes.h"  // DLTags::State_Dead and the other life-state tags

namespace DLTags
{
	// State_Dead ("State.Dead") comes from CoreSystems/DLCoreTypes.h (core-systems pack), same namespace.
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Invulnerable);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Attacking);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Casting);
}

// SetByCaller names. Names (not tags) so they are safe to use in effect constructors.
namespace DLNames
{
	inline FName Damage()   { static const FName N(TEXT("DL.Damage"));   return N; }
	inline FName Crit()     { static const FName N(TEXT("DL.Crit"));     return N; }
	inline FName ManaCost() { static const FName N(TEXT("DL.ManaCost")); return N; }
}
