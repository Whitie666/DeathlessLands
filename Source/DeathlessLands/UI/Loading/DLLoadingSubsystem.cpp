#include "UI/Loading/DLLoadingSubsystem.h"
#include "Localization/DLLoc.h"   // localization_sk

#include "UI/Loading/DLLoadingTypes.h"
#include "UI/Loading/SDLLoadingScreen.h"
#include "Perf/DLShaderWarmupSubsystem.h"
#include "World/WorldTypes.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "DeathlessLands.h"

#include "MoviePlayer.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/DataTable.h"
#include "Engine/PendingNetGame.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Widgets/SWindow.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "RHI.h"
#include "TimerManager.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "DLLoading"

namespace DLLoadingSubsystemPrivate
{
	static constexpr int32 RecentTipCount = 20;
	static constexpr int32 TipsPerScreen = 6;
	static const TCHAR* LearnSection = TEXT("DeathlessLands.Loading");

	// Bar stages (spec §5 "Progress"): connecting 0-15, map load 15-45 (eased by time, learned per map), hero 45-60,
	// streaming 60-85, shaders + settle 85-100. Teleport: streaming 0-90, settle 90-100.
	static constexpr float StageConnect = 0.15f;
	static constexpr float StageMapEnd = 0.45f;
	static constexpr float StageHero = 0.60f;
	static constexpr float StageStream = 0.85f;

	static bool CanShowAnything()
	{
		return FApp::CanEverRender() && !GUsingNullRHI && !IsRunningCommandlet() && !IsRunningDedicatedServer();
	}

	/** The first local player's hero level in World (0 when there is no hero yet), for the tip MinLevel filter. */
	static int32 DLLoadingSubsystem_LocalHeroLevel(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		const UDLWorldDirectorSubsystem* WD = World ? World->GetSubsystem<UDLWorldDirectorSubsystem>() : nullptr;
		return (Pawn && WD) ? WD->GetHeroLevel(Pawn) : 0;
	}

	static const UDataTable* ScreensTable()
	{
		return UDLFrontEndSettings::Get()->LoadingScreensTable.LoadSynchronous();
	}

	/** "/Game/World/L_DeathlessLands.L_DeathlessLands" or "L_DeathlessLands" -> "L_DeathlessLands". */
	static FString ShortMapName(const FString& Map)
	{
		FString Name = FPackageName::GetShortName(FPackageName::ObjectPathToPackageName(Map));
		Name.RemoveFromStart(TEXT("UEDPIE_0_"));
		return Name;
	}

	/** The front-end (menu) map: Project Settings > Maps & Modes > Game Default Map. */
	static FString MenuMapShortName()
	{
		static FString Cached;
		if (Cached.IsEmpty())
		{
			FString Path;
			GConfig->GetString(TEXT("/Script/EngineSettings.GameMapsSettings"), TEXT("GameDefaultMap"), Path, GEngineIni);
			Cached = ShortMapName(Path.IsEmpty() ? FString(TEXT("Template_Default")) : Path);
		}
		return Cached;
	}

	/** Translated now, on the game thread (DLLoc returns the input on any other thread). */
	static FText Tr(const FText& Text) { return DLLoc::T(Text); }

	/** Quitting: hide the game window at once. Shutdown removes the viewport widgets (menu, backdrop, HUD) before the
	 *  window closes, and the frames in between showed the bare Template_Default menu map (Whitie 8 Dec). */
	static void HideGameWindowForQuit()
	{
		static bool bDone = false;
		if (bDone || GIsEditor || !GEngine || !GEngine->GameViewport)
		{
			return;
		}
		bDone = true;
		if (TSharedPtr<SWindow> Window = GEngine->GameViewport->GetWindow())
		{
			Window->HideWindow();
		}
	}

	/** Tags are FString data: look up "[Loading tag] X" first so short words (Core, Cold) get the loading-screen meaning. */
	static FText TagText(const FString& Tag)
	{
		const FString Key = FString(TEXT("[Loading tag] ")) + Tag;
		const FString Hit = DLLoc::S(Key);
		return FText::FromString((Hit != Key ? Hit : DLLoc::S(Tag)).ToUpper());
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Lifetime

bool UDLLoadingSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UDLLoadingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (!DLLoadingSubsystemPrivate::CanShowAnything())
	{
		return;
	}
	PreLoadHandle = FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this, &UDLLoadingSubsystem::HandlePreLoadMap);
	PostLoadHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UDLLoadingSubsystem::HandlePostLoadMap);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UDLLoadingSubsystem::TickLoading), 0.f);
	Progress = MakeShared<FDLLoadingProgress>();
	// Both fire on the game thread before the game instance shuts down (OnEnginePreExit first).
	EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddStatic(&DLLoadingSubsystemPrivate::HideGameWindowForQuit);
	PreExitHandle = FCoreDelegates::OnPreExit.AddStatic(&DLLoadingSubsystemPrivate::HideGameWindowForQuit);
}

