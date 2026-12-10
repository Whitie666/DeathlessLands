#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "DLPlayerController.generated.h"

class SDLMenu;
class UUserWidget;
class SDLCreator;
class ADLCreatorStage;
struct FDLAppearance;

/** Owns the main menu and the pause menu, and the actions their buttons trigger. */
UCLASS()
class DEATHLESSLANDS_API ADLPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ADLPlayerController();

	// Map and game mode options used by the menu buttons.
	static const TCHAR* GameMapPath();
	static const TCHAR* GameModeOption();

	void ShowMainMenu();
	/** royal_ui_wire: opens the Slate menu straight on a page (EDLMenuPage as int: 1 Join, 2 Settings, 4 Credits).
	 *  bReturnToRoyal: BACK / Esc there brings the Royal WBP_MainMenu back instead of the Slate main page. */
	void OpenMenuPage(int32 PageIndex, bool bReturnToRoyal);
	/** royal_ui_wire: closes the Slate menu and shows the main menu again (Royal WBP when set, else Slate). */
	void ReturnToRoyalMainMenu();
	void TogglePauseMenu();
	void ClosePauseMenu();
	bool IsMenuOpen() const { return Menu.IsValid(); }
	/** hud_menus_help: in game, opens the pause menu on a page (EDLMenuPage as int, 5 = Help). Toggles it off if it is
	 *  already open on that page. Used by F1. */
	void OpenPauseMenuPage(int32 PageIndex);
	/** hud_menus_help: pause menu EDIT HUD: closes the menu and starts HUD edit mode (UDLHUDSubsystem). */
	void BeginHUDEdit();

	void PlaySolo();
	void HostGame();
	void JoinServer(const FString& Address);
	void ReturnToMainMenu();
	void QuitGame();
	void OnUserSettingsApplied();

	// ---------- Character creator ----------
	// Main menu only: swaps the menu for the creator screen and its preview room.
	void OpenCharacterCreator();
	// In game, after a permanent death (Client_OnPermadeath): the whole creator for the next hero. WaitSeconds: how long
	// the server still waits before a random hero rises (shown as a countdown).
	void OpenNewHeroCreator(float WaitSeconds);
	// In game, at a town mirror (ADLMirrorActor): hair, beard, brows, accessories and eyes of the living hero.
	void OpenMirror();
	// bCreated: a hero was made (or the mirror's DONE). Main menu: if a Play / Host / Connect button opened the creator,
	// that action now continues. In game: back to the hero and game input.
	void CloseCharacterCreator(bool bCreated);
	bool IsCreatorOpen() const { return Creator.IsValid(); }
	// The creator's CREATE HERO (Encoded look) or RANDOM HERO (empty) after a permanent death.
	void SubmitNewHero(const FString& Encoded);
	// The mirror's DONE: sends the look; the server keeps only the mirror's part of it (DLCreator::MergeMirrorLook).
	void SubmitMirrorLook(const FDLAppearance& Look);
	// The creator's MAIN MENU after a death: closes it and leaves the game (as the pause menu's Main Menu does).
	void LeaveCreatorToMainMenu();
	// Server: a hero the player asked for after joining (encoded FDLAppearance), used for the next spawn.
	const FString& GetRequestedHero() const { return RequestedHero; }
	void ClearRequestedHero() { RequestedHero.Reset(); }
	// Server: the hero sent in the join URL is used for one spawn only (death is permanent).
	bool IsJoinHeroUsed() const { return bJoinHeroUsed; }
	void MarkJoinHeroUsed() { bJoinHeroUsed = true; }
	// Only while this player has no living hero (after a permanent death): a living hero changes its look at a mirror.
	// An empty Encoded asks for a random hero. Either way the held respawn may go ahead (IsNewHeroChosen).
	UFUNCTION(Server, Reliable)
	void Server_RequestHero(const FString& Encoded);
	// Server: the player answered the creator after a death; ADLGameMode::OnHeroDied holds the respawn until then.
	bool IsNewHeroChosen() const { return bNewHeroChosen; }
	void ClearNewHeroChosen() { bNewHeroChosen = false; }
	FTimerHandle& GetRespawnHoldTimer() { return RespawnHoldTimer; }
	// Server -> owning client: the hero died for good. Opens the creator for the next one after a short look at the
	// death screen (unattended test runs answer RANDOM HERO at once).
	UFUNCTION(Client, Reliable)
	void Client_OnPermadeath(float WaitSeconds);
	// The town mirror: a living hero next to an ADLMirrorActor changes hair, beard, brows, accessories and eyes.
	// Checked, merged onto the current look, applied (replicated) and saved with the hero.
	UFUNCTION(Server, Reliable)
	void Server_ChangeLook(const FString& Encoded);
	// Server -> owning client: the mirror's answer. Applied: the local creator save takes the look. Refused: why.
	UFUNCTION(Client, Reliable)
	void Client_MirrorResult(bool bApplied, const FString& EncodedOrReason);
	// Server -> owning client: the look of the hero that just rose after a permanent death (chosen, random or timed
	// out). The local creator save makes it the current hero, so the next Play continues with it.
	UFUNCTION(Client, Reliable)
	void Client_OnNewHeroRisen(const FString& Encoded);

	// Downed: "Rise again" (the free revive button; UDLDeathComponent::RequestUseFreeRevive calls this on clients).
	// Sends Server_RequestFreeRevive on this controller's connection; nothing changes locally. If the RPC cannot leave
	// this machine right now (called from a Python script: every RPC would run locally), it is sent on the next tick.
	void RequestFreeRevive();
	// Server: the controlled pawn's death component handles it (UDLDeathComponent::ServerHandleFreeReviveRequest).
	UFUNCTION(Server, Reliable)
	void Server_RequestFreeRevive();

	// The pack HUD root widget is on screen (ADLHUD then skips its own vitals, skill bar and target frame).
	bool IsPackHUDShown() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PlayerTick(float DeltaTime) override;
	// Logging out while downed is permadeath (Whitie 4 Dec). Runs while the pawn still has its PlayerState, so the
	// grave gets the PlayerState inventory.
	virtual void PawnLeavingGame() override;

