// Boss affixes (prefix / postfix) for random-dungeon bosses. Tables: code/boss-affixes/datatables/.
// Bosses only: normal, elite and named enemies never roll affixes (Whitie, 4 Dec 2026).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "GameplayEffect.h"
#include "DLBossAffixTypes.generated.h"

/** DT_BossPrefixes and DT_BossSuffixes share this row. Grade 1 Minor, 2 Major, 3 Mythic. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLBossAffixRow : public FTableRowBase
{
	GENERATED_BODY()
	/** Shown in the name: prefix "Blazing", suffix "the Greedy" / "of Thorns". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Text;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 Grade = 1;
	/** 0 I, 1 II, 2 III, 3 IV, 4 V, 5 S, 6 SS. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MinTier = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float Weight = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HPMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float DamageMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float MoveSpeedMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ScaleMult = 1.f;
	/** Affixes sharing a group never roll together (prefix and suffix included). Empty = no group. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName ExclusiveGroup;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FGameplayTag GrantTag;
	/** The mechanic. Placeholder path /Game/Bosses/Affixes/GE_<Name>; make the GE (or GA via the GE's granted abilities). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TSoftClassPtr<UGameplayEffect> Effect;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText Mechanic;
	/** Tooltip on the boss bar (hover / inspect). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FText PlayerHint;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Look;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString NameColour;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LootRarityBonus = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float LootQuantityBonus = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float GoldMult = 1.f;
};

/** DT_BossAffixTiers: how many affixes and which grades per Breach tier. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLBossAffixTierRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 TierIndex = 0;
	/** Same strings as DT_BreachTiers: I, II, III, IV, V, S, SS. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName BreachTier;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float ChanceNone = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WeightPrefixOnly = 50.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WeightSuffixOnly = 50.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float WeightBoth = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 MaxGrade = 1;
	/** "1:55;2:45" = grade:weight. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString GradeWeights;
	/** Pick a random given name from DT_BossNamePools (off for SS: Paragon keeps its name). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool RandomName = true;
	/** Product of all affix HPMults is clamped to this. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) float HPMultCap = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_BossAffixContexts: which kinds of boss roll affixes, and where their tier comes from. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLBossAffixContextRow : public FTableRowBase
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Context;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) bool Enabled = false;
	/** BreachTier (caller passes it), Fixed (use FixedTier) or None. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName TierSource;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName FixedTier;
	/** Spawn, DailyLockout, WeeklyLockout: the caller builds the seed accordingly (see README). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName RerollOn;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** DT_BossNamePools: random given names per Breach theme. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLBossNamePoolRow : public FTableRowBase
{
	GENERATED_BODY()
	/** DT_BreachThemes row (TH_*) or "Any". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName Theme;
	/** ";"-separated. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Names;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Epithets;
	UPROPERTY(EditAnywhere, BlueprintReadOnly) FString Note;
};

/** Result of a roll. Feed it into the spawn request (ExtraEffects, HPMult, DamageMult, Scale, MoveSpeedMult, DisplayNameOverride). */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLBossAffixRoll
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) bool bRolled = false;
	UPROPERTY(BlueprintReadOnly) FName PrefixId;
	UPROPERTY(BlueprintReadOnly) FName SuffixId;
	/** Given name picked from the pool (empty when the base name is kept). */
	UPROPERTY(BlueprintReadOnly) FText GivenName;
	/** "[Prefix] <GivenName or BaseName> [Suffix]", e.g. "Venomous Grishka the Unbroken". */
	UPROPERTY(BlueprintReadOnly) FText DisplayName;
	/** Under the boss bar: the base enemy name and tier, e.g. "Hollow Knight · Tier IV". */
	UPROPERTY(BlueprintReadOnly) FText SubTitle;
	UPROPERTY(BlueprintReadOnly) FLinearColor NameColour = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly) TArray<TSubclassOf<UGameplayEffect>> Effects;
	/** SetByCaller.Boss.AffixGrade (highest grade rolled) and SetByCaller.Boss.TierIndex, for the GEs that scale. */
	UPROPERTY(BlueprintReadOnly) TMap<FGameplayTag, float> SetByCaller;
	UPROPERTY(BlueprintReadOnly) FGameplayTagContainer GrantedTags;
	UPROPERTY(BlueprintReadOnly) float HPMult = 1.f;
	UPROPERTY(BlueprintReadOnly) float DamageMult = 1.f;
	UPROPERTY(BlueprintReadOnly) float MoveSpeedMult = 1.f;
	UPROPERTY(BlueprintReadOnly) float ScaleMult = 1.f;
	/** Add to the boss / Heart chest loot roll. */
	UPROPERTY(BlueprintReadOnly) float LootRarityBonus = 0.f;
	UPROPERTY(BlueprintReadOnly) float LootQuantityBonus = 0.f;
	UPROPERTY(BlueprintReadOnly) float GoldMult = 1.f;
	/** Player-facing lines for the boss tooltip: "Blazing: Do not chase it through its trail; go round." */
	UPROPERTY(BlueprintReadOnly) TArray<FText> Hints;
};
