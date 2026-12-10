// DeathlessLands - PerfP1 (profiling thread, 6 Dec 2026, cloud, not compiled yet).
// Session keep-alive for assets that gameplay code loads synchronously by path.
//
// Why: Whitie's 5 Dec play log shows the FlushAsyncLoading counter at ~13,900 after 16 minutes and ~100 frames over
// 100 ms. Enemies load their Paragon/creature look (mesh + 5-8 anims) with StaticLoadObject when they spawn. Once the
// last enemy of a look dies, GC drops those assets, and the next respawn (about a minute later) loads them from disk
// again on the game thread. LoadCached() keeps every asset it loaded for the rest of the session (bounded: the set of
// looks met so far) and remembers paths that do not exist, so a missing pack is not probed on every spawn either.
//
// Console:
//   dl.Perf.KeepAlive 0|1   1 (default) = keep what LoadCached/Keep loaded; 0 = plain StaticLoadObject (rollback).
//   dl.Perf.KeepAliveIdleSec perf_p3: a path asset nobody asked for in this many seconds is let go (default 600; 0 =
//                           keep for the session). Enemies respawn about every minute, so a look in use is never
//                           dropped; a boss met once (a Paragon hero mesh is 100-140 MB in the editor) is freed again.
//   DL.Perf.Stats           log kept assets, sync loads, slow loads, misses and process memory.
//   DL.Perf.Mark <name>     put a named event into the CSV profiler capture and the Insights trace (profiling runs).

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "DLAssetKeepAlive.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLAssetKeepAlive : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** Find or load (sync) Path as Class and keep it for the session. Falls back to StaticLoadObject without a game instance. */
	static UObject* LoadCached(const UObject* WorldContext, UClass* Class, const FString& Path);

	/** Keep an already loaded object (a Blueprint class, a StateTree) alive for the session. Null-safe. */
	static void Keep(const UObject* WorldContext, UObject* Object);

	static UDLAssetKeepAlive* Get(const UObject* WorldContext);

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void LogStats() const;

private:
	UObject* LoadCachedInternal(UClass* Class, const FString& Path);
	bool TickEvict(float DeltaTime);

	/** perf_p3: path -> last time (FPlatformTime::Seconds) LoadCached asked for it. */
	TMap<FString, double> LastUse;
	FTSTicker::FDelegateHandle EvictTicker;
	int32 NumEvicted = 0;

	/** Path -> loaded asset. UPROPERTY so GC sees the references. */
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UObject>> Loaded;

	UPROPERTY(Transient)
	TSet<TObjectPtr<UObject>> Extra;

	TSet<FString> Missing;
	int32 NumSyncLoads = 0;
	int32 NumSlowLoads = 0;
	int32 NumHits = 0;
	double SyncLoadSeconds = 0.0;
};
