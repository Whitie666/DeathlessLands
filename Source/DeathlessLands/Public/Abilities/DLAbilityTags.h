// DeathlessLands - native gameplay tags for skills, cards and combat locks.
// Data-driven tags (Element.*, Status.*, Card.Flag.*, Card.Ult.*, Curse.*, Buff.Skill.*) are in
// Config/Tags/DLAbilities.ini, written by _generator/make_ability_tables.py.
#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"

class UAbilitySystemComponent;

DECLARE_LOG_CATEGORY_EXTERN(LogDLAbilities, Log, All);

namespace DLAbilityTags
{
	// Combat locks (Whitie 3 Dec): only the action in progress locks other skills. No GCD anywhere.
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Charging);     // holding a Charged skill
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_AnimLocked);   // rooted cast, jump, dodge, committed attack
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Drafting);     // card draft open: immortal, cannot act
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_InCombat);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Unstoppable);  // card flag: no CC while casting
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Airborne);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Guarding);     // Guard skills: hits are blocked, Event.Skill.Blocked sent
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Invulnerable); // dash/blink with the Untouchable card
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Rooted);       // rooted cast: character movement must stop

	// Statuses that stop skill use
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Stun);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Freeze);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Silence);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Knockup);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Charm);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Status_Fear);

	// Ability asset tags
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Skill);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Relic);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Ultimate);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_WeaponSpell);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_PairedUltimate);

	// SetByCaller
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Damage_WeaponPct);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Damage_Flat);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Damage_Bonus);      // extra % from cards (elite, behind, execute...)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Damage_CritChance); // extra crit % from cards
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Damage_CritDamage);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Damage_Lifesteal);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Cost);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Heal);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Shield);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Duration);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Magnitude);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Status_Magnitude);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Status_Duration);

	// Damage typing on the effect spec (dynamic asset tags)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Damage_Skill);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Damage_DoT);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Damage_CannotCrit);

	// Events
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Skill_Hit);      // AnimNotify "Hit" in the skill montage
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Skill_Kill);     // sent to the killer's ASC by the attribute set
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_Skill_Blocked);  // Guard skills react to it
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Event_LevelUp);

	// Cues (one generic cue per phase, element + slot passed in the cue parameters)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Skill_Cast);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Skill_Impact);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Skill_Area);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Skill_Beam);
	/** Slash arc for melee strikes/arcs (slot Trail.<element>) and the body trail of dashes and leaps (slot Dash.<element>). */
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(GameplayCue_Skill_Trail);

	// Card flags used by C++ (the rest are read by name)
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_Mobile);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_Unstoppable);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_Returns);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_Homing);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_ExplodeOnHit);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_PullIn);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_Aftershock);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_LeavesGround);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_ArrivalBurst);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_ImmuneDuringMove);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_ShareWithParty);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_EndBurst);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_ApplyInArea);
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Card_Flag_Cleanse);

	/** "fire" -> Element.Fire (cached). Invalid tag for unknown names. */
	DEATHLESSLANDS_API FGameplayTag ElementTag(FName Element);
	/** "Burn" -> Status.Burn */
	DEATHLESSLANDS_API FGameplayTag StatusTag(FName StatusId);
	/** "Card.Flag.Returns|Card.Flag.Homing" -> container (unknown names ignored with a warning). */
	DEATHLESSLANDS_API void ParseTagList(const FString& Text, FGameplayTagContainer& Out);
	/** Hard crowd control (Status.Stun / Freeze / Knockup / Charm / Fear): no attacks, casts, dodges or movement. */
	DEATHLESSLANDS_API bool HasHardControl(const UAbilitySystemComponent* ASC);
	/** Hard control or Status.Root: movement input / AI movement must stop (attacks still allowed while only rooted). */
	DEATHLESSLANDS_API bool IsMovementControlled(const UAbilitySystemComponent* ASC);
}
