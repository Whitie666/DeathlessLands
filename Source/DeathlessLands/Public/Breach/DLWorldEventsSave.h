// Server save for world events (separate slot from character saves and the core-systems world save).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Breach/DLBreachTypes.h"
#include "DLWorldEventsSave.generated.h"

USTRUCT()
struct FDLRegionClockSave
{
	GENERATED_BODY()
	UPROPERTY() FName RegionId;
	UPROPERTY() double PeriodStart = 0.0;
	UPROPERTY() double RollOffset = 0.0;
	UPROPERTY() bool bRolledThisPeriod = false;
};

USTRUCT()
struct FDLTownSave
{
	GENERATED_BODY()
	UPROPERTY() FName TownId;
	UPROPERTY() EDLTownState State = EDLTownState::Normal;
	UPROPERTY() double RespawnAt = 0.0;
	UPROPERTY() double MoraleUntil = 0.0;
	/** Ruined buildings: "<actor name>" -> auto repair time. */
	UPROPERTY() TMap<FString, double> Ruined;
};

USTRUCT()
struct FDLWorldBossSave
{
	GENERATED_BODY()
	UPROPERTY() FName Row;
	UPROPERTY() double NextSpawnAt = 0.0;
};

UCLASS()
class DEATHLESSLANDS_API UDLWorldEventsSave : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Version = 1;
	UPROPERTY() double ActiveTime = 0.0;
	UPROPERTY() int32 LastEventId = 0;
	UPROPERTY() double NextRareBossRoll = 0.0;
	UPROPERTY() TArray<FDLRegionClockSave> Regions;
	UPROPERTY() TArray<FDLBreachSpec> Breaches;
	UPROPERTY() TArray<FDLRaidSpec> Raids;
	UPROPERTY() TArray<FDLRaidSpec> PendingRaids;
	UPROPERTY() TArray<FDLTownSave> Towns;
	UPROPERTY() TArray<FDLWorldBossSave> WorldBosses;
};
