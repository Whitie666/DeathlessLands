// DeathlessLands - WBP_PairedInvite parent. The consent prompt the PARTNER sees (mockup: ui/paired_invite.png).
// Rounded royal frame, purple border with gold bracing, edges fading out (Whitie's UI rule, 4 Dec).
//
//   [crest]  Aria invites you to a Paired Ultimate
//            "Steamheart"  (combo of your two ultimates, element icon)
//            Scalding steam cloud, 10 m, 8 s ...      style pip: Sweet / Flirty
//            [ Y  Accept ]   [ N  Decline ]          ring timer (6 s, empty = decline)
//            [ ] Always accept from Aria      Block Aria
//
// Accept / Decline are also bound to IA_PairedAccept (Y, D-pad up) and IA_PairedDecline (N, D-pad down).
// Never steals focus from combat: no mouse capture, game input stays on (Accept/Decline are their own actions).
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PairedUltimate/DLPairedTypes.h"
#include "DLPairedInviteWidget.generated.h"

class UTextBlock;
class UButton;
class UCheckBox;
class UImage;
class UDLPairedUltimateComponent;

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLPairedInviteWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Bind to the local player's paired component. The HUD calls this once. */
	UFUNCTION(BlueprintCallable, Category = "Paired") void BindTo(UDLPairedUltimateComponent* Component);

	UFUNCTION(BlueprintCallable, Category = "Paired") void Accept();
	UFUNCTION(BlueprintCallable, Category = "Paired") void Decline();
	UFUNCTION(BlueprintCallable, Category = "Paired") void BlockSender();

	/** 1 -> 0 over the timeout (for the ring material parameter "Progress"). */
	UFUNCTION(BlueprintPure, Category = "Paired") float GetTimeLeftFraction() const;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	/** BP: play the show / hide animation (fade + 0.96 -> 1.0 scale), set the element icon. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Paired") void OnShow(const FDLPairedInviteView& Invite);
	UFUNCTION(BlueprintImplementableEvent, Category = "Paired") void OnHide();

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ComboNameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ComboSummaryText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StyleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> AcceptButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> DeclineButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> BlockButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UCheckBox> AlwaysAcceptCheck;
	/** Ring timer image using M_UI_RingTimer (scalar "Progress"). */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> TimerRing;

private:
	UFUNCTION() void HandleInvite(const FDLPairedInviteView& Invite);
	UFUNCTION() void HandleClosed(const FDLPairedInviteView& Invite);
	UFUNCTION() void HandleAcceptClicked();
	UFUNCTION() void HandleDeclineClicked();
	UFUNCTION() void HandleBlockClicked();

	TWeakObjectPtr<UDLPairedUltimateComponent> Paired;
	FDLPairedInviteView Current;
	FTimerHandle BindRetryTimer;            // the PlayerState (and its component) may replicate after the HUD is built
};
