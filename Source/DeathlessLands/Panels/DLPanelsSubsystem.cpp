// DeathlessLands - ui_panels pack. See header.
#include "Panels/DLPanelsSubsystem.h"
#include "Panels/DLPanelWindows.h"
#include "Panels/DLChat.h"
#include "Panels/DLSkillsWindow.h"   // skills_ui
#include "UI/DLDraftHost.h"   // skills_ui v2: card draft key

#include "Input/DLKeybindSubsystem.h"
#include "UI/Royal/DLRoyalWidgets.h"
#include "HUD/DLHUDSubsystem.h"
#include "HUD/DLHUDRootWidget.h"
#include "HUD/DLHUDTypes.h"
#include "HUD/DLQuickPotions.h"   // hud_round2
#include "Quests/DLDialogueComponent.h"
#include "Breach/DLDefensePlacementComponent.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"

#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UnrealClient.h"

#define LOCTEXT_NAMESPACE "DLPanels"

namespace DLPanelsPrivate
{
	TAutoConsoleVariable<int32> CVarDLPanels(TEXT("dl.UI.Panels"), 1,
		TEXT("ui_panels: 1 = Character/Party/Titles/Leaderboards/DPS/Chat/Hide HUD/Screenshot keys work, 0 = off."), ECVF_Default);

	static FAutoConsoleCommandWithWorldAndArgs CmdPanel(TEXT("DL.Panel"),
		TEXT("DL.Panel Character|Party|Titles|Leaderboards|Skills|Chat|HideHUD|Screenshot|DPS (ui_panels pack)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			UDLPanelsSubsystem* S = UDLPanelsSubsystem::GetFor(PC);
			if (!S || Args.Num() == 0) return;
			const FString& A = Args[0];
			if (A.Equals(TEXT("Character"), ESearchCase::IgnoreCase)) S->TogglePanel(EDLPanel::Character);
			else if (A.Equals(TEXT("Party"), ESearchCase::IgnoreCase)) S->TogglePanel(EDLPanel::Party);
			else if (A.Equals(TEXT("Titles"), ESearchCase::IgnoreCase)) S->TogglePanel(EDLPanel::Titles);
			else if (A.StartsWith(TEXT("Leader"), ESearchCase::IgnoreCase)) S->TogglePanel(EDLPanel::Leaderboards);
			else if (A.Equals(TEXT("Skills"), ESearchCase::IgnoreCase)) S->TogglePanel(EDLPanel::Skills);
			else if (A.Equals(TEXT("Chat"), ESearchCase::IgnoreCase)) S->OpenChat(false);
			else if (A.Equals(TEXT("HideHUD"), ESearchCase::IgnoreCase)) S->ToggleHUDHidden();
			else if (A.Equals(TEXT("Screenshot"), ESearchCase::IgnoreCase)) S->TakeScreenshot();
			else if (A.Equals(TEXT("DPS"), ESearchCase::IgnoreCase)) S->ToggleDPSMeter();
		}));

	static UClass* PanelClass(EDLPanel Kind)
	{
		switch (Kind)
		{
		case EDLPanel::Character:    return UDLCharacterWindow::StaticClass();
		case EDLPanel::Party:        return UDLPartyWindow::StaticClass();
		case EDLPanel::Titles:       return UDLTitlesWindow::StaticClass();
		case EDLPanel::Leaderboards: return UDLLeaderboardWindow::StaticClass();
		case EDLPanel::Skills:       return UDLSkillsWindow::StaticClass();
		default:                     return nullptr;
		}
	}
}
using namespace DLPanelsPrivate;

UDLPanelsSubsystem* UDLPanelsSubsystem::GetFor(const APlayerController* PC)
{
	const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
	return LP ? LP->GetSubsystem<UDLPanelsSubsystem>() : nullptr;
}

