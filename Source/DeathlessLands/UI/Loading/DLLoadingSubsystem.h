// DeathlessLands - loading screens (ui/loading/LOADING_UMG_SPEC.md §3). R5 completion, group 8; loading_screens pack 8 Dec.
//
// One loading "flow" per wait, one shared progress bar that never goes backwards:
//  - Connecting (Join / Play Online): while the engine has a pending net game, the title card with "Finding the road"
//    fades in over the menu. Detected by polling the world context, so no menu code calls anything.
//  - Map load (join server, Play Solo / Host, enter or leave an instance, return to menu): PreLoadMapWithContext sets up a
//    MoviePlayer loading screen (Slate SDLLoadingScreen, keeps animating while the game thread is blocked). Into the world
//    with no known destination it shows the region this PC's hero last stood in (GameUserSettings.ini), else Hearthmere.
//  - Hold (after a map load into the game world): the same screen stays as a viewport overlay until the local hero is
//    in, World Partition has streamed the cells around them and the bundled PSO cache is compiled (UDLShaderWarmupSubsystem,
//    Precompile mode while held). Then a short settle and a 0.5 s fade. No pop-in, no shader hitch, no frozen bar.
//  - Teleport (Return Spell, waystone, Breach portal, respawn): the local hero jumping further than TeleportScreenMeters
//    shows the destination region's screen until its cells are in. Never shows when the destination is already loaded.
//    BeginSoftWait(Destination) still forces it from code.
// Picks the screen from DT_WorldRegions bounds -> DT_LoadingScreens.WorldRegion, the tip from DT_LoadingTips (region 3x,
// Any 1x, x Weight, MinLevel <= hero level, no repeat of the last 20). All player text goes through DLLoc on the game thread.
// Never runs on a dedicated server, under -nullrhi, or in a commandlet. Automatic screens are off in the editor (PIE).
// Console: DL.Loading.Preview [x_m y_m] [seconds], DL.Loading.State.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "Engine/TimerHandle.h"
#include "UI/Loading/SDLLoadingScreen.h"
#include "DLLoadingSubsystem.generated.h"

class UTexture2D;
class UWorld;
class SWidget;
class APawn;
class APlayerController;
struct FWorldContext;
struct FStreamableHandle;
struct FDLLoadingScreenRow;

UENUM()
enum class EDLLoadingPhase : uint8
{
	None,
	Connecting,
	MapLoad,
	Hold,
	Teleport,
	FadeOut
};

UCLASS()
class DEATHLESSLANDS_API UDLLoadingSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UDLLoadingSubsystem* Get(const UObject* WorldContext);

	/** Where the next hard travel lands (world position, cm). Cleared after the next map load. */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Loading")
	void SetNextDestination(FVector WorldLocation);

	/** Next hard travel goes into an instance (dungeon, raid, Breach interior): LS_BR with this name and "CROSSING INTO". */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Loading")
	void SetNextInstance(FText InstanceName);

	/** The hero's level, for the tip MinLevel filter (the HUD / hero code may set it; default 1). */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Loading")
	void SetHeroLevel(int32 Level) { HeroLevel = FMath::Max(1, Level); }

	/** Soft wait on this client: shows the loading overlay for Destination until its cells are streamed, EndSoftWait,
	 *  or MaxSeconds (0 = SoftWaitMaxSeconds). */
	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Loading")
	void BeginSoftWait(FVector Destination, float MaxSeconds = 0.f);

	UFUNCTION(BlueprintCallable, Category = "DeathlessLands|Loading")
	void EndSoftWait();

	UFUNCTION(BlueprintPure, Category = "DeathlessLands|Loading")
	bool IsShowingLoadingScreen() const { return Phase != EDLLoadingPhase::None; }

	/** DT_LoadingScreens row name for a world position (cm); NAME_None when no region contains it. */
	FName ResolveScreenRow(const FVector& WorldLocation) const;

	/** A weighted tip for a region code (HM, GV ...); fills OutKind. Empty when no tips table. */
	FText PickTip(FName RegionCode, FText& OutKind);

	/** One line for DL.Loading.State. */
	FString DescribeState() const;

private:
	void HandlePreLoadMap(const FWorldContext& WorldContext, const FString& MapName);
	void HandlePostLoadMap(UWorld* LoadedWorld);
	bool TickLoading(float DeltaTime);

	/** Fills OutView (texts translated here, on the game thread) and returns the art path of the row. */
	FSoftObjectPath BuildView(FName ScreenRow, const FText& InstanceName, FDLLoadingScreenView& OutView);
	TSharedRef<SDLLoadingScreen> MakeScreen(UTexture2D* Art, const FDLLoadingScreenView& View);

	void ShowOverlay(EDLLoadingPhase NewPhase, FName ScreenRow, const FText& InstanceName, float StartOpacity, bool bAsyncArt);
	void BeginFadeOut(float Seconds);
	void RemoveOverlay();
	void ReleaseArt();

	void TickConnecting(double Now);
	void TickHoldOrTeleport(double Now);
	void WatchForTeleport(double Now);

	void BlockInput(APlayerController* PC);
	void UnblockInput();
	void SetShadersHeld(bool bHeld, bool bInGameplay);

	bool IsGameplayWorld(const UWorld* World) const;
	static bool IsStreamedAround(UWorld* World, APlayerController* PC);
	float LearnedLoadSeconds(const FString& MapName) const;
	void RememberRegion(FName ScreenRow);
	FName RememberedRegion() const;
	void LearnLoadSeconds(const FString& MapName, float Seconds);

	FDelegateHandle PreLoadHandle;
	FDelegateHandle PostLoadHandle;
	FDelegateHandle EnginePreExitHandle;   // quit: hide the window before the viewport is torn down
	FDelegateHandle PreExitHandle;
	FTSTicker::FDelegateHandle TickHandle;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> CurrentArt;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> BarCap;

	TSharedPtr<SDLLoadingScreen> Overlay;
	TSharedPtr<FDLLoadingProgress> Progress;
	TSharedPtr<FStreamableHandle> ArtHandle;
	FDLLoadingScreenView LastView;
	FTimerHandle SoftTimer;   // kept for ABI with older callers; the ticker does the timing now

	EDLLoadingPhase Phase = EDLLoadingPhase::None;
	double PhaseStart = 0.0;
	double ReadySince = 0.0;
	double ForcedUntil = 0.0;      // BeginSoftWait: hold at least until this time / at most MaxSeconds
	float PhaseMaxSeconds = 0.f;
	int32 PhaseFrames = 0;
	int32 PeakPending = 0;
	bool bForcedSoftWait = false;
	bool bShadersHeld = false;
	bool bGameplayLoad = false;

	FString LoadingMap;
	double LoadStartSeconds = 0.0;

	TWeakObjectPtr<APlayerController> InputBlockedPC;
	TWeakObjectPtr<APawn> LastPawn;
	TWeakObjectPtr<UWorld> LastWorld;
	FVector LastPawnLocation = FVector::ZeroVector;
	bool bHaveLastLocation = false;

	TOptional<FVector> NextDestination;
	FText NextInstance;
	int32 HeroLevel = 1;
	TArray<FName> RecentTips;   // ring of the last 20 tips shown
};
