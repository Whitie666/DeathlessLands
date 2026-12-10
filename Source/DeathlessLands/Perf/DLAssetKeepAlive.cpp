// DeathlessLands - PerfP1, see header.

#include "Perf/DLAssetKeepAlive.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLPerf, Log, All);

namespace DLPerfKeepAlivePrivate
{
	static TAutoConsoleVariable<int32> CVarKeepAlive(
		TEXT("dl.Perf.KeepAlive"), 1,
		TEXT("1 = assets loaded by path for enemies (and other PerfP1 call sites) stay in memory for the session, so a respawn never re-loads them on the game thread. 0 = plain StaticLoadObject (rollback)."),
		ECVF_Default);

	static TAutoConsoleVariable<float> CVarKeepAliveIdleSec(
		TEXT("dl.Perf.KeepAliveIdleSec"), 600.f,
		TEXT("perf_p3: a kept path asset that nobody asked for in this many seconds is released (GC frees it when no actor uses it). 0 = keep for the session."),
		ECVF_Default);

	static TAutoConsoleVariable<float> CVarSlowLoadMs(
		TEXT("dl.Perf.SlowLoadMs"), 20.f,
		TEXT("A synchronous load by path that takes longer than this (ms) is logged once with its path."),
		ECVF_Default);

	static FAutoConsoleCommandWithWorld StatsCmd(
		TEXT("DL.Perf.Stats"),
		TEXT("Log the PerfP1 keep-alive counters (kept assets, sync loads, slow loads, misses) and the process memory."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UDLAssetKeepAlive* K = UDLAssetKeepAlive::Get(World))
			{
				K->LogStats();
			}
			else
			{
				UE_LOG(LogDLPerf, Log, TEXT("[DLPerf] no game instance: keep-alive inactive"));
			}
		}));

	static FAutoConsoleCommand MarkCmd(
		TEXT("DL.Perf.Mark"),
		TEXT("DL.Perf.Mark <name>: put a named event into the CSV profiler capture and an Insights bookmark (profiling runs)."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			const FString Name = Args.Num() > 0 ? FString::Join(Args, TEXT("_")) : FString(TEXT("mark"));
			CSV_EVENT_GLOBAL(TEXT("%s"), *Name);	// also writes an Insights bookmark
			UE_LOG(LogDLPerf, Log, TEXT("[DLPerf] mark %s"), *Name);
		}));
}

UDLAssetKeepAlive* UDLAssetKeepAlive::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UDLAssetKeepAlive>() : nullptr;
}

UObject* UDLAssetKeepAlive::LoadCached(const UObject* WorldContext, UClass* Class, const FString& Path)
{
	if (Path.IsEmpty() || !Class)
	{
		return nullptr;
	}
	UDLAssetKeepAlive* Self = DLPerfKeepAlivePrivate::CVarKeepAlive.GetValueOnGameThread() != 0 ? Get(WorldContext) : nullptr;
	if (!Self)
	{
		return StaticLoadObject(Class, nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	return Self->LoadCachedInternal(Class, Path);
}

UObject* UDLAssetKeepAlive::LoadCachedInternal(UClass* Class, const FString& Path)
{
	if (const TObjectPtr<UObject>* Found = Loaded.Find(Path))
	{
		if (UObject* Obj = Found->Get(); Obj && Obj->IsA(Class))
		{
			++NumHits;
			LastUse.Add(Path, FPlatformTime::Seconds());
			return Obj;
		}
	}
	if (Missing.Contains(Path))
	{
		++NumHits;
		return nullptr;
	}
	const double Start = FPlatformTime::Seconds();
	UObject* Obj = StaticLoadObject(Class, nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
	++NumSyncLoads;
	SyncLoadSeconds += Ms / 1000.0;
	if (Ms > DLPerfKeepAlivePrivate::CVarSlowLoadMs.GetValueOnGameThread())
	{
		++NumSlowLoads;
		UE_LOG(LogDLPerf, Log, TEXT("[DLPerf] slow sync load %.1f ms: %s (kept from now on)"), Ms, *Path);
	}
	if (Obj)
	{
		Loaded.Add(Path, Obj);
		LastUse.Add(Path, FPlatformTime::Seconds());
	}
	else
	{
		Missing.Add(Path);
	}
	return Obj;
}

void UDLAssetKeepAlive::Keep(const UObject* WorldContext, UObject* Object)
{
	if (!Object || DLPerfKeepAlivePrivate::CVarKeepAlive.GetValueOnGameThread() == 0)
	{
		return;
	}
	if (UDLAssetKeepAlive* Self = Get(WorldContext))
	{
		Self->Extra.Add(Object);
	}
}

void UDLAssetKeepAlive::LogStats() const
{
	const FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
	UE_LOG(LogDLPerf, Log, TEXT("[DLPerf] keep-alive: %d by path + %d extra kept, %d released idle, %d sync loads (%.2f s total, %d slow), %d cache hits, %d missing paths | process %.0f MB used, %.0f MB peak"),
		Loaded.Num(), Extra.Num(), NumEvicted, NumSyncLoads, SyncLoadSeconds, NumSlowLoads, NumHits, Missing.Num(),
		Mem.UsedPhysical / 1048576.0, Mem.PeakUsedPhysical / 1048576.0);
}

void UDLAssetKeepAlive::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// perf_p3: look for idle entries every 30 s (cheap: a map walk over the looks met so far).
	EvictTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UDLAssetKeepAlive::TickEvict), 30.f);
}

bool UDLAssetKeepAlive::TickEvict(float /*DeltaTime*/)
{
	const float IdleSec = DLPerfKeepAlivePrivate::CVarKeepAliveIdleSec.GetValueOnGameThread();
	if (IdleSec <= 0.f || Loaded.Num() == 0)
	{
		return true;
	}
	const double Now = FPlatformTime::Seconds();
	TArray<FString> Drop;
	for (const TPair<FString, double>& It : LastUse)
	{
		if (Now - It.Value > IdleSec)
		{
			Drop.Add(It.Key);
		}
	}
	for (const FString& Path : Drop)
	{
		LastUse.Remove(Path);
		if (Loaded.Remove(Path) > 0)
		{
			++NumEvicted;
			UE_LOG(LogDLPerf, Verbose, TEXT("[DLPerf] keep-alive released idle %s"), *Path);
		}
	}
	if (Drop.Num() > 0)
	{
		UE_LOG(LogDLPerf, Log, TEXT("[DLPerf] keep-alive released %d idle asset(s) (unused %.0f s); %d kept"), Drop.Num(), IdleSec, Loaded.Num());
	}
	return true;
}

void UDLAssetKeepAlive::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(EvictTicker);
	LogStats();
	LastUse.Reset();
	Loaded.Reset();
	Extra.Reset();
	Missing.Reset();
	Super::Deinitialize();
}