void UDLPanelsSubsystem::Deinitialize()
{
	for (UDLPanelWindow* W : Panels) if (W) W->RemoveFromParent();
	Panels.Reset();
	if (ChatBox) ChatBox->RemoveFromParent();
	ChatBox = nullptr;
	Super::Deinitialize();
}

TStatId UDLPanelsSubsystem::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLPanelsSubsystem, STATGROUP_Tickables); }

UWorld* UDLPanelsSubsystem::GetTickableGameObjectWorld() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	return LP ? LP->GetWorld() : nullptr;
}

bool UDLPanelsSubsystem::IsTickable() const
{
	return !HasAnyFlags(RF_ClassDefaultObject) && GetLocalPlayer() != nullptr;
}

APlayerController* UDLPanelsSubsystem::GetPC() const
{
	const ULocalPlayer* LP = GetLocalPlayer();
	UWorld* World = LP ? LP->GetWorld() : nullptr;
	return (LP && World) ? LP->GetPlayerController(World) : nullptr;
}

void UDLPanelsSubsystem::Rebind(APlayerController* PC)
{
	// Travel: the old widgets belong to the old world.
	for (UDLPanelWindow* W : Panels) if (W) W->RemoveFromParent();
	Panels.Reset();
	Panels.SetNum(static_cast<int32>(EDLPanel::MAX));
	WasOpen.Init(false, static_cast<int32>(EDLPanel::MAX));
	if (ChatBox) ChatBox->RemoveFromParent();
	ChatBox = nullptr;
	HiddenWidgets.Reset();
	bHUDHidden = false;
	BoundPC = PC;
}

bool UDLPanelsSubsystem::Pressed(APlayerController* PC, const TCHAR* Mapping, const FKey& Default) const
{
	const ULocalPlayer* LP = PC->GetLocalPlayer();
	const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
	FKey Key = Default;
	FKey Pad;
	if (Keys && Keys->HasMappableRows())
	{
		// The keybind table is there: its keys win, and an action set to None stays unbound.
		Key = Keys->GetKeyForDevice(FName(Mapping), false);
		Pad = Keys->GetKeyForDevice(FName(Mapping), true);
	}
	return (Key.IsValid() && PC->WasInputKeyJustPressed(Key)) || (Pad.IsValid() && Pad != Key && PC->WasInputKeyJustPressed(Pad));
}

bool UDLPanelsSubsystem::IsBusy(APlayerController* PC) const
{
	if (PC->IsPaused()) return true;
	if (const UDLDialogueComponent* D = PC->FindComponentByClass<UDLDialogueComponent>()) { if (D->IsOpen()) return true; }
	const ULocalPlayer* LP = PC->GetLocalPlayer();
	if (const UDLHUDSubsystem* H = LP ? LP->GetSubsystem<UDLHUDSubsystem>() : nullptr) { if (H->IsEditing()) return true; }
	return false;
}

bool UDLPanelsSubsystem::IsTyping() const
{
	return ChatBox && ChatBox->IsTyping();
}

