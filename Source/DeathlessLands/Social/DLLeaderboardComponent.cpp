#include "Social/DLLeaderboardComponent.h"
#include "Social/DLSocialRecordsSubsystem.h"
#include "Social/DLSocialDataSubsystem.h"
#include "Social/DLSocialSettings.h"
#include "Social/DLHeroStatsComponent.h"

#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "Interfaces/OnlineStatsInterface.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLSocialBoards, Log, All);

namespace DLSocialBoardsPrivate
{
	const TCHAR* BoardCacheSlot = TEXT("DLLeaderboardCache");
	constexpr int32 BoardBurstLimit = 8;    // requests allowed back to back (opening the window fires a few)
}
using namespace DLSocialBoardsPrivate;

UDLLeaderboardComponent::UDLLeaderboardComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLLeaderboardComponent* UDLLeaderboardComponent::GetLocal(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? PC->FindComponentByClass<UDLLeaderboardComponent>() : nullptr;
}

// ============================================================================ client -> server

void UDLLeaderboardComponent::RequestBoard(FName BoardId, int32 Offset, int32 Count) { Server_RequestBoard(BoardId, Offset, Count); }
void UDLLeaderboardComponent::RequestFallen(EDLFallenSort Sort, int32 Offset, int32 Count, const FString& Search) { Server_RequestFallen(Sort, Offset, Count, Search.Left(32)); }
void UDLLeaderboardComponent::RequestHeroCard(FGuid HeroId) { Server_RequestHeroCard(HeroId); }

bool UDLLeaderboardComponent::ServerRateLimit()
{
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Now - LastServerRequest >= UDLSocialSettings::Get()->ClientRequestCooldown) { BurstCount = 0; }
	LastServerRequest = Now;
	return ++BurstCount <= BoardBurstLimit;
}

void UDLLeaderboardComponent::Server_RequestBoard_Implementation(FName BoardId, int32 Offset, int32 Count)
{
	UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this);
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!R || !PC || !ServerRateLimit()) { return; }
	const UDLHeroStatsComponent* Stats = UDLHeroStatsComponent::FindFor(PC);
	Client_ReceiveBoard(R->QueryBoard(BoardId, Offset, Count, DLSocial::AccountIdOf(PC->PlayerState), Stats ? Stats->GetHeroId() : FGuid()));
}

void UDLLeaderboardComponent::Server_RequestFallen_Implementation(EDLFallenSort Sort, int32 Offset, int32 Count, const FString& Search)
{
	UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this);
	if (!R || !ServerRateLimit()) { return; }
	Client_ReceiveFallen(R->QueryFallen(Sort, Offset, Count, Search));
}

void UDLLeaderboardComponent::Server_RequestHeroCard_Implementation(FGuid HeroId)
{
	UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this);
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	const FDLHeroRecord* H = R && D ? R->FindHero(HeroId) : nullptr;
	if (!H || !ServerRateLimit()) { return; }

	FDLLeaderboardEntry S;
	S.Name = H->HeroName;
	S.Level = H->Level;
	S.Weapon = H->Weapon;
	S.TitleId = H->TitleId;
	S.bFallen = H->bFallen;
	S.HeroId = H->HeroId;
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	S.bIsMe = PC && H->AccountId == DLSocial::AccountIdOf(PC->PlayerState);

	// Only the stats meant for profiles (no internal counters).
	TArray<FDLStatValue> Out;
	const TArray<FName> Profile = D->GetProfileStatIds();
	for (const FDLStatValue& V : H->Stats) { if (Profile.Contains(V.Stat)) { Out.Add(V); } }
	Client_ReceiveHeroCard(HeroId, S, Out);
}

// ============================================================================ server -> client

void UDLLeaderboardComponent::Client_ReceiveBoard_Implementation(const FDLLeaderboardPage& Page)
{
	OnBoardPage.Broadcast(Page);
	if (Page.Offset == 0)
	{
		WriteCache([&Page](UDLLeaderboardCacheSave& C)
		{
			C.Boards.RemoveAll([&Page](const FDLLeaderboardPage& P) { return P.BoardId == Page.BoardId; });
			C.Boards.Add(Page);
		});
	}
}

