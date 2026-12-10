// Implement on the PlayerState (preferred), the Character or the Controller: the bridge from quests into the
// progression, inventory, ability and title systems, which live outside this pack.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Loot/DLLootTypes.h"
#include "DLQuestHeroInterface.generated.h"

UINTERFACE(MinimalAPI, BlueprintType)
class UDLQuestHeroInterface : public UInterface
{
	GENERATED_BODY()
};

class DEATHLESSLANDS_API IDLQuestHeroInterface
{
	GENERATED_BODY()

public:
	/** Current hero level (no max level). */
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") int32 GetHeroLevel() const;
	/** Server. Give XP (progression system handles level ups and calls UDLQuestComponent::NotifyLevelChanged). */
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") void GrantXP(int64 Amount, FName Source);
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") void GrantGold(int64 Amount, FName Source);
	/** Server. Items rolled from the quest's loot table. Put in the bag (or mail it if full). */
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") void GrantItems(const TArray<FDLItemInstance>& Items, FName Source);
	/** Server. Stack / special item by id (ITEM_RerollCrystal, ITEM_Material_Random, Item_Ember_1 ...). */
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") void GrantItemById(FName ItemId, int32 Count, FName Source);
	/**
	 * Server. Quest "Unlocks" that are not handled here: Ability_ReturnSpell, Skill_Slot12_Ultimate, UI_QuestLog, Map_RooftopRoutes,
	 * Feature_FogOfWar, Glider ... (Waystone_* unlocks are handled by the exploration component.)
	 */
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") void GrantUnlock(FName UnlockId, FName Source);
	/** Server. Achievement reward text ("Title: Wanderer", "Legendary chest", "Return Spell cooldown -50%"). */
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") void GrantAchievementReward(FName AchievementId, const FString& RewardText);
	/** Server. Optional: counts an item in the bag (Collect objectives also count items already carried at accept). */
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") int32 CountItem(FName ItemId) const;
	/** Server. Optional: remove quest items on turn-in. */
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") void RemoveQuestItem(FName ItemId, int32 Count);
	/** Optional: magic find for the quest loot rolls. */
	UFUNCTION(BlueprintNativeEvent, Category = "Quest Hero") float GetMagicFind() const;

	// Defaults (override the _Implementation in your class).
	virtual int32 GetHeroLevel_Implementation() const { return 1; }
	virtual void GrantXP_Implementation(int64 Amount, FName Source) {}
	virtual void GrantGold_Implementation(int64 Amount, FName Source) {}
	virtual void GrantItems_Implementation(const TArray<FDLItemInstance>& Items, FName Source) {}
	virtual void GrantItemById_Implementation(FName ItemId, int32 Count, FName Source) {}
	virtual void GrantUnlock_Implementation(FName UnlockId, FName Source) {}
	virtual void GrantAchievementReward_Implementation(FName AchievementId, const FString& RewardText) {}
	virtual int32 CountItem_Implementation(FName ItemId) const { return 0; }
	virtual void RemoveQuestItem_Implementation(FName ItemId, int32 Count) {}
	virtual float GetMagicFind_Implementation() const { return 0.f; }

	/** Finds the interface on a PlayerState, its pawn or its controller. */
	static UObject* FindImplementer(class APlayerState* PS);
};
