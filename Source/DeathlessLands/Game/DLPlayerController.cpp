#include "Game/DLPlayerController.h"
#include "Game/DLMenuGameMode.h"
#include "Game/DLTestArena.h"
#include "Characters/DLHeroCharacter.h"
#include "Framework/SlateDelegates.h"
#include "UI/SDLMenu.h"
#include "CharacterCreator/SDLCreator.h"
#include "CharacterCreator/DLCreatorStage.h"
#include "Gear/DLGearOptions.h"
#include "CharacterCreator/DLCreatorSave.h"
#include "CharacterCreator/DLAppearanceComponent.h"
#include "CharacterCreator/DLMirrorActor.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerState.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "DeathlessLands.h"
#include "Integration/DLComponentHosts.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "CoreSystems/DLHeroSaveSubsystem.h"
#include "HUD/DLHUDSettings.h"
#include "HUD/DLHUDRootWidget.h"
#include "HUD/DLHUDSubsystem.h"   // hud_menus_help
#include "Blueprint/UserWidget.h"
#include "Audio/DLMusicComponent.h"
#include "Input/DLInputDeviceSubsystem.h"
#include "Input/DLKeybindSubsystem.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "Online/DLEOSSubsystem.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/SkeletalMeshComponent.h"
#include "UI/Loading/DLFrontEndLibrary.h"

namespace DLInGameCreator
{
	static TAutoConsoleVariable<int32> CVarDeathCreator(
		TEXT("dl.Creator.AfterDeath"), 1,
		TEXT("1: after a permanent death the character creator opens for the next hero. 0: a random hero rises (old behaviour)."));
	static TAutoConsoleVariable<float> CVarMirrorCooldown(
		TEXT("dl.Creator.MirrorCooldown"), 2.f,
		TEXT("Server: seconds between two look changes at a mirror from one player."));

	// Unattended runs never wait on a creator screen.
	bool IsUnattendedRun()
	{
		static const bool bUnattended = FApp::IsUnattended()
			|| FParse::Param(FCommandLine::Get(), TEXT("DLAutoHero")) || FParse::Param(FCommandLine::Get(), TEXT("DLMenuShots"))
			|| FParse::Param(FCommandLine::Get(), TEXT("DLWorldShots")) || FParse::Param(FCommandLine::Get(), TEXT("DLShots"))
			|| FParse::Param(FCommandLine::Get(), TEXT("DLAutoTest")) || FParse::Param(FCommandLine::Get(), TEXT("DLSpawnShot"))
			|| FParse::Param(FCommandLine::Get(), TEXT("DLMoveTest")) || FParse::Param(FCommandLine::Get(), TEXT("DLArena"))
			|| FParse::Param(FCommandLine::Get(), TEXT("DLGallery")) || FParse::Param(FCommandLine::Get(), TEXT("DLEnemyGallery"))
			|| FParse::Param(FCommandLine::Get(), TEXT("DLSwimTest")) || FParse::Param(FCommandLine::Get(), TEXT("DLMannyTest"))
			|| FParse::Param(FCommandLine::Get(), TEXT("DLCreatorShots"));
		static const bool bMirrorShots = FParse::Param(FCommandLine::Get(), TEXT("DLMirrorShots"));
		return bUnattended && !bMirrorShots;
	}

	ADLPlayerController* FirstLocalPC(UWorld* World)
	{
		if (!World)
		{
			return nullptr;
		}
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			ADLPlayerController* PC = Cast<ADLPlayerController>(It->Get());
			if (PC && PC->IsLocalController())
			{
				return PC;
			}
		}
		return nullptr;
	}

	// Console: opens the mirror screen anywhere, to look at it. DONE only changes the hero next to a real mirror (the
	// server checks); elsewhere the server refuses and says so.
	static FAutoConsoleCommandWithWorld CmdOpenMirror(
		TEXT("dl.Creator.OpenMirror"),
		TEXT("Opens the town mirror screen for the local hero (DONE works only next to a mirror)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (ADLPlayerController* PC = FirstLocalPC(World))
			{
				PC->OpenMirror();
			}
		}));
}

ADLPlayerController::ADLPlayerController()
{
	DLHosts::AddPlayerControllerComponents(this);  // pack components (dialogue, crafting, social...)
	PrimaryActorTick.bCanEverTick = true;
}

const TCHAR* ADLPlayerController::GameMapPath()
{
	// The 16 km world. -DLArena keeps the old code-built test arena for the movement and gallery tests.
	static const bool bArena = FParse::Param(FCommandLine::Get(), TEXT("DLArena"));
	return bArena ? TEXT("/Engine/Maps/Templates/Template_Default") : TEXT("/Game/World/L_DeathlessLands");
}

const TCHAR* ADLPlayerController::GameModeOption()
{
	return TEXT("game=/Script/DeathlessLands.DLGameMode");
}

void ADLPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (!IsLocalController())
	{
		return;
	}
	DLUserSettings::ApplyGlobal();

	// Controller options from DeathlessInput.ini (vibration on/off and strength) on this controller.
	ULocalPlayer* LP = GetLocalPlayer();
	if (const UDLInputDeviceSubsystem* Devices = LP ? LP->GetSubsystem<UDLInputDeviceSubsystem>() : nullptr)
	{
		Devices->ApplyToController(this);
	}

	// The menu level only ever runs locally, so the game mode is available here.
	if (GetWorld()->GetAuthGameMode<ADLMenuGameMode>())
	{
		// Back in the main menu: the hero's gameplay contexts must not stay active (the local player outlives travel).
		if (UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr)
		{
			Keys->RemoveGameplayContexts();
			Keys->SetRuntimeContext(nullptr, 0);
		}
		// Menu theme instead of world music (travel to the game map makes a new controller, so no reset needed).
		if (UDLMusicComponent* MenuMusic = FindComponentByClass<UDLMusicComponent>())
		{
			MenuMusic->SetMenuMode(true);
		}
		ShowMainMenu();
	}
	else
	{
		SetInputMode(FInputModeGameOnly());
		bShowMouseCursor = false;
		CreatePackHUDRoot();
	}
}

void ADLPlayerController::CreatePackHUDRoot()
{
	if (HUDRoot)
	{
		return;
	}
	const TSoftClassPtr<UDLHUDRootWidget>& RootClassRef = UDLHUDSettings::Get()->RootWidgetClass;
	if (RootClassRef.IsNull())
	{
		UE_LOG(LogTemp, Log, TEXT("DLPlayerController: no HUD RootWidgetClass set (DeathlessLands HUD settings); using the canvas HUD."));
		return;
	}
	if (UClass* RootClass = RootClassRef.LoadSynchronous())
	{
		HUDRoot = CreateWidget<UUserWidget>(this, RootClass);
		if (HUDRoot)
		{
			HUDRoot->AddToPlayerScreen(0);
		}
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("DLPlayerController: HUD RootWidgetClass %s failed to load; using the canvas HUD."), *RootClassRef.ToString());
	}
}

bool ADLPlayerController::IsPackHUDShown() const
{
	return HUDRoot && HUDRoot->IsInViewport();
}

void ADLPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (HUDRoot)
	{
		HUDRoot->RemoveFromParent();
		HUDRoot = nullptr;
	}
	CloseMenu();
	if (Creator.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Creator.ToSharedRef());
	}
	Creator.Reset();
	if (CreatorStage.IsValid())
	{
		CreatorStage->Destroy();
		CreatorStage.Reset();
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(DeathCreatorTimer);
		World->GetTimerManager().ClearTimer(RespawnHoldTimer);
	}
	Super::EndPlay(EndPlayReason);
}

void ADLPlayerController::PawnLeavingGame()
{
	if (HasAuthority())
	{
		if (UDLDeathComponent* Death = UDLDeathComponent::FindFor(GetPawn()))
		{
			if (Death->IsDowned() && UDLCoreSystemsSettings::Get()->bLogoutWhileDownedIsPermadeath)
			{
				Death->ForcePermadeath(); // LifeState -> Dead, so the component's EndPlay fallback does not run again
			}
		}
		// Logout: the server hero save is written while the pawn and PlayerState still exist. A hero that just fell
		// (above) is skipped: its record was deleted on permadeath.
		if (const ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetPawn()))
		{
			if (UDLHeroSaveSubsystem* HeroSaves = UDLHeroSaveSubsystem::Get(this))
			{
				HeroSaves->HeroLeaving(Hero);
			}
		}
	}
	Super::PawnLeavingGame();
}

void ADLPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	if (bInMainMenu)
	{
		// Slow turn of the backdrop behind the menu.
		FRotator Rotation = GetControlRotation();
		Rotation.Yaw += 1.5f * DeltaTime;
		Rotation.Pitch = -4.f;
		SetControlRotation(Rotation);

	}

	// Permadeath for the saved hero: the first hero pawn this player gets is the one from the creator.
	if (!bInMainMenu && IsLocalController())
	{
		if (ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetPawn()))
		{
			if (!bSavedHeroSeen)
			{
				bSavedHeroSeen = true;
				SavedHeroPawn = Hero;
			}
			else if (SavedHeroPawn.Get() == Hero && Hero->IsDead())
			{
				SavedHeroPawn.Reset();
				DLCreator::MarkCurrentHeroDead();
			}
		}
	}

	static const bool bCreatorShots = FParse::Param(FCommandLine::Get(), TEXT("DLCreatorShots"));
	if (bCreatorShots)
	{
		TickCreatorShots();
	}

	if (!bInMainMenu && IsLocalController())
	{
		TickInGameCreator();
		static const bool bMirrorShots = FParse::Param(FCommandLine::Get(), TEXT("DLMirrorShots"));
		if (bMirrorShots)
		{
			TickMirrorShots();
		}
	}

	static const bool bMenuShots = FParse::Param(FCommandLine::Get(), TEXT("DLMenuShots"));
	if (bMenuShots)
	{
		TickMenuShots();
	}
}

// ===================== Menu handling =====================

void ADLPlayerController::OpenMenu(bool bPauseMenu, int32 StartPage, bool bReturnToRoyal)
{
	if (Menu.IsValid() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	// Royal WBP_MainMenu when Project Settings > DeathlessLands Front End > MainMenuWidgetClass is set (Slate menu is the fallback).
	if (!bPauseMenu && StartPage == 0 && UDLFrontEndLibrary::TryShowMainMenuWidget(this))
	{
		return;
	}

	// The studio logo intro plays once per launch.
	static bool bIntroShown = false;
	const bool bShowIntro = !bPauseMenu && !bIntroShown && StartPage == 0;
	bIntroShown = bIntroShown || !bPauseMenu;

	SAssignNew(Menu, SDLMenu)
		.bPauseMenu(bPauseMenu)
		.bShowIntro(bShowIntro)
		.StartPage((EDLMenuPage)FMath::Clamp(StartPage, 0, (int32)EDLMenuPage::Help))   // royal_ui_wire (+ Help, hud_menus_help)
		.bReturnToRoyal(bReturnToRoyal)
		.Owner(this);
	GEngine->GameViewport->AddViewportWidgetContent(Menu.ToSharedRef(), 100);

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Menu);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
	bShowMouseCursor = true;
}

