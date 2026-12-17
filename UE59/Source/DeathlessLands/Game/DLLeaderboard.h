#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "DLLeaderboard.generated.h"

class UDLHeroProgressSave;

/** The only information about a run that travels to other players. */
USTRUCT()
struct DEATHLESSLANDS_API FDLLeaderboardRow
{
	GENERATED_BODY()

	UPROPERTY() FString Character;
	UPROPERTY() FString Account;
	UPROPERTY() FString Weapon;
	UPROPERTY() int32 Level = 1;
	UPROPERTY() int64 XP = 0;
	UPROPERTY() bool bFallen = false;
};

/** Server standings use the same save domain as character progress. No score RPC. */
UCLASS()
class DEATHLESSLANDS_API ADLLeaderboardState : public AGameStateBase
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	const TArray<FDLLeaderboardRow>& GetRankings() const { return Rankings; }
	int32 GetRevision() const { return Revision; }

	void RecordHero(const UDLHeroProgressSave& Hero, const FString& Slot, APlayerController* PC, const APawn* Body, bool bFinalDeath);
	void FlushStandings();

private:
	UPROPERTY(ReplicatedUsing=OnRep_Rankings) TArray<FDLLeaderboardRow> Rankings;
	UFUNCTION() void OnRep_Rankings();
	// Parallel to Rankings on the host. No private identifier is replicated or published.
	TArray<FString> Runs;
	int32 Revision = 0;
	bool bInitialized = false;
	bool bDirty = false;
	bool bReadOnly = false;
	bool bExportPending = false;
	FString Realm;
	FString File;
	FTimerHandle SaveTimer;
	void LoadStandings();
};