void UDLLoadingSubsystem::Deinitialize()
{
	if (IsEngineExitRequested())
	{
		DLLoadingSubsystemPrivate::HideGameWindowForQuit();   // last chance, before RemoveOverlay below
	}
	FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
	FCoreDelegates::OnPreExit.Remove(PreExitHandle);
	FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadHandle);
	if (TickHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
		TickHandle.Reset();
	}
	RemoveOverlay();
	UnblockInput();
	Phase = EDLLoadingPhase::None;
	CurrentArt = nullptr;
	BarCap = nullptr;
	Super::Deinitialize();
}

UDLLoadingSubsystem* UDLLoadingSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UDLLoadingSubsystem>() : nullptr;
}

void UDLLoadingSubsystem::SetNextDestination(FVector WorldLocation)
{
	NextDestination = WorldLocation;
	NextInstance = FText::GetEmpty();
}

void UDLLoadingSubsystem::SetNextInstance(FText InstanceName)
{
	NextInstance = InstanceName.IsEmpty() ? LOCTEXT("Instance", "The Breach") : InstanceName;
	NextDestination.Reset();
}

// ---------------------------------------------------------------------------------------------------------------------
// Data

FName UDLLoadingSubsystem::ResolveScreenRow(const FVector& WorldLocation) const
{
	const UDataTable* Screens = DLLoadingSubsystemPrivate::ScreensTable();
	const UDataTable* Regions = UDLCoreSystemsSettings::Get()->WorldRegionsTable.LoadSynchronous();
	if (!Screens || !Regions || Regions->GetRowStruct() != FWorldRegionsRow::StaticStruct())
	{
		return NAME_None;
	}
	// DT_WorldRegions bounds are metres. The smallest region that contains the point wins (Hearthmere inside Greenvale).
	const double Xm = WorldLocation.X / 100.0;
	const double Ym = WorldLocation.Y / 100.0;
	FName BestRegion;
	double BestArea = TNumericLimits<double>::Max();
	Regions->ForeachRow<FWorldRegionsRow>(TEXT("DLLoading"), [&](const FName& Key, const FWorldRegionsRow& R)
	{
		if (R.XMax <= R.XMin || R.YMax <= R.YMin || Xm < R.XMin || Xm > R.XMax || Ym < R.YMin || Ym > R.YMax)
		{
			return;
		}
		const double Area = double(R.XMax - R.XMin) * double(R.YMax - R.YMin);
		if (Area < BestArea)
		{
			BestArea = Area;
			BestRegion = Key;
		}
	});
	if (BestRegion.IsNone())
	{
		return NAME_None;
	}
	FName Found;
	Screens->ForeachRow<FDLLoadingScreenRow>(TEXT("DLLoading"), [&](const FName& Key, const FDLLoadingScreenRow& Row)
	{
		if (Found.IsNone() && Row.WorldRegion == BestRegion)
		{
			Found = Key;
		}
	});
	return Found;
}

FText UDLLoadingSubsystem::PickTip(FName RegionCode, FText& OutKind)
{
	OutKind = FText::GetEmpty();
	const UDataTable* Tips = UDLFrontEndSettings::Get()->LoadingTipsTable.LoadSynchronous();
	if (!Tips || Tips->GetRowStruct() != FDLLoadingTipRow::StaticStruct())
	{
		return FText::GetEmpty();
	}
	static const FName AnyName(TEXT("Any"));
	TArray<TPair<FName, float>> Pool;
	float Total = 0.f;
	for (int32 Pass = 0; Pass < 2 && Pool.Num() == 0; ++Pass)
	{
		// Pass 0 skips recently shown tips; pass 1 allows them again when the pool ran dry.
		Tips->ForeachRow<FDLLoadingTipRow>(TEXT("DLLoading"), [&](const FName& Key, const FDLLoadingTipRow& Row)
		{
			if (Row.MinLevel > HeroLevel || Row.Text.IsEmpty() || (Pass == 0 && RecentTips.Contains(Key)))
			{
				return;
			}
			const bool bRegion = !RegionCode.IsNone() && Row.Region == RegionCode;
			if (!bRegion && Row.Region != AnyName)
			{
				return;
			}
			const float W = (bRegion ? 3.f : 1.f) * FMath::Max(0.01f, Row.Weight);
			Pool.Emplace(Key, W);
			Total += W;
		});
	}
	if (Pool.Num() == 0)
	{
		return FText::GetEmpty();
	}
	float Pick = FMath::FRand() * Total;
	FName Chosen = Pool.Last().Key;
	for (const TPair<FName, float>& P : Pool)
	{
		if (Pick < P.Value)
		{
			Chosen = P.Key;
			break;
		}
		Pick -= P.Value;
	}
	RecentTips.Add(Chosen);
	while (RecentTips.Num() > DLLoadingSubsystemPrivate::RecentTipCount)
	{
		RecentTips.RemoveAt(0);
	}
	const FDLLoadingTipRow* Row = Tips->FindRow<FDLLoadingTipRow>(Chosen, TEXT("DLLoading"), false);
	if (!Row)
	{
		return FText::GetEmpty();
	}
	OutKind = DLLoc::T(Row->Kind.ToString().ToUpper());   // localization_sk
	return DLLoc::T(Row->Text);                            // loading_screens: table FText may not be in Game.locres yet
}