void UDLPanelsSubsystem::Tick(float DeltaTime)
{
	APlayerController* PC = GetPC();
	if (!PC || !PC->IsLocalController() || !PC->PlayerState) return;
	if (BoundPC.Get() != PC) Rebind(PC);
	EnsureChatBox();

	// Escape (Royal CloseTop) hides a window without telling us: stop its timer.
	for (int32 i = 0; i < Panels.Num(); ++i)
	{
		const bool bOpen = IsPanelOpen(static_cast<EDLPanel>(i));
		if (WasOpen.IsValidIndex(i) && WasOpen[i] && !bOpen && Panels[i]) Panels[i]->OnShown(false);
		if (WasOpen.IsValidIndex(i)) WasOpen[i] = bOpen;
	}

	if (CVarDLPanels.GetValueOnGameThread() == 0 || IsTyping() || IsBusy(PC)) return;
	const UWorld* World = PC->GetWorld();
	const double Now = World ? World->GetRealTimeSeconds() : 0.0;

	// crouch_climb (Whitie 8 Dec "remove C from default on Profile/Character screen"): C is crouch. The Character row
	// has no default key any more (P opens the profile below); a key the player binds to the row still works.
	if (Pressed(PC, TEXT("UI.Character"), EKeys::Invalid)) TogglePanel(EDLPanel::Character);
	{
		// hud_round2 (Whitie 8 Dec "try the P menu for profile"): P opens the hero profile (Character window). A keybind row
		// "UI.Profile" wins once the input table has one. While a loot roll card waits, P stays "Pass" (Royal UI).
		const ULocalPlayer* LP = PC->GetLocalPlayer();
		const UDLRoyalWindowSubsystem* Royal = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
		const bool bRollWaits = Royal && Royal->IsLootRollAwaitingChoice();
		const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
		const bool bHasRow = Keys && Keys->HasMappableRows() && Keys->GetKeyForDevice(TEXT("UI.Profile"), false).IsValid();
		const bool bProfile = bHasRow ? Pressed(PC, TEXT("UI.Profile"), EKeys::P) : PC->WasInputKeyJustPressed(EKeys::P);
		if (bProfile && !bRollWaits) TogglePanel(EDLPanel::Character);
	}
	UDLQuickPotionsWidget::PollKeys(PC);   // hud_round2: Z / X drink the two quick potions (not while typing or busy)
	if (Pressed(PC, TEXT("UI.Social"), EKeys::O)) TogglePanel(EDLPanel::Party);
	if (Pressed(PC, TEXT("UI.Leaderboard"), EKeys::L)) TogglePanel(EDLPanel::Leaderboards);
	if (Pressed(PC, TEXT("UI.DPSMeter"), EKeys::U)) ToggleDPSMeter();
	if (Pressed(PC, TEXT("UI.ToggleHUD"), EKeys::F10)) ToggleHUDHidden();
	if (Pressed(PC, TEXT("UI.Screenshot"), EKeys::F12)) TakeScreenshot();
	{
		// Y also accepts a paired-ultimate invite while one is pending (DLHUD): the invite keeps it then.
		const UDLPairedUltimateComponent* Paired = PC->GetPawn() ? UDLPairedUltimateComponent::FindFor(PC->GetPawn()) : nullptr;
		const bool bInvite = Paired && Paired->HasIncomingInvite();
		if (!bInvite && Pressed(PC, TEXT("UI.Titles"), EKeys::Y)) TogglePanel(EDLPanel::Titles);
	}
	{
		// skills_ui v2 (Whitie 8 Dec "lets put the cards on unused letter and skills at K"): V opens / puts away the stored
		// card draft; K (UI.Skills) is the Skills and cards window. A keybind row "UI.CardDraft" wins once the input
		// table has one; until then UDLSkillUISettings::CardDraftKey (V).
		const ULocalPlayer* LP = PC->GetLocalPlayer();
		const UDLKeybindSubsystem* Keys = LP ? LP->GetSubsystem<UDLKeybindSubsystem>() : nullptr;
		const FKey Fallback = UDLSkillUISettings::Get()->CardDraftKey;
		const bool bHasRow = Keys && Keys->HasMappableRows() && Keys->GetKeyForDevice(TEXT("UI.CardDraft"), false).IsValid();
		const bool bDraftKey = bHasRow ? Pressed(PC, TEXT("UI.CardDraft"), Fallback) : (Fallback.IsValid() && PC->WasInputKeyJustPressed(Fallback));
		if (bDraftKey)
		{
			if (UDLDraftHostComponent* Host = PC->GetPawn() ? PC->GetPawn()->FindComponentByClass<UDLDraftHostComponent>() : nullptr)
			{
				Host->ToggleCardDraft();
			}
		}
	}
	// Chat: not right after a line was sent with the same Enter, and not while Enter places a town defense.
	if (Now - ChatClosedAt > 0.25)
	{
		const UDLDefensePlacementComponent* Place = PC->FindComponentByClass<UDLDefensePlacementComponent>();
		const bool bPlacing = Place && Place->IsPlacing();
		if (!bPlacing && Pressed(PC, TEXT("UI.Chat"), EKeys::Enter)) OpenChat(false);
		else if (Pressed(PC, TEXT("UI.ChatCommand"), EKeys::Slash)) OpenChat(true);
	}
}

