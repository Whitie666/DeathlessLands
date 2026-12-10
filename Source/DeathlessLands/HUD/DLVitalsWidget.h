// DeathlessLands - health, mana, shield and XP for your own hero. Event driven: binds GAS attribute change delegates,
// no Tick. Health under 25 % throbs (Pulse) and plays LowHealthAnim if the WBP has one.
//
// WBP_Vitals (parent UDLVitalsWidget), all rounded, half-size royal braces:
//   Frame (royal frame small) > VerticalBox
//     ├─ Overlay: HealthBar (Image, M_HUD_RoundedBar, 420x22) + HealthText ("12,480 / 15,000", Roboto Condensed 14, outline 1 px)
//     ├─ Overlay: ManaBar   (Image, M_HUD_RoundedBar, 420x14) + ManaText
//     └─ Overlay: XPBar     (Image, M_HUD_RoundedBar, 420x6, gold) + XPText ("Lv 37 · 62.4 %") [optional]
#pragma once

#include "CoreMinimal.h"
#include "HUD/DLHUDElementWidget.h"
#include "HUD/DLHUDBar.h"
#include "GameplayEffectTypes.h"
#include "DLVitalsWidget.generated.h"

class UImage;
class UTextBlock;
class UWidgetAnimation;

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLVitalsWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;   // hud_round2: builds the hero frame (portrait + name) around the bars
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* ASC) override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> HealthBar;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> ManaBar;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> XPBar;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> HealthText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> ManaText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> XPText;
	UPROPERTY(Transient, meta = (BindWidgetAnimOptional)) TObjectPtr<UWidgetAnimation> LowHealthAnim;

	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor HealthColorA = FLinearColor(0.3424f, 0.0039f, 0.0060f); // sRGB #9E0D12
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor HealthColorB = FLinearColor(0.8481f, 0.0509f, 0.0331f); // sRGB #ED4033
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor ManaColorA = FLinearColor(0.0100f, 0.0331f, 0.4480f); // sRGB #1A33B2
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor ManaColorB = FLinearColor(0.1005f, 0.2633f, 1.0000f); // sRGB #598CFF
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor XPColorA = FLinearColor(0.3185f, 0.1473f, 0.0134f); // sRGB #996B1F
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor XPColorB = FLinearColor(0.8073f, 0.5705f, 0.1960f); // sRGB #E8C77A
	UPROPERTY(EditDefaultsOnly, Category = "Style") float LowHealthFraction = 0.25f;

private:
	void Bind(UAbilitySystemComponent* ASC);
	void Unbind();
	void OnAnyAttributeChanged(const FOnAttributeChangeData& Data);
	void RefreshAll(bool bInstant);
	/** playtest_8dec: the hero's XP is a replicated int on ADLHeroCharacter, not a GAS attribute, so XPAttribute is unset
	 *  and the bar stayed collapsed. While it is unset, a 4 Hz timer reads XP / XP to next / level from the hero. */
	void PollHeroXP();
	bool RefreshHeroXP(bool bForce);

	FTimerHandle HeroXPTimer;

	/** hud_round2: hero frame. Whitie 8 Dec: "upgrade the left top corner to show character we are playing, merge it with
	 *  hp and mana bar make a portrait HP MP LVL and XP bar on the left side to the skills". Built in code around the
	 *  WBP's bars (the layout builder cannot add graphs), so no WBP rebuild is needed. dl.HUD.HeroFrame 0 = old vitals. */
	void BuildHeroFrame();
	void RefreshHeroIdentity();
	UPROPERTY(Transient) TObjectPtr<UImage> PortraitImage;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> HeroNameText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> LevelBadgeText;
	UPROPERTY(Transient) TObjectPtr<class UDLHeroPortrait> Portrait;
	FString ShownHeroName;
	int32 ShownBadgeLevel = -1;
	bool bHeroFrame = false;
	int32 LastHeroXP = -1;
	int32 LastHeroLevel = -1;

	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	TArray<TPair<FGameplayAttribute, FDelegateHandle>> Handles;
	FDLHUDBar Health;
	FDLHUDBar Mana;
	FDLHUDBar XP;
	bool bLowHealth = false;
};

/**
 * Cast bar for charge and channel (no bar for instant skills). Abilities send Event.HUD.ChargeStart /
 * ChannelStart with EventMagnitude = seconds and InstigatorTags = their Ability.* id, then Event.HUD.CastEnd.
 * Channels drain right to left, charges fill left to right. A 30 Hz timer runs only while a cast is up.
 */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLCastBarWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	virtual bool WantsContentVisible() const override { return bCasting || bFading; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeHeroChanged(APawn* Hero, UAbilitySystemComponent* ASC) override;
	virtual void NativeEditModeChanged(bool bEditing) override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> CastBar;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SpellNameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TimeText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> SpellIcon;

	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor ChargeColorA = FLinearColor(0.2633f, 0.1005f, 0.0100f); // sRGB #8C591A
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor ChargeColorB = FLinearColor(0.8073f, 0.5705f, 0.1960f); // sRGB #E8C77A
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor ChannelColorA = FLinearColor(0.0732f, 0.0134f, 0.2633f); // sRGB #4C1F8C
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor ChannelColorB = FLinearColor(0.4480f, 0.1706f, 1.0000f); // sRGB #B273FF
	UPROPERTY(EditDefaultsOnly, Category = "Style") FLinearColor InterruptedColor = FLinearColor(0.4480f, 0.0100f, 0.0072f); // sRGB #B21A14

private:
	void OnCastEvent(FGameplayTag EventTag, const struct FGameplayEventData* Payload);
	void Unbind();
	void TickCast();
	void Finish(bool bCompleted);

	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	TArray<TPair<FGameplayTag, FDelegateHandle>> Handles;
	FDLHUDBar Bar;
	FTimerHandle CastTimer;
	double CastStart = 0.0;
	float CastDuration = 0.f;
	bool bChannel = false;
	bool bCasting = false;
	bool bFading = false;
};
