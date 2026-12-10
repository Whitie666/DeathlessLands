// Loads the social DataTables once per game instance (server and clients) and keeps fast lookups.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Social/DLSocialTypes.h"
#include "DLSocialDataSubsystem.generated.h"

class UDataTable;

UCLASS()
class DEATHLESSLANDS_API UDLSocialDataSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UDLSocialDataSubsystem* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	const FDLSocialStatRow* GetStat(FName Stat) const;
	EDLStatKind GetStatKind(FName Stat) const;
	const FDLLeaderboardRow* GetBoard(FName BoardId) const;
	const FDLTitleRow* GetTitle(FName TitleId) const;
	/** Titles whose AchievementId is this achievement (usually 0 or 1). */
	const TArray<FName>* GetTitlesForAchievement(FName AchievementId) const { return TitlesByAchievement.Find(AchievementId); }
	/** Achievement criteria that watch this stat. */
	const TArray<TPair<FName, const FDLAchievementCriteriaRow*>>* GetCriteriaForStat(FName Stat) const { return CriteriaByStat.Find(Stat); }

	UFUNCTION(BlueprintPure, Category = "Social") TArray<FName> GetAllBoardIds() const { return BoardOrder; }
	UFUNCTION(BlueprintPure, Category = "Social") TArray<FName> GetAllTitleIds() const { return TitleOrder; }
	UFUNCTION(BlueprintPure, Category = "Social") TArray<FName> GetProfileStatIds() const { return ProfileStats; }
	UFUNCTION(BlueprintPure, Category = "Social") bool GetBoardRow(FName BoardId, FDLLeaderboardRow& Out) const;
	UFUNCTION(BlueprintPure, Category = "Social") bool GetTitleRow(FName TitleId, FDLTitleRow& Out) const;
	UFUNCTION(BlueprintPure, Category = "Social") bool GetStatRow(FName Stat, FDLSocialStatRow& Out) const;
	/** Tabs in table order (Legends, Combat, Breaches, Duels, Exploration, Fallen). */
	UFUNCTION(BlueprintPure, Category = "Social") TArray<FName> GetBoardTabs() const;
	UFUNCTION(BlueprintPure, Category = "Social") TArray<FName> GetBoardsInTab(FName Tab) const;

private:
	void Build();

	UPROPERTY(Transient) TObjectPtr<UDataTable> StatsTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> BoardsTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> CriteriaTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> TitlesTable;

	TArray<FName> BoardOrder;
	TArray<FName> TitleOrder;
	TArray<FName> ProfileStats;
	TMap<FName, TArray<FName>> TitlesByAchievement;
	TMap<FName, TArray<TPair<FName, const FDLAchievementCriteriaRow*>>> CriteriaByStat;
};
