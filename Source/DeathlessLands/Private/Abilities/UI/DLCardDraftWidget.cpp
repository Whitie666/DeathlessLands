#include "Abilities/UI/DLCardDraftWidget.h"
#include "Abilities/UI/DLHoloCardWidget.h"
#include "Abilities/UI/DLSkillLibrary.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Components/PanelWidget.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "GameFramework/PlayerController.h"

#define LOCTEXT_NAMESPACE "DLCardDraft"

UDLSkillComponent* UDLCardDraftWidget::GetSkills() const
{
	const APlayerController* PC = GetOwningPlayer();
	return PC ? UDLSkillComponent::FindFor(PC) : nullptr;
}

void UDLCardDraftWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (UDLSkillComponent* S = GetSkills()) { S->OnDraftChanged.AddUniqueDynamic(this, &UDLCardDraftWidget::HandleDraftChanged); }
	if (RerollButton) { RerollButton->OnClicked.AddUniqueDynamic(this, &UDLCardDraftWidget::HandleRerollClicked); }
	if (LaterButton) { LaterButton->OnClicked.AddUniqueDynamic(this, &UDLCardDraftWidget::HandleLaterClicked); }
	HandleDraftChanged();
}

void UDLCardDraftWidget::NativeDestruct()
{
	if (UDLSkillComponent* S = GetSkills()) { S->OnDraftChanged.RemoveDynamic(this, &UDLCardDraftWidget::HandleDraftChanged); }
	Super::NativeDestruct();
}

void UDLCardDraftWidget::OpenDraft() { if (UDLSkillComponent* S = GetSkills()) { S->RequestOpenNextDraft(); } } // in-combat cooldown answered locally (OnDraftNotify)
void UDLCardDraftWidget::CloseDraft() { if (UDLSkillComponent* S = GetSkills()) { S->Server_CloseDraft(); } }
void UDLCardDraftWidget::ChooseSkill(int32 Index) { if (UDLSkillComponent* S = GetSkills()) { S->Server_ChooseSkill(Index); } }
void UDLCardDraftWidget::ChooseTarget(FName Skill) { if (UDLSkillComponent* S = GetSkills()) { S->Server_ChooseTarget(Skill); } }
void UDLCardDraftWidget::Reroll() { if (UDLSkillComponent* S = GetSkills()) { S->Server_Reroll(); } }
void UDLCardDraftWidget::HandleRerollClicked() { Reroll(); }
void UDLCardDraftWidget::HandleLaterClicked() { CloseDraft(); }

void UDLCardDraftWidget::Back()
{
	// Locally show the spell list again; the server keeps the stage at ChooseCard until another target is chosen.
	if (UDLSkillComponent* S = GetSkills(); S && S->GetDraft().Stage == EDLDraftStage::ChooseCard && !S->GetDraft().bRerollUsed)
	{
		FDLDraftState Copy = S->GetDraft();
		Copy.Stage = EDLDraftStage::ChooseTargetSpell;
		ShownStage = Copy.Stage;
		for (UDLHoloCardWidget* C : Cards) { if (C) { C->RemoveFromParent(); } }
		Cards.Reset();
		ShownCards.Reset();
		OnStageChanged(Copy.Stage, Copy);
	}
}

void UDLCardDraftWidget::HandleDraftChanged()
{
	UDLSkillComponent* S = GetSkills();
	if (!S) { return; }
	const FDLDraftState& D = S->GetDraft();
	bPickSent = false;

	if (D.Stage == EDLDraftStage::None)
	{
		if (ShownStage != EDLDraftStage::None) { ShownStage = EDLDraftStage::None; OnDraftClosed(); }
		return;
	}

	if (TitleText)
	{
		const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
		const FText Target = D.TargetSkill.IsNone() ? LOCTEXT("General", "General") : (Data ? Data->GetSkillDisplayName(D.TargetSkill) : FText::FromName(D.TargetSkill));
		TitleText->SetText(D.Stage == EDLDraftStage::ChooseNewSkill ? FText::Format(LOCTEXT("TNew", "Level {0} · Learn a new spell"), D.Level)
			: D.Stage == EDLDraftStage::ChooseTargetSpell ? FText::Format(LOCTEXT("TTarget", "Level {0} · Choose a spell to upgrade"), D.Level)
			: FText::Format(LOCTEXT("TCard", "Level {0} · Choose a card for {1}"), D.Level, Target));
	}
	if (RerollButton)
	{
		RerollButton->SetIsEnabled(D.Stage == EDLDraftStage::ChooseCard && !D.bRerollUsed && S->GetRerollCrystals() > 0);
		RerollButton->SetVisibility(D.Stage == EDLDraftStage::ChooseCard ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	}
	if (RerollText) { RerollText->SetText(FText::Format(LOCTEXT("Reroll", "Reroll ({0})"), S->GetRerollCrystals())); }

	TArray<FName> Now;
	for (const FDLCardOffer& O : D.Cards) { Now.Add(O.CardRow); }
	const bool bNewCards = D.Stage == EDLDraftStage::ChooseCard && (ShownStage != D.Stage || ShownTarget != D.TargetSkill || Now != ShownCards);
	if (bNewCards) { BuildCards(D); }
	else if (D.Stage != EDLDraftStage::ChooseCard)
	{
		for (UDLHoloCardWidget* C : Cards) { if (C) { C->RemoveFromParent(); } }
		Cards.Reset();
		ShownCards.Reset();
	}
	ShownStage = D.Stage;
	ShownTarget = D.TargetSkill;
	OnStageChanged(D.Stage, D);
}

void UDLCardDraftWidget::BuildCards(const FDLDraftState& D)
{
	for (UDLHoloCardWidget* C : Cards) { if (C) { C->RemoveFromParent(); } }
	Cards.Reset();
	ShownCards.Reset();
	if (!CardRow || !CardClass) { return; }
	for (int32 i = 0; i < D.Cards.Num(); ++i)
	{
		UDLHoloCardWidget* W = CreateWidget<UDLHoloCardWidget>(this, CardClass);
		const FDLCardView View = UDLSkillLibrary::MakeOfferView(this, D.Cards[i], D.TargetSkill);
		W->SetCard(View, i);
		W->OnClicked.AddUniqueDynamic(this, &UDLCardDraftWidget::HandleCardClicked);
		W->OnHovered.AddUniqueDynamic(this, &UDLCardDraftWidget::HandleCardHovered);
		CardRow->AddChild(W);
		W->PlayReveal(i * RevealStagger + (View.bCursed ? RevealStagger * 2.f : 0.f)); // the optional cursed card flips in last, on its own beat
		Cards.Add(W);
		ShownCards.Add(D.Cards[i].CardRow);
	}
	if (Cards.Num() > 0) { Cards[0]->SetFocus(); } // gamepad starts on the first card
}

void UDLCardDraftWidget::HandleCardClicked(int32 Index)
{
	UDLSkillComponent* S = GetSkills();
	if (!S || bPickSent) { return; }
	bPickSent = true; // one click = one pick, even if the server is slow to answer
	for (UDLHoloCardWidget* C : Cards) { if (C) { C->SetSelectable(false); } }
	S->Server_PickCard(Index);
}

void UDLCardDraftWidget::HandleCardHovered(int32 Index, bool bHovered)
{
	if (const UDLSkillComponent* S = GetSkills(); S && S->GetDraft().Cards.IsValidIndex(Index))
	{
		OnCardFocus(S->GetDraft().Cards[Index], bHovered);
	}
}

#undef LOCTEXT_NAMESPACE
