// Per-life hero stats (kills, time alive, duels, biggest hit ...) that feed achievements, titles, leaderboards and
// the Hall of the Fallen. Add ONE to the PlayerState (next to the quest/exploration components).
// Server-authoritative. The owner gets a replicated copy for Character > This life; everyone else gets it through
// Inspect. Wiped with the hero on permadeath (the Hall of the Fallen and the account record keep the memory).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayEffectTypes.h"
#include "Social/DLSocialTypes.h"
#include "CoreSystems/DLCoreTypes.h"
#include "Traversal/DLTraversalTypes.h"
#include "DLHeroStatsComponent.generated.h"

class APlayerState;
class APawn;
class ADLGraveActor;
class UAbilitySystemComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnHeroStatsReplicated);

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLHeroStatsSaveData
{
	GENERATED_BODY()
	UPROPERTY(SaveGame) FGuid HeroId;
	UPROPERTY(SaveGame) int64 CreatedUtcTicks = 0;
	UPROPERTY(SaveGame) TArray<FDLStatValue> Stats;
	UPROPERTY(SaveGame) TArray<FDLStatUniqueKeys> Uniques;
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLHeroStatsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLHeroStatsComponent();

	/** Accepts the pawn, PlayerState, Controller, or anything owned by a hero pawn (projectiles, summons). */
	UFUNCTION(BlueprintPure, Category = "Stats") static UDLHeroStatsComponent* FindFor(const AActor* Actor);
	UFUNCTION(BlueprintPure, Category = "Stats", meta = (WorldContext = "WorldContext")) static UDLHeroStatsComponent* GetLocal(const UObject* WorldContext);

	// ---------------- Queries (server + owning client) ----------------
	UFUNCTION(BlueprintPure, Category = "Stats") int64 GetStat(FName Stat) const;
	/** Min stats are "unset" until first written. */
	UFUNCTION(BlueprintPure, Category = "Stats") bool HasStat(FName Stat) const;
	UFUNCTION(BlueprintPure, Category = "Stats") const TArray<FDLStatValue>& GetAllStats() const { return RepStats; }
	UFUNCTION(BlueprintPure, Category = "Stats") FGuid GetHeroId() const { return HeroId; }
	UFUNCTION(BlueprintPure, Category = "Stats") bool IsFallen() const { return bFallen; }
	/** Owner's Epic Games or Steam display name (replicated to everyone: nameplates, inspect, boards). */
	UFUNCTION(BlueprintPure, Category = "Stats") const FString& GetAccountDisplayName() const { return AccountDisplayName; }
	/** EOS, Steam ... (the online subsystem the owner signed in with). */
	UFUNCTION(BlueprintPure, Category = "Stats") FName GetAccountPlatform() const { return AccountPlatform; }
	/** "Time alive" for the character sheet, ticking smoothly on the client between updates. */
	UFUNCTION(BlueprintPure, Category = "Stats") int64 GetPlayedSecondsLive() const;

	// ---------------- Server: write stats ----------------
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stats") void AddStat(FName Stat, int64 Delta = 1);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stats") void MaxStat(FName Stat, int64 Value);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stats") void MinStat(FName Stat, int64 Value);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stats") void AddUnique(FName Stat, FName Key);
	/** Writes by the stat's Kind in DT_SocialStats (Counter adds, Max/Min compare). */
	void ApplyByKind(FName Stat, int64 Value);

	// ---------------- Server: life cycle ----------------
	/** Fresh hero: new id, creation time, empty stats, account "heroes created" +1, legacy titles. Call after creating a character. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stats") void InitNewHero();
	/** Wipe (the save system calls this with the quest/exploration ResetAll on permadeath). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stats") void ResetAll();

	// ---------------- Server: what killed us (Hall of the Fallen) ----------------
	/** Called for every damage taken (the social damage hook does this). */
	void NoteDamageFrom(AActor* Instigator);
	/** Falls, cold, heat, drowning ... Id is the Reaper's Ledger key (Fall, Cold, Heat, Drowning). */
	void NoteEnvironmentHit(FName KillerId, const FString& KillerName);

	// ---------------- Client ----------------
	/** Death screen: optional last words (60 chars) for the Hall of the Fallen. Works for 5 min after permadeath. */
	UFUNCTION(BlueprintCallable, Category = "Stats") void SubmitEpitaph(const FString& Text) { Server_SetEpitaph(Text.Left(60)); }

	// ---------------- Save ----------------
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stats|Save") FDLHeroStatsSaveData ExportSave() const;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Stats|Save") void ImportSave(const FDLHeroStatsSaveData& Data);

	/** Owner client: stats arrived (refresh the This life panel). */
	UPROPERTY(BlueprintAssignable, Category = "Stats") FDLOnHeroStatsReplicated OnStatsReplicated;

	/** Server: builds the record the leaderboards store. */
	FDLHeroRecord BuildRecord() const;
	APlayerState* GetPlayerState() const;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(Server, Reliable) void Server_SetEpitaph(const FString& Text);
	/** Owning client: its platform display name, sent once the online login is done. */
	UFUNCTION(Server, Reliable) void Server_SetAccountName(const FString& DisplayName, FName Platform);
	UFUNCTION() void OnRep_Stats();

