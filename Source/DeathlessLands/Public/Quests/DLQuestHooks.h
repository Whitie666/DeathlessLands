// Health fix HF1 (5 Dec 2026): two quest data hooks that had data but no code.
//
//  DT_QuestItemSources (quests/datatables): where each quest item comes from. While a hero's current step is
//  'Collect <ItemId>' of that quest, the item is granted:
//    Kill      a kill of SourceId (EnemyId or NamedId) by the hero or a party member in range, Chance and PerKill ("1-3")
//    KillRank  a kill of any enemy of a rank in SourceId ("Elite|Boss|BreachBoss") at MinLevel or above
//    Pickup    using the objective point SourceId (a DLSpawn Objective point, spawned as a quest POI): the rest of Count
//    Give      talking to the NPC SourceId: the rest of Count
//    Vendor    sold by SourceId (data only, nothing to do here)
//  The Collect step then completes through the usual CountItem check.
//
//  DT_QuestStepSpawns (quests/datatables): while any hero on the server is on step Step of QuestId, the world spawn
//  row SpawnId is spawned (UDLWorldSpawnSubsystem::SpawnEventById, Event rows only) and, when ReportTarget is set,
//  every full clear of that spawner reports 'Survive <ReportTarget>' to heroes nearby (one wave). When no hero needs
//  it any more (30 s grace), what SpawnEventById made is removed again. Event groups are one-off waves (Respawn_s 0),
//  so after a cleared wave of a row it spawned, the row is spawned again 8 s later while a hero still needs it.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Subsystems/WorldSubsystem.h"
#include "AI/DLEnemyAITypes.h"
#include "DLQuestHooks.generated.h"

class APlayerState;
class APawn;
class ADLEnemySpawner;
class UDLQuestComponent;
struct FDLQuestKillInfo;

/** DT_QuestItemSources. Row name = <ItemId>__<QuestId>. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestItemSourceRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName QuestId;
	/** 1-based objective index of the Collect step (documentation: the hook matches the current Collect step by item). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Step = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Count = 1;
	/** Kill, KillRank, Pickup, Give, Vendor. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName SourceType;
	/** Enemy / named id, rank list "Elite|Boss|BreachBoss", objective point id, NPC id or vendor id. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString SourceId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Chance = 1.f;
	/** Items per kill: "1" or a range "1-3". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString PerKill = TEXT("1");
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MinLevel = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Location;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_QuestStepSpawns. Row name = <SpawnId>__<QuestId>. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLQuestStepSpawnRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName QuestId;
	/** 1-based objective index: the spawn is wanted while a hero's current step is this one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Step = 0;
	/** DT_WorldSpawns row (an Event row is spawned; an always-on Group row is only watched). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName SpawnId;
	/** Survive objective target credited once per full clear of the group. None = no report (Kill steps count kills). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ReportTarget;
	/** HF2: also credit ReportTarget to a hero who has been on the step this long (hold the wall 3 min). 0 = off. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float SurviveSeconds = 0.f;
	/** HF2: SurviveSeconds only counts while the hero stands still (lie in the coffin); moving restarts it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bStayStill = false;
	/** HF2: SurviveSeconds only counts within this many metres of the spawn (or of where the step started). 0 = anywhere. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Radius_m = 0.f;
	/** HF2: credit ReportTarget when the hero gets this far from the spawn / step start (escape to the boat). 0 = off. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float EscapeRadius_m = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** Read-only index of both tables (server and clients: clients need the pickup points for the interact marker). */
UCLASS()
class DEATHLESSLANDS_API UDLQuestHookData : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UDLQuestHookData* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	const TArray<const FDLQuestItemSourceRow*>& GetItemSources(FName QuestId) const;
	/** The Pickup row whose objective point is PointId (Q_G_GK_06_O5), or null. */
	const FDLQuestItemSourceRow* FindPickup(FName PointId) const;
	const TArray<const FDLQuestStepSpawnRow*>& GetStepSpawns(FName QuestId) const;

private:
	UPROPERTY(Transient) TArray<TObjectPtr<UDataTable>> KeepAlive;
	TMap<FName, TArray<const FDLQuestItemSourceRow*>> SourcesByQuest;
	TMap<FName, const FDLQuestItemSourceRow*> PickupByPoint;
	TMap<FName, TArray<const FDLQuestStepSpawnRow*>> SpawnsByQuest;
};

/** Server hooks called by the quest events, the POI component and the dialogue. */
struct DEATHLESSLANDS_API FDLQuestItemHooks
{
	/** After UDLQuestEvents::ReportKill credited the kill (a DefeatBoss step has already moved on to its Collect step). */
	static void OnKill(APlayerState* Killer, const FDLQuestKillInfo& Kill);
	/** A hero used a quest POI (UDLQuestPOIComponent::ReportInteract). */
	static void OnInteract(APlayerState* Hero, FName PointId);
	/** A hero talked to an NPC (UDLQuestComponent::NotifyTalkedTo). */
	static void OnTalk(UDLQuestComponent* Quests, FName NPCId);
	/** Client or server: is PointId a pickup for the current Collect step of one of this hero's quests? */
	static bool IsPickupForCurrentStep(const UDLQuestComponent* Quests, FName PointId);
	/** Server: DT_WorldSpawns Objective rows that are pickup points get a quest POI with the point id. */
	static bool IsPickupPoint(const UObject* WorldContext, FName PointId);
};

/** Server: spawns and watches the world spawn rows quest steps need (DT_QuestStepSpawns). */
UCLASS()
class DEATHLESSLANDS_API UDLQuestStepSpawnSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLQuestStepSpawnSubsystem* Get(const UObject* WorldContext);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Re-checks what is wanted now (also runs every ReconcileInterval_s). */
	void Reconcile();

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

	UFUNCTION() void HandleSpawnerKill(ADLEnemySpawner* Spawner, APawn* Enemy, const FDLEnemySpawnInit& Info, AActor* Killer);

private:
	struct FActive
	{
		FName ReportTarget;
		TWeakObjectPtr<ADLEnemySpawner> Spawner;
		bool bSpawnedByUs = false;
		double UnwantedSince = -1.0;
		/** One-off waves (Respawn_s 0) never come back: after a cleared wave the Event row is spawned again then. */
		double NextWaveAt = -1.0;
	};
	TMap<FName, FActive> Active;
	FTimerHandle ReconcileTimer;

	/** HF2: per hero and step, for SurviveSeconds / bStayStill / EscapeRadius_m rows. Key "<PS id>#<Quest>#<Step>". */
	struct FHeroTimer
	{
		double Start = 0.0;
		FVector Anchor = FVector::ZeroVector;
		FVector LastPos = FVector::ZeroVector;
		bool bReported = false;
	};
	TMap<FString, FHeroTimer> HeroTimers;
	void TickHeroTimers(APlayerState* PS, const FDLQuestStepSpawnRow& Row, int32 Step, double Now, TSet<FString>& Seen);

	static constexpr float ReconcileInterval_s = 2.f;
	static constexpr double DespawnGrace_s = 30.0;
	static constexpr double NextWaveDelay_s = 8.0;
};