void ADLPlayerController::CloseMenu()
{
	if (Menu.IsValid())
	{
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(Menu.ToSharedRef());
		}
		Menu.Reset();
	}
}

void ADLPlayerController::ShowMainMenu()
{
	bInMainMenu = true;
	// Camera above the arena, looking over the rooftops towards the great tower.
	SetInitialLocationAndRotation(FVector(-1500.f, 600.f, ADLTestArena::GroundZ + 900.f), FRotator(-4.f, 70.f, 0.f));
	OpenMenu(false);
}

void ADLPlayerController::OpenMenuPage(int32 PageIndex, bool bReturnToRoyal)
{
	// royal_ui_wire: Connect / Settings / Credits from the Royal WBP_MainMenu.
	CloseMenu();
	bInMainMenu = true;
	OpenMenu(false, PageIndex, bReturnToRoyal);
}

void ADLPlayerController::ReturnToRoyalMainMenu()
{
	// royal_ui_wire: BACK on a page opened from the Royal menu. OpenMenu(false) shows WBP_MainMenu again (Slate fallback).
	CloseMenu();
	OpenMenu(false);
}

void ADLPlayerController::TogglePauseMenu()
{
	if (bInMainMenu)
	{
		return;
	}
	if (Menu.IsValid())
	{
		ClosePauseMenu();
	}
	else
	{
		OpenMenu(true);
	}
}

void ADLPlayerController::OpenPauseMenuPage(int32 PageIndex)
{
	// hud_menus_help: F1 = pause menu on the Help page; F1 again closes it.
	if (bInMainMenu)
	{
		return;
	}
	if (Menu.IsValid())
	{
		ClosePauseMenu();
		return;
	}
	OpenMenu(true, PageIndex);
}

void ADLPlayerController::BeginHUDEdit()
{
	// hud_menus_help: close the pause menu first (it takes UI-only input), then the HUD root takes focus for editing.
	ClosePauseMenu();
	if (UDLHUDSubsystem* HUDSub = UDLHUDSubsystem::Get(this))
	{
		HUDSub->BeginEditMode();
	}
}

void ADLPlayerController::ClosePauseMenu()
{
	if (bInMainMenu)
	{
		return;
	}
	CloseMenu();
	SetInputMode(FInputModeGameOnly());
	bShowMouseCursor = false;
}

// ===================== Button actions =====================

void ADLPlayerController::PlaySolo()
{
	if (!EnsureHero(EPendingPlay::Solo))
	{
		return;
	}
	CloseMenu();
	UGameplayStatics::OpenLevel(this, FName(GameMapPath()), true, GameModeOption() + DLCreator::GetTravelOption());
}

void ADLPlayerController::HostGame()
{
	// Listen server: you play and friends connect to your IP on port 7777.
	if (!EnsureHero(EPendingPlay::Host))
	{
		return;
	}
	CloseMenu();
	UGameplayStatics::OpenLevel(this, FName(GameMapPath()), true, FString::Printf(TEXT("%s?listen%s"), GameModeOption(), *DLCreator::GetTravelOption()));
}

void ADLPlayerController::JoinServer(const FString& Address)
{
	if (Address.IsEmpty())
	{
		return;
	}
	if (!EnsureHero(EPendingPlay::Join, Address))
	{
		return;
	}
	UE_LOG(LogDeathless, Log, TEXT("Connecting to %s"), *Address);
	CloseMenu();
	// The hero travels in the login URL; the server reads it when it spawns the pawn.
	ClientTravel(Address + DLCreator::GetTravelOption(), TRAVEL_Absolute);
}

void ADLPlayerController::ReturnToMainMenu()
{
	// Leaves the session (or ends it, for the host) and loads the default map, which is the menu.
	CloseMenu();
	// Drop the EOS session of the owner's server too, or the next Play Online has to destroy it first.
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UDLEOSSubsystem* EOS = GI->GetSubsystem<UDLEOSSubsystem>()) { EOS->LeaveServer(); }
	}
	ConsoleCommand(TEXT("disconnect"));
}

void ADLPlayerController::QuitGame()
{
	UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

void ADLPlayerController::OnUserSettingsApplied()
{
	if (ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetPawn()))
	{
		Hero->ApplyUserSettings();
	}
}

// ===================== Character creator =====================

bool ADLPlayerController::EnsureHero(EPendingPlay Action, const FString& Address)
{
	FDLAppearance Hero;
	if (DLCreator::GetCurrentHero(Hero))
	{
		return true;
	}
	// Unattended test runs get a random hero instead of the creator screen.
	static const bool bAutoHero = FParse::Param(FCommandLine::Get(), TEXT("DLMenuShots")) || FParse::Param(FCommandLine::Get(), TEXT("DLAutoHero"));
	if (bAutoHero)
	{
		FRandomStream Stream(FMath::Rand());
		DLCreator::SetCurrentHero(FDLAppearance::MakeRandom(Stream, true));
		return true;
	}
	PendingPlay = Action;
	PendingAddress = Address;
	OpenCharacterCreator();
	return false;
}

void ADLPlayerController::OpenCharacterCreator()
{
	if (!bInMainMenu)
	{
		return;
	}
	OpenCreatorScreen((uint8)EDLCreatorMode::Menu, nullptr, 0.f);
}

void ADLPlayerController::OpenNewHeroCreator(float WaitSeconds)
{
	if (bInMainMenu || !IsLocalController())
	{
		return;
	}
	if (Creator.IsValid())
	{
		if (CreatorMode == (uint8)EDLCreatorMode::NewHero)
		{
			return;
		}
		CloseCharacterCreator(false); // a mirror screen left open
	}
	OpenCreatorScreen((uint8)EDLCreatorMode::NewHero, nullptr, WaitSeconds);
}

void ADLPlayerController::OpenMirror()
{
	if (bInMainMenu || !IsLocalController() || Creator.IsValid())
	{
		return;
	}
	const ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetPawn());
	const UDLAppearanceComponent* Look = Hero ? Hero->FindComponentByClass<UDLAppearanceComponent>() : nullptr;
	if (!Look || Hero->IsDead() || Hero->IsDowned())
	{
		return;
	}
	const FDLAppearance Current = Look->GetAppearance();
	OpenMirrorActor = ADLMirrorActor::FindNear(Hero, ADLMirrorActor::ServerRange);
	OpenCreatorScreen((uint8)EDLCreatorMode::Mirror, &Current, 0.f);
}

void ADLPlayerController::OpenCreatorScreen(uint8 InMode, const FDLAppearance* StartLook, float WaitSeconds)
{
	if (Creator.IsValid() || !GEngine || !GEngine->GameViewport || !GetWorld())
	{
		return;
	}
	const EDLCreatorMode ScreenMode = (EDLCreatorMode)InMode;
	CloseMenu();   // the main menu, or a pause menu left open in game
	CreatorMode = InMode;

	// The preview room. In the menu world it hangs over the arena. In the game world it goes 300 m straight above the
	// hero: the room is closed, and world streaming (which follows the camera) keeps the hero's surroundings loaded.
	FVector StageAt = ADLCreatorStage::GetSpawnLocation();
	if (ScreenMode != EDLCreatorMode::Menu)
	{
		FVector Base = FVector::ZeroVector;
		if (const APawn* P = GetPawn())
		{
			Base = P->GetActorLocation();
		}
		else if (PlayerCameraManager)
		{
			Base = PlayerCameraManager->GetCameraLocation();
		}
		StageAt = Base + FVector(0.f, 0.f, 30000.f);

		// The world HUD would draw nameplates and bars over the room.
		if (AHUD* H = GetHUD())
		{
			bHUDHiddenForCreator = H->bShowHUD;
			H->bShowHUD = false;
		}
		if (HUDRoot)
		{
			HUDRootVisibilityBefore = (uint8)HUDRoot->GetVisibility();
			HUDRoot->SetVisibility(ESlateVisibility::Collapsed);
		}
		// The server takes a remote player's view point (relevancy: mirror, townsfolk, enemies) from the camera this
		// client sends. Stop sending while the camera is in the room above, so the world stays relevant around the hero.
		if (PlayerCameraManager)
		{
			bCameraUpdatesBeforeCreator = PlayerCameraManager->bUseClientSideCameraUpdates;
			PlayerCameraManager->bUseClientSideCameraUpdates = false;
		}
	}
	if (!CreatorStage.IsValid())
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		CreatorStage = GetWorld()->SpawnActor<ADLCreatorStage>(ADLCreatorStage::StaticClass(), StageAt, FRotator::ZeroRotator, Params);
	}
	if (CreatorStage.IsValid())
	{
		// g7 R5: preview-mode gear on the creator body, in the menu. Not in game: the mirror edits the hair a helmet
		// would hide, and after a death the gear is already in the grave.
		if (ScreenMode == EDLCreatorMode::Menu)
		{
			DLGearOptions::AttachPreviewGear(CreatorStage.Get(), this);
		}
		SetViewTarget(CreatorStage.Get());
	}

	TOptional<FDLAppearance> Start;
	if (StartLook)
	{
		Start = *StartLook;
	}
	SAssignNew(Creator, SDLCreator)
		.Owner(this)
		.Stage(CreatorStage)
		.Mode(ScreenMode)
		.StartLook(Start)
		.WaitSeconds(WaitSeconds);
	GEngine->GameViewport->AddViewportWidgetContent(Creator.ToSharedRef(), 100);

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Creator);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
	bShowMouseCursor = true;
}