private:
	UAbilitySystemComponent* GetASC() const;
	void SetRaw(FName Stat, int64 Value);
	bool GetRaw(FName Stat, int64& Out) const;
	void OnStatChanged(FName Stat, int64 NewValue);
	void ServerTick();
	void FlushReplication();
	void BindToPawn(APawn* Pawn);
	void BindToASC();
	void BindToExploration();
	void OnLevelChanged(int32 NewLevel);

	UFUNCTION() void HandlePawnSet(APlayerState* Player, APawn* NewPawn, APawn* OldPawn);
	UFUNCTION() void HandlePermadeath(AActor* DeadHero, ADLGraveActor* Grave);
	UFUNCTION() void HandleRevived(EDLReviveSource Source, AActor* Reviver);
	UFUNCTION() void HandleGraveClaimed(APlayerState* ClaimedBy);
	UFUNCTION() void HandleFallLanded(const FDLFallResult& Result);
	UFUNCTION() void HandleExtremeEventSurvived(FName Event, FName Achievement);
	void HandleHealthChanged(const FOnAttributeChangeData& Data);
	void HandleLevelAttrChanged(const FOnAttributeChangeData& Data);
	void HandleAchievementServer(APlayerState* PS, FName AchievementId);
	void CheckOneHP();

	// Server state (saved)
	TMap<FName, int64> Stats;
	TMap<FName, TSet<FName>> Uniques;
	UPROPERTY(Replicated) FGuid HeroId;
	int64 CreatedUtcTicks = 0;

	// Replicated to owner
	UPROPERTY(ReplicatedUsing = OnRep_Stats) TArray<FDLStatValue> RepStats;
	UPROPERTY(Replicated) bool bFallen = false;
	double ClientStatsArrivedAt = 0.0;

	// Server runtime
	bool bRepDirty = false;
	double LastTickTime = 0.0;
	double LastSnapshotTime = 0.0;
	int32 LastKnownLevel = 0;
	TWeakObjectPtr<APawn> BoundPawn;
	TWeakObjectPtr<AActor> LastHitBy;
	FName LastEnvKillerId;
	FString LastEnvKillerName;
	double LastHitTime = -1.0;
	double LastEnvHitTime = -1.0;
	double LowLifeSince = -1.0;
	double LastOneHPCredit = -1000.0;
	FGuid FallenHeroId;
	double FallenAt = -1.0;
	FTimerHandle TickTimer;

	// Account name (Epic Games / Steam)
	UPROPERTY(Replicated) FString AccountDisplayName;
	UPROPERTY(Replicated) FName AccountPlatform;
	FTimerHandle AccountReportTimer;
	int32 AccountReportTries = 0;
	bool bAccountNameReceived = false;
	/** Client: read the signed-in platform's nickname and send it (retries while the login is still running). */
	void TryReportAccountName();
	FTimerHandle OneHPTimer;
	FDelegateHandle HealthHandle;
	FDelegateHandle LevelHandle;
	/** The hero ASC HealthHandle / LevelHandle are bound on (a new hero after permadeath has a new pawn and ASC). */
	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	FDelegateHandle AchievementHandle;
	bool bBoundExploration = false;
};
