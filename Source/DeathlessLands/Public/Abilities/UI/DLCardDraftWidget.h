// DeathlessLands - level-up draft screen (WBP_CardDraft parent, opened by the "Draft ready" HUD badge or key K).
// Stages follow FDLDraftState (server-owned, replicated to the owner):
//   ChooseNewSkill     3 spell cards (skill unlock, ultimate unlock, trainer swap)
//   ChooseTargetSpell  pick which learned spell gets a card, or General
//   ChooseCard         3 holo cards (Magic+) + Reroll Crystal button (once per draft)
// The world behind is darkened and blurred; the hero is immortal and can't act while it is open (server side).
// The game never pauses (co-op, owner decision 5): in combat the server closes the window after DraftCombatMaxOpenSeconds
// (the draft stays queued) and a new one opens only after DraftCombatReopenCooldown; see UDLSkillComponent::OnDraftNotify.
// Closing ("Later") keeps the draft stored with the same offers. No hard rectangles: BP uses the royal ring 9-slice
// with a fade-out edge mask for every panel, cards are WBP_HoloCard.
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Abilities/DLAbilityTypes.h"
#include "DLCardDraftWidget.generated.h"

class UDLSkillComponent;
class UDLHoloCardWidget;
class UPanelWidget;
class UButton;
class UTextBlock;

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLCardDraftWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Call when shown; asks the server to open the next stored draft. */
	UFUNCTION(BlueprintCallable, Category = "Draft") void OpenDraft();
	UFUNCTION(BlueprintCallable, Category = "Draft") void CloseDraft();
	UFUNCTION(BlueprintCallable, Category = "Draft") void ChooseSkill(int32 Index);
	UFUNCTION(BlueprintCallable, Category = "Draft") void ChooseTarget(FName Skill);
	UFUNCTION(BlueprintCallable, Category = "Draft") void Reroll();
	/** Back from the card stage to the spell list (the cards already rolled for that spell stay the same). */
	UFUNCTION(BlueprintCallable, Category = "Draft") void Back();

	UPROPERTY(EditDefaultsOnly, Category = "Draft") TSubclassOf<UDLHoloCardWidget> CardClass;
	/** Stagger between the three cards flipping in. */
	UPROPERTY(EditDefaultsOnly, Category = "Draft") float RevealStagger = 0.12f;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UFUNCTION() void HandleDraftChanged();
	UFUNCTION() void HandleCardClicked(int32 Index);
	UFUNCTION() void HandleCardHovered(int32 Index, bool bHovered);
	UFUNCTION() void HandleRerollClicked();
	UFUNCTION() void HandleLaterClicked();

	/** BP builds the stage it shows: spell tiles for ChooseNewSkill / ChooseTargetSpell; C++ fills CardRow for ChooseCard. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Draft") void OnStageChanged(EDLDraftStage Stage, const FDLDraftState& State);
	/** BP: hovered card's "what changes" rows (UDLSkillLibrary::GetCardDeltaValues) for the side panel. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Draft") void OnCardFocus(const FDLCardOffer& Offer, bool bFocused);
	UFUNCTION(BlueprintImplementableEvent, Category = "Draft") void OnDraftClosed();

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UPanelWidget> CardRow;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> RerollButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> RerollText;   // "Reroll (2 crystals)"
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UButton> LaterButton;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TitleText;    // "Level 7 · Choose a card for Cleaving Arc"

	UDLSkillComponent* GetSkills() const;
	void BuildCards(const FDLDraftState& State);

	UPROPERTY(Transient) TArray<TObjectPtr<UDLHoloCardWidget>> Cards;
	EDLDraftStage ShownStage = EDLDraftStage::None;
	FName ShownTarget;
	TArray<FName> ShownCards;
	bool bPickSent = false;
};