FSoftObjectPath UDLLoadingSubsystem::BuildView(FName ScreenRow, const FText& InstanceName, FDLLoadingScreenView& View)
{
	using namespace DLLoadingSubsystemPrivate;
	const UDLFrontEndSettings* S = UDLFrontEndSettings::Get();
	const UDataTable* Screens = ScreensTable();
	const FDLLoadingScreenRow* Row = (Screens && !ScreenRow.IsNone()) ? Screens->FindRow<FDLLoadingScreenRow>(ScreenRow, TEXT("DLLoading"), false) : nullptr;

	View = FDLLoadingScreenView();
	View.TipSeconds = S->TipSeconds;
	View.Status = Tr(LOCTEXT("Status", "Finding the road"));
	View.Footer = Tr(LOCTEXT("Footer", "DEATHLESS LANDS  ·  WHITIE GAMES"));
	View.NextTipHint = Tr(LOCTEXT("NextTip", "SPACE  next tip"));
	View.PercentSuffix = DLLoc::CurrentLanguage() == TEXT("sk") ? TEXT(" %") : TEXT("%");

	FSoftObjectPath ArtPath;
	FName TipRegion;
	if (Row)
	{
		ArtPath = Row->Texture.ToSoftObjectPath();
		TipRegion = Row->RegionCode;
		View.Accent = Row->GetAccent();
		const bool bInstance = !InstanceName.IsEmpty();
		View.Entering = bInstance ? Tr(LOCTEXT("Crossing", "CROSSING INTO")) : Tr(LOCTEXT("Entering", "ENTERING"));
		View.Region = bInstance ? Tr(InstanceName) : Row->DisplayName;   // place names stay English (Whitie 6 Dec)
		View.Epigraph = Tr(Row->Epigraph);
		if (!Row->Town.IsEmpty() && !bInstance)
		{
			View.Chips.Add(FText::FromString(Row->Town.ToString().ToUpper()));
		}
		if (Row->LevelMin > 0 && Row->LevelMax > 0)
		{
			View.LevelChipIndex = View.Chips.Num();
			View.Chips.Add(Tr(FText::Format(LOCTEXT("Levels", "LEVELS {0}–{1}"), Row->LevelMin, Row->LevelMax)));
		}
		TArray<FString> TagList;
		Row->Tags.ParseIntoArray(TagList, TEXT("|"), true);
		for (int32 i = 0; i < TagList.Num() && i < 2; ++i)
		{
			View.Chips.Add(TagText(TagList[i].TrimStartAndEnd()));   // localization_sk
		}
	}
	if (ArtPath.IsNull())
	{
		ArtPath = S->TitleCardTexture.ToSoftObjectPath();   // destination unknown: title card, no header (spec §3 rule 3)
	}

	for (int32 i = 0; i < TipsPerScreen; ++i)
	{
		FText Kind;
		const FText Tip = PickTip(TipRegion, Kind);
		if (Tip.IsEmpty())
		{
			break;
		}
		View.Tips.Add(Tip);
		View.TipKinds.Add(Kind);
	}
	return ArtPath;
}

TSharedRef<SDLLoadingScreen> UDLLoadingSubsystem::MakeScreen(UTexture2D* Art, const FDLLoadingScreenView& View)
{
	if (!BarCap)
	{
		BarCap = UDLFrontEndSettings::Get()->BarCapTexture.LoadSynchronous();   // 28 KB, once
	}
	if (!Progress.IsValid())
	{
		Progress = MakeShared<FDLLoadingProgress>();
	}
	return SNew(SDLLoadingScreen).Art(Art).BarCap(BarCap).View(View).Progress(Progress);
}

// ---------------------------------------------------------------------------------------------------------------------
// Map load (MoviePlayer)

