// Server-only memory of every hero life and every account: the source of the global leaderboards (no seasons),
// the Hall of the Fallen and account-wide achievements. Only Whitie hosts, so the dedicated server is the one
// trusted authority. Saved to its own slot (DLSocialRecords.sav), every RecordsAutosaveSeconds while dirty and on
// shutdown. Boards are sorted on demand and cached for BoardRebuildSeconds.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "Social/DLSocialTypes.h"
#include "DLSocialRecordsSubsystem.generated.h"

class APlayerState;

UCLASS()
class DEATHLESSLANDS_API UDLSocialRecordsSave : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Version = 1;
	UPROPERTY() TArray<FDLHeroRecord> Heroes;
	UPROPERTY() TArray<FDLAccountRecord> Accounts;
	UPROPERTY() TArray<FDLFallenRecord> Fallen;
};

UCLASS()
class DEATHLESSLANDS_API UDLSocialRecordsSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	static UDLSocialRecordsSubsystem* Get(const UObject* WorldContext);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// FTickableGameObject (autosave + nothing else; cheap)
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLSocialRecordsSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return bLoaded; }
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }

	// ---------------- Heroes ----------------
	void UpdateHero(const FDLHeroRecord& Record, const FString& AccountDisplayName);
	void RecordFallen(const FDLFallenRecord& Record);
	void SetEpitaph(const FGuid& HeroId, const FString& AccountId, const FString& Text);
	void SetGraveLooted(const FGuid& HeroId, const FString& LooterName);
	/** Login: the account's Epic Games / Steam name. Boards follow renames; fallen records keep the name they died with. */
	void SetAccountName(const FString& AccountId, const FString& DisplayName, FName Platform);
	const FDLHeroRecord* FindHero(const FGuid& HeroId) const { return Heroes.Find(HeroId); }
	const FDLFallenRecord* FindFallen(const FGuid& HeroId) const;

	// ---------------- Accounts ----------------
	/** Writes by the stat's kind (Counter adds, Max/Min compare) and checks Account-scope achievements. */
	void ApplyAccountStat(APlayerState* PS, FName Stat, int64 Value);
	/** First time an account earns an achievement (any hero): remembered forever. */
	void RecordAccountAchievement(APlayerState* PS, FName AchievementId);
	/** Legacy (cosmetic) titles this account unlocked. */
	TArray<FName> GetLegacyTitles(const FString& AccountId) const;
	int64 GetAccountStat(const FString& AccountId, FName Stat) const;

	// ---------------- Queries ----------------
	FDLLeaderboardPage QueryBoard(FName BoardId, int32 Offset, int32 Count, const FString& AskingAccountId, const FGuid& AskingHeroId);
	FDLFallenPage QueryFallen(EDLFallenSort Sort, int32 Offset, int32 Count, const FString& Search) const;
	int32 NumFallen() const { return Fallen.Num(); }

	// ---------------- Admin ----------------
	void SaveNow(bool bAsync);
	void DumpBoard(FName BoardId, int32 Count);

private:
	struct FBoardCache
	{
		TArray<FDLLeaderboardEntry> Entries;   // sorted, Rank filled
		TArray<FString> AccountIds;            // parallel to Entries
		double BuiltAt = -1.0;
		bool bDirty = true;
	};

	bool IsServer() const;
	void Load();
	void MarkDirty();
	FDLAccountRecord& FindOrAddAccount(const FString& AccountId, const FString& DisplayName);
	void ApplyStatToArray(TArray<FDLStatValue>& Stats, FName Stat, int64 Value, int64& OutNew, bool& bChanged) const;
	void CheckAccountCriteria(APlayerState* PS, FDLAccountRecord& Acc, FName Stat, int64 NewValue);
	void BuildBoard(FName BoardId, const FDLLeaderboardRow& Row, FBoardCache& Out) const;
	void PushEOSStats(APlayerState* PS, const FDLHeroRecord& Old, const FDLHeroRecord& New, const FDLAccountRecord* Acc) const;
	APlayerState* FindOnlinePlayer(const FString& AccountId) const;

	TMap<FGuid, FDLHeroRecord> Heroes;
	TMap<FString, FDLAccountRecord> Accounts;
	TArray<FDLFallenRecord> Fallen;             // oldest first
	TMap<FGuid, int32> FallenIndex;
	mutable TMap<FName, FBoardCache> Boards;

	bool bLoaded = false;
	bool bSaveDirty = false;
	bool bSaving = false;
	/** The save file exists but could not be read: never write over it this session. */
	bool bLoadFailed = false;
	double LastSaveTime = 0.0;
};
