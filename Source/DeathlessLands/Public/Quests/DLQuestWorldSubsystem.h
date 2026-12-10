// Runtime registry of quest NPCs and quest points placed in the loaded world (server + client).
// Objective targets resolve here first (moving NPCs, props), then fall back to DT_QuestPOIs / DT_AllNPCs positions.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLQuestWorldSubsystem.generated.h"

class UDLQuestNPCComponent;
class UDLQuestPOIComponent;
class ADLWaystone;

UCLASS()
class DEATHLESSLANDS_API UDLQuestWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLQuestWorldSubsystem* Get(const UObject* WorldContext);

	void RegisterNPC(UDLQuestNPCComponent* NPC);
	void UnregisterNPC(UDLQuestNPCComponent* NPC);
	void RegisterPOI(UDLQuestPOIComponent* POI);
	void UnregisterPOI(UDLQuestPOIComponent* POI);
	void RegisterWaystone(ADLWaystone* Waystone);
	void UnregisterWaystone(ADLWaystone* Waystone);

	/** First live NPC with this id. Several actors can share an id (NPC_BountyBoard in every town). */
	UDLQuestNPCComponent* FindNPC(FName NPCId) const;
	/** The live NPC with this id closest to Near (shared ids such as town boards). */
	UDLQuestNPCComponent* FindNearestNPC(FName NPCId, const FVector& Near) const;
	UDLQuestPOIComponent* FindPOI(FName Id) const;
	ADLWaystone* FindWaystone(FName WaystoneId) const;

	/**
	 * Where is this objective target? Live NPC / POI actor first, then the tables. bOutFound false if unknown.
	 * OutRadius_cm: how close counts as "there".
	 */
	UFUNCTION(BlueprintCallable, Category = "Quests")
	bool ResolveLocation(FName Id, FVector& OutLocation, float& OutRadius_cm) const;

	/** Every live NPC (markers ask each one which glyph to show). */
	void GetAllNPCs(TArray<UDLQuestNPCComponent*>& Out) const;
	/** Every live quest place / prop (the interact key looks for the nearest one with an objective). */
	void GetAllPOIs(TArray<UDLQuestPOIComponent*>& Out) const;

	/** Broadcast on the client when a quest NPC streams in or out (marker widgets refresh). */
	DECLARE_MULTICAST_DELEGATE(FOnRegistryChanged);
	FOnRegistryChanged OnRegistryChanged;

private:
	/** A list per id: shared ids (town boards) stay registered while any of their actors is loaded. */
	TMap<FName, TArray<TWeakObjectPtr<UDLQuestNPCComponent>>> NPCs;
	TMap<FName, TWeakObjectPtr<UDLQuestPOIComponent>> POIs;
	TMap<FName, TWeakObjectPtr<ADLWaystone>> Waystones;
};
