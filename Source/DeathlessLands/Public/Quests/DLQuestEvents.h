// The one place gameplay reports quest progress. Server only. Handles group credit (party / alliance in range).
//
// Hook-ups (one line each, see README):
//   Enemy death:      UDLEnemyBrainComponent::HandleDeath -> UDLQuestEvents::ReportEnemyKilled(this, Killer);
//   Dungeon cleared:  ReportGroupEvent(Hero, "ClearDungeon", D_DrownedCrypt)
//   Breach closed:    ReportGroupEvent(Hero, "CloseBreach", BreachId)   (and "Any" breach objectives)
//   Events:           ReportGroupEvent(Hero, "Survive", Event_BridgeHold), "Defend", "Escort" ...
//   Items picked up:  ReportEvent(Hero, "Collect", Item_WarHorn, Count)
//   Props:            UDLQuestPOIComponent::ReportInteract (Interact / Break / Place / Deliver)
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Quests/DLQuestSystemTypes.h"
#include "DLQuestEvents.generated.h"

class APlayerState;
class UDLEnemyBrainComponent;

UCLASS()
class DEATHLESSLANDS_API UDLQuestEvents : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Personal event for one hero (Talk, Reach, Collect, Interact, Climb, Use, Craft, Sell ...). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests|Events")
	static void ReportEvent(APlayerState* Hero, FName Type, FName Target, int32 Count = 1, FName Location = NAME_None);

	/** Group event: the hero plus party members in range (and the alliance for 16-player quests). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests|Events")
	static void ReportGroupEvent(APlayerState* Hero, FName Type, FName Target, int32 Count = 1, FName Location = NAME_None);

	/** Area event: every hero within Radius of Origin (world events, town defence, Breach march). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests|Events", meta = (WorldContext = "WorldContext"))
	static void ReportAreaEvent(const UObject* WorldContext, FVector Origin, float Radius_m, FName Type, FName Target, int32 Count = 1);

	/** A kill: matches Kill / KillTag / DefeatBoss by enemy id, named id, family and region family ("Family_Greenvale"). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Quests|Events")
	static void ReportKill(APlayerState* Killer, const FDLQuestKillInfo& Kill);

	/** Adapter for the enemy AI pack. Killer can be a pawn, controller, projectile owner... */
	static void ReportEnemyKilled(const UDLEnemyBrainComponent* Brain, AActor* Killer);

	/** Who gets the credit for a damaging actor (pawn, controller, projectile with an instigator). */
	UFUNCTION(BlueprintPure, Category = "Quests|Events")
	static APlayerState* ResolveHero(AActor* Actor);

	/** Candidate target ids a kill satisfies (used by the kill markers too). */
	static void GetKillTargets(const FDLQuestKillInfo& Kill, TArray<FName>& OutTargets);

private:
	static void Fanout(APlayerState* Hero, const struct FDLQuestEvent& Event, bool bGroup, const FVector* Origin);
};