// ------------------------------------------------------------------------------------------------ windows

UDLPanelWindow* UDLPanelsSubsystem::EnsurePanel(EDLPanel Kind)
{
	APlayerController* PC = GetPC();
	const int32 Index = static_cast<int32>(Kind);
	if (!PC || !Panels.IsValidIndex(Index)) return nullptr;
	if (Panels[Index]) return Panels[Index];
	UClass* Cls = PanelClass(Kind);
	if (!Cls) return nullptr;

	const int32 Z = UDLPanelSettings::Get()->ZOrder;
	UUserWidget* W = nullptr;
	const ULocalPlayer* LP = GetLocalPlayer();
	if (UDLRoyalWindowSubsystem* RW = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr)
	{
		W = RW->MakeWindow(TSoftClassPtr<UUserWidget>(Cls), Z);
	}
	if (!W)
	{
		W = CreateWidget<UUserWidget>(PC, Cls);
		if (W) { W->AddToPlayerScreen(Z); W->SetVisibility(ESlateVisibility::Collapsed); }
	}
	UDLPanelWindow* P = Cast<UDLPanelWindow>(W);
	if (P) P->Kind = Kind;
	Panels[Index] = P;
	return P;
}

bool UDLPanelsSubsystem::IsPanelOpen(EDLPanel Kind) const
{
	const int32 Index = static_cast<int32>(Kind);
	const UUserWidget* W = Panels.IsValidIndex(Index) ? Panels[Index].Get() : nullptr;
	return W && W->IsInViewport() && W->GetVisibility() != ESlateVisibility::Collapsed && W->GetVisibility() != ESlateVisibility::Hidden;
}