void ADLPlayerController::CloseCharacterCreator(bool bCreated)
{
	if (Creator.IsValid())
	{
		if (GEngine && GEngine->GameViewport)
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(Creator.ToSharedRef());
		}
		Creator.Reset();
	}
	if (CreatorStage.IsValid())
	{
		CreatorStage->Destroy();
		CreatorStage.Reset();
	}

	const EDLCreatorMode ClosedMode = (EDLCreatorMode)CreatorMode;
	CreatorMode = (uint8)EDLCreatorMode::Menu;
	if (ClosedMode != EDLCreatorMode::Menu)
	{
		// In game: back to the hero (a dead one until the next hero rises; possessing it moves the camera again).
		if (APawn* P = GetPawn())
		{
			SetViewTarget(P);
		}
		else
		{
			SetViewTarget(this);
		}
		if (AHUD* H = GetHUD())
		{
			H->bShowHUD = bHUDHiddenForCreator || H->bShowHUD;
		}
		bHUDHiddenForCreator = false;
		if (HUDRoot)
		{
			HUDRoot->SetVisibility((ESlateVisibility)HUDRootVisibilityBefore);
		}
		if (PlayerCameraManager)
		{
			PlayerCameraManager->bUseClientSideCameraUpdates = bCameraUpdatesBeforeCreator;
		}
		bCameraUpdatesBeforeCreator = true;
		OpenMirrorActor.Reset();
		SetInputMode(FInputModeGameOnly());
		bShowMouseCursor = false;
		return;
	}
	SetViewTarget(this);

	const EPendingPlay Action = PendingPlay;
	const FString Address = PendingAddress;
	PendingPlay = EPendingPlay::None;
	PendingAddress.Reset();

	if (bCreated)
	{
		switch (Action)
		{
		case EPendingPlay::Solo: PlaySolo(); return;
		case EPendingPlay::Host: HostGame(); return;
		case EPendingPlay::Join: JoinServer(Address); return;
		default: break;
		}
	}
	OpenMenu(false);
}

