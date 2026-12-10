#include "Social/DLSocialDataSubsystem.h"
#include "Social/DLSocialSettings.h"
#include "Engine/DataTable.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLSocialData, Log, All);

UDLSocialDataSubsystem* UDLSocialDataSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UDLSocialDataSubsystem>() : nullptr;
}

void UDLSocialDataSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Build();
}

void UDLSocialDataSubsystem::Build()
{
	const UDLSocialSettings* S = UDLSocialSettings::Get();
	StatsTable = S->StatsTable.LoadSynchronous();
	BoardsTable = S->LeaderboardTable.LoadSynchronous();
	CriteriaTable = S->CriteriaTable.LoadSynchronous();
	TitlesTable = S->TitlesTable.LoadSynchronous();

	if (!StatsTable || !BoardsTable || !CriteriaTable || !TitlesTable)
	{
		UE_LOG(LogDLSocialData, Warning, TEXT("Social tables missing (Stats %d, Boards %d, Criteria %d, Titles %d). Import code/social/Data/*.csv to /Game/Data/Social/."),
			StatsTable != nullptr, BoardsTable != nullptr, CriteriaTable != nullptr, TitlesTable != nullptr);
	}

	BoardOrder.Reset(); TitleOrder.Reset(); ProfileStats.Reset(); TitlesByAchievement.Reset(); CriteriaByStat.Reset();

	if (StatsTable)
	{
		StatsTable->ForeachRow<FDLSocialStatRow>(TEXT("DLSocial"), [this](const FName& Key, const FDLSocialStatRow& Row)
		{
			if (Row.bShowOnProfile && !Key.ToString().StartsWith(TEXT("Acc_"))) { ProfileStats.Add(Key); }
		});
	}
	if (BoardsTable) { BoardOrder = BoardsTable->GetRowNames(); }
	if (TitlesTable)
	{
		TitleOrder = TitlesTable->GetRowNames();
		TitlesTable->ForeachRow<FDLTitleRow>(TEXT("DLSocial"), [this](const FName& Key, const FDLTitleRow& Row)
		{
			if (!Row.AchievementId.IsNone()) { TitlesByAchievement.FindOrAdd(Row.AchievementId).Add(Key); }
		});
	}
	if (CriteriaTable)
	{
		for (const TPair<FName, uint8*>& It : CriteriaTable->GetRowMap())
		{
			const FDLAchievementCriteriaRow* Row = reinterpret_cast<const FDLAchievementCriteriaRow*>(It.Value);
			if (Row && !Row->Stat.IsNone()) { CriteriaByStat.FindOrAdd(Row->Stat).Emplace(It.Key, Row); }
		}
	}
	UE_LOG(LogDLSocialData, Log, TEXT("Social data: %d boards, %d titles, %d criteria stats, %d profile stats"),
		BoardOrder.Num(), TitleOrder.Num(), CriteriaByStat.Num(), ProfileStats.Num());
}

const FDLSocialStatRow* UDLSocialDataSubsystem::GetStat(FName Stat) const
{
	return StatsTable ? StatsTable->FindRow<FDLSocialStatRow>(Stat, TEXT("DLSocial"), false) : nullptr;
}

EDLStatKind UDLSocialDataSubsystem::GetStatKind(FName Stat) const
{
	const FDLSocialStatRow* R = GetStat(Stat);
	return R ? R->Kind : EDLStatKind::Counter;
}

const FDLLeaderboardRow* UDLSocialDataSubsystem::GetBoard(FName BoardId) const
{
	return BoardsTable ? BoardsTable->FindRow<FDLLeaderboardRow>(BoardId, TEXT("DLSocial"), false) : nullptr;
}

const FDLTitleRow* UDLSocialDataSubsystem::GetTitle(FName TitleId) const
{
	return TitlesTable ? TitlesTable->FindRow<FDLTitleRow>(TitleId, TEXT("DLSocial"), false) : nullptr;
}

bool UDLSocialDataSubsystem::GetBoardRow(FName BoardId, FDLLeaderboardRow& Out) const
{
	if (const FDLLeaderboardRow* R = GetBoard(BoardId)) { Out = *R; return true; }
	return false;
}

bool UDLSocialDataSubsystem::GetTitleRow(FName TitleId, FDLTitleRow& Out) const
{
	if (const FDLTitleRow* R = GetTitle(TitleId)) { Out = *R; return true; }
	return false;
}

bool UDLSocialDataSubsystem::GetStatRow(FName Stat, FDLSocialStatRow& Out) const
{
	if (const FDLSocialStatRow* R = GetStat(Stat)) { Out = *R; return true; }
	return false;
}

TArray<FName> UDLSocialDataSubsystem::GetBoardTabs() const
{
	TArray<FName> Tabs;
	for (const FName& Id : BoardOrder) { if (const FDLLeaderboardRow* R = GetBoard(Id)) { Tabs.AddUnique(R->Tab); } }
	return Tabs;
}

TArray<FName> UDLSocialDataSubsystem::GetBoardsInTab(FName Tab) const
{
	TArray<FName> Out;
	for (const FName& Id : BoardOrder) { if (const FDLLeaderboardRow* R = GetBoard(Id)) { if (R->Tab == Tab) { Out.Add(Id); } } }
	return Out;
}
