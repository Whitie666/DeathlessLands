// DeathlessLands - card draft UI host (R5 group 1 skills-hud).
//
// UDLSkillComponent queues level-up / quest / NPC card drafts on the server; this local-only component on the hero
// shows them:
//  * a "Draft ready" badge (top centre, clickable) with the queued count and the open key (V = UDLSkillUISettings::CardDraftKey / row UI.CardDraft),
//  * short toasts for UDLSkillComponent::OnDraftNotify (queued, combat time limit, re-open cooldown, fight over),
//  * the draft window while a draft is open: UDLDraftFallbackWidget, the Royal card draft window built in C++/Slate
//    (fix pack card_draft_royal, 7 Dec: holo cards with quality rim, skill icon, value changes, cursed tag, Reroll
//    Crystal, Back, Later; learn 1 of 3 spells, pick the spell to upgrade, pick 1 of 3 cards). No WBP is needed.
//    WBP_CardDraft (UDLSkillUISettings::CardDraftWidgetClass) is used only when it really draws cards (its CardClass is
//    set); the Royal kit shell has none, so it is skipped.
// Created by ADLHeroCharacter::SetupPackSkillInput (owning client / listen host only; never on a dedicated server).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Blueprint/UserWidget.h"
#include "Components/Widget.h"
#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "Abilities/DLSkillComponent.h"
#include "DLDraftHost.generated.h"

class UButton;
class UTextBlock;
class UVerticalBox;
class UHorizontalBox;
class UTexture2D;
class SBox;
class SWidget;
struct FSlateBrush;
struct FDLDraftCardLook;

UCLASS(config = Game, defaultconfig, meta = (DisplayName = "DeathlessLands Skill UI"))
class DEATHLESSLANDS_API UDLSkillUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLSkillUISettings* Get() { return GetDefault<UDLSkillUISettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	/** WBP_CardDraft (child of UDLCardDraftWidget). Used only when bUseCardDraftWBP is on AND its CardClass is set;
	 *  else the C++ Royal card window. */
	UPROPERTY(Config, EditAnywhere, Category = "Draft", meta = (AllowAbstract = "false"))
	TSoftClassPtr<UUserWidget> CardDraftWidgetClass;
	/** skills_ui (8 Dec, build 1903): the kit WBP_CardDraft got a CardClass but its blueprint never draws the spell
	 *  stages (level 2 showed only "Reroll (0)" / "Later" on a full-screen panel). Off = always the C++ Royal card
	 *  window, which draws every stage. Turn on only for a WBP that really implements OnStageChanged. */
	UPROPERTY(Config, EditAnywhere, Category = "Draft") bool bUseCardDraftWBP = false;
	/** Show the "Draft ready" badge while drafts are stored. */
	UPROPERTY(Config, EditAnywhere, Category = "Draft") bool bShowDraftBadge = true;
	/** Seconds a draft toast (queued, combat limit...) stays on screen. */
	UPROPERTY(Config, EditAnywhere, Category = "Draft", meta = (ClampMin = "0.5")) float ToastSeconds = 4.f;
	/** Top offset of the badge in viewport pixels (below the target frame). */
	UPROPERTY(Config, EditAnywhere, Category = "Draft") float BadgeTopOffset = 96.f;
	/** card_draft_royal: clicks on a card are ignored this long after the cards appear (no accidental pick mid-fight). */
	UPROPERTY(Config, EditAnywhere, Category = "Draft", meta = (ClampMin = "0")) float CardArmSeconds = 0.35f;
	/** card_draft_royal: alpha of the screen dim behind the card window (the world keeps running; clicks pass through it). */
	UPROPERTY(Config, EditAnywhere, Category = "Draft", meta = (ClampMin = "0", ClampMax = "1")) float ScrimAlpha = 0.35f;
	/** skills_ui v2 (Whitie 8 Dec "lets put the cards on unused letter and skills at K"): the card draft key. A keybind
	 *  row "UI.CardDraft" wins once the input table has one; until then this key (V was free: no game or UI key uses it). */
	UPROPERTY(Config, EditAnywhere, Category = "Draft") FKey CardDraftKey = EKeys::V;
};

/** What a button of the fallback window / badge does (not reflected). */
enum class EDLDraftButtonAction : uint8 { ChooseSkill, ChooseTarget, PickCard, Reroll, Back, Later, OpenNext };

/** One clickable option of the fallback window (UButton::OnClicked has no payload). */
UCLASS()
class DEATHLESSLANDS_API UDLDraftButtonProxy : public UObject
{
	GENERATED_BODY()

public:
	TWeakObjectPtr<UDLSkillComponent> Skills;
	TWeakObjectPtr<class UDLDraftFallbackWidget> Window;
	EDLDraftButtonAction Action = EDLDraftButtonAction::Later;
	int32 Index = INDEX_NONE;
	FName Name;

	UFUNCTION() void HandleClicked();
};

/** Hosts a Slate tree inside UMG (the Royal card window is Slate, built in code). */
UCLASS()
class DEATHLESSLANDS_API UDLDraftSlateHost : public UWidget
{
	GENERATED_BODY()

public:
	void SetContent(const TSharedRef<SWidget>& Content);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

