// DeathlessLands - target frame (top centre) and party / alliance frames.
//
// Target frame (WBP_TargetFrame, royal frame small, 460 px):
//   StarBadge (Image: 1 normal, 2 elite/named, 3 boss; stars in a circle before the bar)
//   NameText (name colour from the enemy data, prefix included) + LevelText ("Lv 42") + SubtitleText ("Elite")
//   BuffRow (UDLStatusRowWidget, Buffs, above the bar) / HealthBar (M_HUD_RoundedBar; red = aggressive,
//   yellow = neutral/passive, green = friendly player) + HealthText ("72 %")  / DebuffRow (Harmful, below the bar)
//   TargetOfTargetText ("▸ Isolde") optional, EnragedGlow optional (night-enraged spirits)
//
// Party frames (WBP_PartyFrames): a vertical box of WBP_PartyMember (name, level, crown for the leader, HP + mana
// bars, downed timer, small buff/debuff rows). Click = target that member, right click = player menu (spec §7b).
// Alliance frames: same member widget in compact mode, three columns (one per other party).
#pragma once

#include "CoreMinimal.h"
#include "HUD/DLHUDElementWidget.h"
#include "HUD/DLHUDBar.h"
#include "GameplayEffectTypes.h"
#include "DLTargetFrameWidget.generated.h"

class UImage;
class UTextBlock;
class UPanelWidget;
class UDLStatusRowWidget;
class APlayerState;

/** Watches one actor's health/mana attributes. Shared by the target frame and party members. */
struct FDLAttributeWatch
{
	TWeakObjectPtr<UAbilitySystemComponent> ASC;
	TArray<TPair<FGameplayAttribute, FDelegateHandle>> Handles;

	void Bind(UAbilitySystemComponent* InASC, const TArray<FGameplayAttribute>& Attrs, TFunction<void()> OnChanged);
	void Unbind();
	float Get(const FGameplayAttribute& A) const;
};

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLTargetFrameWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	virtual bool WantsContentVisible() const override { return Target.IsValid(); }

	/** target_aggro: true when a target frame of this player is on screen with a target (the canvas HUD then does
	 *  not draw its own frame). False when the WBP is missing, not built into the HUD, or hidden. */
	static bool IsShowingFor(const APlayerController* PC);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeEditModeChanged(bool bEditing) override;

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> HealthBar;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> StarBadge;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> LevelText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SubtitleText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> HealthText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TargetOfTargetText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> EnragedGlow;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UDLStatusRowWidget> BuffRow;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UDLStatusRowWidget> DebuffRow;

	/** "Target changed" sound/flash in BP. */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD") void OnTargetSwitched(const FDLHUDTargetInfo& Info);

private:
	UFUNCTION() void HandleTargetChanged(AActor* NewTarget);
	void RefreshHealth();
	void RefreshInfo();

	TWeakObjectPtr<AActor> Target;
	FDLAttributeWatch Watch;
	FDLHUDBar Bar;
	FTimerHandle InfoTimer;   // 2 Hz: level/enrage/target-of-target can change without an attribute event
	// target_aggro: the WBP's own LevelText colour, used again for player targets (enemies get the level colour).
	FSlateColor LevelTextDefaultColor;
	bool bLevelColorCached = false;
};

/** One member row. Used by both party (full) and alliance (compact) frames. */
UCLASS(Abstract)
class DEATHLESSLANDS_API UDLPartyMemberWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMember(APlayerState* PS, bool bCompact);
	APlayerState* GetMember() const { return Member.Get(); }

protected:
	virtual void NativeOnInitialized() override;   // hud_round2: adds the round portrait into the level disc
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;

	/** Right click: open the player context menu (spec §7b: inspect, trade, duel, invite, whisper ...). */
	UFUNCTION(BlueprintImplementableEvent, Category = "HUD") void OnOpenPlayerMenu(APlayerState* PS, FVector2D ScreenPosition);

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UImage> HealthBar;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> ManaBar;
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> NameText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> LevelText;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> StateText;   // "Downed 0:42", "Far away", "Offline"
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UWidget> LeaderCrown;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UDLStatusRowWidget> BuffRow;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UDLStatusRowWidget> DebuffRow;

	UPROPERTY(EditDefaultsOnly, Category = "Style") float OutOfRangeMeters = 120.f;
	UPROPERTY(EditDefaultsOnly, Category = "Style") float OutOfRangeOpacity = 0.45f;

private:
	void Rebind();
	void Refresh();
	void SlowRefresh();

	TWeakObjectPtr<APlayerState> Member;
	TWeakObjectPtr<APawn> BoundPawn;
	FDLAttributeWatch Watch;
	FDLHUDBar HP;
	FDLHUDBar MP;
	FTimerHandle SlowTimer;   // 2 Hz: range, downed timer, pawn respawn
	bool bCompact = false;

	// hud_round2: member portrait (live capture of their hero) + hero name and level filled natively.
	void UpdatePortrait();
	UPROPERTY(Transient) TObjectPtr<UImage> PortraitImage;
	UPROPERTY(Transient) TObjectPtr<class UDLHeroPortrait> Portrait;
	float PortraitSize = 44.f;
};

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLPartyFramesWidget : public UDLHUDElementWidget
{
	GENERATED_BODY()

public:
	/** false = your party (PartyFrames), true = the other parties of your alliance (AllianceFrames). */
	UPROPERTY(EditDefaultsOnly, Category = "Party") bool bAlliance = false;
	UPROPERTY(EditDefaultsOnly, Category = "Party") TSubclassOf<UDLPartyMemberWidget> MemberClass;
	/** Alliance mode: one panel per other party (WBP has 3 VerticalBoxes: Group1..Group3). */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPanelWidget> Group1;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPanelWidget> Group2;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPanelWidget> Group3;

	virtual bool WantsContentVisible() const override { return NumShown > 0; }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeEditModeChanged(bool bEditing) override;

	/** Party mode: members go here. */
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UPanelWidget> MemberList;

private:
	UFUNCTION() void HandlePartiesChanged();
	void Rebuild();
	UDLPartyMemberWidget* GetPooled(int32 Index, UPanelWidget* Parent);
	/** hud_round2: MemberClass is empty in the generated WBP_PartyFrames, so no member row was ever made (party
	 *  frames never showed after joining). Falls back to WBP_PartyMember by path (cooked with /Game/UI). */
	TSubclassOf<UDLPartyMemberWidget> ResolveMemberClass();
	UPROPERTY(Transient) TSubclassOf<UDLPartyMemberWidget> FallbackMemberClass;

	UPROPERTY() TArray<TObjectPtr<UDLPartyMemberWidget>> Pool;
	FTimerHandle BindRetry;
	int32 NumShown = 0;
};
