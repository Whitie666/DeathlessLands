// DeathlessLands - skills_ui pack (8 Dec 2026): the skill card builder (no reflected types here, see DLSkillTooltip.h).
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

class SWidget;
class UTexture2D;
class UDLSkillComponent;
struct FSlateBrush;
struct FDLActionSlotView;

namespace DLSkillTooltip
{
	/** Brushes + texture refs a built card needs; the caller keeps it alive as long as the card is on screen. */
	struct FResources
	{
		TArray<TSharedPtr<FSlateBrush>> Brushes;
		TArray<TWeakObjectPtr<UTexture2D>> Textures;   // also referenced by the owner's UPROPERTY array (GC)
		void Reset() { Brushes.Reset(); Textures.Reset(); }
	};

	/** Skill row name from a HUD ability id (Ability.Skill.DashStrike -> DashStrike). None for other tags. */
	DEATHLESSLANDS_API FName SkillFromAbilityId(const FGameplayTag& AbilityId);

	/**
	 * The card. Skill may be None (prototype / potion slot): then only View is used (name, cooldown).
	 * View may be null (Skills window). Width = card width in Slate units. OutTextures gets every texture used.
	 */
	DEATHLESSLANDS_API TSharedRef<SWidget> Build(const UObject* WorldContext, UDLSkillComponent* Skills, FName Skill,
		const FDLActionSlotView* View, float Width, FResources& Res, TArray<UTexture2D*>& OutTextures, bool bCompactNumbers = false);

	/** "Instant", "Charged" ... with a short rule ("hold, release to fire"). */
	DEATHLESSLANDS_API FText CastTypeText(uint8 CastType, bool bWithRule);
	/** Element display name ("fire" -> Fire). */
	DEATHLESSLANDS_API FText ElementText(FName Element);
	/** Spell, Weapon spell, Ultimate, Relic ... from the tuning row source. */
	DEATHLESSLANDS_API FText SourceText(uint8 Source);
	/** Summary from the tuning row, else a sentence from the skill kind. */
	DEATHLESSLANDS_API FText SummaryText(const UObject* WorldContext, FName Skill);
}