void UDLLoadingSubsystem::HandlePreLoadMap(const FWorldContext& WorldContext, const FString& MapName)
{
	using namespace DLLoadingSubsystemPrivate;
	if (WorldContext.OwningGameInstance != GetGameInstance() || GIsEditor || !UDLFrontEndSettings::Get()->bShowLoadingScreen)
	{
		return;
	}
	// Whatever overlay was up (connecting, a teleport) goes: LoadMap clears the viewport anyway.
	const bool bFromConnecting = Phase == EDLLoadingPhase::Connecting;
	RemoveOverlay();
	UnblockInput();
	Phase = EDLLoadingPhase::None;

	if (!IsMoviePlayerEnabled() || !GetMoviePlayer() || GetMoviePlayer()->IsMovieCurrentlyPlaying())
	{
		return;   // startup movie still playing (first map), or no movie player in this build
	}
	if (HeroLevel <= 1)
	{
		// Nobody called SetHeroLevel: read it from the hero of the world we are leaving.
		HeroLevel = FMath::Max(HeroLevel, DLLoadingSubsystem_LocalHeroLevel(WorldContext.World()));
	}

	// Leaving the world with a hero: remember where they stood, so the next Play / Join shows that region.
	if (IsGameplayWorld(WorldContext.World()))
	{
		if (APlayerController* OldPC = WorldContext.World()->GetFirstPlayerController())
		{
			if (const APawn* OldPawn = OldPC->GetPawn())
			{
				RememberRegion(ResolveScreenRow(OldPawn->GetActorLocation()));
			}
		}
	}

	const UDLFrontEndSettings* S = UDLFrontEndSettings::Get();
	LoadingMap = ShortMapName(MapName);
	bGameplayLoad = !LoadingMap.Equals(MenuMapShortName(), ESearchCase::IgnoreCase);

	FName ScreenRow;
	if (!NextInstance.IsEmpty())
	{
		ScreenRow = TEXT("LS_BR");
	}
	else if (NextDestination.IsSet())
	{
		ScreenRow = ResolveScreenRow(NextDestination.GetValue());
	}
	else if (bGameplayLoad)
	{
		// Play Solo / Host / Join: the server decides where the hero appears, so guess: where this PC's hero last stood,
		// else Hearthmere (every new hero starts there). Back to the menu: title card with tips only (spec §3 rule 3).
		ScreenRow = RememberedRegion();
	}
	const bool bHold = S->bHoldUntilWorldReady && bGameplayLoad;

	// One bar for the whole flow: carry on from "connecting", else start fresh. Eases by time while the game thread is
	// blocked, toward the end of the map-load stage, at the speed this map took last time on this PC.
	if (!bFromConnecting || !Progress.IsValid())
	{
		Progress = MakeShared<FDLLoadingProgress>();
	}
	const float From = FMath::Max(Progress->Shown.load(), bFromConnecting ? StageConnect : 0.f);
	Progress->Ease(From, bHold ? StageMapEnd : 0.95f, LearnedLoadSeconds(LoadingMap));

	FDLLoadingScreenView View;
	const FSoftObjectPath ArtPath = BuildView(ScreenRow, NextInstance, View);
	View.StartOpacity = 1.f;
	CurrentArt = Cast<UTexture2D>(ArtPath.TryLoad());   // the game thread is about to block on the map anyway
	LastView = View;
	LastView.NextTipHint = FText::GetEmpty();   // the overlay after the load never takes keyboard focus

	FLoadingScreenAttributes Attr;
	Attr.WidgetLoadingScreen = MakeScreen(CurrentArt, View);
	Attr.bAutoCompleteWhenLoadingCompletes = true;
	Attr.bMoviesAreSkippable = false;
	Attr.bWaitForManualStop = false;
	// With the hold overlay the waiting happens after the load without blocking the game thread (streaming keeps going).
	Attr.MinimumLoadingScreenDisplayTime = bHold ? 0.f : S->MinimumDisplaySeconds;
	GetMoviePlayer()->SetupLoadingScreen(Attr);
	Phase = EDLLoadingPhase::MapLoad;
	PhaseStart = LoadStartSeconds = FPlatformTime::Seconds();
	SetShadersHeld(true, false);
	UE_LOG(LogDeathless, Log, TEXT("[DLLoading] loading screen for %s (screen %s, hold %d)"), *MapName, *ScreenRow.ToString(), bHold ? 1 : 0);

	NextDestination.Reset();
	NextInstance = FText::GetEmpty();
}

void UDLLoadingSubsystem::HandlePostLoadMap(UWorld* LoadedWorld)
{
	using namespace DLLoadingSubsystemPrivate;
	if (Phase != EDLLoadingPhase::MapLoad)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	LearnLoadSeconds(LoadingMap, static_cast<float>(Now - LoadStartSeconds));

	const UDLFrontEndSettings* S = UDLFrontEndSettings::Get();
	if (S->bHoldUntilWorldReady && bGameplayLoad && LoadedWorld && LoadedWorld->IsGameWorld() && GEngine && GEngine->GameViewport)
	{
		// Same screen, same tips, same bar: the overlay is in the viewport before the next frame is drawn, so the
		// player goes from the MoviePlayer widget to the overlay without seeing the half-loaded world in between.
		Progress->SetTarget(FMath::Max(Progress->Shown.load(), StageMapEnd));
		LastView.StartLife = static_cast<float>(Now - LoadStartSeconds);
		Overlay = MakeScreen(CurrentArt, LastView);
		GEngine->GameViewport->AddViewportWidgetContent(Overlay.ToSharedRef(), 9000);
		Phase = EDLLoadingPhase::Hold;
		PhaseStart = Now;
		PhaseFrames = 0;
		ReadySince = 0.0;
		PeakPending = 0;
		PhaseMaxSeconds = S->MaxHoldSeconds;
		bForcedSoftWait = false;
		return;
	}

	Phase = EDLLoadingPhase::None;
	SetShadersHeld(false, bGameplayLoad);
	// The movie player may still be showing the widget for its minimum time; drop the art a moment later.
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &UDLLoadingSubsystem::ReleaseArt));
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Overlays (connecting, hold, teleport, soft wait)

