// DeathlessLands - skills_ui pack (8 Dec 2026). Whitie, packaged build 2026.12.08-1903: "skill window is not working".
// K ("Skills and cards", keybind row UI.Skills) only ever opened a stored card draft, so there was no skills window.
// v2 (Whitie 8 Dec 21:15): "lets put the cards on unused letter and skills at K", "K should normally show entire card
// collection currently on character". K now always opens this window; the card draft has its own key (V).
//   Cards tab   (opens first) the whole card collection on the hero: grouped by the spell it sits on (bar order),
//               then General and Cursed cards, then cards kept on weapons that are not equipped. Copies of the same
//               card stack into one tile "x3".
//   Spells tab  every learned spell as a card with what it does, cast type, element, every current number and the
//               cards picked on it.
//   History tab every pick this life in order, newest first.
// Banner "Open card draft" when one waits; footer: Reroll Crystals, drafts waiting and the draft key.
#pragma once

#include "CoreMinimal.h"
#include "Panels/DLPanelBase.h"
#include "UI/DLSkillTooltipCard.h"
#include "DLSkillsWindow.generated.h"

class UTexture2D;
class UDLSkillComponent;

UCLASS()
class DEATHLESSLANDS_API UDLSkillsWindow : public UDLPanelWindow
{
	GENERATED_BODY()
public:
	virtual void OnShown(bool bShown) override;
protected:
	virtual FText GetWindowTitle() const override;
	virtual FVector2D GetPanelSize() const override { return FVector2D(1080.f, 780.f); }
	virtual void BuildTabs() override;
	virtual void Rebuild() override;
	virtual FString GetSignature() const override;

private:
	UDLSkillComponent* GetSkills() const;
	void BuildSpells(UDLSkillComponent* Skills);
	void BuildCollection(UDLSkillComponent* Skills);
	void BuildHistory(UDLSkillComponent* Skills);
	void BuildFooter(UDLSkillComponent* Skills);
	void OpenDraft();

	DLSkillTooltip::FResources Res;
	UPROPERTY(Transient) TArray<TObjectPtr<UTexture2D>> TextureRefs;
};
