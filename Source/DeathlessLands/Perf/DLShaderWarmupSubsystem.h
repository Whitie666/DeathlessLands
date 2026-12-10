// DeathlessLands - first-launch shader warm-up (bundled PSO cache + PSO precaching).
// Backlog item "render", prepared 4 Dec 2026 in the cloud (not compiled yet).
// PerfP1 (6 Dec 2026): placed in Source/DeathlessLands/Perf/ by the fix pack (same code as the render kit).
// PerfP1 also adds "RenderCore" to DeathlessLands.Build.cs.
//
// How the game uses it (no widget work is required for it to run):
//  - Boot: r.ShaderPipelineCache.StartupMode=1 already compiles the bundled cache in Fast mode behind the splash movie.
//  - Main menu: WBP_MainMenu shows "Preparing shaders NN %" from GetProgress() while !IsWarmupDone() (main-menu README §2.4).
//    The menu is never blocked.
//  - Play / Host: the loading screen calls SetLoadingScreenUp(true) and stays up while !IsWarmupDone(), so the first
//    world load never compiles in front of the player. Then SetLoadingScreenUp(false) + SetInGameplay(true).
//  - Rollback: console "dl.PSO.HoldLoadingScreen 0" makes IsWarmupDone() always true (nothing waits any more).

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "DLShaderWarmupSubsystem.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLShaderWarmupSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** 0..1 progress of the bundled PSO cache precompile. 1 when there is nothing (left) to compile. */
	UFUNCTION(BlueprintPure, Category = "DL|Shaders")
	float GetProgress() const;

	/** PSOs from the bundled cache still waiting to compile. */
	UFUNCTION(BlueprintPure, Category = "DL|Shaders")
	int32 GetRemaining() const;

	/** True when the loading screen may close: bundled cache done and (optionally) no PSO precache request pending. */
	UFUNCTION(BlueprintPure, Category = "DL|Shaders")
	bool IsWarmupDone() const;

	/** Loading screen up = compile as fast as possible (Precompile mode); down = Fast (menu) or Background (gameplay). */
	UFUNCTION(BlueprintCallable, Category = "DL|Shaders")
	void SetLoadingScreenUp(bool bUp);

	UFUNCTION(BlueprintCallable, Category = "DL|Shaders")
	void SetInGameplay(bool bInGameplay);

private:
	bool TickWarmup(float DeltaTime);
	void ApplyBatchMode();

	FTSTicker::FDelegateHandle TickHandle;
	uint32 PeakRemaining = 0;
	double StartSeconds = 0.0;
	bool bLoggedDone = false;
	bool bLoadingScreenUp = false;
	bool bGameplay = false;
};