void UDLPanelsSubsystem::SetPanelOpen(EDLPanel Kind, bool bOpen)
{
	UDLPanelWindow* W = bOpen ? EnsurePanel(Kind) : (Panels.IsValidIndex(static_cast<int32>(Kind)) ? Panels[static_cast<int32>(Kind)].Get() : nullptr);
	if (!W || IsPanelOpen(Kind) == bOpen) return;
	const ULocalPlayer* LP = GetLocalPlayer();
	UDLRoyalWindowSubsystem* RW = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
	if (RW && RW->IsRoyalUIActive())
	{
		RW->ShowWindow(W, bOpen);   // stack: Escape, cursor, open/close sounds
	}
	else if (APlayerController* PC = GetPC())
	{
		W->SetVisibility(bOpen ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
		PC->SetShowMouseCursor(bOpen);
		if (bOpen) { FInputModeGameAndUI M; M.SetHideCursorDuringCapture(false); PC->SetInputMode(M); }
		else PC->SetInputMode(FInputModeGameOnly());
	}
	W->OnShown(bOpen);
	const int32 Index = static_cast<int32>(Kind);
	if (WasOpen.IsValidIndex(Index)) WasOpen[Index] = bOpen;
}

void UDLPanelsSubsystem::TogglePanel(EDLPanel Kind)
{
	SetPanelOpen(Kind, !IsPanelOpen(Kind));
}

// ------------------------------------------------------------------------------------------------ chat

void UDLPanelsSubsystem::EnsureChatBox()
{
	if (ChatBox) return;
	APlayerController* PC = GetPC();
	if (!PC) return;
	ChatBox = CreateWidget<UDLChatBoxWidget>(PC, UDLChatBoxWidget::StaticClass());
	if (ChatBox)
	{
		ChatBox->AddToPlayerScreen(6);   // under the Royal windows, over the world
		ChatBox->ApplyHUDLayout();
		if (bHUDHidden) ChatBox->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UDLPanelsSubsystem::OpenChat(bool bCommand)
{
	EnsureChatBox();
	APlayerController* PC = GetPC();
	if (!ChatBox || !PC) return;
	if (bHUDHidden) ToggleHUDHidden();   // typing into an invisible box helps nobody
	ChatBox->BeginTyping(PC, bCommand);
}

void UDLPanelsSubsystem::OnChatTypingEnded()
{
	APlayerController* PC = GetPC();
	if (const UWorld* World = PC ? PC->GetWorld() : nullptr) ChatClosedAt = World->GetRealTimeSeconds();
	if (!PC) return;
	const ULocalPlayer* LP = GetLocalPlayer();
	const UDLRoyalWindowSubsystem* RW = LP ? LP->GetSubsystem<UDLRoyalWindowSubsystem>() : nullptr;
	bool bWindowOpen = RW && RW->HasOpenWindow();
	for (int32 i = 0; i < Panels.Num(); ++i) bWindowOpen |= IsPanelOpen(static_cast<EDLPanel>(i));
	if (bWindowOpen)
	{
		FInputModeGameAndUI M;
		M.SetHideCursorDuringCapture(false);
		PC->SetInputMode(M);
		PC->SetShowMouseCursor(true);
	}
	else
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->SetShowMouseCursor(false);
	}
}

void UDLPanelsSubsystem::Notify(const FString& Message)
{
	APlayerController* PC = GetPC();
	if (UDLChatComponent* Chat = PC ? PC->FindComponentByClass<UDLChatComponent>() : nullptr) Chat->AddSystemLine(Message);
}

// ------------------------------------------------------------------------------------------------ HUD, screenshot, DPS

void UDLPanelsSubsystem::ToggleHUDHidden()
{
	APlayerController* PC = GetPC();
	if (!PC) return;
	bHUDHidden = !bHUDHidden;
	if (AHUD* Hud = PC->GetHUD()) Hud->bShowHUD = !bHUDHidden;   // canvas HUD: nameplates, prompts, floating text

	if (bHUDHidden)
	{
		TArray<UUserWidget*> Roots;
		UWidgetBlueprintLibrary::GetAllWidgetsOfClass(PC, Roots, UDLHUDRootWidget::StaticClass(), true);
		if (ChatBox) Roots.Add(ChatBox);
		for (UUserWidget* W : Roots)
		{
			if (!W || W->GetVisibility() == ESlateVisibility::Collapsed) continue;
			HiddenWidgets.Add(W, W->GetVisibility());
			W->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	else
	{
		for (const TPair<TWeakObjectPtr<UUserWidget>, ESlateVisibility>& It : HiddenWidgets)
		{
			if (UUserWidget* W = It.Key.Get()) W->SetVisibility(It.Value);
		}
		HiddenWidgets.Reset();
	}
}

void UDLPanelsSubsystem::TakeScreenshot()
{
	// Saved/Screenshots/<Platform>/ScreenShotNNNNN.png, with the HUD as it is on screen (F10 first for a clean shot).
	FScreenshotRequest::RequestScreenshot(true);
	Notify(LOCTEXT("Shot", "Screenshot saved (Saved/Screenshots).").ToString());
}

void UDLPanelsSubsystem::ToggleDPSMeter()
{
	UDLHUDSubsystem* H = UDLHUDSubsystem::Get(GetPC());
	if (!H) return;
	FDLHUDElementLayout L = H->GetLayout(EDLHUDElement::DPSMeter);
	L.bVisible = !L.bVisible;
	H->SetLayout(EDLHUDElement::DPSMeter, L, true);   // remembered in DeathlessHUD.ini
}

#undef LOCTEXT_NAMESPACE