private:
	void SendFreeReviveRequest(bool bDeferred);

	void CreatePackHUDRoot();
	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> HUDRoot;

	void OpenMenu(bool bPauseMenu, int32 StartPage = 0, bool bReturnToRoyal = false);   // royal_ui_wire: + page args
	void CloseMenu();
	void TickMenuShots();

	TSharedPtr<SDLMenu> Menu;
	bool bInMainMenu = false;
	int32 MenuShotStep = 0;

	// Play buttons need a living hero; without one they open the creator and continue afterwards.
	enum class EPendingPlay : uint8 { None, Solo, Host, Join };
	bool EnsureHero(EPendingPlay Action, const FString& Address = FString());
	void TickCreatorShots();

	TSharedPtr<SDLCreator> Creator;
	TWeakObjectPtr<ADLCreatorStage> CreatorStage;
	// EDLCreatorMode of the open creator (SDLCreator.h).
	uint8 CreatorMode = 0;
	bool bHUDHiddenForCreator = false;
	bool bCameraUpdatesBeforeCreator = true;
	// The mirror the open mirror screen belongs to (null when opened from the console).
	TWeakObjectPtr<AActor> OpenMirrorActor;
	uint8 HUDRootVisibilityBefore = 0;
	void OpenCreatorScreen(uint8 Mode, const FDLAppearance* StartLook, float WaitSeconds);
	void TickInGameCreator();
	FTimerHandle DeathCreatorTimer;
	// Server
	bool bNewHeroChosen = false;
	double LastLookChangeTime = -1000.0;
	FTimerHandle RespawnHoldTimer;
	// -DLMirrorShots: mirror and new-hero test in the game world (screenshots + PASS/FAIL in the log).
	void TickMirrorShots();
	int32 MirrorShotStep = 0;
	float MirrorShotTime = 0.f;
	float MirrorShotMark = 0.f;
	FString MirrorShotExpect;
	TWeakObjectPtr<APawn> MirrorShotDeadPawn;
	TArray<FString> MirrorShotResults;
	EPendingPlay PendingPlay = EPendingPlay::None;
	FString PendingAddress;
	// The hero from the local save is the first one this controller plays; its death is permanent.
	TWeakObjectPtr<APawn> SavedHeroPawn;
	bool bSavedHeroSeen = false;
	int32 CreatorShotStep = 0;
	float CreatorShotTime = 0.f;

	FString RequestedHero;
	bool bJoinHeroUsed = false;
};