void UDLLeaderboardComponent::Client_ReceiveFallen_Implementation(const FDLFallenPage& Page)
{
	OnFallenPage.Broadcast(Page);
	if (Page.Offset == 0 && Page.Sort == EDLFallenSort::Newest)
	{
		WriteCache([&Page](UDLLeaderboardCacheSave& C) { C.RecentFallen = Page; });
	}
}

void UDLLeaderboardComponent::Client_ReceiveHeroCard_Implementation(FGuid HeroId, const FDLLeaderboardEntry& Summary, const TArray<FDLStatValue>& Stats)
{
	OnHeroCard.Broadcast(HeroId, Summary, Stats);
}

// ============================================================================ cache

void UDLLeaderboardComponent::WriteCache(TFunctionRef<void(UDLLeaderboardCacheSave&)> Edit)
{
	UDLLeaderboardCacheSave* C = Cast<UDLLeaderboardCacheSave>(UGameplayStatics::LoadGameFromSlot(BoardCacheSlot, 0));
	if (!C) { C = Cast<UDLLeaderboardCacheSave>(UGameplayStatics::CreateSaveGameObject(UDLLeaderboardCacheSave::StaticClass())); }
	Edit(*C);
	UGameplayStatics::AsyncSaveGameToSlot(C, BoardCacheSlot, 0);
}

bool UDLLeaderboardComponent::LoadCachedBoard(FName BoardId, FDLLeaderboardPage& OutPage)
{
	const UDLLeaderboardCacheSave* C = Cast<UDLLeaderboardCacheSave>(UGameplayStatics::LoadGameFromSlot(BoardCacheSlot, 0));
	const FDLLeaderboardPage* P = C ? C->Boards.FindByPredicate([BoardId](const FDLLeaderboardPage& X) { return X.BoardId == BoardId; }) : nullptr;
	if (!P) { return false; }
	OutPage = *P;
	for (FDLLeaderboardEntry& E : OutPage.Entries) { E.bIsMe = false; } // stale "me" flags would point at old heroes
	return true;
}

bool UDLLeaderboardComponent::LoadCachedFallen(FDLFallenPage& OutPage)
{
	const UDLLeaderboardCacheSave* C = Cast<UDLLeaderboardCacheSave>(UGameplayStatics::LoadGameFromSlot(BoardCacheSlot, 0));
	if (!C || C->RecentFallen.BuiltUtcTicks == 0) { return false; }
	OutPage = C->RecentFallen;
	return true;
}

// ============================================================================ EOS mirror (optional)

void UDLLeaderboardComponent::Client_PostEOSStats_Implementation(const TArray<FDLEOSStatPost>& Stats)
{
	// The client ingests its own stats with its own Epic login (EOS game clients may only write their own stats).
	// Portal setup: README part C. VERIFY: FOnlineStatUpdate's constructor / enum spelling on 5.8.
	IOnlineSubsystem* OSS = Online::GetSubsystem(GetWorld());
	IOnlineStatsPtr StatsIf = OSS ? OSS->GetStatsInterface() : nullptr;
	IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : nullptr;
	FUniqueNetIdPtr User = Identity ? Identity->GetUniquePlayerId(0) : nullptr;
	if (!StatsIf || !User.IsValid() || Stats.Num() == 0) { return; }

	FOnlineStatsUserUpdatedStats Update(User.ToSharedRef());
	for (const FDLEOSStatPost& S : Stats)
	{
		Update.Stats.Add(S.Name, FOnlineStatUpdate(FOnlineStatValue(S.Value), FOnlineStatUpdate::EOnlineStatModificationType::Unknown));
	}
	TArray<FOnlineStatsUserUpdatedStats> Updates;
	Updates.Add(MoveTemp(Update));
	StatsIf->UpdateStats(User.ToSharedRef(), Updates, FOnlineStatsUpdateStatsComplete::CreateLambda([](const FOnlineError& Result)
	{
		if (!Result.WasSuccessful()) { UE_LOG(LogDLSocialBoards, Verbose, TEXT("EOS stats ingest failed: %s"), *Result.GetErrorCode()); }
	}));
}
