// DeathlessLands - cursed level-up cards (DT_CursedCards): the behaviour behind each CurseTag.
//
// Owner decision 4 Dec: cursed cards stay in the game, always as an OPTIONAL extra card next to the normal ones, with
// a clear look (FDLCardOffer::bCursed / FDLCardView::bCursed) and a big payoff. A picked curse is hero-wide: the skill
// component puts its Curse.<X> tag on the hero's ASC as a replicated loose tag and sums its Benefit/Drawback attributes
// into the card-attributes GE. Everything else reads the tag through the helpers below.
//
// Where each curse lives:
//   Damage dealt / taken     DLCurses::ModifyIncomingDamage (UDLAttributeSet::PreGameplayEffectExecute, every hit,
//                            skills and weapon attacks): Moonstruck, Sunkissed, LoneWolf, Gamble, SlowBurn, Frenzy,
//                            MirrorImage (+30% out, +10% in), RandomElement (+20% skill hits), Fragile, Jinx (heal)
//   Skill casts              UDLGameplayAbility_Skill: BloodMagic (health cost), RandomElement (random element),
//                            Echo (one 40% echo), DodgeRecast (free recast after a dodge)
//   Dodge                    UDLCharacterMovementComponent::TryDodge -> UDLSkillComponent::NotifyDodge:
//                            DodgeRecast (15 mana, recast), Dancer (dodge damage)
//   Ticking (server, 0.5 s)  UDLSkillComponent::CurseTick: Eruption, LightningRod, Hunger / Vampire / Overcharge drains,
//                            Frenzy combat hold, RedMist attack speed and Vampire night lifesteal (second GE)
//   Kills                    UDLSkillComponent::CurseOnKill: Hunger, Frenzy, Jinx (extra item)
//   Body (every machine)     UDLSkillComponent::CurseBodyTick: Giant / Tiny size, Feather jump
//   Other systems            enemy sight (AggroRange), knockback and fall damage (Feather), potions (RedMist),
//                            Guard blocking (Dancer)
//   Data only                Hollow (Lifesteal +50, LifeRegen x0), Overcharge's ManaRegen x2, Echoes' -20% CDR ...
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

class AActor;
class UAbilitySystemComponent;
struct FGameplayEffectModCallbackData;

/** One entry per CurseTag in DT_CursedCards (Curse.<Name> in Config/Tags/DLAbilities.ini). */
enum class EDLCurse : uint8
{
	DodgeRecast, BloodMagic, Eruption, Giant, Tiny, Moonstruck, Sunkissed, AggroRange, RedMist, RandomElement,
	Hollow, Echo, Fragile, Hunger, LightningRod, Frenzy, Feather, Vampire, Gamble, LoneWolf, SlowBurn, MirrorImage,
	Overcharge, Jinx, Dancer,
	Count
};

namespace DLCurses
{
	/** Curse.<Name> (invalid if the ini tag is missing). */
	DEATHLESSLANDS_API FGameplayTag Tag(EDLCurse Curse);
	DEATHLESSLANDS_API bool Has(const UAbilitySystemComponent* ASC, EDLCurse Curse);
	/** Actor = the hero pawn (or anything UAbilitySystemGlobals finds an ASC on). */
	DEATHLESSLANDS_API bool HasOn(const AActor* Actor, EDLCurse Curse);
	/** Any Curse.* tag (cheap early-out). */
	DEATHLESSLANDS_API bool HasAny(const UAbilitySystemComponent* ASC);

	/** Card-text attributes DT_CursedCards has no second column for (attribute name, value with the general-card rules). */
	DEATHLESSLANDS_API const TArray<TPair<FString, float>>& GetExtraCardAttributes(FName CurseTag);

	DEATHLESSLANDS_API bool IsNight(const UObject* WorldContext);
	DEATHLESSLANDS_API bool IsThunderstormAt(const UObject* WorldContext, const FVector& Location);
	/** Lone Wolf: a living party member within LoneWolfRangeCm. */
	DEATHLESSLANDS_API bool IsPartyMemberNear(const AActor* Hero);

	/** Server, UDLAttributeSet::PreGameplayEffectExecute (IncomingDamage). Scales InOutDamage by the attacker's and the
	 *  target's curses. Returns > 0 when Jinx turned the hit into a heal of that amount (InOutDamage is then 0). */
	DEATHLESSLANDS_API float ModifyIncomingDamage(const FGameplayEffectModCallbackData& Data, bool bCrit, float& InOutDamage);

	/** Loot Magnet: enemies notice this hero from 50% further. */
	DEATHLESSLANDS_API float GetNoticeRangeMult(const AActor* Hero);
	/** Feather Bones: knockbacks throw the hero twice as far. */
	DEATHLESSLANDS_API float GetKnockbackMult(const AActor* Target);
	/** Feather Bones: no fall damage. */
	DEATHLESSLANDS_API bool IgnoresFallDamage(const AActor* Hero);
	/** Red Mist: below 40% health the hero cannot use potions. */
	DEATHLESSLANDS_API bool ArePotionsBlocked(const UAbilitySystemComponent* ASC);
	/** Death Dancer: blocking (Guard skills) is disabled. */
	DEATHLESSLANDS_API bool IsBlockingDisabled(const UAbilitySystemComponent& ASC);
	/** Mirror Dance: a dodge needs MirrorDanceManaCost mana. Runs on the server and the predicting client. */
	DEATHLESSLANDS_API bool CanDodge(const AActor* Hero);
	/** Blood Magic: health paid per point of mana cost (0 = pay mana as usual). */
	DEATHLESSLANDS_API float GetHealthCostPerMana(const UAbilitySystemComponent* ASC);
	/** Wild Magic: a random damage element for one cast. */
	DEATHLESSLANDS_API FName RollChaosElement();

	/** Server. Curse damage on the hero himself (self hits, drains): true damage, never while drafting / downed / dead,
	 *  and stops at 1 HP unless UDLAbilitySettings::bCurseSelfDamageCanKill. */
	DEATHLESSLANDS_API void ApplySelfDamage(UAbilitySystemComponent* ASC, float Amount);
}
