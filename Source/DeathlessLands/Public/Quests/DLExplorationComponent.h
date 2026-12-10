// Per-hero exploration: fog of war over the whole map, discovery XP, achievements, attuned Waystones,
// and the server side of the Return Spell. Add ONE to the PlayerState. Wiped with the hero on permadeath.
//
// Fog: 512 x 512 bits over 16 x 16 km (31.25 m cells, 32 KB per hero). The server marks cells around the pawn
// every 0.5 s and sends only the new ones to the owner. The client keeps a 512^2 G8 texture for M_MapFog
// (world map) and the minimap.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Quests/DLQuestSystemTypes.h"
#include "DLExplorationComponent.generated.h"

class UTexture2D;
class UDLQuestDatabase;
class APawn;
class APlayerState;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnFogUpdated);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FDLOnLocationDiscovered, FName, LocationId, FText, DisplayName, int64, XP, FName, AchievementId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnWaystoneAttuned, FName, WaystoneId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnAchievementUnlocked, FName, AchievementId, const FDLAchievementRow&, Row);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnRegionUncovered, FName, RegionId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnReturnArrival, FName, WaystoneId, bool, bReady);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLExplorationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLExplorationComponent();

	UFUNCTION(BlueprintPure, Category = "Exploration") static UDLExplorationComponent* FindFor(const AActor* Actor);
	UFUNCTION(BlueprintPure, Category = "Exploration", meta = (WorldContext = "WorldContext")) static UDLExplorationComponent* GetLocal(const UObject* WorldContext);

	// ---------------- Queries (server + owning client) ----------------
	UFUNCTION(BlueprintPure, Category = "Exploration") bool IsDiscovered(FName LocationId) const { return Discovered.Contains(LocationId); }
	UFUNCTION(BlueprintPure, Category = "Exploration") bool IsWaystoneAttuned(FName WaystoneId) const { return Waystones.Contains(WaystoneId); }
	UFUNCTION(BlueprintPure, Category = "Exploration") bool HasAchievement(FName AchievementId) const { return Achievements.Contains(AchievementId); }
	UFUNCTION(BlueprintPure, Category = "Exploration") TArray<FName> GetAttunedWaystones() const { return Waystones; }
	UFUNCTION(BlueprintPure, Category = "Exploration") TArray<FName> GetDiscovered() const { return Discovered; }
	UFUNCTION(BlueprintPure, Category = "Exploration") TArray<FName> GetAchievements() const { return Achievements; }
	UFUNCTION(BlueprintPure, Category = "Exploration") bool IsRevealedAt(FVector WorldLocation) const;
	/** 0..1 of the region's land cells (title bar "Uncovered %", hover card). */
	UFUNCTION(BlueprintPure, Category = "Exploration") float GetRegionUncovered(FName RegionId) const;
	UFUNCTION(BlueprintPure, Category = "Exploration") float GetWorldUncovered() const;
	/** Client: the fog mask for M_MapFog / M_Minimap (G8, 255 = revealed). Created on first call. */
	UFUNCTION(BlueprintCallable, Category = "Exploration") UTexture2D* GetFogTexture();

	// ---------------- Server ----------------
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Exploration") void AttuneWaystone(FName WaystoneId);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Exploration") void GrantAchievement(FName AchievementId);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Exploration") void DiscoverLocation(FName LocationId, bool bSilent = false);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Exploration") void RevealCircle(FVector Center, float Radius_m);
	/** Fresh hero: Hearthmere revealed + its Waystone attuned (call after creating a new character). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Exploration") void InitNewHero();
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Exploration") void ResetAll();
	void AdminRevealAll();

	// ---------------- Return Spell ----------------
	/** Client: pick a town on the map side panel. Starts GA_ReturnSpell on the server if that Waystone is attuned. */
	UFUNCTION(BlueprintCallable, Category = "Return Spell") void RequestReturn(FName WaystoneId) { Server_RequestReturn(WaystoneId); }
	/** Server: the ability takes the destination picked by RequestReturn. */
	FName ConsumePendingReturn();
	/** Server: the channel finished. Teleports and holds the hero until the town has streamed in on their client. */
	bool PerformReturn(FName WaystoneId);
	/** Return Spell cooldown for this hero (ACH_AllTowns halves it). */
	UFUNCTION(BlueprintPure, Category = "Return Spell") float GetReturnCooldownSeconds() const;

	// ---------------- Save ----------------
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Exploration|Save") FDLExplorationSaveData ExportSave() const;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Exploration|Save") void ImportSave(const FDLExplorationSaveData& Data);

	// ---------------- Events ----------------
	UPROPERTY(BlueprintAssignable, Category = "Exploration") FDLOnFogUpdated OnFogUpdated;
	UPROPERTY(BlueprintAssignable, Category = "Exploration") FDLOnLocationDiscovered OnLocationDiscovered;
	UPROPERTY(BlueprintAssignable, Category = "Exploration") FDLOnWaystoneAttuned OnWaystoneAttuned;
	UPROPERTY(BlueprintAssignable, Category = "Exploration") FDLOnAchievementUnlocked OnAchievementUnlocked;
	UPROPERTY(BlueprintAssignable, Category = "Exploration") FDLOnRegionUncovered OnRegionUncovered;
	/** Client: bReady false = show the travel fade, true = town streamed in, fade out. */
	UPROPERTY(BlueprintAssignable, Category = "Return Spell") FDLOnReturnArrival OnReturnArrival;

	/** Server: account-wide achievement record hook (achievements are recorded on the account, rewards stay with the hero). */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAchievementServer, APlayerState*, FName);
	FOnAchievementServer OnAchievementUnlockedServer;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(Server, Reliable) void Server_RequestReturn(FName WaystoneId);
	UFUNCTION(Server, Reliable) void Server_ArrivalReady();
	UFUNCTION(Server, Reliable) void Server_RequestFogSnapshot();

	UFUNCTION(Client, Reliable) void Client_RevealCells(const TArray<int32>& Cells);
	UFUNCTION(Client, Reliable) void Client_FogSnapshot(const TArray<uint8>& Chunk, int32 ByteOffset, bool bLast);
	UFUNCTION(Client, Reliable) void Client_Discovered(FName LocationId, int64 XP, FName AchievementId);
	UFUNCTION(Client, Reliable) void Client_Achievement(FName AchievementId);
	UFUNCTION(Client, Reliable) void Client_BeginArrival(FName WaystoneId, FVector_NetQuantize Location);
	UFUNCTION(Client, Reliable) void Client_RegionUncovered(FName RegionId);

	UFUNCTION() void OnRep_Waystones();

