// Runtime navmesh for the 16x16 km World Partition map (navmesh pack, 6 Dec 2026). Server / single player only.
//
// The navmesh is never baked. DefaultEngine.ini puts Recast in "only around invokers" + Dynamic mode, and this
// subsystem:
//  - gives every player-controlled pawn a UNavigationInvokerComponent (radius from UDLNavSettings, ~200 m), so enemies,
//    raids and townsfolk near any hero have a navmesh and nobody pays for the rest of the world;
//  - sets the nav area of the Water plugin's bodies (river bed = DL Water, lakes/ocean = no navmesh);
//  - adds nav modifiers to actors tagged DLNav:Water / DLNav:Hazard / DLNav:Steep / DLNav:Block (placed or streamed in);
//  - warns once at begin play when the map has no NavMeshBoundsVolume or a nav data actor overrides the ini;
//  - runs the nav self test (DL.Nav.SelfTest, or -DLNavSelfTest[=Sites] [-DLNavSelfTestQuit] on the command line):
//    visits clusters of DLSpawn points with an ADLNavProbe and writes Saved/DLNav/SelfTest_<time>.csv.
// Console: DL.Nav.Report, DL.Nav.SelfTest [Sites] [Quit 0/1], DL.Nav.SelfTestStop.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "DLNavigationSubsystem.generated.h"

class ADLNavProbe;
class APawn;
class ULevel;
class ARecastNavMesh;
class UNavigationSystemV1;

UCLASS()
class DEATHLESSLANDS_API UDLNavigationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLNavigationSubsystem* Get(const UObject* WorldContext);

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableWhenPaused() const override { return false; }

	/** One-line state: invokers, tiles, memory, pending builds, bounds. */
	FString BuildReport() const;

	/** Starts the self test over up to MaxSites clusters of spawn points. Returns false when it cannot run here. */
	bool StartSelfTest(int32 MaxSites, bool bQuitWhenDone);
	void StopSelfTest(const TCHAR* Why);
	bool IsSelfTestRunning() const { return Test.bRunning; }

private:
	struct FTestPoint
	{
		FVector Location = FVector::ZeroVector;
		FName Id;
		FName Kind;
		FName Region;
	};

	struct FTestSite
	{
		FVector Center = FVector::ZeroVector;
		FName Region;
		TArray<int32> Points;	// indexes into FSelfTest::AllPoints
	};

	struct FSelfTest
	{
		bool bRunning = false;
		bool bQuit = false;
		TArray<FTestPoint> AllPoints;
		TArray<FTestSite> Sites;
		int32 SiteIndex = -1;
		double SiteStart = 0.0;
		double QuietSince = -1.0;
		TArray<FString> Rows;
		int32 Points = 0, OnNav = 0, PathOK = 0, PathPartial = 0, PathFail = 0, Timeouts = 0;
		double BuildSecondsSum = 0.0;
		double BuildSecondsMax = 0.0;
		int32 MaxTiles = 0;
		int32 LastTiles = -1;
		int32 MaxTilesThisSite = 0;
		uint32 MaxNavMemBytes = 0;
		TWeakObjectPtr<ADLNavProbe> Probe;
	};

	bool HasAuthorityWorld() const;
	UNavigationSystemV1* GetNavSys() const;
	ARecastNavMesh* GetRecast() const;

	void ScanPawns();
	void EnsureInvoker(APawn* Pawn);

	void ConfigureWaterBodies();
	void ApplyTaggedModifiers(AActor* Actor);
	/** Water body type whose bounds hold Location (River/Lake/Ocean) or "-". Self test only (bounds, not exact). */
	FString WaterAt(const FVector& Location) const;
	void HandleActorSpawned(AActor* Actor);
	void HandleLevelAdded(ULevel* Level, UWorld* InWorld);
	void CheckMapSetup();

	void TickSelfTest();
	void BeginSite(int32 Index);
	void MeasureSite();
	void FinishSelfTest();

	float GenRadius_cm = 20000.f;
	float RemovalRadius_cm = 26000.f;
	float PawnScanTimer = 0.f;
	bool bStarted = false;
	bool bMapChecked = false;
	int32 NumInvokersAdded = 0;
	int32 NumWaterBodies = 0;
	int32 NumWaterBodiesSet = 0;
	int32 NumTaggedModifiers = 0;
	bool bAutoSelfTestPending = false;
	double AutoSelfTestAt = 0.0;
	int32 AutoSelfTestSites = 24;
	bool bAutoSelfTestQuit = false;

	TSet<TWeakObjectPtr<APawn>> PawnsWithInvoker;
	FDelegateHandle ActorSpawnedHandle;
	FDelegateHandle LevelAddedHandle;
	FSelfTest Test;
};
