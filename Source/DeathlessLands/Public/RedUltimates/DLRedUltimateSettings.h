// DeathlessLands - Project Settings > Game > DeathlessLands Red Ultimates ([/Script/DeathlessLands.DLRedUltimateSettings]).
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "DLRedUltimateSettings.generated.h"

class UDataTable;

UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "DeathlessLands Red Ultimates"))
class DEATHLESSLANDS_API UDLRedUltimateSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UDLRedUltimateSettings* Get() { return GetDefault<UDLRedUltimateSettings>(); }
	virtual FName GetCategoryName() const override { return TEXT("Game"); }

	// ---------------- Tables (all optional: the effect rows are compiled in, the boss names fall back to the skill tables)
	/** DT_RedUltimateEffects (FDLRedUltEffectRow). A row here overrides the built-in row of the same name. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> EffectsTable;
	/** DT_RedUltimates (FDLRedUltimatesRow, quests/datatables): ultimate -> boss for the level 24 omen. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> RedUltimatesTable;
	/** DT_RedUltimateUpgrades (FDLRedUltimateUpgradesRow, quests/datatables): upgrade -> boss, boss name, theme, tier. */
	UPROPERTY(Config, EditAnywhere, Category = "Tables") TSoftObjectPtr<UDataTable> RedUltimateUpgradesTable;

	// ---------------- Meter
	/** The ultimate meter follows the resolved cooldown: after a cast the meter starts at 1 - Cooldown / FillSeconds,
	 *  so cooldown cards and Cooldown Recovery shorten the wait (the 90 s meter alone would ignore them). */
	UPROPERTY(Config, EditAnywhere, Category = "Meter") bool bMeterFollowsCooldown = true;
	/** Most a cast can pre-fill the meter by that rule (0.6 = the next ultimate is never sooner than 40% of the fill time). */
	UPROPERTY(Config, EditAnywhere, Category = "Meter", meta = (ClampMin = "0", ClampMax = "0.95")) float MaxMeterHeadStart = 0.6f;

	// ---------------- Red boss kill (loot hook)
	/** Heroes within this range of a red boss (and the killer's loot group) get the red bonus. */
	UPROPERTY(Config, EditAnywhere, Category = "Boss Kill") float BonusRadiusM = 80.f;
	/** Personal bonus roll for every hero there (DT_LootSources row). Empty = none. */
	UPROPERTY(Config, EditAnywhere, Category = "Boss Kill") FName BonusLootSource = TEXT("LS_StaticDungeonBoss");
	UPROPERTY(Config, EditAnywhere, Category = "Boss Kill") int32 BonusRerollCrystals = 1;
	/** Stack id + count put straight in the bag (themed boss forge material). */
	UPROPERTY(Config, EditAnywhere, Category = "Boss Kill") FName BonusMaterial = TEXT("Mat_BossCore");
	UPROPERTY(Config, EditAnywhere, Category = "Boss Kill") int32 BonusMaterialCount = 1;
	/** Omen holders in range get DefeatBoss credit even outside the killer's party (Sister Veil: "only holders get the pick"). */
	UPROPERTY(Config, EditAnywhere, Category = "Boss Kill") bool bCreditHoldersInRange = true;

	/** Kill_DropConsumable (Junk upgrade): one of these stacks (DT_Consumables) at random. */
	UPROPERTY(Config, EditAnywhere, Category = "Boss Kill") TArray<FName> ConsumableDrops;

	// ---------------- Display
	/** Boss names for the 4 level 24 bosses (DT_RedUltimates has no name column). */
	UPROPERTY(Config, EditAnywhere, Category = "Display") TMap<FName, FText> BossNames;
	/** Red rim / pips colour of the red ultimate slot (linear). */
	UPROPERTY(Config, EditAnywhere, Category = "Display") FLinearColor RedUltimateColor = FLinearColor(0.80f, 0.02f, 0.03f);
	/** Owner-only outline for After_RevealLowHP (needs a post-process outline material that reads custom depth). */
	UPROPERTY(Config, EditAnywhere, Category = "Display") int32 RevealStencil = 252;

	UDLRedUltimateSettings()
	{
		BossNames.Add(TEXT("Boss_EmberHeretic"), NSLOCTEXT("DLRedUlt", "BossEmber", "The Ember Heretic"));
		BossNames.Add(TEXT("Boss_TideShogun"), NSLOCTEXT("DLRedUlt", "BossTide", "The Tide Shogun"));
		BossNames.Add(TEXT("Boss_IronMatriarch"), NSLOCTEXT("DLRedUlt", "BossIron", "The Iron Matriarch"));
		BossNames.Add(TEXT("Boss_MirrorWitch"), NSLOCTEXT("DLRedUlt", "BossMirror", "The Mirror Witch"));
		for (const TCHAR* P : { TEXT("Potion_Health_S"), TEXT("Potion_Mana_S"), TEXT("Potion_Health_M"), TEXT("Potion_Mana_M"),
			TEXT("Potion_Health_L"), TEXT("Potion_Mana_L"), TEXT("Potion_Rejuvenation") }) { ConsumableDrops.Add(FName(P)); }
	}
};