void ADLPlayerController::TickCreatorShots()
{
	// -DLCreatorShots: opens the creator, walks through looks and tabs, saves screenshots, quits.
	if (!bInMainMenu)
	{
		return;
	}
	CreatorShotTime += GetWorld()->GetDeltaSeconds();
	const float T = CreatorShotTime;
	auto Shot = [](const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") / Name, true, false);
	};
	auto Look = [this](bool bFemale, float Amount, EDLCreatorView View, float Yaw)
	{
		if (!Creator.IsValid() || !CreatorStage.IsValid())
		{
			return;
		}
		FDLAppearance& W = Creator->GetWorking();
		const FString Name = W.Name;
		W = FDLAppearance::MakeDefault(bFemale);
		W.Name = Name;
		if (UDLAppearanceComponent* StageLook = CreatorStage->FindComponentByClass<UDLAppearanceComponent>())
		{
			StageLook->SetGearAccessories(0); // headgear shown by an earlier shot
		}
		for (int32 i = 0; i < (int32)EDLBodySlider::Count; ++i)
		{
			W.SetSlider((EDLBodySlider)i, Amount);
		}
		W.SetSlider(EDLBodySlider::Height, 0.f);
		W.SetSlider(EDLBodySlider::HeadSize, 0.f);
		Creator->Refresh(EDLCreatorChange::All);
		CreatorStage->SetView(View);
		CreatorStage->AddYaw(Yaw);
	};

	auto Hair = [this, Look](bool bFemale, int32 Style, float Yaw)
	{
		Look(bFemale, 0.f, EDLCreatorView::Face, 0.f);
		if (CreatorStage.IsValid())
		{
			CreatorStage->SetYaw(Yaw);
		}
		if (Creator.IsValid())
		{
			Creator->GetWorking().HairStyle = (uint8)Style;
			Creator->Refresh(EDLCreatorChange::All);
		}
	};
	auto Face = [this, Look](bool bFemale, float Amount)
	{
		Look(bFemale, 0.f, EDLCreatorView::Face, 0.f);
		if (CreatorStage.IsValid())
		{
			CreatorStage->SetYaw(20.f);
		}
		if (Creator.IsValid())
		{
			for (int32 i = 0; i < DLCreator::NumSculptFace; ++i)
			{
				Creator->GetWorking().SetFace((EDLFaceSlider)i, Amount);
			}
			Creator->Refresh(EDLCreatorChange::All);
		}
	};

	auto Acc = [this, Hair](bool bFemale, int32 Style, uint8 Bits, float Yaw)
	{
		Hair(bFemale, Style, Yaw);
		if (Creator.IsValid())
		{
			// Accessories are headgear items now: shown on the preview as if worn (the look itself has none).
			if (UDLAppearanceComponent* StageLook = CreatorStage.IsValid() ? CreatorStage->FindComponentByClass<UDLAppearanceComponent>() : nullptr)
			{
				StageLook->SetGearAccessories(Bits);
			}
		}
	};

	// The default looks as a player first sees them (MakeDefault), with one slider changed.
	auto Default = [this](bool bFemale, EDLCreatorView View, float Yaw, float LegLength)
	{
		if (!Creator.IsValid() || !CreatorStage.IsValid())
		{
			return;
		}
		FDLAppearance& W = Creator->GetWorking();
		const FString Name = W.Name;
		W = FDLAppearance::MakeDefault(bFemale);
		W.Name = Name;
		if (LegLength > -2.f)
		{
			W.SetSlider(EDLBodySlider::LegLength, LegLength);
		}
		Creator->Refresh(EDLCreatorChange::All);
		CreatorStage->SetView(View);
		CreatorStage->SetYaw(Yaw);
	};
	// -DLShotSet=<name>: the newer checks, one set per run (hair, parts, colors, cut, beard, eyes, sliders, face, move, raster). Each step
	// changes the look, waits and takes a picture.
	static FString ShotSet;
	static const bool bShotSet = FParse::Value(FCommandLine::Get(), TEXT("DLShotSet="), ShotSet);
	if (bShotSet)
	{
		if (CreatorShotStep == 0)
		{
			if (T > 4.5f)
			{
				OpenCharacterCreator();
				++CreatorShotStep;
			}
			return;
		}
		int32 Index = 1;
		float At = 9.f;
		auto Step = [&](float Wait, TFunctionRef<void()> Do, const FString& ShotName)
		{
			if (CreatorShotStep == Index && T > At)
			{
				Do();
				++CreatorShotStep;
			}
			++Index;
			At += Wait;
			if (CreatorShotStep == Index && T > At)
			{
				Shot(*ShotName);
				++CreatorShotStep;
			}
			++Index;
			At += 0.4f;
		};
		// The default hero of that sex, seen from View at Yaw. ZoomTo: 1 = the view as it opens, 0.45 = closest.
		auto Base = [this](bool bFemale, EDLCreatorView View, float Yaw, float ZoomTo) -> FDLAppearance*
		{
			if (!Creator.IsValid() || !CreatorStage.IsValid())
			{
				return nullptr;
			}
			FDLAppearance& W = Creator->GetWorking();
			const FString Name = W.Name;
			W = FDLAppearance::MakeDefault(bFemale);
			W.Name = Name;
			CreatorStage->SetView(View);
			CreatorStage->AddZoom(FMath::Loge(ZoomTo) / FMath::Loge(0.9f));
			CreatorStage->SetYaw(Yaw);
			return &W;
		};
		auto Apply = [this]()
		{
			if (Creator.IsValid())
			{
				Creator->Refresh(EDLCreatorChange::All);
			}
		};
		auto Turn = [this](float Yaw)
		{
			if (CreatorStage.IsValid())
			{
				CreatorStage->SetYaw(Yaw);
			}
		};
		const TArray<DLCreator::FGroomStyle>& Styles = DLCreator::GetGroomStyles();
		auto StyleIndex = [&Styles](const TCHAR* Name)
		{
			const int32 Found = Styles.IndexOfByPredicate([Name](const DLCreator::FGroomStyle& S) { return S.Name && FCString::Strcmp(S.Name, Name) == 0; });
			return (uint8)FMath::Max(Found, 0);
		};
		const TCHAR* F = TEXT("F");
		const TCHAR* M = TEXT("M");

		if (ShotSet == TEXT("hair"))
		{
			// Every style on both sexes: front three-quarter, side, back.
			for (const bool bFemale : { true, false })
			{
				for (int32 Style = 1; Style < Styles.Num(); ++Style)
				{
					const FString Tag = FString::Printf(TEXT("Hair_%s_%02d_%s"), bFemale ? F : M, Style, Styles[Style].Name);
					Step(3.5f, [&]() { if (FDLAppearance* W = Base(bFemale, EDLCreatorView::Face, 30.f, 1.4f)) { W->HairStyle = (uint8)Style; Apply(); } }, Tag + TEXT("_a.png"));
					Step(1.2f, [&]() { Turn(100.f); }, Tag + TEXT("_b.png"));
					Step(1.2f, [&]() { Turn(180.f); }, Tag + TEXT("_c.png"));
				}
			}
		}
		else if (ShotSet == TEXT("parts"))
		{
			// The hair controls: whole length, each part's length, hidden parts, thickness, colour.
			auto Case = [&](const TCHAR* Tag, bool bFemale, const TCHAR* Style, float Yaw, TFunctionRef<void(FDLAppearance&)> Set)
			{
				Step(3.5f, [&]() { if (FDLAppearance* W = Base(bFemale, EDLCreatorView::Face, Yaw, 1.4f)) { W->HairStyle = StyleIndex(Style); Set(*W); Apply(); } },
					FString::Printf(TEXT("Parts_%s.png"), Tag));
			};
			Case(TEXT("01_Long_full"), true, TEXT("Long"), 30.f, [](FDLAppearance&) {});
			Case(TEXT("02_Long_length_min"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairLength = 0; });
			Case(TEXT("03_Long_length_mid"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairLength = 128; });
			Case(TEXT("04_Long_fringe_short"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairPartLength[0] = 0; });
			Case(TEXT("05_Long_top_short"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairPartLength[1] = 0; });
			Case(TEXT("06_Long_sides_short"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairPartLength[2] = 0; });
			Case(TEXT("07_Long_back_short"), true, TEXT("Long"), 150.f, [](FDLAppearance& W) { W.HairPartLength[3] = 0; });
			Case(TEXT("08_Long_fringe_hidden"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairPartsHidden = 0x01; });
			Case(TEXT("09_Long_sides_hidden"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairPartsHidden = 0x04; });
			Case(TEXT("10_Long_thin"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairThickness = 0; });
			Case(TEXT("11_Long_thick"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairThickness = 255; });
			Case(TEXT("12_Long_blonde"), true, TEXT("Long"), 30.f, [](FDLAppearance& W) { W.HairColor = FColor(214, 180, 110); });
			Case(TEXT("13_Long_red_back"), true, TEXT("Long"), 150.f, [](FDLAppearance& W) { W.HairColor = FColor(150, 50, 30); });
			Case(TEXT("14_Pony_tail_short"), true, TEXT("PonyHigh"), 100.f, [](FDLAppearance& W) { W.HairPartLength[1] = 60; });
			Case(TEXT("15_Pony_tail_hidden"), true, TEXT("PonyHigh"), 100.f, [](FDLAppearance& W) { W.HairPartsHidden = 0x02; });
			Case(TEXT("16_Mohawk_crest_short"), false, TEXT("Mohawk"), 60.f, [](FDLAppearance& W) { W.HairPartLength[0] = 60; });
			Case(TEXT("17_Crop_top_short"), false, TEXT("Crop"), 30.f, [](FDLAppearance& W) { W.HairPartLength[0] = 0; });
			Case(TEXT("18_Crop_white"), false, TEXT("Crop"), 30.f, [](FDLAppearance& W) { W.HairColor = FColor(225, 225, 220); });
			Case(TEXT("19_Old_ponytail_length_min"), true, TEXT("Ponytail"), 100.f, [](FDLAppearance& W) { W.HairLength = 0; });
			Case(TEXT("20_Old_curly_length_min"), true, TEXT("Curly"), 30.f, [](FDLAppearance& W) { W.HairLength = 0; });
		}
		else if (ShotSet == TEXT("colors"))
		{
			// Own colour per part of the hair, for the eyebrows and for the beard.
			auto Case = [&](const TCHAR* Tag, bool bFemale, const TCHAR* Style, float Yaw, float Zoom, TFunctionRef<void(FDLAppearance&)> Set)
			{
				Step(3.5f, [&]() { if (FDLAppearance* W = Base(bFemale, EDLCreatorView::Face, Yaw, Zoom)) { W->HairStyle = StyleIndex(Style); Set(*W); Apply(); } },
					FString::Printf(TEXT("Colors_%s.png"), Tag));
			};
			const FColor Pink(214, 70, 130), Blue(40, 90, 190), White(230, 230, 235), Red(170, 30, 30), Blond(214, 180, 110);
			Case(TEXT("01_Long_one_colour"), true, TEXT("Long"), 30.f, 1.4f, [](FDLAppearance&) {});
			Case(TEXT("02_Long_fringe_pink"), true, TEXT("Long"), 30.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(0, Pink); });
			Case(TEXT("03_Long_top_blue"), true, TEXT("Long"), 30.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(1, Blue); });
			Case(TEXT("04_Long_sides_white"), true, TEXT("Long"), 30.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(2, White); });
			Case(TEXT("05_Long_back_red"), true, TEXT("Long"), 150.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(3, Red); });
			Case(TEXT("06_Long_all_four"), true, TEXT("Long"), 30.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(0, Pink); W.SetHairPartColor(1, Blue); W.SetHairPartColor(2, White); W.SetHairPartColor(3, Red); });
			Case(TEXT("07_Long_all_four_back"), true, TEXT("Long"), 150.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(0, Pink); W.SetHairPartColor(1, Blue); W.SetHairPartColor(2, White); W.SetHairPartColor(3, Red); });
			Case(TEXT("08_Long_hair_colour_changed_keeps_pink"), true, TEXT("Long"), 30.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(0, Pink); W.SetHairColor(Blond); });
			Case(TEXT("09_Long_cleared"), true, TEXT("Long"), 30.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(0, Pink); W.SetHairPartColor(2, White); W.SetHairColor(Blond); W.ClearOwnHairColors(); });
			Case(TEXT("10_Pony_tail_pink"), true, TEXT("PonyHigh"), 100.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(1, Pink); });
			Case(TEXT("11_Mohawk_crest_red"), false, TEXT("Mohawk"), 60.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(0, Red); });
			Case(TEXT("12_Mohawk_sides_white"), false, TEXT("Mohawk"), 60.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(1, White); });
			Case(TEXT("13_Undercut_top_blue"), false, TEXT("Undercut"), 30.f, 1.4f, [&](FDLAppearance& W) { W.SetHairPartColor(0, Blue); });
			Case(TEXT("14_Crop_brows_white"), false, TEXT("Crop"), 15.f, 0.75f, [&](FDLAppearance& W) { W.SetBrowColor(White); });
			Case(TEXT("15_Crop_beard_red"), false, TEXT("Crop"), 25.f, 0.75f, [&](FDLAppearance& W) { W.BeardStyle = 5; W.SetBeardColor(Red); });
			Case(TEXT("16_Crop_beard_same_as_hair"), false, TEXT("Crop"), 25.f, 0.75f, [&](FDLAppearance& W) { W.BeardStyle = 5; W.SetBeardColor(Red); W.ClearBeardColor(); });
			Case(TEXT("17_Bob_brows_pink"), true, TEXT("Bob"), 15.f, 0.75f, [&](FDLAppearance& W) { W.SetBrowColor(Pink); });
			// The controls: hair tab, colour targets in view, a part picked.
			Step(3.5f, [&]() { if (FDLAppearance* W = Base(true, EDLCreatorView::Face, 30.f, 1.4f)) { W->HairStyle = StyleIndex(TEXT("Long")); W->SetHairPartColor(0, Pink); Apply(); Creator->ShowTab(2); } }, TEXT("Colors_20_ui_top.png"));
			for (int32 i = 1; i <= 4; ++i)
			{
				Step(1.f, [&]() { if (Creator.IsValid()) { Creator->PickHairColorTarget(0); Creator->ScrollHairTab(i * 260.f); } }, FString::Printf(TEXT("Colors_2%d_ui_scrolled.png"), i));
			}
		}
		else if (ShotSet == TEXT("cut"))
		{
			// Lengths changed on a head that already has its hair, and styles switched with a length set: the hair
			// must stay on the head through all of it (it once went invisible here).
			auto Change = [&](float Wait, const TCHAR* Tag, TFunctionRef<void(FDLAppearance&)> Set)
			{
				Step(Wait, [&]() { if (Creator.IsValid()) { Set(Creator->GetWorking()); Apply(); } }, FString::Printf(TEXT("Cut_%s.png"), Tag));
			};
			Step(3.5f, [&]() { if (FDLAppearance* W = Base(true, EDLCreatorView::Face, 30.f, 1.4f)) { W->HairStyle = StyleIndex(TEXT("Long")); Apply(); } }, TEXT("Cut_01_Long.png"));
			Change(1.5f, TEXT("02_Long_length_half"), [](FDLAppearance& W) { W.HairLength = 128; });
			Change(1.5f, TEXT("03_Long_length_min"), [](FDLAppearance& W) { W.HairLength = 0; });
			Change(1.5f, TEXT("04_Long_length_full_again"), [](FDLAppearance& W) { W.HairLength = 255; });
			Change(1.5f, TEXT("05_Long_fringe_min"), [](FDLAppearance& W) { W.HairPartLength[0] = 0; });
			Change(1.5f, TEXT("06_Long_sides_min_too"), [](FDLAppearance& W) { W.HairPartLength[2] = 0; });
			Change(3.f, TEXT("07_switch_to_Wavy_keeps_cuts"), [&](FDLAppearance& W) { W.HairStyle = StyleIndex(TEXT("Wavy")); });
			Change(3.f, TEXT("08_switch_to_Bob"), [&](FDLAppearance& W) { W.HairStyle = StyleIndex(TEXT("Bob")); });
			Change(1.5f, TEXT("09_Bob_length_min"), [](FDLAppearance& W) { W.HairLength = 0; });
			Change(3.f, TEXT("10_switch_to_Buzz_length_min"), [&](FDLAppearance& W) { W.HairStyle = StyleIndex(TEXT("Buzz")); });
			Change(1.5f, TEXT("11_Buzz_length_full"), [](FDLAppearance& W) { W.HairLength = 255; W.HairPartLength[0] = 255; W.HairPartLength[2] = 255; });
			Change(3.f, TEXT("12_switch_to_PonyHigh"), [&](FDLAppearance& W) { W.HairStyle = StyleIndex(TEXT("PonyHigh")); });
			Change(1.5f, TEXT("13_PonyHigh_tail_min"), [](FDLAppearance& W) { W.HairPartLength[1] = 0; });
			Change(3.f, TEXT("14_switch_to_Curly_thin"), [&](FDLAppearance& W) { W.HairStyle = StyleIndex(TEXT("Curly")); W.HairThickness = 0; });
			Change(1.5f, TEXT("15_Curly_thick_half_length"), [](FDLAppearance& W) { W.HairThickness = 255; W.HairLength = 128; });
			Change(3.f, TEXT("16_bald"), [](FDLAppearance& W) { W.HairStyle = 0; });
			Change(3.f, TEXT("17_back_to_Long_all_reset"), [&](FDLAppearance& W) { W.HairStyle = StyleIndex(TEXT("Long")); W.HairLength = 255; W.HairThickness = 128; for (uint8& P : W.HairPartLength) { P = 255; } });
			// Short hair at every length: it must get shorter, not thinner.
			for (const TCHAR* Style : { TEXT("Buzz"), TEXT("Crop"), TEXT("Undercut") })
			{
				for (const int32 Length : { 255, 128, 60, 0 })
				{
					Step(Length == 255 ? 3.5f : 1.5f, [&]() { if (FDLAppearance* W = Base(false, EDLCreatorView::Face, 60.f, 0.9f)) { W->HairStyle = StyleIndex(Style); W->HairLength = (uint8)Length; Apply(); } },
						FString::Printf(TEXT("Cut_3_%s_%03d.png"), Style, Length));
				}
			}
			// The back of the head, where short styles had a bald patch.
			for (const TCHAR* Style : { TEXT("Buzz"), TEXT("Crop"), TEXT("Undercut"), TEXT("Mohawk") })
			{
				for (const bool bFemale : { true, false })
				{
					Step(3.5f, [&]() { if (FDLAppearance* W = Base(bFemale, EDLCreatorView::Face, 180.f, 0.9f)) { W->HairStyle = StyleIndex(Style); Apply(); } },
						FString::Printf(TEXT("Cut_4_back_%s_%s.png"), Style, bFemale ? F : M));
				}
			}
			// The hairline, close: the shade under the hair fades out, no dark steps.
			for (const bool bFemale : { true, false })
			{
				Step(3.5f, [&]() { if (FDLAppearance* W = Base(bFemale, EDLCreatorView::Face, 20.f, 0.6f)) { W->HairStyle = StyleIndex(TEXT("Buzz")); Apply(); } }, FString::Printf(TEXT("Cut_5_hairline_Buzz_%s.png"), bFemale ? F : M));
				Step(3.5f, [&]() { if (FDLAppearance* W = Base(bFemale, EDLCreatorView::Face, 20.f, 0.6f)) { W->HairStyle = StyleIndex(TEXT("Ponytail")); W->HairColor = FColor(214, 180, 110); Apply(); } }, FString::Printf(TEXT("Cut_5_hairline_Ponytail_blond_%s.png"), bFemale ? F : M));
			}
		}
		else if (ShotSet == TEXT("raster"))
		{
			// Thin strands as single bright pixels (eyebrows, short hair): with and without stable rasterisation.
			auto Stable = [](int32 Value)
			{
				if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("dl.Creator.HairStableRaster")))
				{
					Var->Set(Value);
				}
			};
			for (const int32 Value : { 0, 1 })
			{
				Step(3.5f, [&]() { Stable(Value); if (FDLAppearance* W = Base(true, EDLCreatorView::Face, 0.f, 0.45f)) { W->HairStyle = StyleIndex(TEXT("Long")); Apply(); } }, FString::Printf(TEXT("Raster_%d_brows_close.png"), Value));
				Step(3.5f, [&]() { if (FDLAppearance* W = Base(true, EDLCreatorView::Face, 20.f, 1.f)) { W->HairStyle = StyleIndex(TEXT("Long")); Apply(); } }, FString::Printf(TEXT("Raster_%d_face_Long.png"), Value));
				Step(3.5f, [&]() { if (FDLAppearance* W = Base(false, EDLCreatorView::Face, 20.f, 1.f)) { W->HairStyle = StyleIndex(TEXT("Buzz")); W->BeardStyle = 4; Apply(); } }, FString::Printf(TEXT("Raster_%d_face_Buzz_beard.png"), Value));
				Step(3.5f, [&]() { if (FDLAppearance* W = Base(true, EDLCreatorView::Body, 20.f, 1.f)) { W->HairStyle = StyleIndex(TEXT("Wavy")); Apply(); } }, FString::Printf(TEXT("Raster_%d_body_Wavy.png"), Value));
			}
			Step(0.5f, [&]() { Stable(0); }, TEXT("Raster_9_end.png"));
		}
		else if (ShotSet == TEXT("beard"))
		{
			const TArray<DLCreator::FBeardStyle>& Beards = DLCreator::GetBeardStyles();
			for (int32 Beard = 0; Beard < Beards.Num(); ++Beard)
			{
				const FString Tag = FString::Printf(TEXT("Beard_%02d_%s"), Beard, Beards[Beard].Name ? Beards[Beard].Name : (Beard == 0 ? TEXT("Clean") : TEXT("Stubble")));
				Step(3.5f, [&]() { if (FDLAppearance* W = Base(false, EDLCreatorView::Face, 25.f, 0.75f)) { W->HairStyle = StyleIndex(TEXT("Crop")); W->BeardStyle = (uint8)Beard; Apply(); } }, Tag + TEXT("_a.png"));
				Step(1.2f, [&]() { Turn(90.f); }, Tag + TEXT("_b.png"));
			}
			Step(3.5f, [&]() { if (FDLAppearance* W = Base(false, EDLCreatorView::Face, 25.f, 0.75f)) { W->HairStyle = StyleIndex(TEXT("Crop")); W->BeardStyle = 6; W->BeardLength = 0; Apply(); } }, TEXT("Beard_07_Long_length_min.png"));
			Step(3.5f, [&]() { if (FDLAppearance* W = Base(false, EDLCreatorView::Face, 25.f, 0.75f)) { W->HairStyle = StyleIndex(TEXT("Slick")); W->BeardStyle = 5; W->HairColor = FColor(200, 160, 90); Apply(); } }, TEXT("Beard_08_Full_blond.png"));
			Step(3.5f, [&]() { if (FDLAppearance* W = Base(false, EDLCreatorView::Face, 25.f, 0.75f)) { W->HairStyle = StyleIndex(TEXT("Buzz")); W->BeardStyle = 5; W->HairColor = FColor(215, 215, 210); Apply(); } }, TEXT("Beard_09_Full_white.png"));
		}
		else if (ShotSet == TEXT("eyes"))
		{
			static const FColor Colors[] = { FColor(96, 64, 40), FColor(70, 44, 28), FColor(122, 92, 48), FColor(84, 124, 150), FColor(70, 104, 170),
				FColor(88, 132, 96), FColor(120, 128, 136), FColor(150, 110, 40), FColor(150, 40, 40), FColor(140, 80, 190), FColor(214, 170, 40), FColor(235, 235, 235), FColor(12, 12, 12) };
			for (int32 i = 0; i < UE_ARRAY_COUNT(Colors); ++i)
			{
				Step(i == 0 ? 4.f : 1.5f, [&]() { if (FDLAppearance* W = Base(true, EDLCreatorView::Face, 0.f, 0.45f)) { W->EyeColor = Colors[i]; Apply(); } },
					FString::Printf(TEXT("Eyes_%02d_%03d_%03d_%03d.png"), i, Colors[i].R, Colors[i].G, Colors[i].B));
			}
			Step(3.f, [&]() { if (FDLAppearance* W = Base(false, EDLCreatorView::Face, 0.f, 0.6f)) { W->EyeColor = Colors[4]; Apply(); } }, TEXT("Eyes_20_male_blue.png"));
			Step(1.5f, [&]() { if (FDLAppearance* W = Base(false, EDLCreatorView::Face, 0.f, 0.6f)) { W->EyeColor = Colors[5]; Apply(); } }, TEXT("Eyes_21_male_green.png"));
			// From the side: the iris sits on the cornea.
			Step(1.5f, [&]() { if (FDLAppearance* W = Base(true, EDLCreatorView::Face, 55.f, 0.45f)) { W->EyeColor = Colors[4]; Apply(); } }, TEXT("Eyes_30_side_blue.png"));
			Step(1.5f, [&]() { if (FDLAppearance* W = Base(true, EDLCreatorView::Face, 20.f, 1.f)) { W->EyeColor = Colors[5]; Apply(); } }, TEXT("Eyes_31_face_green.png"));
			Step(1.5f, [&]() { if (FDLAppearance* W = Base(false, EDLCreatorView::Face, 20.f, 1.f)) { W->EyeColor = Colors[3]; Apply(); } }, TEXT("Eyes_32_male_face_blue.png"));
		}
		else if (ShotSet == TEXT("sliders"))
		{
			// Every body slider at both ends, on both sexes.
			const TArray<DLCreator::FSliderInfo>& Sliders = DLCreator::GetSliders();
			for (const bool bFemale : { true, false })
			{
				Step(3.5f, [&]() { if (Base(bFemale, EDLCreatorView::Body, 25.f, 1.f)) { Apply(); } }, FString::Printf(TEXT("Body_%s_00_neutral.png"), bFemale ? F : M));
				for (int32 i = 0; i < Sliders.Num(); ++i)
				{
					for (const float Value : { -1.f, 1.f })
					{
						const FString Label = FString(Sliders[i].Label).Replace(TEXT(" "), TEXT(""));
						Step(1.6f, [&]() { if (FDLAppearance* W = Base(bFemale, EDLCreatorView::Body, 25.f, 1.f)) { W->SetSlider(Sliders[i].Slider, Value); Apply(); } },
							FString::Printf(TEXT("Body_%s_%02d_%s_%s.png"), bFemale ? F : M, i + 1, *Label, Value < 0.f ? TEXT("min") : TEXT("max")));
					}
				}
			}
			// Head, neck and shoulders closer.
			for (const bool bFemale : { true, false })
			{
				for (const EDLBodySlider Slider : { EDLBodySlider::HeadSize, EDLBodySlider::Neck, EDLBodySlider::Shoulders })
				{
					for (const float Value : { -1.f, 1.f })
					{
						Step(1.6f, [&]() { if (FDLAppearance* W = Base(bFemale, EDLCreatorView::Torso, 0.f, 1.25f)) { W->SetSlider(Slider, Value); Apply(); } },
							FString::Printf(TEXT("Upper_%s_%d_%s.png"), bFemale ? F : M, (int32)Slider, Value < 0.f ? TEXT("min") : TEXT("max")));
					}
				}
			}
		}
		else if (ShotSet == TEXT("face"))
		{
			// Every face slider at both ends (the eye sliders closer and from the side too: the eyeballs must follow).
			const TArray<DLCreator::FFaceSliderInfo>& Sliders = DLCreator::GetFaceSliders();
			for (const bool bFemale : { true, false })
			{
				Step(3.5f, [&]() { if (Base(bFemale, EDLCreatorView::Face, 20.f, 0.7f)) { Apply(); } }, FString::Printf(TEXT("Face_%s_00_neutral.png"), bFemale ? F : M));
				for (int32 i = 0; i < Sliders.Num(); ++i)
				{
					const FString SliderName = Sliders[i].Name ? FString(Sliders[i].Name) : FPaths::MakeValidFileName(FString(Sliders[i].Label).Replace(TEXT(" "), TEXT("")));
					for (const float Value : { -1.f, 1.f })
					{
						Step(1.4f, [&]() { if (FDLAppearance* W = Base(bFemale, EDLCreatorView::Face, 20.f, 0.7f)) { W->SetFace(Sliders[i].Slider, Value); Apply(); } },
							FString::Printf(TEXT("Face_%s_%02d_%s_%s.png"), bFemale ? F : M, i + 1, *SliderName, Value < 0.f ? TEXT("min") : TEXT("max")));
					}
				}
			}
			for (const EDLFaceSlider Slider : { EDLFaceSlider::EyeSize, EDLFaceSlider::EyeHeight, EDLFaceSlider::EyeSpacing, EDLFaceSlider::EyeTilt, EDLFaceSlider::EyeDepth })
			{
				for (const float Value : { -1.f, 1.f })
				{
					const FString Tag = FString::Printf(TEXT("EyeFollow_%d_%s"), (int32)Slider, Value < 0.f ? TEXT("min") : TEXT("max"));
					Step(1.6f, [&]() { if (FDLAppearance* W = Base(true, EDLCreatorView::Face, 0.f, 0.45f)) { W->SetFace(Slider, Value); Apply(); } }, Tag + TEXT("_front.png"));
					Step(1.2f, [&]() { Turn(65.f); }, Tag + TEXT("_side.png"));
				}
			}
		}
		else if (ShotSet == TEXT("move"))
		{
			// Hair while the body moves: mid hop and mid turn.
			for (const TCHAR* Style : { TEXT("Long"), TEXT("Ponytail"), TEXT("Curly"), TEXT("PonyHigh") })
			{
				Step(4.f, [&]() { if (FDLAppearance* W = Base(true, EDLCreatorView::Face, 150.f, 1.4f)) { W->HairStyle = StyleIndex(Style); Apply(); } }, FString::Printf(TEXT("Move_%s_0_rest.png"), Style));
				Step(0.12f, [&]() { if (CreatorStage.IsValid()) { CreatorStage->Bounce(); } }, FString::Printf(TEXT("Move_%s_1_hop.png"), Style));
				Step(0.3f, [&]() {}, FString::Printf(TEXT("Move_%s_2_land.png"), Style));
				Step(0.12f, [&]() { Turn(30.f); }, FString::Printf(TEXT("Move_%s_3_turning.png"), Style));
				Step(1.5f, [&]() {}, FString::Printf(TEXT("Move_%s_4_front.png"), Style));
			}
		}
		if (CreatorShotStep == Index && T > At + 0.5f)
		{
			++CreatorShotStep;
			FPlatformMisc::RequestExit(false);
		}
		return;
	}

	// -DLLooksOnly: skip to the default-look shots.
	static const bool bLooksOnly = FParse::Param(FCommandLine::Get(), TEXT("DLLooksOnly"));
	const float L = bLooksOnly ? 10.f : 142.f;
	if (bLooksOnly && CreatorShotStep == 2)
	{
		CreatorShotStep = 60;
	}

	switch (CreatorShotStep)
	{
	case 0:  if (T > 4.5f)  { OpenCharacterCreator(); ++CreatorShotStep; } break;
	case 1:  if (T > 9.0f)  { Shot(TEXT("Creator_01_Opened.png")); ++CreatorShotStep; } break;
	case 2:  if (T > 9.5f)  { Look(true, 1.f, EDLCreatorView::Body, 0.f); ++CreatorShotStep; } break;
	case 3:  if (T > 11.5f) { Shot(TEXT("Creator_02_Female_Max.png")); ++CreatorShotStep; } break;
	case 4:  if (T > 12.0f) { Look(true, 1.f, EDLCreatorView::Body, 70.f); ++CreatorShotStep; } break;
	case 5:  if (T > 14.0f) { Shot(TEXT("Creator_03_Female_Max_Side.png")); ++CreatorShotStep; } break;
	case 6:  if (T > 14.5f) { Look(true, -1.f, EDLCreatorView::Body, 0.f); ++CreatorShotStep; } break;
	case 7:  if (T > 16.5f) { Shot(TEXT("Creator_04_Female_Min_Side.png")); ++CreatorShotStep; } break;
	case 8:  if (T > 17.0f) { Look(false, 0.f, EDLCreatorView::Body, -70.f); ++CreatorShotStep; } break;
	case 9:  if (T > 20.0f) { Shot(TEXT("Creator_05_Male_Default.png")); ++CreatorShotStep; } break;
	case 10: if (T > 20.5f) { Look(false, 1.f, EDLCreatorView::Body, 70.f); ++CreatorShotStep; } break;
	case 11: if (T > 22.5f) { Shot(TEXT("Creator_06_Male_Max_Side.png")); ++CreatorShotStep; } break;
	case 12: if (T > 23.0f) { if (Creator.IsValid()) { Creator->ShowTab(2); } Hair(true, 1, 0.f); ++CreatorShotStep; } break;
	case 13: if (T > 28.0f) { Shot(TEXT("Creator_07_Hair_Ponytail.png")); ++CreatorShotStep; } break;
	case 14: if (T > 28.5f) { Hair(true, 1, 150.f); ++CreatorShotStep; } break;
	case 15: if (T > 33.5f) { Shot(TEXT("Creator_08_Hair_Ponytail_Back.png")); ++CreatorShotStep; } break;
	case 16: if (T > 34.0f) { Hair(true, 2, 35.f); ++CreatorShotStep; } break;
	case 17: if (T > 39.0f) { Shot(TEXT("Creator_09_Hair_Bob.png")); ++CreatorShotStep; } break;
	case 18: if (T > 39.5f) { Hair(true, 3, 35.f); ++CreatorShotStep; } break;
	case 19: if (T > 44.5f) { Shot(TEXT("Creator_10_Hair_Fringe.png")); ++CreatorShotStep; } break;
	case 20: if (T > 45.0f) { Hair(true, 4, 35.f); ++CreatorShotStep; } break;
	case 21: if (T > 50.0f) { Shot(TEXT("Creator_11_Hair_Curls.png")); ++CreatorShotStep; } break;
	case 22: if (T > 50.5f) { Hair(false, 3, -35.f); ++CreatorShotStep; } break;
	case 23: if (T > 55.5f) { Shot(TEXT("Creator_12_Male_Fringe.png")); ++CreatorShotStep; } break;
	case 24: if (T > 56.0f) { Hair(false, 1, 150.f); ++CreatorShotStep; } break;
	case 25: if (T > 61.0f) { Shot(TEXT("Creator_13_Male_Ponytail_Back.png")); ++CreatorShotStep; } break;
	case 26: if (T > 61.5f) { if (Creator.IsValid()) { Creator->ShowTab(1); } Face(true, 0.6f); ++CreatorShotStep; } break;
	case 27: if (T > 66.5f) { Shot(TEXT("Creator_14_Face_Strong_Plus.png")); ++CreatorShotStep; } break;
	case 28: if (T > 67.0f) { Face(true, -0.6f); ++CreatorShotStep; } break;
	case 29: if (T > 72.0f) { Shot(TEXT("Creator_15_Face_Strong_Minus.png")); ++CreatorShotStep; } break;
	case 30: if (T > 72.5f) { Face(false, 0.6f); ++CreatorShotStep; } break;
	case 31: if (T > 77.5f) { Shot(TEXT("Creator_16_Male_Face_Plus.png")); ++CreatorShotStep; } break;
	case 32: if (T > 78.0f) { if (Creator.IsValid()) { Creator->RandomizeAll(); } ++CreatorShotStep; } break;
	case 33: if (T > 83.0f) { Shot(TEXT("Creator_17_Random.png")); ++CreatorShotStep; } break;
	case 34: if (T > 83.5f) { if (Creator.IsValid()) { Creator->ShowTab(2); } Acc(true, 3, 0x01 | 0x08, 30.f); ++CreatorShotStep; } break;
	case 35: if (T > 88.5f) { Shot(TEXT("Creator_18_Acc_Circlet_Earrings.png")); ++CreatorShotStep; } break;
	case 36: if (T > 89.0f) { Acc(true, 1, 0x04 | 0x10, 100.f); ++CreatorShotStep; } break;
	case 37: if (T > 94.0f) { Shot(TEXT("Creator_19_Acc_Horns_Pin.png")); ++CreatorShotStep; } break;
	case 38: if (T > 94.5f) { Acc(false, 2, 0x02 | 0x20, 20.f); ++CreatorShotStep; } break;
	case 39: if (T > 99.5f) { Shot(TEXT("Creator_20_Acc_Crown_Mask.png")); ++CreatorShotStep; } break;
	case 40: if (T > 100.f) { Look(true, 0.f, EDLCreatorView::Body, 20.f); ++CreatorShotStep; } break;
	case 41: if (T > 102.f) { Shot(TEXT("Creator_21_Underwear_Female.png")); ++CreatorShotStep; } break;
	case 42: if (T > 102.5f) { Look(true, 0.f, EDLCreatorView::Torso, 0.f); if (CreatorStage.IsValid()) { CreatorStage->SetYaw(0.f); } ++CreatorShotStep; } break;
	case 43: if (T > 105.f) { Shot(TEXT("Creator_22_Top_Female_Front.png")); ++CreatorShotStep; } break;
	case 44: if (T > 105.5f) { Look(true, 0.f, EDLCreatorView::Torso, 0.f); if (CreatorStage.IsValid()) { CreatorStage->SetYaw(180.f); } ++CreatorShotStep; } break;
	case 45: if (T > 108.f) { Shot(TEXT("Creator_23_Top_Female_Back.png")); ++CreatorShotStep; } break;
	case 46: if (T > 108.5f) { Look(true, 0.f, EDLCreatorView::Legs, 0.f); if (CreatorStage.IsValid()) { CreatorStage->SetYaw(0.f); } ++CreatorShotStep; } break;
	case 47: if (T > 111.f) { Shot(TEXT("Creator_24_Briefs_Female_Front.png")); ++CreatorShotStep; } break;
	case 48: if (T > 111.5f) { Look(false, 0.f, EDLCreatorView::Torso, 0.f); if (CreatorStage.IsValid()) { CreatorStage->SetYaw(0.f); } ++CreatorShotStep; } break;
	case 49: if (T > 114.f) { Shot(TEXT("Creator_25_Male_Torso_Front.png")); ++CreatorShotStep; } break;
	case 50: if (T > 114.5f) { if (Creator.IsValid()) { Creator->ShowTab(1); } Face(true, 0.f); if (Creator.IsValid()) { Creator->GetWorking().SetFace(EDLFaceSlider::Gender, 1.f); Creator->GetWorking().SetFace(EDLFaceSlider::LipFullness, 0.8f); Creator->Refresh(EDLCreatorChange::All); } ++CreatorShotStep; } break;
	case 51: if (T > 119.5f) { Shot(TEXT("Creator_26_Female_Feminine_Lips.png")); ++CreatorShotStep; } break;
	case 52: if (T > 120.f) { Face(true, 0.f); if (Creator.IsValid()) { Creator->GetWorking().SetFace(EDLFaceSlider::Gender, -0.5f); Creator->Refresh(EDLCreatorChange::All); } ++CreatorShotStep; } break;
	case 53: if (T > 125.f) { Shot(TEXT("Creator_27_Female_Less_Feminine.png")); ++CreatorShotStep; } break;
	case 54: if (T > 125.5f) { Face(false, 0.f); if (Creator.IsValid()) { Creator->GetWorking().SetFace(EDLFaceSlider::Gender, 1.f); Creator->Refresh(EDLCreatorChange::All); } ++CreatorShotStep; } break;
	case 55: if (T > 130.5f) { Shot(TEXT("Creator_28_Male_Masculine.png")); ++CreatorShotStep; } break;
	case 56: if (T > 131.f) { Face(false, 0.f); if (Creator.IsValid()) { Creator->GetWorking().SetFace(EDLFaceSlider::Gender, -0.5f); Creator->Refresh(EDLCreatorChange::All); } ++CreatorShotStep; } break;
	case 57: if (T > 136.f) { Shot(TEXT("Creator_29_Male_Less_Masculine.png")); ++CreatorShotStep; } break;
	case 58: if (T > 136.5f) { Face(true, 0.f); if (Creator.IsValid()) { const TArray<DLCreator::FFacePreset>& P = DLCreator::GetFacePresets(); for (const TPair<EDLFaceSlider, float>& V : P[9].Values) { Creator->GetWorking().SetFace(V.Key, V.Value); } Creator->Refresh(EDLCreatorChange::All); } ++CreatorShotStep; } break;
	case 59: if (T > 141.5f) { Shot(TEXT("Creator_30_Preset_Fox.png")); ++CreatorShotStep; } break;
	case 60: if (T > L)         { if (Creator.IsValid()) { Creator->ShowTab(0); } Default(true, EDLCreatorView::Body, 0.f, -3.f); ++CreatorShotStep; } break;
	case 61: if (T > L + 3.f)   { Shot(TEXT("Creator_31_Female_Default.png")); ++CreatorShotStep; } break;
	case 62: if (T > L + 3.5f)  { Default(true, EDLCreatorView::Body, 70.f, -3.f); ++CreatorShotStep; } break;
	case 63: if (T > L + 6.f)   { Shot(TEXT("Creator_32_Female_Default_Side.png")); ++CreatorShotStep; } break;
	case 64: if (T > L + 6.5f)  { Default(false, EDLCreatorView::Body, 0.f, -3.f); ++CreatorShotStep; } break;
	case 65: if (T > L + 9.5f)  { Shot(TEXT("Creator_33_Male_Default_New.png")); ++CreatorShotStep; } break;
	case 66: if (T > L + 10.f)  { Default(false, EDLCreatorView::Body, 70.f, -3.f); ++CreatorShotStep; } break;
	case 67: if (T > L + 12.5f) { Shot(TEXT("Creator_34_Male_Default_Side.png")); ++CreatorShotStep; } break;
	case 68: if (T > L + 13.f)  { Default(true, EDLCreatorView::Body, 0.f, -1.f); ++CreatorShotStep; } break;
	case 69: if (T > L + 15.5f) { Shot(TEXT("Creator_35_Female_Legs_Short.png")); ++CreatorShotStep; } break;
	case 70: if (T > L + 16.f)  { Default(true, EDLCreatorView::Body, 0.f, 1.f); ++CreatorShotStep; } break;
	case 71: if (T > L + 18.5f) { Shot(TEXT("Creator_36_Female_Legs_Long.png")); ++CreatorShotStep; } break;
	case 72: if (T > L + 19.f)  { Default(true, EDLCreatorView::Torso, 20.f, -3.f); ++CreatorShotStep; } break;
	case 73: if (T > L + 21.5f) { Shot(TEXT("Creator_37_Female_Torso.png")); ++CreatorShotStep; } break;
	case 74: if (T > L + 22.f)  { ++CreatorShotStep; FPlatformMisc::RequestExit(false); } break;
	default: break;
	}
}

