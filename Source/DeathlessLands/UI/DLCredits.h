// DeathlessLands (g7 R5) - credits text for the main menu CREDITS page (SDLMenu). CC-BY downloads must be credited
// (weapon-visuals README): every distinct non-empty Credit of DT_WeaponModels (/Game/Data/Weapons, cooked via
// DirectoriesToAlwaysCook) is listed, sorted, one per line.
#pragma once

#include "CoreMinimal.h"

namespace DLCredits
{
	/** Distinct non-empty DT_WeaponModels.Credit values, sorted. Empty if the table is not imported yet. */
	DEATHLESSLANDS_API TArray<FString> GetWeaponModelCredits();
	/** The whole credits body (studio line, third-party models, engine). */
	DEATHLESSLANDS_API FText BuildCreditsText();
}
