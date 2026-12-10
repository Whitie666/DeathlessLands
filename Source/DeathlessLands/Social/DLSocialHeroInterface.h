// What the social systems need to know about a hero that lives in other packs (inventory, gear, save).
// Implement on the PlayerState (or one of its components, or the pawn). Every function has a safe default,
// so the pack works before anything is implemented; boards just show less.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "DLSocialHeroInterface.generated.h"

class APlayerState;

UINTERFACE(MinimalAPI, BlueprintType)
class UDLSocialHeroInterface : public UInterface
{
	GENERATED_BODY()
};

class DEATHLESSLANDS_API IDLSocialHeroInterface
{
	GENERATED_BODY()

public:
	/** Hero name shown on boards and in the Hall. Default: PlayerState->GetPlayerName(). */
	UFUNCTION(BlueprintNativeEvent, Category = "Social") FString GetSocialHeroName() const;
	/** Main-hand weapon archetype (Katana, Greataxe ...). Default: the DPS meter archetype if set. */
	UFUNCTION(BlueprintNativeEvent, Category = "Social") FName GetSocialWeapon() const;
	/** 0 = let the pack read the Level attribute / quest hero interface. */
	UFUNCTION(BlueprintNativeEvent, Category = "Social") int32 GetSocialLevel() const;
	/** Gold carried (Richest board). */
	UFUNCTION(BlueprintNativeEvent, Category = "Social") int64 GetSocialGold() const;
	/** Naked Ambition: no armor piece equipped (weapons don't count). */
	UFUNCTION(BlueprintNativeEvent, Category = "Social") bool IsWearingNoArmor() const;
	/** Hall of the Fallen: best item at death, e.g. "Ember of Ruin (Katana +12)", rarity "Legendary". */
	UFUNCTION(BlueprintNativeEvent, Category = "Social") bool GetBestItem(FString& OutText, FName& OutRarity) const;
	/** Hall of the Fallen: where it happened. Default: none. */
	UFUNCTION(BlueprintNativeEvent, Category = "Social") void GetWhereabouts(FName& OutRegionId, FString& OutPlaceName) const;

	/** PlayerState, its components, then the pawn. nullptr = defaults are used. */
	static UObject* FindImplementer(const APlayerState* PS);
};