void UDLLoadingSubsystem::ShowOverlay(EDLLoadingPhase NewPhase, FName ScreenRow, const FText& InstanceName, float StartOpacity, bool bAsyncArt)
{
	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	RemoveOverlay();
	FDLLoadingScreenView View;
	const FSoftObjectPath ArtPath = BuildView(ScreenRow, InstanceName, View);
	View.StartOpacity = StartOpacity;
	View.NextTipHint = FText::GetEmpty();
	LastView = View;

	UTexture2D* Art = Cast<UTexture2D>(ArtPath.ResolveObject());
	if (!Art && !ArtPath.IsNull())
	{
		if (bAsyncArt)
		{
			// No hitch in gameplay: the screen fades in on the plain night colour, the painting joins when it is loaded.
			TWeakObjectPtr<UDLLoadingSubsystem> WeakThis(this);
			ArtHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(ArtPath, FStreamableDelegate::CreateLambda([WeakThis, ArtPath]()
			{
				UDLLoadingSubsystem* Self = WeakThis.Get();
				UTexture2D* Loaded = Cast<UTexture2D>(ArtPath.ResolveObject());
				if (Self && Loaded && Self->Overlay.IsValid())
				{
					Self->CurrentArt = Loaded;
					Self->Overlay->SetArt(Loaded);
				}
			}));
		}
		else
		{
			Art = Cast<UTexture2D>(ArtPath.TryLoad());
		}
	}
	CurrentArt = Art;
	Overlay = MakeScreen(Art, View);
	if (StartOpacity < 1.f)
	{
		// Teleports wait a few frames before fading in: if the destination turns out to be loaded already, nothing shows.
		Overlay->SetFadeTarget(NewPhase == EDLLoadingPhase::Teleport ? 0.f : 1.f, 0.25f);
	}
	GEngine->GameViewport->AddViewportWidgetContent(Overlay.ToSharedRef(), 9000);
	Phase = NewPhase;
	PhaseStart = FPlatformTime::Seconds();
	PhaseFrames = 0;
	ReadySince = 0.0;
	PeakPending = 0;
}

void UDLLoadingSubsystem::BeginFadeOut(float Seconds)
{
	UnblockInput();
	if (Phase == EDLLoadingPhase::Hold)
	{
		SetShadersHeld(false, true);
	}
	if (Overlay.IsValid())
	{
		Overlay->SetFadeTarget(0.f, Seconds);
		Phase = EDLLoadingPhase::FadeOut;
		PhaseStart = FPlatformTime::Seconds();
	}
	else
	{
		Phase = EDLLoadingPhase::None;
		ReleaseArt();
	}
}

void UDLLoadingSubsystem::RemoveOverlay()
{
	if (Overlay.IsValid())
	{
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(Overlay.ToSharedRef());
		}
		Overlay.Reset();
	}
	if (ArtHandle.IsValid())
	{
		ArtHandle->CancelHandle();
		ArtHandle.Reset();
	}
}

void UDLLoadingSubsystem::ReleaseArt()
{
	if (Phase == EDLLoadingPhase::None && !Overlay.IsValid())
	{
		CurrentArt = nullptr;   // one loading art texture in memory at a time (spec §7)
	}
}

