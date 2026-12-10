#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Core/DLTypes.h"
#include "Characters/DLEnemyCharacter.h"
#include "DLGameMode.generated.h"

class ADLHeroCharacter;
class ADLEnemyCharacter;
class ADLTestArena;

USTRUCT()
struct FDLEnemySpawnPoint
{
	GENERATED_BODY()

	FVector Location = FVector::ZeroVector;
	EDLEnemyRank Rank = EDLEnemyRank::Normal;
	int32 LevelOffset = 0;
	float RespawnDelay = 60.f;
	FDLEnemySetup Setup;
	float RespawnAt = 0.f;
	TWeakObjectPtr<ADLEnemyCharacter> Enemy;
	// Open world: which enemy settlement this point belongs to, and the level and name the table gives it.
	int32 Settlement = INDEX_NONE;
	int32 FixedLevel = 0;
	FString FixedName;
	// Model by name (wildlife such as "Grey wolf"); empty = any model of the rank.
	FString Look;
};

/** An enemy settlement from DT_EnemySettlements. Its enemies only exist while a hero is near. */
USTRUCT()
struct FDLSettlementState
{
	GENERATED_BODY()

	FName Id;
	FString DisplayName;
	FVector2D Centre = FVector2D::ZeroVector;
	float RadiusCm = 6000.f;
	float LastHeroNearTime = -1000.f;
	bool bActive = false;
};

/**
 * Server-only rules for the vertical slice: builds the test arena, keeps enemy camps
 * populated, and handles permadeath (a dead hero is gone; the player gets a brand new one).
 */
UCLASS()
class DEATHLESSLANDS_API ADLGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ADLGameMode();

	virtual void StartPlay() override;
	virtual void RestartPlayer(AController* NewPlayer) override;

	void OnHeroDied(ADLHeroCharacter* Hero);
	void OnEnemyDied(ADLEnemyCharacter* Enemy, ADLHeroCharacter* Killer);

	/** Open world: freezes a hero until the terrain below has streamed in, then drops them onto it (start town when far). */
	void HoldUntilGround(ADLHeroCharacter* Hero);

protected:
	void EnsureArena();
	bool IsOpenWorld() const;
	void UpdateWaitingForGround();
	void SetupSpawnPoints();
	/** Open world: one group of spawn points per row of DT_EnemySettlements. */
	void SetupSettlementSpawns();
	/** Wakes settlements with a hero nearby and removes the enemies of those left alone. */
	void UpdateSettlementActivity();
	void UpdateSpawns();
	void SpawnEnemyAt(FDLEnemySpawnPoint& Point);
	int32 GetHighestHeroLevel() const;
	FTransform GetPlayerSpawnTransform();
	/** hip_fit_spawn: moves a new hero's start spot (XY) to the nearest clear place within ~15 m: no prop, stall roof,
	 *  arch or wall around or over the capsule, ground near the town level. OutGroundZ = ground there. False = none found. */
	bool FindClearStartSpot(const class ADLHeroCharacter* Hero, FVector& InOutLocation, float ReferenceZ, float& OutGroundZ) const;
	/** True when a hero capsule standing on GroundZ at XY has free room around and above it. */
	bool IsStartSpotClear(const class ADLHeroCharacter* Hero, const FVector2D& XY, float GroundZ) const;

	UPROPERTY()
	TObjectPtr<ADLTestArena> Arena;

	TArray<FDLEnemySpawnPoint> SpawnPoints;
	TArray<FDLSettlementState> Settlements;
	FTimerHandle SpawnTimer;
	int32 NextPlayerSpawnIndex = 0;
	TArray<TWeakObjectPtr<ADLHeroCharacter>> WaitingForGround;
	/** When each held hero started waiting (falls back to any ground after 30 s). */
	TMap<TWeakObjectPtr<ADLHeroCharacter>, double> WaitingSince;
	bool bWorldReady = false;
};