void ADLPlayerController::Server_RequestHero_Implementation(const FString& Encoded)
{
	// A living hero does not choose its next life (that would be a free new look; the mirror is for that).
	const ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetPawn());
	if (Hero && !Hero->IsDead())
	{
		UE_LOG(LogTemp, Warning, TEXT("DLCreator: %s asked for a new hero while alive; ignored."), *GetNameSafe(PlayerState));
		return;
	}
	// Decoded and clamped when it is used (DLCreator::TakeChoiceForController). Empty = a random hero.
	RequestedHero = Encoded.Left(1024);
	bNewHeroChosen = true;
}

void ADLPlayerController::LeaveCreatorToMainMenu()
{
	GetWorldTimerManager().ClearTimer(DeathCreatorTimer);
	CloseCharacterCreator(false);
	ReturnToMainMenu();
}

void ADLPlayerController::SubmitNewHero(const FString& Encoded)
{
	Server_RequestHero(Encoded);
}

void ADLPlayerController::SubmitMirrorLook(const FDLAppearance& Look)
{
	// The local creator save follows once the server applied it (Client_MirrorResult).
	Server_ChangeLook(Look.Encode());
}

void ADLPlayerController::Client_MirrorResult_Implementation(bool bApplied, const FString& EncodedOrReason)
{
	ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetPawn());
	FDLAppearance Applied;
	if (bApplied && FDLAppearance::Decode(EncodedOrReason, Applied))
	{
		// So the next Play sends the look the hero now has.
		DLCreator::UpdateCurrentHeroLook(Applied);
		if (Hero)
		{
			Hero->AddLocalLog(TEXT("The mirror shows your new look."), FLinearColor(0.6f, 0.9f, 0.6f));
		}
	}
	else if (!bApplied && Hero)
	{
		Hero->AddLocalLog(FString::Printf(TEXT("The mirror: %s"), *EncodedOrReason), FLinearColor(1.f, 0.6f, 0.3f));
	}
}

