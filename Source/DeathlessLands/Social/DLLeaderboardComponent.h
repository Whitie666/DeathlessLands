// Leaderboards and Hall of the Fallen for the UI: client asks, server answers with one page.
// Add ONE to the PlayerController. Pages are also cached on disk (Saved/SaveGames/DLLeaderboardCache.sav) so the
// main menu can show the Hall of the Fallen and the boards while you are not connected ("as of <date>").
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/SaveGame.h"
#include "Social/DLSocialTypes.h"
#include "DLLeaderboardComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnBoardPage, const FDLLeaderboardPage&, Page);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnFallenPage, const FDLFallenPage&, Page);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FDLOnHeroCard, FGuid, HeroId, const FDLLeaderboardEntry&, Summary, const TArray<FDLStatValue>&, Stats);

/** One EOS stat ingest (int32 on Epic's side). */
USTRUCT()
struct DEATHLESSLANDS_API FDLEOSStatPost
{
	GENERATED_BODY()
	UPROPERTY() FString Name;
	UPROPERTY() int32 Value = 0;
	FDLEOSStatPost() {}
	FDLEOSStatPost(const FString& InName, int32 InValue) : Name(InName), Value(InValue) {}
};

UCLASS()
class DEATHLESSLANDS_API UDLLeaderboardCacheSave : public USaveGame
{
	GENERATED_BODY()
public:
	UPROPERTY() TArray<FDLLeaderboardPage> Boards;
	UPROPERTY() FDLFallenPage RecentFallen;
	UPROPERTY() FString ServerName;
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLLeaderboardComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLLeaderboardComponent();

	UFUNCTION(BlueprintPure, Category = "Leaderboards", meta = (WorldContext = "WorldContext")) static UDLLeaderboardComponent* GetLocal(const UObject* WorldContext);

	// ---------------- Client requests (answers arrive on the delegates) ----------------
	UFUNCTION(BlueprintCallable, Category = "Leaderboards") void RequestBoard(FName BoardId, int32 Offset = 0, int32 Count = 25);
	UFUNCTION(BlueprintCallable, Category = "Leaderboards") void RequestFallen(EDLFallenSort Sort, int32 Offset = 0, int32 Count = 25, const FString& Search = TEXT(""));
	/** Click a row: summary + profile stats of that hero (living or fallen). */
	UFUNCTION(BlueprintCallable, Category = "Leaderboards") void RequestHeroCard(FGuid HeroId);

	UPROPERTY(BlueprintAssignable, Category = "Leaderboards") FDLOnBoardPage OnBoardPage;
	UPROPERTY(BlueprintAssignable, Category = "Leaderboards") FDLOnFallenPage OnFallenPage;
	UPROPERTY(BlueprintAssignable, Category = "Leaderboards") FDLOnHeroCard OnHeroCard;

	// ---------------- Offline cache (main menu) ----------------
	/** Last page of this board this PC saw. false if never seen. BuiltUtcTicks says how old it is. */
	UFUNCTION(BlueprintCallable, Category = "Leaderboards|Cache") static bool LoadCachedBoard(FName BoardId, FDLLeaderboardPage& OutPage);
	/** Newest fallen heroes this PC saw (Hall of the Fallen and the Tidings panel in the main menu). */
	UFUNCTION(BlueprintCallable, Category = "Leaderboards|Cache") static bool LoadCachedFallen(FDLFallenPage& OutPage);

	// ---------------- Server -> client ----------------
	UFUNCTION(Client, Reliable) void Client_PostEOSStats(const TArray<FDLEOSStatPost>& Stats);

protected:
	UFUNCTION(Server, Reliable) void Server_RequestBoard(FName BoardId, int32 Offset, int32 Count);
	UFUNCTION(Server, Reliable) void Server_RequestFallen(EDLFallenSort Sort, int32 Offset, int32 Count, const FString& Search);
	UFUNCTION(Server, Reliable) void Server_RequestHeroCard(FGuid HeroId);
	UFUNCTION(Client, Reliable) void Client_ReceiveBoard(const FDLLeaderboardPage& Page);
	UFUNCTION(Client, Reliable) void Client_ReceiveFallen(const FDLFallenPage& Page);
	UFUNCTION(Client, Reliable) void Client_ReceiveHeroCard(FGuid HeroId, const FDLLeaderboardEntry& Summary, const TArray<FDLStatValue>& Stats);

private:
	bool ServerRateLimit();
	static void WriteCache(TFunctionRef<void(UDLLeaderboardCacheSave&)> Edit);
	double LastServerRequest = -100.0;
	int32 BurstCount = 0;
};