void UDLLoadingSubsystem::BeginSoftWait(FVector Destination, float MaxSeconds)
{
	if (!DLLoadingSubsystemPrivate::CanShowAnything() || !UDLFrontEndSettings::Get()->bShowLoadingScreen || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	if (const int32 Level = DLLoadingSubsystemPrivate::DLLoadingSubsystem_LocalHeroLevel(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr))
	{
		HeroLevel = FMath::Max(1, Level);
	}
	UnblockInput();
	Progress = MakeShared<FDLLoadingProgress>();
	ShowOverlay(EDLLoadingPhase::Teleport, ResolveScreenRow(Destination), FText::GetEmpty(), 0.f, true);
	bForcedSoftWait = true;
	PhaseMaxSeconds = MaxSeconds > 0.f ? MaxSeconds : UDLFrontEndSettings::Get()->SoftWaitMaxSeconds;
	// Old contract: stays until EndSoftWait or MaxSeconds (DL.Loading.Preview relies on it).
	ForcedUntil = PhaseStart + static_cast<double>(PhaseMaxSeconds);
	if (Overlay.IsValid())
	{
		Overlay->SetFadeTarget(1.f, 0.25f);
	}
}

void UDLLoadingSubsystem::EndSoftWait()
{
	if (Phase == EDLLoadingPhase::Teleport || Phase == EDLLoadingPhase::Hold || Phase == EDLLoadingPhase::Connecting)
	{
		BeginFadeOut(0.35f);
	}
}

// ---------------------------------------------------------------------------------------------------------------------
// Ticker (game thread, every frame)

bool UDLLoadingSubsystem::TickLoading(float DeltaTime)
{
	const double Now = FPlatformTime::Seconds();
	switch (Phase)
	{
	case EDLLoadingPhase::None:
		if (!GIsEditor)
		{
			TickConnecting(Now);
			if (Phase == EDLLoadingPhase::None)
			{
				WatchForTeleport(Now);
			}
		}
		break;
	case EDLLoadingPhase::Connecting:
		TickConnecting(Now);
		break;
	case EDLLoadingPhase::Hold:
	case EDLLoadingPhase::Teleport:
		TickHoldOrTeleport(Now);
		break;
	case EDLLoadingPhase::FadeOut:
		if (!Overlay.IsValid() || Overlay->IsFadedOut() || Now - PhaseStart > 30.0)
		{
			RemoveOverlay();
			Phase = EDLLoadingPhase::None;
			ReleaseArt();
		}
		break;
	default:
		break;   // MapLoad: the game thread is inside LoadMap; nothing ticks here
	}
	return true;
}

void UDLLoadingSubsystem::TickConnecting(double Now)
{
	using namespace DLLoadingSubsystemPrivate;
	UGameInstance* GI = GetGameInstance();
	const FWorldContext* Ctx = GI ? GI->GetWorldContext() : nullptr;
	const bool bPending = Ctx && Ctx->PendingNetGame != nullptr;

	if (Phase == EDLLoadingPhase::None)
	{
		if (bPending && UDLFrontEndSettings::Get()->bShowWhileConnecting && UDLFrontEndSettings::Get()->bShowLoadingScreen)
		{
			Progress = MakeShared<FDLLoadingProgress>();
			Progress->Ease(0.f, StageConnect, 4.f);
			ShowOverlay(EDLLoadingPhase::Connecting, NAME_None, FText::GetEmpty(), 0.f, true);
			if (Overlay.IsValid())
			{
				Overlay->SetStatus(Tr(LOCTEXT("Connecting", "Reaching the server")));
			}
		}
		return;
	}
	// Connecting: a successful connection ends in PreLoadMap (which takes over). No pending game and no load = it failed.
	if (!bPending || Now - PhaseStart > 60.0)
	{
		BeginFadeOut(0.25f);
	}
}

bool UDLLoadingSubsystem::IsStreamedAround(UWorld* World, APlayerController* PC)
{
	if (!World)
	{
		return true;
	}
	if (World->GetWorldPartition())
	{
		const UWorldPartitionSubsystem* WPS = World->GetSubsystem<UWorldPartitionSubsystem>();
		return !WPS || !PC || WPS->IsStreamingCompleted(PC);
	}
	// Not a World Partition map (arena, instances): done when nothing is loading any more.
	return GetNumAsyncPackages() == 0;
}

void UDLLoadingSubsystem::TickHoldOrTeleport(double Now)
{
	using namespace DLLoadingSubsystemPrivate;
	const UDLFrontEndSettings* S = UDLFrontEndSettings::Get();
	UGameInstance* GI = GetGameInstance();
	UWorld* World = GI ? GI->GetWorld() : nullptr;
	APlayerController* PC = GI ? GI->GetFirstLocalPlayerController(World) : nullptr;
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	++PhaseFrames;
	const float Elapsed = static_cast<float>(Now - PhaseStart);
	const bool bHold = Phase == EDLLoadingPhase::Hold;

	if (PC && !InputBlockedPC.IsValid())
	{
		BlockInput(PC);   // nobody walks off a ledge they cannot see
	}

	const bool bHero = Pawn != nullptr;
	// The streaming source moves to the new spot on the next World Partition update: ask from the third frame on.
	const bool bStream = bHero && PhaseFrames >= 3 && IsStreamedAround(World, PC);
	UDLShaderWarmupSubsystem* Warm = GI ? GI->GetSubsystem<UDLShaderWarmupSubsystem>() : nullptr;
	const bool bShaderTimeout = Elapsed > S->MaxHoldSeconds + S->MaxShaderHoldSeconds;
	const bool bShaders = !bHold || !Warm || Warm->IsWarmupDone() || bShaderTimeout;

	const int32 Pending = GetNumAsyncPackages();
	PeakPending = FMath::Max(PeakPending, Pending);
	const float StreamFrac = bStream ? 1.f : (PeakPending > 0 ? 0.9f * (1.f - float(Pending) / float(PeakPending)) : 0.25f);

	// Teleport into cells that were already loaded: cancel before the fade-in shows anything (no flicker).
	if (!bHold && !bForcedSoftWait && bStream && Elapsed < 0.2f)
	{
		UE_LOG(LogDeathless, Verbose, TEXT("[DLLoading] teleport: destination already streamed, no screen"));
		BeginFadeOut(0.1f);
		return;
	}
	if (!bHold && Overlay.IsValid() && PhaseFrames >= 3)
	{
		Overlay->SetFadeTarget(1.f, 0.25f);
	}

	float Target;
	FText Status;
	if (bHold)
	{
		Target = !bHero ? StageMapEnd + 0.05f * FMath::Min(1.f, Elapsed / 3.f)
			: StageHero + (StageStream - StageHero) * StreamFrac + (bStream && bShaders ? 1.f - StageStream : 0.f);
		if (bStream && !bShaders && Warm)
		{
			Target = StageStream + (0.97f - StageStream) * Warm->GetProgress();
		}
		Status = !bHero ? Tr(LOCTEXT("StatusHero", "Gathering the dead"))
			: !bStream ? Tr(LOCTEXT("StatusStream", "Waking the world"))
			: !bShaders ? DLLoc::T(FString::Printf(TEXT("Preparing shaders %d %%"), FMath::RoundToInt(100.f * (Warm ? Warm->GetProgress() : 1.f))))
			: Tr(LOCTEXT("StatusReady", "Lighting the lanterns"));
	}
	else
	{
		Target = 0.9f * StreamFrac + (bStream ? 0.1f : 0.f);
		Status = bStream ? Tr(LOCTEXT("StatusReady", "Lighting the lanterns")) : Tr(LOCTEXT("StatusStream", "Waking the world"));
	}
	Progress->SetTarget(FMath::Max(Progress->Target.load(), Target));
	if (Overlay.IsValid())
	{
		Overlay->SetStatus(Status);
	}

	const bool bReady = bHero && bStream && bShaders && (!bForcedSoftWait || Now >= ForcedUntil);
	if (bReady)
	{
		if (ReadySince <= 0.0)
		{
			ReadySince = Now;
		}
		const float Settle = bHold ? S->SettleSeconds : 0.35f;
		if (Now - ReadySince >= Settle && Progress->Shown.load() >= 0.985f)
		{
			UE_LOG(LogDeathless, Log, TEXT("[DLLoading] %s done in %.1f s"), bHold ? TEXT("hold") : TEXT("teleport"), Elapsed);
			if (Pawn)
			{
				RememberRegion(ResolveScreenRow(Pawn->GetActorLocation()));
			}
			BeginFadeOut(0.5f);
		}
		return;
	}
	ReadySince = 0.0;

	// Never trap the player: give up after the max time (shaders get their own longer budget on first launch).
	const bool bWorldTimeout = Elapsed > PhaseMaxSeconds;
	if (bWorldTimeout && (!(bHero && bStream) || bShaderTimeout))
	{
		UE_LOG(LogDeathless, Warning, TEXT("[DLLoading] %s gave up after %.1f s (hero %d, streamed %d, shaders %d, pending %d)"),
			bHold ? TEXT("hold") : TEXT("teleport"), Elapsed, bHero ? 1 : 0, bStream ? 1 : 0, bShaders ? 1 : 0, Pending);
		BeginFadeOut(0.5f);
	}
}

void UDLLoadingSubsystem::WatchForTeleport(double Now)
{
	const UDLFrontEndSettings* S = UDLFrontEndSettings::Get();
	UGameInstance* GI = GetGameInstance();
	UWorld* World = GI ? GI->GetWorld() : nullptr;
	if (!IsGameplayWorld(World))
	{
		bHaveLastLocation = false;
		LastWorld.Reset();
		return;
	}
	if (LastWorld.Get() != World)
	{
		bHaveLastLocation = false;   // new map: the hold screen covered the first spawn
		LastWorld = World;
	}
	APlayerController* PC = GI->GetFirstLocalPlayerController(World);
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;   // dead / between pawns: keep the last spot, so a respawn far away is caught
	}
	const FVector Loc = Pawn->GetActorLocation();
	const double Jump = bHaveLastLocation ? FVector::Dist2D(Loc, LastPawnLocation) : 0.0;
	LastPawn = Pawn;
	LastPawnLocation = Loc;
	bHaveLastLocation = true;
	if (S->TeleportScreenMeters <= 0.f || !S->bShowLoadingScreen || Jump < S->TeleportScreenMeters * 100.0)
	{
		return;
	}
	// Respawn (new pawn) or a long jump of the same pawn in one frame: show the destination while it streams in.
	if (const int32 Level = DLLoadingSubsystemPrivate::DLLoadingSubsystem_LocalHeroLevel(World))
	{
		HeroLevel = FMath::Max(1, Level);
	}
	const FName Row = ResolveScreenRow(Loc);
	Progress = MakeShared<FDLLoadingProgress>();
	ShowOverlay(EDLLoadingPhase::Teleport, Row, FText::GetEmpty(), 0.f, true);
	bForcedSoftWait = false;
	PhaseMaxSeconds = S->MaxHoldSeconds;
	UE_LOG(LogDeathless, Log, TEXT("[DLLoading] teleport %.0f m -> screen %s"), Jump / 100.0, *Row.ToString());
}