void ADLPlayerController::Client_OnNewHeroRisen_Implementation(const FString& Encoded)
{
	FDLAppearance Risen;
	if (FDLAppearance::Decode(Encoded, Risen))
	{
		DLCreator::SetCurrentHero(Risen);
	}
}

void ADLPlayerController::Server_ChangeLook_Implementation(const FString& Encoded)
{
	UWorld* World = GetWorld();
	ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetPawn());
	if (!World || !Hero || Hero->IsDead() || Hero->IsDowned())
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if (Now - LastLookChangeTime < DLInGameCreator::CVarMirrorCooldown.GetValueOnGameThread())
	{
		UE_LOG(LogTemp, Warning, TEXT("DLCreator: look change from %s too soon; ignored."), *GetNameSafe(PlayerState));
		Client_MirrorResult(false, TEXT("too soon, try again in a moment."));
		return;
	}
	if (!ADLMirrorActor::FindNear(Hero, ADLMirrorActor::ServerRange))
	{
		UE_LOG(LogTemp, Warning, TEXT("DLCreator: look change from %s with no mirror in reach; ignored."), *GetNameSafe(PlayerState));
		Client_MirrorResult(false, TEXT("stand right in front of a mirror."));
		return;
	}
	FDLAppearance Wanted;
	UDLAppearanceComponent* Look = Hero->FindComponentByClass<UDLAppearanceComponent>();
	if (!Look || !FDLAppearance::Decode(Encoded.Left(1024), Wanted))
	{
		return;
	}
	const FDLAppearance NewLook = DLCreator::MergeMirrorLook(Look->GetAppearance(), Wanted);
	if (NewLook == Look->GetAppearance())
	{
		return; // nothing changed: no cooldown either
	}
	LastLookChangeTime = Now;
	Look->SetAppearance(NewLook);   // replicated: every client rebuilds the hair
	Client_MirrorResult(true, NewLook.Encode());
	if (UDLHeroSaveSubsystem* Saves = UDLHeroSaveSubsystem::Get(this))
	{
		Saves->RequestSave(Hero);   // AppearanceEncoded is written from the live look
	}
	UE_LOG(LogTemp, Log, TEXT("DLCreator: %s changed their look at a mirror."), *Hero->GetDisplayName());
}

