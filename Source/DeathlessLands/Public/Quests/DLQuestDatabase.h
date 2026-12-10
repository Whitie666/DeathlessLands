// Read-only quest data with fast lookups. One per game instance (server and clients load the same tables).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Quests/DLQuestSystemTypes.h"
#include "World/WorldTypes.h"
#include "DLQuestDatabase.generated.h"

class UDataTable;

UCLASS()
class DEATHLESSLANDS_API UDLQuestDatabase : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UDLQuestDatabase* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ---------------- Quests ----------------
	const FQuestRow* FindQuest(FName QuestId) const;
	const FQuestObjective* FindObjective(FName QuestId, int32 Step) const;
	int32 NumObjectives(FName QuestId) const;
	const TArray<FName>& GetQuestsByGiver(FName NPCId) const;
	const TArray<FName>& GetAllQuestIds() const { return AllQuestIds; }
	/** Red/black pool of a quest (tag RedPool_* / BlackPool_*), None if it is not a pool quest. */
	FName GetPoolOf(FName QuestId) const;
	const TArray<FName>& GetPoolQuests(FName Pool) const;
	const TMap<FName, int32>& GetPoolUnlockLevels() const { return PoolUnlockLevel; }
	TArray<FName> GetPrereqs(FName QuestId) const;
	TArray<FName> GetUnlocks(FName QuestId) const;
	bool HasTag(FName QuestId, FName Tag) const;

	UFUNCTION(BlueprintPure, Category = "Quests") FText GetQuestName(FName QuestId) const;
	UFUNCTION(BlueprintPure, Category = "Quests") int64 GetXPToNext(int32 Level) const;
	/** XP for a quest at QuestLevel, with the grey-quest rule against HeroLevel. */
	UFUNCTION(BlueprintPure, Category = "Quests") int64 GetQuestXP(FName QuestId, int32 QuestLevel, int32 HeroLevel) const;

	bool IsGroupObjective(FName Type) const { return GroupTypes.Contains(Type); }
	bool IsProximityObjective(FName Type) const { return ProximityTypes.Contains(Type); }

	// ---------------- Dialogue ----------------
	/** Lines of one quest stage (Offer, Progress, Complete, Choice_A, Complete_B ...), sorted by Order. */
	const TArray<const FDLDialogueRow*>& GetDialogue(FName QuestId, FName Stage) const;
	/** Ambient lines and barks of an NPC (no quest). */
	const TArray<const FDLDialogueRow*>& GetAmbient(FName NPCId) const;
	const FDLQuestNPCRow* FindNPC(FName NPCId) const;
	UFUNCTION(BlueprintPure, Category = "Quests") FText GetNPCName(FName NPCId) const;
	TArray<const FDLQuestChoiceRow*> GetStoryChoices(FName QuestId) const;

	// ---------------- Places ----------------
	const FDLQuestPOIRow* FindPOI(FName Id) const;
	const FWorldLocationsRow* FindLocation(FName LocationId) const;
	const TArray<FName>& GetAllLocationIds() const { return AllLocationIds; }
	const FDLWaystoneRow* FindWaystone(FName WaystoneId) const;
	const TArray<FName>& GetAllWaystoneIds() const { return AllWaystoneIds; }
	/** Town id (T_Millbrook) -> waystone id, and back. */
	FName GetWaystoneOfTown(FName TownId) const;
	const FDLAchievementRow* FindAchievement(FName Id) const;
	const FDLQuestLootTableRow* FindQuestLootTable(FName Id) const;

	// ---------------- Fog grid ----------------
	int32 GetFogGridSize() const { return FogGridSize; }
	/** 255 = sea, 254 = land outside every region, else index into GetFogRegions(). */
	uint8 GetCellRegion(int32 CellIndex) const { return CellRegion.IsValidIndex(CellIndex) ? CellRegion[CellIndex] : 255; }
	const TArray<FName>& GetFogRegions() const { return FogRegionIds; }
	int32 GetRegionLandCells(int32 RegionIndex) const { return RegionLandCells.IsValidIndex(RegionIndex) ? RegionLandCells[RegionIndex] : 0; }
	int32 GetTotalLandCells() const { return TotalLandCells; }
	/** World (cm) -> cell. Returns INDEX_NONE outside the grid. */
	int32 WorldToCell(const FVector& WorldLocation) const;
	FIntPoint WorldToCellXY(const FVector& WorldLocation) const;
	FVector CellToWorld(int32 CellX, int32 CellY) const;
	float GetCellSize_cm() const { return CellSize_cm; }

	bool IsLoaded() const { return bLoaded; }

private:
	void LoadAll();
	void BuildFog();

	UPROPERTY(Transient) TArray<TObjectPtr<UDataTable>> KeepAlive;

	TMap<FName, const FQuestRow*> QuestRows;
	TArray<FName> AllQuestIds;
	TMap<FName, TArray<FName>> QuestsByGiver;
	TMap<FName, FName> PoolOfQuest;
	TMap<FName, TArray<FName>> QuestsByPool;
	TMap<FName, int32> PoolUnlockLevel;

	TMap<FName, TMap<FName, TArray<const FDLDialogueRow*>>> DialogueByQuest; // quest -> stage -> lines
	TMap<FName, TArray<const FDLDialogueRow*>> AmbientByNPC;
	TMap<FName, const FDLQuestNPCRow*> NPCRows;
	TMap<FName, TArray<const FDLQuestChoiceRow*>> ChoicesByQuest;

	TMap<FName, const FDLQuestPOIRow*> POIRows;
	TMap<FName, const FWorldLocationsRow*> LocationRows;
	TArray<FName> AllLocationIds;
	TMap<FName, const FDLWaystoneRow*> WaystoneRows;
	TArray<FName> AllWaystoneIds;
	TMap<FName, FName> WaystoneByTown;
	TMap<FName, const FDLAchievementRow*> AchievementRows;
	TMap<FName, const FDLQuestLootTableRow*> LootRows;

	TSet<FName> GroupTypes;
	TSet<FName> ProximityTypes;

	int32 FogGridSize = 512;
	float CellSize_cm = 3125.f;
	float HalfSize_cm = 800000.f;
	TArray<uint8> CellRegion;
	TArray<FName> FogRegionIds;
	TArray<int32> RegionLandCells;
	int32 TotalLandCells = 0;

	bool bLoaded = false;
};
