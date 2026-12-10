// DeathlessLands - R5 group 5: the quest and crafting controls and canvas overlay that need no UMG asset.
// One per PlayerController (DLHosts::AddPlayerControllerComponents).
//
// Keys (local player, its own mapping context, so the hero input is untouched):
//   J          quest journal          -> UDLDialogueComponent::ToggleQuestJournal
//   T          emote                  -> server credits the current Emote quest steps near you
//   B          Return Spell picker    (the hero's B handler calls ToggleReturnPickerFor; list of attuned Waystones)
//   While a picker is open: 1-9 pick, Up/Down (D-pad) move, Enter (A / Cross) confirm, Esc (B / Circle) close.
// The Dungeon Reset Scroll opens the same picker with your lockouts (UDLInventoryComponent::OnConsumableNeedsUI).
//
// Overlay (ADLHUD::DrawHUD calls DrawHUDOverlay): canvas quest journal when WBP_QuestJournal is missing, NPC quest markers (! ? from GetMarkerStateForLocalHero), NPC bark
// bubbles (OnBark), enemy kill markers (9/15, !, boss) sent by the server, the Return arrival fade (OnReturnArrival)
// and the picker.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InputCoreTypes.h"
#include "Quests/QuestTypes.h"
#include "DLQuestControlsComponent.generated.h"

class AHUD;
class UCanvas;
class APawn;
class APlayerController;
class UInputAction;
class UInputMappingContext;
class UDLQuestNPCComponent;

/** Server -> owner: one enemy near the hero that a current kill step wants. */
USTRUCT()
struct FDLQuestKillMarker
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<AActor> Enemy = nullptr;
	UPROPERTY() EQuestMarker Type = EQuestMarker::Green;
	UPROPERTY() int16 Current = 0;
	UPROPERTY() int16 Needed = 0;
	UPROPERTY() bool bBoss = false;
	UPROPERTY() bool bNamed = false;
};

/** Forwards one NPC's OnBark to the controls component with the speaker (the delegate has no sender). */
UCLASS()
class DEATHLESSLANDS_API UDLQuestBarkListener : public UObject
{
	GENERATED_BODY()
public:
	TWeakObjectPtr<UDLQuestNPCComponent> NPC;
	TWeakObjectPtr<class UDLQuestControlsComponent> Owner;
	UFUNCTION() void HandleBark(const FText& Line);
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLQuestControlsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLQuestControlsComponent();

	static UDLQuestControlsComponent* FindFor(const AActor* PawnOrController);

	/** Hero B handler: opens / closes the Return Spell picker. False if this player has no controls component. */
	static bool ToggleReturnPickerFor(APawn* Hero);

	/** ADLHUD::DrawHUD. Draws the overlay of the HUD owner's controls component. */
	static void DrawHUDOverlay(AHUD* HUD, UCanvas* Canvas, APawn* Hero, float UIScale);

	UFUNCTION(BlueprintCallable, Category = "Quest Controls") void ToggleReturnPicker();
	UFUNCTION(BlueprintCallable, Category = "Quest Controls") void OpenResetScrollPicker(bool bRaid);
	UFUNCTION(BlueprintCallable, Category = "Quest Controls") void ClosePicker();
	UFUNCTION(BlueprintPure, Category = "Quest Controls") bool IsPickerOpen() const { return PickerMode != EPicker::None; }
	UFUNCTION(BlueprintCallable, Category = "Quest Controls") void ToggleJournal();
	UFUNCTION(BlueprintCallable, Category = "Quest Controls") void Emote();

	void AddBark(UDLQuestNPCComponent* NPC, const FText& Line);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(Server, Reliable) void Server_Emote();
	UFUNCTION(Client, Reliable) void Client_EmoteResult(bool bCredited);
	UFUNCTION(Client, Unreliable) void Client_KillMarkers(const TArray<FDLQuestKillMarker>& Markers);

	UFUNCTION() void HandleReturnArrival(FName WaystoneId, bool bReady);
	UFUNCTION() void HandleConsumableNeedsUI(FName Effect, const FGuid& EntryId);

private:
	enum class EPicker : uint8 { None, Return, ResetScroll };
	struct FPickerRow { FName Id; FString Label; bool bEnabled = true; };
	struct FBark { TWeakObjectPtr<AActor> Speaker; FString Text; double Until = 0.0; };