	TSharedPtr<SBox> Box;
	TSharedPtr<SWidget> Pending;
};

/**
 * Royal card draft window (C++/Slate, no WBP; fix pack card_draft_royal). Rounded plum panel with purple ring and gold
 * braces (DLRoyalSlate::Frame), light dim behind it (clicks pass through: the game never pauses, drafts are allowed in
 * combat). Holo cards: rim in the card quality colour that pulses with the quality's foil preset (rainbow sweep on the
 * top qualities), hover lifts the card, cards fade/slide in one after another. Stages: learn a new spell (1 of 3),
 * choose the spell to upgrade (or General), choose 1 of 3 cards (Cursed cards are optional picks beside the others).
 * Footer: Reroll (Reroll Crystals), Back, Later (keeps the draft stored with the same offers).
 */
UCLASS()
class DEATHLESSLANDS_API UDLDraftFallbackWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual bool Initialize() override;
	/** Rebuild the window when the replicated draft changed (cheap signature check, called by the host). */
	void Refresh(UDLSkillComponent* Skills);
	/** Back from the card stage to the spell list (local only, like UDLCardDraftWidget::Back). */
	void ShowTargetsAgain() { bShowTargets = true; Signature.Reset(); }
	/** A target was chosen: show what the server sends (the card stage) again. */
	void ClearTargetsOverride() { bShowTargets = false; Signature.Reset(); }
	/** A pick was sent: ignore further clicks until the server answers. */
	void MarkPickSent() { bPickSent = true; PickSentTime = FPlatformTime::Seconds(); }
	/** skills_ui v2: a pick the server refused (stage changed under it, packet lost) must not lock the window: after
	 *  2 s without an answer the cards take clicks again (the server ignores a second pick of a finished stage). */
	bool IsPickSent() const { return bPickSent && FPlatformTime::Seconds() - PickSentTime < 2.0; }
	/** A card / spell / footer button was clicked. */
	void HandleAction(EDLDraftButtonAction Action, int32 Index, FName Name);

protected:
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;

	TSharedRef<SWidget> BuildStage(UDLSkillComponent* Skills, const FDLDraftState& D, EDLDraftStage Stage, FText& OutTitle, FText& OutSubtitle);
	TSharedRef<SWidget> MakeCard(int32 Index, const FDLDraftCardLook& Look, EDLDraftButtonAction Action, FName Name);
	TSharedRef<SWidget> MakeFooterButton(const FText& Label, EDLDraftButtonAction Action, bool bEnabled);
	const FSlateBrush* GetIconBrush(FName Skill, float Size);

	UPROPERTY(Transient) TObjectPtr<UDLDraftSlateHost> Host;
	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> IconRefs;
	TArray<TSharedPtr<FSlateBrush>> IconBrushes;
	TWeakObjectPtr<UDLSkillComponent> BoundSkills;
	FString Signature;
	double StageOpenTime = 0.0;
	bool bShowTargets = false;
	bool bPickSent = false;
	double PickSentTime = 0.0;
};

/** "Draft ready" badge + toast line, built in C++. */
UCLASS()
class DEATHLESSLANDS_API UDLDraftBadgeWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual bool Initialize() override;
	void SetBadge(int32 Count, const FText& KeyLabel, UDLSkillComponent* Skills);
	void SetToast(const FText& Text);

protected:
	UPROPERTY(Transient) TObjectPtr<UButton> BadgeButton;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> BadgeText;
	UPROPERTY(Transient) TObjectPtr<UTextBlock> ToastText;
	UPROPERTY(Transient) TObjectPtr<UDLDraftButtonProxy> BadgeProxy;
	int32 ShownCount = -1;
};

UCLASS(ClassGroup = (DeathlessLands))
class DEATHLESSLANDS_API UDLDraftHostComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLDraftHostComponent();

	/** Key K (row UI.Skills): the Skills and cards window (card collection first). An open draft is put away ("Later"). */
	void ToggleDraft();
	/** Card draft key (V, UDLSkillUISettings::CardDraftKey / row UI.CardDraft): open the next stored draft, or close
	 *  ("Later") the open one. */
	void ToggleCardDraft();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

protected:
	APlayerController* GetLocalPC() const;
	UDLSkillComponent* GetSkills() const;
	void ShowToast(const FText& Text);
	void OpenWindow(UDLSkillComponent* Skills);
	void CloseWindow();
	FText GetOpenKeyLabel() const;

	UFUNCTION() void HandleDraftNotify(EDLDraftNotify Kind, int32 QueuedCount, float Seconds);

	UPROPERTY(Transient) TObjectPtr<UDLDraftBadgeWidget> Badge;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> Window;
	/** WBP_CardDraft once resolved (null = fallback window); the soft path is tried once per host. */
	UPROPERTY(Transient) TSubclassOf<UUserWidget> WindowClass;
	bool bWindowClassResolved = false;
	TWeakObjectPtr<UDLSkillComponent> BoundSkills;
	float ToastUntil = 0.f;
	bool bCursorChanged = false;
	bool bPrevCursor = false;
};
