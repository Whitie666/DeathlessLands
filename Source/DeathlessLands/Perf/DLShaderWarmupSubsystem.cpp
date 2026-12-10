// DeathlessLands - see header. Backlog item "render", prepared 4 Dec 2026 (cloud, not compiled yet).
// Engine API used (checked against the engine headers by apply_render.py's name scan before you build):
//   ShaderPipelineCache.h  (module RenderCore): FShaderPipelineCache::NumPrecompilesRemaining(), SetBatchMode(BatchMode)
//   PipelineStateCache.h   (module RHI):        PipelineStateCache::NumActivePrecacheRequests()
//   Containers/Ticker.h    (module Core):       FTSTicker

#include "Perf/DLShaderWarmupSubsystem.h"
#include "ShaderPipelineCache.h"
#include "PipelineStateCache.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Engine/Engine.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLShaders, Log, All);

static TAutoConsoleVariable<int32> CVarDLPSOHold(
	TEXT("dl.PSO.HoldLoadingScreen"), 1,
	TEXT("1 = the loading screen waits until the bundled PSO cache has finished compiling (first launch, new driver). 0 = never wait (rollback)."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarDLPSOWaitPrecache(
	TEXT("dl.PSO.WaitForPrecache"), 1,
	TEXT("1 = the loading screen also waits for PSO precache requests of the level that just loaded (fewer pop-ins). 0 = only the bundled cache."),
	ECVF_Default);

bool UDLShaderWarmupSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Dedicated server is -nullrhi: no shaders to warm.
	return !IsRunningDedicatedServer() && FApp::CanEverRender();
}

void UDLShaderWarmupSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	StartSeconds = FPlatformTime::Seconds();
	PeakRemaining = FShaderPipelineCache::NumPrecompilesRemaining();
	ApplyBatchMode();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UDLShaderWarmupSubsystem::TickWarmup), 0.25f);
	UE_LOG(LogDLShaders, Log, TEXT("[DLShaders] warm-up start: %u bundled PSOs to compile"), PeakRemaining);
}

void UDLShaderWarmupSubsystem::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	TickHandle.Reset();
	Super::Deinitialize();
}

bool UDLShaderWarmupSubsystem::TickWarmup(float /*DeltaTime*/)
{
	const uint32 Remaining = FShaderPipelineCache::NumPrecompilesRemaining();
	PeakRemaining = FMath::Max(PeakRemaining, Remaining);	// the cache may open a moment after we start
	if (Remaining == 0 && PeakRemaining > 0 && !bLoggedDone)
	{
		bLoggedDone = true;
		UE_LOG(LogDLShaders, Log, TEXT("[DLShaders] bundled PSO cache done: %u PSOs in %.1f s"),
			PeakRemaining, FPlatformTime::Seconds() - StartSeconds);
		ApplyBatchMode();
	}
	return true;	// keep ticking (a new driver or a GameVersion bump can start a new batch)
}

float UDLShaderWarmupSubsystem::GetProgress() const
{
	const uint32 Remaining = FShaderPipelineCache::NumPrecompilesRemaining();
	const uint32 Peak = FMath::Max(PeakRemaining, Remaining);
	return Peak == 0 ? 1.f : 1.f - static_cast<float>(Remaining) / static_cast<float>(Peak);
}

int32 UDLShaderWarmupSubsystem::GetRemaining() const
{
	return static_cast<int32>(FShaderPipelineCache::NumPrecompilesRemaining());
}

bool UDLShaderWarmupSubsystem::IsWarmupDone() const
{
	if (CVarDLPSOHold.GetValueOnGameThread() == 0)
	{
		return true;
	}
	if (FShaderPipelineCache::NumPrecompilesRemaining() > 0)
	{
		return false;
	}
	if (CVarDLPSOWaitPrecache.GetValueOnGameThread() != 0 && PipelineStateCache::NumActivePrecacheRequests() > 0)
	{
		return false;
	}
	return true;
}

void UDLShaderWarmupSubsystem::SetLoadingScreenUp(bool bUp)
{
	bLoadingScreenUp = bUp;
	ApplyBatchMode();
}

void UDLShaderWarmupSubsystem::SetInGameplay(bool bInGameplay)
{
	bGameplay = bInGameplay;
	ApplyBatchMode();
}

void UDLShaderWarmupSubsystem::ApplyBatchMode()
{
	// Loading screen up: nothing to keep smooth, compile flat out. Menu: Fast (time-sliced, ~16 ms per frame).
	// Gameplay: Background (one PSO at a time), only reached if the player got in before the cache finished.
	const FShaderPipelineCache::BatchMode Mode =
		bLoadingScreenUp ? FShaderPipelineCache::BatchMode::Precompile :
		bGameplay ? FShaderPipelineCache::BatchMode::Background :
		FShaderPipelineCache::BatchMode::Fast;
	FShaderPipelineCache::SetBatchMode(Mode);
}
