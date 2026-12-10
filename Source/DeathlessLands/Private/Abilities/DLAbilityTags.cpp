#include "Abilities/DLAbilityTags.h"
#include "GameplayTagsManager.h"
#include "AbilitySystemComponent.h"

DEFINE_LOG_CATEGORY(LogDLAbilities);

namespace DLAbilityTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Charging, "State.Charging", "Charging a skill: other skills blocked, input ignored (no buffering)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_AnimLocked, "State.AnimLocked", "Committed animation: other skills blocked");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Drafting, "State.Drafting", "Card draft open: immortal and cannot act");
	UE_DEFINE_GAMEPLAY_TAG(State_InCombat, "State.InCombat");
	UE_DEFINE_GAMEPLAY_TAG(State_Unstoppable, "State.Unstoppable");
	UE_DEFINE_GAMEPLAY_TAG(State_Airborne, "State.Airborne");
	UE_DEFINE_GAMEPLAY_TAG(State_Guarding, "State.Guarding");
	UE_DEFINE_GAMEPLAY_TAG(State_Invulnerable, "State.Invulnerable");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Rooted, "State.Rooted", "Movement input ignored while present");

	UE_DEFINE_GAMEPLAY_TAG(Status_Stun, "Status.Stun");
	UE_DEFINE_GAMEPLAY_TAG(Status_Freeze, "Status.Freeze");
	UE_DEFINE_GAMEPLAY_TAG(Status_Silence, "Status.Silence");
	UE_DEFINE_GAMEPLAY_TAG(Status_Knockup, "Status.Knockup");
	UE_DEFINE_GAMEPLAY_TAG(Status_Charm, "Status.Charm");
	UE_DEFINE_GAMEPLAY_TAG(Status_Fear, "Status.Fear");

	UE_DEFINE_GAMEPLAY_TAG(Ability_Skill, "Ability.Skill");
	UE_DEFINE_GAMEPLAY_TAG(Ability_Relic, "Ability.Relic");
	UE_DEFINE_GAMEPLAY_TAG(Ability_Ultimate, "Ability.Ultimate");
	UE_DEFINE_GAMEPLAY_TAG(Ability_WeaponSpell, "Ability.WeaponSpell");
	UE_DEFINE_GAMEPLAY_TAG(Ability_PairedUltimate, "Ability.PairedUltimate");

	UE_DEFINE_GAMEPLAY_TAG(Data_Damage_WeaponPct, "Data.Damage.WeaponPct");
	UE_DEFINE_GAMEPLAY_TAG(Data_Damage_Flat, "Data.Damage.Flat");
	UE_DEFINE_GAMEPLAY_TAG(Data_Damage_Bonus, "Data.Damage.Bonus");
	UE_DEFINE_GAMEPLAY_TAG(Data_Damage_CritChance, "Data.Damage.CritChance");
	UE_DEFINE_GAMEPLAY_TAG(Data_Damage_CritDamage, "Data.Damage.CritDamage");
	UE_DEFINE_GAMEPLAY_TAG(Data_Damage_Lifesteal, "Data.Damage.Lifesteal");
	UE_DEFINE_GAMEPLAY_TAG(Data_Cost, "Data.Cost");
	UE_DEFINE_GAMEPLAY_TAG(Data_Heal, "Data.Heal");
	UE_DEFINE_GAMEPLAY_TAG(Data_Shield, "Data.Shield");
	UE_DEFINE_GAMEPLAY_TAG(Data_Duration, "Data.Duration");
	UE_DEFINE_GAMEPLAY_TAG(Data_Magnitude, "Data.Magnitude");
	UE_DEFINE_GAMEPLAY_TAG(Data_Status_Magnitude, "Data.Status.Magnitude");
	UE_DEFINE_GAMEPLAY_TAG(Data_Status_Duration, "Data.Status.Duration");

	UE_DEFINE_GAMEPLAY_TAG(Damage_Skill, "Damage.Skill");
	UE_DEFINE_GAMEPLAY_TAG(Damage_DoT, "Damage.DoT");
	UE_DEFINE_GAMEPLAY_TAG(Damage_CannotCrit, "Damage.CannotCrit");

	UE_DEFINE_GAMEPLAY_TAG(Event_Skill_Hit, "Event.Skill.Hit");
	UE_DEFINE_GAMEPLAY_TAG(Event_Skill_Kill, "Event.Skill.Kill");
	UE_DEFINE_GAMEPLAY_TAG(Event_Skill_Blocked, "Event.Skill.Blocked");
	UE_DEFINE_GAMEPLAY_TAG(Event_LevelUp, "Event.LevelUp");

	UE_DEFINE_GAMEPLAY_TAG(GameplayCue_Skill_Cast, "GameplayCue.Skill.Cast");
	UE_DEFINE_GAMEPLAY_TAG(GameplayCue_Skill_Impact, "GameplayCue.Skill.Impact");
	UE_DEFINE_GAMEPLAY_TAG(GameplayCue_Skill_Area, "GameplayCue.Skill.Area");
	UE_DEFINE_GAMEPLAY_TAG(GameplayCue_Skill_Beam, "GameplayCue.Skill.Beam");
	UE_DEFINE_GAMEPLAY_TAG(GameplayCue_Skill_Trail, "GameplayCue.Skill.Trail");

	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_Mobile, "Card.Flag.Mobile");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_Unstoppable, "Card.Flag.Unstoppable");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_Returns, "Card.Flag.Returns");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_Homing, "Card.Flag.Homing");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_ExplodeOnHit, "Card.Flag.ExplodeOnHit");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_PullIn, "Card.Flag.PullIn");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_Aftershock, "Card.Flag.Aftershock");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_LeavesGround, "Card.Flag.LeavesGround");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_ArrivalBurst, "Card.Flag.ArrivalBurst");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_ImmuneDuringMove, "Card.Flag.ImmuneDuringMove");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_ShareWithParty, "Card.Flag.ShareWithParty");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_EndBurst, "Card.Flag.EndBurst");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_ApplyInArea, "Card.Flag.ApplyInArea");
	UE_DEFINE_GAMEPLAY_TAG(Card_Flag_Cleanse, "Card.Flag.Cleanse");

	static FGameplayTag CachedRequest(TMap<FName, FGameplayTag>& Cache, const FString& Prefix, FName Name)
	{
		if (Name.IsNone()) { return FGameplayTag(); }
		if (const FGameplayTag* Found = Cache.Find(Name)) { return *Found; }
		FString S = Name.ToString();
		if (S.Len() > 0) { S[0] = FChar::ToUpper(S[0]); }
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*(Prefix + S)), /*ErrorIfNotFound*/ false);
		Cache.Add(Name, Tag);
		return Tag;
	}

	FGameplayTag ElementTag(FName Element)
	{
		static TMap<FName, FGameplayTag> Cache;
		return CachedRequest(Cache, TEXT("Element."), Element);
	}

	FGameplayTag StatusTag(FName StatusId)
	{
		static TMap<FName, FGameplayTag> Cache;
		return CachedRequest(Cache, TEXT("Status."), StatusId);
	}

	void ParseTagList(const FString& Text, FGameplayTagContainer& Out)
	{
		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT("|"), true);
		for (FString& P : Parts)
		{
			P.TrimStartAndEndInline();
			const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(FName(*P), false);
			if (Tag.IsValid()) { Out.AddTag(Tag); }
			else { UE_LOG(LogDLAbilities, Warning, TEXT("Unknown tag '%s' (add it to Config/Tags/DLAbilities.ini)"), *P); }
		}
	}

	bool HasHardControl(const UAbilitySystemComponent* ASC)
	{
		if (!ASC) { return false; }
		FGameplayTagContainer Hard;
		Hard.AddTag(Status_Stun);
		Hard.AddTag(Status_Freeze);
		Hard.AddTag(Status_Knockup);
		Hard.AddTag(Status_Charm);
		Hard.AddTag(Status_Fear);
		return ASC->HasAnyMatchingGameplayTags(Hard);
	}

	bool IsMovementControlled(const UAbilitySystemComponent* ASC)
	{
		if (!ASC) { return false; }
		if (HasHardControl(ASC)) { return true; }
		const FGameplayTag Root = StatusTag(TEXT("Root"));
		return Root.IsValid() && ASC->HasMatchingGameplayTag(Root);
	}
}