// ---------------------------------------------------------------------------------------------------------------------
// Helpers

void UDLLoadingSubsystem::BlockInput(APlayerController* PC)
{
	if (PC && !InputBlockedPC.IsValid())
	{
		PC->SetIgnoreMoveInput(true);
		InputBlockedPC = PC;
	}
}

void UDLLoadingSubsystem::UnblockInput()
{
	if (APlayerController* PC = InputBlockedPC.Get())
	{
		PC->SetIgnoreMoveInput(false);
	}
	InputBlockedPC.Reset();
}

void UDLLoadingSubsystem::SetShadersHeld(bool bHeld, bool bInGameplay)
{
	UGameInstance* GI = GetGameInstance();
	if (UDLShaderWarmupSubsystem* Warm = GI ? GI->GetSubsystem<UDLShaderWarmupSubsystem>() : nullptr)
	{
		Warm->SetLoadingScreenUp(bHeld);   // Precompile (flat out) while a screen hides the world
		if (!bHeld)
		{
			Warm->SetInGameplay(bInGameplay);
		}
	}
	bShadersHeld = bHeld;
}

bool UDLLoadingSubsystem::IsGameplayWorld(const UWorld* World) const
{
	if (!World || !World->IsGameWorld())
	{
		return false;
	}
	return !DLLoadingSubsystemPrivate::ShortMapName(World->GetMapName()).Equals(DLLoadingSubsystemPrivate::MenuMapShortName(), ESearchCase::IgnoreCase);
}