void ADLPlayerController::Client_OnPermadeath_Implementation(float WaitSeconds)
{
	// Whichever hero it was (the first one or a later one): the next Play from the menu makes a new hero.
	SavedHeroPawn.Reset();
	DLCreator::MarkCurrentHeroDead();

	if (DLInGameCreator::IsUnattendedRun() || DLInGameCreator::CVarDeathCreator.GetValueOnGameThread() == 0)
	{
		Server_RequestHero(FString());
		return;
	}
	// A few seconds on the death screen first, then the creator.
	constexpr float DeathScreenSeconds = 3.f;
	GetWorldTimerManager().SetTimer(DeathCreatorTimer, FTimerDelegate::CreateWeakLambda(this, [this, WaitSeconds]()
	{
		OpenNewHeroCreator(FMath::Max(0.f, WaitSeconds - DeathScreenSeconds));
	}), DeathScreenSeconds, false);
}

void ADLPlayerController::TickInGameCreator()
{
	if (!Creator.IsValid() || CreatorMode == (uint8)EDLCreatorMode::Menu)
	{
		return;
	}
	const ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetPawn());
	if (CreatorMode == (uint8)EDLCreatorMode::Mirror)
	{
		// Downed, killed or pushed away from the mirror: the screen closes and nothing is sent. Measured to the mirror
		// it was opened at (a mirror that is momentarily not replicated here does not count as walking away).
		const AActor* Mirror = OpenMirrorActor.Get();
		const bool bPushedAway = Hero && Mirror
			&& FVector::DistSquared(Hero->GetActorLocation(), Mirror->GetActorLocation() + FVector(0.f, 0.f, 90.f)) > FMath::Square(ADLMirrorActor::ServerRange);
		if (!Hero || Hero->IsDead() || Hero->IsDowned() || bPushedAway)
		{
			CloseCharacterCreator(false);
		}
	}
	else if (CreatorMode == (uint8)EDLCreatorMode::NewHero && Hero && !Hero->IsDead())
	{
		// The server stopped waiting and a random hero rose. Keep what was being made for the next time.
		if (UDLCreatorSave* Save = DLCreator::GetSave())
		{
			Save->LastEditedEncoded = Creator->GetWorking().Encode();
			DLCreator::WriteSave();
		}
		CloseCharacterCreator(false);
	}
}