	APlayerController* GetPC() const;
	void TrySetupLocal();
	void SetPickerInput(bool bOpen);
	void PickIndex(int32 Index);
	void MoveSelection(int32 Delta);
	void ConfirmSelection();
	void RefreshBarkListeners();
	void ServerBuildKillMarkers();
	void Draw(AHUD* HUD, UCanvas* Canvas, APawn* Hero, float S);
	void DrawPicker(UCanvas* Canvas, float S);
	void DrawJournal(UCanvas* Canvas, float S);
	/** quest_markers_autostart: animated §7a icons over quest NPCs (shape per type, NPC name close up). */
	void DrawNPCMarkers(UCanvas* Canvas, APawn* Hero, float S);
	/** quest_markers_autostart: "New campaign quest" / "Quest accepted" banner (drains UDLQuestComponent::PopStartedBanners). */
	void DrawStartedBanner(UCanvas* Canvas, float S);

	// Input handlers (UEnhancedInputComponent::BindAction needs member functions).
	void OnJournalKey() { ToggleJournal(); }
	void OnEmoteKey() { Emote(); }
	void OnPick1() { PickIndex(0); } void OnPick2() { PickIndex(1); } void OnPick3() { PickIndex(2); }
	void OnPick4() { PickIndex(3); } void OnPick5() { PickIndex(4); } void OnPick6() { PickIndex(5); }
	void OnPick7() { PickIndex(6); } void OnPick8() { PickIndex(7); } void OnPick9() { PickIndex(8); }
	void OnPickUp() { MoveSelection(-1); }
	void OnPickDown() { MoveSelection(1); }
	void OnPickConfirm() { ConfirmSelection(); }
	void OnPickClose() { ClosePicker(); }

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> ControlsContext;
	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> PickerContext;
	UPROPERTY(Transient) TArray<TObjectPtr<UInputAction>> Actions;
	// ui_keys_rebind: J / T follow Settings > Keybinds ("Quest journal" UI.Quests, "Emote wheel" Emote).
	UPROPERTY(Transient) TObjectPtr<UInputAction> JournalAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> EmoteAction;
	FKey JournalKeyMapped;
	FKey EmoteKeyMapped;
	/** Re-map J / T when the player rebinds them (called at setup and once a second). */
	void SyncRebindableKeys(class UEnhancedInputLocalPlayerSubsystem* Sub);
	UPROPERTY(Transient) TArray<TObjectPtr<UDLQuestBarkListener>> BarkListeners;

	bool bLocalSetupDone = false;
	bool bArrivalBound = false;
	bool bInventoryBound = false;
	FTimerHandle SetupTimer;
	FTimerHandle MarkerTimer;

	EPicker PickerMode = EPicker::None;
	TArray<FPickerRow> PickerRows;
	int32 PickerSelection = 0;
	FString PickerTitle;
	bool bPickerRaid = false;
	/** The picker context stays until its keys are released, else the 1 that picked a town also casts skill 1. */
	bool bPickerRemovePending = false;

	TArray<FBark> Barks;
	double NextBarkRefresh = 0.0;

	TArray<FDLQuestKillMarker> KillMarkers;
	double KillMarkersTime = 0.0;

	// quest_markers_autostart: per NPC line-of-sight cache (trace at most 4x a second) and smoothed fade.
	struct FMarkerVis { double NextTrace = 0.0; bool bBlocked = false; float Alpha = 0.f; };
	TMap<TWeakObjectPtr<const AActor>, FMarkerVis> MarkerVis;
	double NextMarkerVisCleanup = 0.0;
	// quest_markers_autostart: queued "quest started" banners; the first one shows for BannerSeconds.
	struct FStartedBannerView { FName QuestId; bool bAuto = false; double Start = -1.0; };
	TArray<FStartedBannerView> StartedBanners;

	// J without a WBP_QuestJournal asset: a canvas list of the active quests.
	bool bCanvasJournal = false;
	int8 JournalWidgetState = -1;   // -1 unknown, 0 no widget class, 1 widget class loads

	// Return arrival fade: 0..1 black, target set by OnReturnArrival.
	float FadeAlpha = 0.f;
	float FadeTarget = 0.f;
	FString FadeText;
};