float UDLLoadingSubsystem::LearnedLoadSeconds(const FString& MapName) const
{
	float Secs = 12.f;   // first load on this PC: a fair guess for the 16 km world
	GConfig->GetFloat(DLLoadingSubsystemPrivate::LearnSection, *(TEXT("Load_") + MapName), Secs, GGameUserSettingsIni);
	return FMath::Clamp(Secs, 1.f, 180.f);
}

void UDLLoadingSubsystem::LearnLoadSeconds(const FString& MapName, float Seconds)
{
	if (MapName.IsEmpty() || Seconds <= 0.f)
	{
		return;
	}
	// Moving average, so one slow load (first launch, cold disk cache) does not set the pace forever.
	const float Old = LearnedLoadSeconds(MapName);
	const float New = FMath::Clamp(Old * 0.5f + Seconds * 0.5f, 1.f, 180.f);
	GConfig->SetFloat(DLLoadingSubsystemPrivate::LearnSection, *(TEXT("Load_") + MapName), New, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void UDLLoadingSubsystem::RememberRegion(FName ScreenRow)
{
	if (!ScreenRow.IsNone())
	{
		GConfig->SetString(DLLoadingSubsystemPrivate::LearnSection, TEXT("LastScreenRow"), *ScreenRow.ToString(), GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

FName UDLLoadingSubsystem::RememberedRegion() const
{
	FString Row;
	GConfig->GetString(DLLoadingSubsystemPrivate::LearnSection, TEXT("LastScreenRow"), Row, GGameUserSettingsIni);
	const UDataTable* Screens = DLLoadingSubsystemPrivate::ScreensTable();
	const FName Name(*Row);
	if (!Row.IsEmpty() && Screens && Screens->FindRow<FDLLoadingScreenRow>(Name, TEXT("DLLoading"), false))
	{
		return Name;
	}
	return (Screens && Screens->FindRow<FDLLoadingScreenRow>(TEXT("LS_HM"), TEXT("DLLoading"), false)) ? FName(TEXT("LS_HM")) : NAME_None;
}

FString UDLLoadingSubsystem::DescribeState() const
{
	static const TCHAR* Names[] = { TEXT("None"), TEXT("Connecting"), TEXT("MapLoad"), TEXT("Hold"), TEXT("Teleport"), TEXT("FadeOut") };
	const int32 P = static_cast<int32>(Phase);
	return FString::Printf(TEXT("phase %s, %.1f s, bar %.0f%% (target %.0f%%), pending packages %d, art %s, shaders held %d"),
		P >= 0 && P < static_cast<int32>(UE_ARRAY_COUNT(Names)) ? Names[P] : TEXT("?"), FPlatformTime::Seconds() - PhaseStart,
		Progress.IsValid() ? Progress->Shown.load() * 100.f : 0.f, Progress.IsValid() ? Progress->Target.load() * 100.f : 0.f,
		GetNumAsyncPackages(), CurrentArt ? *CurrentArt->GetName() : TEXT("none"), bShadersHeld ? 1 : 0);
}

// DL.Loading.Preview <x_m> <y_m> [seconds]   or   DL.Loading.Preview (title card). Shows the soft-wait overlay.
static FAutoConsoleCommandWithWorldAndArgs GDLLoadingPreviewCmd(
	TEXT("DL.Loading.Preview"),
	TEXT("Show the loading screen overlay. Args: [x_m y_m] [seconds]. Without a position: the title card."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLLoadingSubsystem* LS = UDLLoadingSubsystem::Get(World);
		if (!LS)
		{
			UE_LOG(LogDeathless, Warning, TEXT("[DLLoading] no loading subsystem (dedicated server or -nullrhi)"));
			return;
		}
		FVector Where(1.0e9, 1.0e9, 0.0);   // outside every region = title card
		float Secs = 6.f;
		if (Args.Num() >= 2)
		{
			Where = FVector(FCString::Atof(*Args[0]) * 100.0, FCString::Atof(*Args[1]) * 100.0, 0.0);
			if (Args.Num() >= 3) { Secs = FCString::Atof(*Args[2]); }
		}
		UE_LOG(LogDeathless, Log, TEXT("[DLLoading] preview screen %s"), *LS->ResolveScreenRow(Where).ToString());
		LS->BeginSoftWait(Where, Secs);
	}));

static FAutoConsoleCommandWithWorld GDLLoadingStateCmd(
	TEXT("DL.Loading.State"),
	TEXT("Log the loading screen state (phase, bar, pending packages, art)."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (UDLLoadingSubsystem* LS = UDLLoadingSubsystem::Get(World))
		{
			UE_LOG(LogDeathless, Log, TEXT("[DLLoading] %s"), *LS->DescribeState());
		}
	}));

#undef LOCTEXT_NAMESPACE
