// One spawner = one spawn group, patrol route or named monster from the region tables.
// Placed by ue_python/place_enemy_spawners.py. Server only.
//  - lazy: spawns its mobs only when a player is within SpawnerActivateRadius_m, removes them
//    (out of combat) when nobody is near for SpawnerDeactivateDelay_s. Far regions cost nothing.
//  - respawn: each slot comes back RespawnSec after death (~1 min), named monsters after 20-45 min.
//  - schedule: Always / Day / Night / Event key / Weather key.
//  - prefixed mobs: rare roll per spawn (DT_EnemyPrefixes).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AI/DLEnemyAITypes.h"
#include "DLEnemySpawner.generated.h"

class UDLEnemyBrainComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FDLOnEnemyKilled, ADLEnemySpawner*, Spawner, APawn*, Enemy, const FDLEnemySpawnInit&, Info, AActor*, Killer);

UCLASS()
class DEATHLESSLANDS_API ADLEnemySpawner : public AActor
{
	GENERATED_BODY()

public:
	ADLEnemySpawner();

	// ---- Config (filled by the place script from DT_*_SpawnGroups / DT_PatrolRoutes / DT_NamedMonsters) ----

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") FName RegionId;
	/** Source row (SG_..., PR_..., NM_...), for debugging and quest hooks. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") FName SourceRow;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") TArray<FDLSpawnEntry> Entries;
	/** 0 = use the enemy row's LevelMin/LevelMax. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") int32 LevelMin = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") int32 LevelMax = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (Units = "m")) float Radius_m = 10.f;
	/** 0 = Settings.DefaultRespawn_s (60). Named entries use their own minutes. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (Units = "s")) float RespawnSec = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") EDLSpawnSchedule Schedule = EDLSpawnSchedule::Always;
	/** Event or weather key for Schedule = Event / Weather. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") FName ScheduleKey;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") EDLIdleMode IdleMode = EDLIdleMode::Guard;
	/** Forces every member passive (ambient life). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") bool bPassive = false;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn") bool bAllowPrefix = true;
	/** 0 = Settings value. Named monsters and world bosses use a bigger radius. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (Units = "m")) float ActivateRadiusOverride_m = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spawn", meta = (Units = "s")) float CorpseLifeSpan_s = 15.f;

	/** World-space patrol points (IdleMode = Patrol). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol", meta = (MakeEditWidget = true)) TArray<FVector> PatrolPoints;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol") bool bPatrolLoop = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Patrol", meta = (Units = "s")) float PatrolPause_s = 4.f;

	/** Server: a member died. The loot system listens here (EnemyId, LootTable, NamedItem + chance, PrefixId). */
	UPROPERTY(BlueprintAssignable) FDLOnEnemyKilled OnEnemyKilled;

	/** Leader for IdleMode = Pack (first living member). */
	APawn* GetPackLeader() const;
	int32 GetPackIndex(const APawn* Member) const;

	/** World-space patrol points (MakeEditWidget points are relative; this converts). */
	FVector GetPatrolPoint(int32 Index) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Spawn") void ForceActivate();
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Spawn") void DespawnAll();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION() void HandleMemberDied(UDLEnemyBrainComponent* Brain, AActor* Killer);

private:
	struct FSlot
	{
		int32 EntryIndex = 0;
		TWeakObjectPtr<APawn> Pawn;
		double RespawnAt = 0.0;
	};

	bool ScheduleAllows(const FDLSpawnEntry& Entry) const;
	bool AnyMemberFighting() const;
	void SpawnSlot(FSlot& Slot);
	bool BuildInit(const FDLSpawnEntry& Entry, FDLEnemySpawnInit& Out) const;
	void RollPrefix(FDLEnemySpawnInit& Init) const;
	FVector PickSpawnLocation(float HalfHeight) const;
	FVector PickSpawnLocationOnce(float HalfHeight) const;

	TArray<FSlot> Slots;
	bool bActive = false;
	double FarSince = 0.0;
};
