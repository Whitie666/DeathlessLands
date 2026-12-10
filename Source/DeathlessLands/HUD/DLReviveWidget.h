// DeathlessLands - centre panel while you are Downed (core-systems death rules: 1 free revive per life, plus an ally's
// Revive skill, within 60 s; after that the hero is lost for good).
//
// WBP_ReviveCountdown (royal frame large, crest on top, centred, screen desaturates behind it via a post-process
// material param in BP if wanted):
//   TitleText       "YOU HAVE FALLEN"
//   CountdownText   "0:42"   (Cinzel 56, gold; turns red and pulses under 10 s)
//   CountdownRing   (Image, M_HUD_RadialSweep, drains with the window)
//   FreeReviveButton "Rise again (1 free revive left)"  [G / pad A]; hidden when none are left
//   HintText        "An ally with Revive can bring you back" / "No free revive left. Only an ally can save you."
//   LostPanel       shown when the window ends: "YOUR HERO IS LOST" + grave note (everything stays in the grave)
#pragma once

#include "CoreMinimal.h"
#include "HUD/DLHUDElementWidget.h"
#include "DLReviveWidget.generated.h"

class UButton;
class UImage;
class UTextBlock;
class UMaterialInstanceDynamic;

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLReviveWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	virtual bool WantsContentVisible() const override { return LifeState != 0; }

	/** Bound to the Interact / Confirm input while downed (G, pad A). */
	UFUNCTION(BlueprintCallable, Category = "Revive") void UseFreeRevive();

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* ASC) override;
	virtual void NativeEditModeChanged(bool bEditing) override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Revive") void OnDowned();
	UFUNCTION(BlueprintImplementableEvent, Category = "Revive") void OnRevived();
	UFUNCTION(BlueprintImplementableEvent, Category = "Revive") void OnHeroLost();

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> CountdownText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> HintText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> CountdownRing;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> FreeReviveButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> FreeReviveText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> LostPanel;

	/** Length of the revive window (core-systems default 60 s); only used for the ring fraction. */
	UPROPERTY(EditDefaultsOnly, Category = "Revive") float WindowSeconds = 60.f;
	UPROPERTY(EditDefaultsOnly, Category = "Revive") FLinearColor NormalColor = FLinearColor(0.8073f, 0.5705f, 0.1960f); // sRGB #E8C77A
	UPROPERTY(EditDefaultsOnly, Category = "Revive") FLinearColor UrgentColor = FLinearColor(0.7484f, 0.1005f, 0.0783f); // sRGB #E0594F

private:
	void Poll();
	UFUNCTION() void HandleFreeReviveClicked();

	TWeakObjectPtr<APawn> Hero;
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> RingMID;
	FTimerHandle PollTimer;
	int32 LifeState = 0;   // 0 alive, 1 downed, 2 dead
};