void ADLPlayerController::TickMirrorShots()
{
	// -DLMirrorShots (solo, game map): walks to the mirror, changes the hair (and tries to change the body, which the
	// server must refuse), checks the hero's replicated look; then a permanent death, a hero from the creator, and a
	// check that the new hero has that look. Screenshots in Saved/Screenshots, results in MirrorShots_Result.txt.
	UWorld* World = GetWorld();
	if (!World || !HasAuthority())
	{
		return;
	}
	MirrorShotTime += World->GetDeltaSeconds();
	const float T = MirrorShotTime;
	auto Shot = [](const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") / Name, true, false);
	};
	auto Result = [this](const FString& Line)
	{
		UE_LOG(LogTemp, Display, TEXT("DLMirrorShots: %s"), *Line);
		MirrorShotResults.Add(Line);
	};
	auto Finish = [this]()
	{
		FFileHelper::SaveStringToFile(FString::Join(MirrorShotResults, TEXT("\n")), *(FPaths::ProjectSavedDir() / TEXT("Screenshots") / TEXT("MirrorShots_Result.txt")));
		FPlatformMisc::RequestExit(false);
	};
	ADLHeroCharacter* Hero = Cast<ADLHeroCharacter>(GetPawn());
	UDLAppearanceComponent* Look = Hero ? Hero->FindComponentByClass<UDLAppearanceComponent>() : nullptr;
	const float L = MirrorShotMark;
	switch (MirrorShotStep)
	{
	case 0:
		if (T > 12.f && Hero && Look && !Hero->IsDead())
		{
			ADLMirrorActor* Mirror = ADLMirrorActor::FindNear(Hero, 1000000.f);
			if (!Mirror)
			{
				if (T > 60.f) { Result(TEXT("FAIL no mirror in the world after 60 s")); Finish(); MirrorShotStep = 99; }
				break;
			}
			Hero->TeleportTo(Mirror->GetUseSpot(), (-Mirror->GetActorForwardVector()).Rotation());
			SetControlRotation((-Mirror->GetActorForwardVector()).Rotation());
			MirrorShotMark = T;
			++MirrorShotStep;
		}
		break;
	case 1: if (T > L + 3.f) { Shot(TEXT("Mirror_00_World.png")); ++MirrorShotStep; } break;
	case 2: if (T > L + 4.f) { OpenMirror(); Result(Creator.IsValid() ? TEXT("PASS mirror screen opens") : TEXT("FAIL mirror screen did not open")); ++MirrorShotStep; } break;
	case 3: if (T > L + 7.f) { Shot(TEXT("Mirror_01_Open.png")); ++MirrorShotStep; } break;
	case 4:
		if (T > L + 8.f && Creator.IsValid() && Look)
		{
			FDLAppearance& W = Creator->GetWorking();
			const FDLAppearance Before = Look->GetAppearance();
			W.SetHairColor(FColor(200, 40, 40));
			W.HairStyle = (uint8)(W.HairStyle == 2 ? 3 : 2);
			W.EyeColor = FColor(40, 200, 220);
			// Tampering the screen cannot do: the server must keep these.
			W.bFemale = !W.bFemale;
			W.Name = TEXT("Tampered");
			if (W.Sliders.Num() > 0) { W.Sliders[0] = 255; }
			W.Skin = FColor(0, 255, 0);
			Creator->Refresh(EDLCreatorChange::All);
			MirrorShotExpect = DLCreator::MergeMirrorLook(Before, W).Encode();
			++MirrorShotStep;
		}
		break;
	case 5: if (T > L + 11.f) { Shot(TEXT("Mirror_02_Edited.png")); ++MirrorShotStep; } break;
	case 6: if (T > L + 12.f && Creator.IsValid()) { Creator->Finish(); ++MirrorShotStep; } break;
	case 7:
		if (T > L + 16.f && Look)
		{
			const FDLAppearance Now = Look->GetAppearance();
			Result(Now.Encode() == MirrorShotExpect ? TEXT("PASS mirror look applied, body/sex/name/skin kept") : TEXT("FAIL mirror look differs from the expected merge"));
			Result(!Creator.IsValid() ? TEXT("PASS mirror screen closed after DONE") : TEXT("FAIL mirror screen still open"));
			FDLAppearance Local;
			if (!DLCreator::GetCurrentHero(Local))
			{
				Result(TEXT("INFO no living hero in the local creator save (run started without the menu)"));
			}
			else
			{
				Result(DLCreator::MergeMirrorLook(Local, Now) == Local ? TEXT("PASS local creator save follows the mirror") : TEXT("FAIL local creator save not updated"));
			}
			Shot(TEXT("Mirror_03_After.png"));
			++MirrorShotStep;
		}
		break;
	case 8:
		if (T > L + 18.f && Hero)
		{
			if (UDLDeathComponent* Death = UDLDeathComponent::FindFor(Hero))
			{
				MirrorShotDeadPawn = Hero;
				Death->ForcePermadeath();
			}
			MirrorShotMark = T;
			++MirrorShotStep;
		}
		break;
	case 9:
		if (Creator.IsValid() && CreatorMode == (uint8)EDLCreatorMode::NewHero)
		{
			Result(TEXT("PASS creator opens after a permanent death"));
			MirrorShotMark = T;
			++MirrorShotStep;
		}
		else if (T > L + 20.f)
		{
			Result(TEXT("FAIL creator did not open after a permanent death"));
			Finish();
			MirrorShotStep = 99;
		}
		break;
	case 10: if (T > L + 3.f) { Shot(TEXT("Mirror_04_NewHero.png")); ++MirrorShotStep; } break;
	case 11:
		if (T > L + 4.f && Creator.IsValid())
		{
			FRandomStream Stream(4242);
			FDLAppearance& W = Creator->GetWorking();
			W = FDLAppearance::MakeRandom(Stream, true);
			W.Name = TEXT("Mirrorborn");
			W.Sanitize();
			Creator->Refresh(EDLCreatorChange::All);
			MirrorShotExpect = W.Encode();
			Creator->Finish();
			MirrorShotMark = T;
			++MirrorShotStep;
		}
		break;
	case 12:
		if (Hero && Look && Hero != MirrorShotDeadPawn.Get() && !Hero->IsDead())
		{
			FDLAppearance Expect;
			FDLAppearance::Decode(MirrorShotExpect, Expect);
			FDLAppearance Got = Look->GetAppearance();
			// The weapon archetype rolls the kit; compare the look itself.
			Got.Archetype = Expect.Archetype;
			Result(Got.Encode() == Expect.Encode() ? TEXT("PASS the new hero has the look from the creator") : TEXT("FAIL the new hero's look differs from the creator"));
			Result(FString::Printf(TEXT("INFO new hero rose %.1f s after CREATE HERO"), T - L));
			MirrorShotMark = T;
			++MirrorShotStep;
		}
		else if (T > L + 30.f)
		{
			Result(TEXT("FAIL no new hero within 30 s of CREATE HERO"));
			Finish();
			MirrorShotStep = 99;
		}
		break;
	case 13: if (T > L + 4.f) { Shot(TEXT("Mirror_05_Respawned.png")); ++MirrorShotStep; } break;
	case 14: if (T > L + 6.f) { Finish(); ++MirrorShotStep; } break;
	default: break;
	}
}

void ADLPlayerController::RequestFreeRevive()
{
	if (HasAuthority())
	{
		// Listen host / Play Solo: no RPC needed.
		if (UDLDeathComponent* Death = UDLDeathComponent::FindFor(GetPawn()))
		{
			Death->ServerHandleFreeReviveRequest(TEXT("host controller"));
		}
		return;
	}
	SendFreeReviveRequest(false);
}

void ADLPlayerController::SendFreeReviveRequest(bool bDeferred)
{
	// A Server RPC leaves this machine only when its callspace has the Remote bit. Inside a Python call
	// (unreal.SystemLibrary.execute_console_command, or a Python-called RequestUseFreeRevive) the plugin holds an
	// FEditorScriptExecutionGuard, and AActor::GetFunctionCallspace then answers Local for every RPC: the _Implementation
	// would run on this client and nothing would reach the server (smoke test 5 Dec). One tick later the guard is gone.
	UFunction* RpcFunc = FindFunction(GET_FUNCTION_NAME_CHECKED(ADLPlayerController, Server_RequestFreeRevive));
	const int32 RpcCallspace = RpcFunc ? GetFunctionCallspace(RpcFunc, nullptr) : FunctionCallspace::Remote;
	if ((RpcCallspace & FunctionCallspace::Remote) == 0)
	{
		UWorld* World = GetWorld();
		if (!bDeferred && World)
		{
			UE_LOG(LogDeathless, Log, TEXT("Free revive request: %s cannot send Server_RequestFreeRevive now (callspace %d, not Remote; script execution guard?). Sending next tick."),
				*GetName(), RpcCallspace);
			World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]() { SendFreeReviveRequest(true); }));
		}
		else
		{
			UE_LOG(LogDeathless, Warning, TEXT("Free revive request dropped: %s still cannot send Server_RequestFreeRevive (callspace %d, NetMode %d)."),
				*GetName(), RpcCallspace, (int32)GetNetMode());
		}
		return;
	}
	UE_LOG(LogDeathless, Log, TEXT("Free revive request: %s sends Server_RequestFreeRevive%s."), *GetName(), bDeferred ? TEXT(" (deferred one tick)") : TEXT(""));
	Server_RequestFreeRevive();
}

void ADLPlayerController::Server_RequestFreeRevive_Implementation()
{
	UDLDeathComponent* Death = UDLDeathComponent::FindFor(GetPawn());
	UE_LOG(LogDeathless, Log, TEXT("Server_RequestFreeRevive from %s (pawn %s, death component %s)."), *GetName(), *GetNameSafe(GetPawn()), Death ? TEXT("found") : TEXT("missing"));
	if (Death)
	{
		Death->ServerHandleFreeReviveRequest(TEXT("ADLPlayerController::Server_RequestFreeRevive"));
	}
}

// ===================== Test scaffolding =====================

void ADLPlayerController::TickMenuShots()
{
	// -DLMenuShots: screenshots of the intro, main menu and settings page, then quit.
	const float T = GetWorld()->GetTimeSeconds();
	auto Shot = [](const TCHAR* Name)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") / Name, true, false);
	};

	if (!bInMainMenu)
	{
		// Second half of the test: we arrived in the game through the Play Solo button.
		switch (MenuShotStep)
		{
		case 0: if (T > 4.0f) { UE_LOG(LogDeathless, Log, TEXT("MENUTEST in game, pawn=%s"), *GetNameSafe(GetPawn())); TogglePauseMenu(); ++MenuShotStep; } break;
		case 1: if (T > 5.5f) { Shot(TEXT("Menu_4_Pause.png")); ++MenuShotStep; } break;
		case 2: if (T > 6.5f) { ClosePauseMenu(); UE_LOG(LogDeathless, Log, TEXT("MENUTEST pause closed, menu open=%d"), IsMenuOpen()); ++MenuShotStep; } break;
		case 3: if (T > 7.5f) { ++MenuShotStep; FPlatformMisc::RequestExit(false); } break;
		default: break;
		}
		return;
	}

	switch (MenuShotStep)
	{
	case 0: if (T > 1.6f)  { Shot(TEXT("Menu_0_Intro.png")); ++MenuShotStep; } break;
	case 1: if (T > 5.0f)  { Shot(TEXT("Menu_1_Main.png")); ++MenuShotStep; } break;
	case 2: if (T > 6.0f)  { if (Menu.IsValid()) { Menu->ShowPage(EDLMenuPage::Settings); } ++MenuShotStep; } break;
	case 3: if (T > 7.0f)  { Shot(TEXT("Menu_2_Settings.png")); ++MenuShotStep; } break;
	case 4: if (T > 8.0f)  { if (Menu.IsValid()) { Menu->ShowPage(EDLMenuPage::Join); } ++MenuShotStep; } break;
	case 5: if (T > 9.0f)  { Shot(TEXT("Menu_3_Connect.png")); ++MenuShotStep; } break;
	case 6: if (T > 10.5f) { ++MenuShotStep; UE_LOG(LogDeathless, Log, TEXT("MENUTEST pressing Play Solo")); PlaySolo(); } break;
	default: break;
	}
}
