// DeathlessLands - ui_panels pack (7 Dec 2026): makes the Interface rows of Settings > Keybinds do something.
// Polls the player's current keys (keyboard row + its ".Pad" controller row) once per frame, like the stable and world
// map subsystems, so a rebind works at once:
//   UI.Character (-)  Character window        UI.Social (O)      Party and alliance window
//   UI.Titles (Y)     Titles and achievements UI.Leaderboard (L) Leaderboards + Hall of the Fallen
//   UI.DPSMeter (U)   show / hide the HUD DPS meter (saved in DeathlessHUD.ini)
//   UI.Chat (Enter)   type in chat            UI.ChatCommand (/) type a chat command
//   UI.ToggleHUD (F10) hide the whole HUD     UI.Screenshot (F12) screenshot to Saved/Screenshots
// Console: DL.Panel Character|Party|Titles|Leaderboards|Chat|HideHUD|Screenshot|DPS.  CVar dl.UI.Panels 0 = keys off.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Tickable.h"
#include "Panels/DLPanelBase.h"
#include "DLPanelsSubsystem.generated.h"

class UDLChatBoxWidget;

UCLASS()
class DEATHLESSLANDS_API UDLPanelsSubsystem : public ULocalPlayerSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	static UDLPanelsSubsystem* GetFor(const APlayerController* PC);

	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual UWorld* GetTickableGameObjectWorld() const override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override;
	virtual bool IsTickableWhenPaused() const override { return false; }

	void TogglePanel(EDLPanel Kind);
	void SetPanelOpen(EDLPanel Kind, bool bOpen);
	bool IsPanelOpen(EDLPanel Kind) const;

	/** Opens the chat input. bCommand = the line starts with "/" (the slash key). */
	void OpenChat(bool bCommand);
	void ToggleHUDHidden();
	bool IsHUDHidden() const { return bHUDHidden; }
	void TakeScreenshot();
	void ToggleDPSMeter();
	/** System line in the chat box (screenshots, errors). */
	void Notify(const FString& Message);

	/** The chat box calls this when typing ends: restores game input (or the cursor when a window is open). */
	void OnChatTypingEnded();
	bool IsTyping() const;

private:
	APlayerController* GetPC() const;
	void Rebind(APlayerController* PC);
	UDLPanelWindow* EnsurePanel(EDLPanel Kind);
	void EnsureChatBox();
	bool Pressed(APlayerController* PC, const TCHAR* Mapping, const FKey& Default) const;
	bool IsBusy(APlayerController* PC) const;

	TWeakObjectPtr<APlayerController> BoundPC;
	UPROPERTY(Transient) TArray<TObjectPtr<UDLPanelWindow>> Panels;   // indexed by EDLPanel
	TArray<bool> WasOpen;
	UPROPERTY(Transient) TObjectPtr<UDLChatBoxWidget> ChatBox;
	bool bHUDHidden = false;
	double ChatClosedAt = -10.0;
	TMap<TWeakObjectPtr<UUserWidget>, ESlateVisibility> HiddenWidgets;
};
