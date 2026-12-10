#include "FarView/DLMenuPanorama.h"

#include "CoreSystems/Environment/DLSeasonCalendar.h"
#include "Containers/Ticker.h"
#include "FileMediaSource.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLMenuPanorama, Log, All);

namespace DLMenuPanoramaPrivate
{
	static TAutoConsoleVariable<int32> CVarMenuPanorama(TEXT("dl.MenuPanorama"), 1,
		TEXT("1 = play the world flyover video behind the main menu when Content/Movies/MenuPanorama*.mp4 exists, 0 = painted backdrop."));

	struct FState
	{
		TStrongObjectPtr<UMediaPlayer> Player;
		TStrongObjectPtr<UMediaTexture> Texture;
		TStrongObjectPtr<UFileMediaSource> Source;
		FSlateBrush Brush;
		FString Clip;
		double LastTick = 0.0;
		bool bOpenFailed = false;
		bool bPaused = false;
		FTSTicker::FDelegateHandle Watchdog;
		FDelegateHandle PreExit;
	};
	static FState* GState = nullptr;

	static void Shutdown()
	{
		if (!GState)
		{
			return;
		}
		if (GState->Watchdog.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(GState->Watchdog);
		}
		if (GState->PreExit.IsValid())
		{
			FCoreDelegates::OnPreExit.Remove(GState->PreExit);
		}
		if (UMediaPlayer* P = GState->Player.Get())
		{
			P->Close();
		}
		GState->Brush.SetResourceObject(nullptr);
		delete GState;      // strong pointers release the player, texture and source to GC
		GState = nullptr;
		UE_LOG(LogDLMenuPanorama, Log, TEXT("[MenuPanorama] closed"));
	}

	static FString SeasonName()
	{
		int64 Epoch = 0;
		if (!FDLSeasonCalendar::ParseEpoch(TEXT("2026-11-30T00:00:00Z"), Epoch))
		{
			return FString();
		}
		const FDLSeasonInfo Info = FDLSeasonCalendar::Compute(FDLSeasonCalendar::NowUnix(), Epoch, 7);
		return FDLSeasonCalendar::SeasonToName(Info.Season).ToString();
	}

	static bool Open()
	{
		const FString Clip = FDLMenuPanorama::ResolveClip();
		if (Clip.IsEmpty())
		{
			return false;
		}
		GState = new FState();
		GState->Clip = Clip;
		UFileMediaSource* Src = NewObject<UFileMediaSource>(GetTransientPackage(), NAME_None, RF_Transient);
		Src->SetFilePath(Clip);
		UMediaPlayer* Player = NewObject<UMediaPlayer>(GetTransientPackage(), NAME_None, RF_Transient);
		Player->PlayOnOpen = true;
		Player->SetLooping(true);
		UMediaTexture* Tex = NewObject<UMediaTexture>(GetTransientPackage(), NAME_None, RF_Transient);
		Tex->AutoClear = true;
		Tex->ClearColor = FLinearColor(0.006f, 0.003f, 0.012f, 1.f);
		Tex->SetMediaPlayer(Player);
		Tex->UpdateResource();
		GState->Source.Reset(Src);
		GState->Player.Reset(Player);
		GState->Texture.Reset(Tex);
		GState->Brush.SetResourceObject(Tex);
		GState->Brush.ImageSize = FVector2D(1920.0, 1080.0);
		GState->Brush.DrawAs = ESlateBrushDrawType::Image;
		if (!Player->OpenSource(Src))
		{
			UE_LOG(LogDLMenuPanorama, Warning, TEXT("[MenuPanorama] could not open %s: painted backdrop stays"), *Clip);
			GState->bOpenFailed = true;
		}
		else
		{
			UE_LOG(LogDLMenuPanorama, Log, TEXT("[MenuPanorama] playing %s"), *Clip);
		}
		// Closed 2 s after the menu stops asking (map travel into the game, creator opened for long, quit).
		GState->Watchdog = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			if (GState && FPlatformTime::Seconds() - GState->LastTick > 2.0)
			{
				Shutdown();
				return false;
			}
			return true;
		}), 0.5f);
		GState->PreExit = FCoreDelegates::OnPreExit.AddStatic(&Shutdown);
		return true;
	}
}

FString FDLMenuPanorama::ResolveClip()
{
	const FString Dir = FPaths::ProjectContentDir() / TEXT("Movies");
	const FString Season = DLMenuPanoramaPrivate::SeasonName();
	if (!Season.IsEmpty())
	{
		const FString S = Dir / FString::Printf(TEXT("MenuPanorama_%s.mp4"), *Season);
		if (IFileManager::Get().FileExists(*S))
		{
			return FPaths::ConvertRelativePathToFull(S);
		}
	}
	const FString D = Dir / TEXT("MenuPanorama.mp4");
	return IFileManager::Get().FileExists(*D) ? FPaths::ConvertRelativePathToFull(D) : FString();
}

const FSlateBrush* FDLMenuPanorama::Tick(bool bWanted)
{
	using namespace DLMenuPanoramaPrivate;
	if (CVarMenuPanorama.GetValueOnGameThread() == 0 || IsRunningDedicatedServer())
	{
		Shutdown();
		return nullptr;
	}
	static bool bNoClipLogged = false;
	if (!GState)
	{
		if (!bWanted)
		{
			return nullptr;
		}
		if (!Open())
		{
			if (!bNoClipLogged)
			{
				bNoClipLogged = true;
				UE_LOG(LogDLMenuPanorama, Log, TEXT("[MenuPanorama] no Content/Movies/MenuPanorama*.mp4: painted backdrop"));
			}
			return nullptr;
		}
	}
	GState->LastTick = FPlatformTime::Seconds();
	UMediaPlayer* Player = GState->Player.Get();
	if (GState->bOpenFailed || !Player)
	{
		return nullptr;
	}
	if (!bWanted)
	{
		if (!GState->bPaused && Player->IsPlaying())
		{
			Player->Pause();
			GState->bPaused = true;
		}
		return nullptr;
	}
	if (GState->bPaused)
	{
		Player->Play();
		GState->bPaused = false;
	}
	if (Player->HasError())
	{
		GState->bOpenFailed = true;
		UE_LOG(LogDLMenuPanorama, Warning, TEXT("[MenuPanorama] player error on %s: painted backdrop stays"), *GState->Clip);
		return nullptr;
	}
	const UMediaTexture* Tex = GState->Texture.Get();
	if (!Tex || Tex->GetWidth() <= 4 || !Player->IsPlaying())
	{
		return nullptr;      // first frames not decoded yet: keep the painted art (no black flash)
	}
	return &GState->Brush;
}