private:
	const UDLQuestDatabase* DB() const;
	APawn* GetHeroPawn() const;
	void ServerTick();
	void CheckDiscoveries(const FVector& Loc);
	void CheckProximityObjectives(APawn* Pawn);
	bool SetCell(int32 Index);   // returns true if newly revealed (updates region counters)
	void RebuildCounters();
	void FlushPendingCells();
	void SendFogSnapshot();
	void ApplyCellsClient(const TArray<int32>& Cells);
	void UpdateFogTexture();
	void CheckRegionCompletion(uint8 RegionIndex);
	void FinishArrival();
	void ClientPollStreaming();

	// Replicated to owner
	UPROPERTY(Replicated) TArray<FName> Discovered;
	UPROPERTY(ReplicatedUsing = OnRep_Waystones) TArray<FName> Waystones;
	UPROPERTY(Replicated) TArray<FName> Achievements;
	UPROPERTY(Replicated) TArray<FName> RegionsCompleted;

	// Server + client mirror
	TBitArray<> FogBits;
	TArray<int32> RegionRevealed;
	int32 TotalRevealedLand = 0;

	// Server
	TArray<int32> PendingCells;
	FTimerHandle TickTimer;
	FName PendingReturn;
	FName ArrivingWaystone;
	FTimerHandle ArrivalTimeout;

	// Client
	UPROPERTY(Transient) TObjectPtr<UTexture2D> FogTexture;
	TArray<uint8> SnapshotBuffer;
	bool bFogTextureDirty = false;
	double LastTextureUpdate = 0.0;
	FTimerHandle TextureTimer;
	FTimerHandle StreamingPoll;
	FVector ArrivalLocation = FVector::ZeroVector;
	double ArrivalStart = 0.0;
};
