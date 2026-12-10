#include "Traversal/DLTraversalTypes.h"

DEFINE_LOG_CATEGORY(LogDLTraversal);

namespace DLTraversalTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Gliding, "State.Gliding", "Hero is gliding (local loose tag on every machine)");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Mounted, "State.Mounted", "Riding a mount");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Mounted_CanFight, "State.Mounted.CanFight", "Legendary mount: skills do not dismount");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_FallStagger, "State.FallStagger", "Stagger after a heavy fall");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_FallCripple, "State.FallCripple", "Crippled after a severe fall (-40% move speed)");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_DiveStrike, "Ability.Traversal.DiveStrike", "Glider dive strike");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_MountToggle, "Ability.Traversal.MountToggle", "Mount / pet toggle");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_AllowedWhileGliding, "Ability.Traversal.AllowedWhileGliding", "Ranged basic attacks usable while gliding");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_NoDismount, "Ability.Traversal.NoDismount", "Using this ability never dismounts");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_FallDamagePct, "Data.FallDamagePct", "SetByCaller: fraction of max HP");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_DiveStrikeMult, "Data.DiveStrikeMult", "SetByCaller: weapon damage multiplier 1..4");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_LightningPct, "Data.LightningPct", "SetByCaller: fraction of max HP");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_PetDamagePct, "Data.PetDamagePct", "SetByCaller: fraction of owner attack power");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_PetHealPct, "Data.PetHealPct", "SetByCaller: fraction of max HP");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_PetMarkPct, "Data.PetMarkPct", "SetByCaller: extra damage taken");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_PetTraitMagnitude, "Data.PetTraitMagnitude", "SetByCaller: passive trait magnitude");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_Duration, "Data.Duration", "SetByCaller: duration seconds");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_Seconds, "Data.Seconds", "SetByCaller: stagger / cripple seconds");

	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_LandingRoll, "Event.Traversal.LandingRoll", "Timed landing roll succeeded");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_GliderDeployed, "Event.Traversal.GliderDeployed", "Glider opened");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_GliderFolded, "Event.Traversal.GliderFolded", "Glider closed");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_DiveStrikeImpact, "Event.Traversal.DiveStrikeImpact", "Dive strike landed");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Event_DamageTaken, "Event.Traversal.DamageTaken", "Hero took damage (Magnitude >= 1 = heavy)");
}

bool FDLTraversalUtil::ListContains(const FString& PipeList, FName Name)
{
	if (Name.IsNone() || PipeList.IsEmpty())
	{
		return false;
	}
	TArray<FString> Parts;
	PipeList.ParseIntoArray(Parts, TEXT("|"), true);
	const FString N = Name.ToString();
	for (const FString& P : Parts)
	{
		if (P.TrimStartAndEnd().Equals(N, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}
