// DeathlessLands - loads the skill/card tables once and answers every data question:
// pools, level schedule, card rolls, and ResolveParams (tuning + cards + gear = the numbers combat AND the UI use).
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Abilities/DLAbilityTypes.h"
#include "DLSkillDataSubsystem.generated.h"

class UDataTable;
struct FStreamableHandle;
class UAbilitySystemComponent;

/** One thing a level gives. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLLevelReward
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 Level = 0;
	UPROPERTY(BlueprintReadOnly, SaveGame) EDLLevelEvent Event = EDLLevelEvent::None;
	UPROPERTY(BlueprintReadOnly, SaveGame) int32 Choices = 3;
	UPROPERTY(BlueprintReadOnly, SaveGame) EDLCardQuality MinQuality = EDLCardQuality::Magic;
};

UCLASS()
class DEATHLESSLANDS_API UDLSkillDataSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UDLSkillDataSubsystem* Get(const UObject* WorldContext);

	// ---------- rows
	const FDLSkillTuningRow* GetTuning(FName Skill) const;
	const FDLSkillCardRow* GetSkillCard(FName Row) const;
	const FDLGeneralCardRow* GetGeneralCard(FName Row) const;
	const FDLCursedCardRow* GetCursedCard(FName Row) const;
	const FDLUltimateUpgradeRow* GetUltimateUpgrade(FName Row) const;
	const FDLCardQualityRow* GetQuality(EDLCardQuality Q) const;
	const FDLStatusEffectRow* GetStatus(FName Status) const;
	const FDLVFXSlotRow* GetVFXSlot(FName Slot) const;
	const FDLSkillVFXOverrideRow* GetVFXOverride(FName Skill) const;
	const TArray<FName>& GetCardsForSkill(FName Skill) const;

	UFUNCTION(BlueprintPure, Category = "Skills") FText GetSkillDisplayName(FName Skill) const;
	UFUNCTION(BlueprintPure, Category = "Skills") TSoftObjectPtr<UTexture2D> GetSkillIcon(FName Skill) const;
	UFUNCTION(BlueprintPure, Category = "Skills") FLinearColor GetQualityColour(EDLCardQuality Quality) const;
	/** The gameplay ability class to grant for a skill (override or the default data-driven one). */
	TSubclassOf<class UGameplayAbility> GetAbilityClass(FName Skill) const;

	// ---------- pools (Whitie 3 Dec: start = starting weapon's own pool; unlocks = general pool + that weapon's pool)
	UFUNCTION(BlueprintPure, Category = "Skills") TArray<FName> GetStartingPool(FName Weapon) const;
	UFUNCTION(BlueprintPure, Category = "Skills") TArray<FName> GetUnlockPool(FName Weapon) const;
	UFUNCTION(BlueprintPure, Category = "Skills") TArray<FName> GetUltimatesForBoss(FName BossId) const;
	/** Weighted pick of Count distinct skills from the unlock pool, excluding Known. */
	TArray<FName> RollSkillChoices(FName Weapon, int32 Count, const TSet<FName>& Known, FRandomStream& Rng) const;

	// ---------- level schedule (DT_LevelSchedule, no max level)
	TArray<FDLLevelReward> GetRewardsForLevel(int32 Level) const;

	// ---------- cards
	/** Rolls Count offers for a skill (or General when Skill is None). Distinct within the offer. Cards may repeat across drafts (they stack). */
	TArray<FDLCardOffer> RollCards(FName Skill, int32 Count, EDLCardQuality MinQuality, FRandomStream& Rng) const;
	/** Reroll Crystal: Count new normal cards; per reroll one chance that one of them goes up a quality and one chance
	 *  that an optional cursed card is ADDED next to them (Count + 1 cards). Never replaces a normal card. */
	TArray<FDLCardOffer> RerollCards(FName Skill, int32 Count, EDLCardQuality MinQuality, FRandomStream& Rng) const;
	/** Owner decision 4 Dec: appends one cursed card (not already offered) as an optional extra pick. Does nothing and
	 *  returns false when Offers holds no non-cursed card, so a draft never consists only of cursed cards. */
	bool AddOptionalCursedOffer(TArray<FDLCardOffer>& Offers, FRandomStream& Rng) const;
	EDLCardQuality RollQuality(EDLCardQuality MinQuality, FRandomStream& Rng) const;

	/** Quality-scaled value of one card modifier (counts round down, plus CountBonus). */
	float ScaleModValue(EDLSkillStat Stat, float MagicValue, bool bScales, EDLCardQuality Quality) const;
	static bool IsCountStat(EDLSkillStat Stat);

	/** Card text with {0}{1}{2} filled for a quality. */
	UFUNCTION(BlueprintPure, Category = "Skills") FText FormatCardText(FName CardRow, uint8 Table, EDLCardQuality Quality) const;
	UFUNCTION(BlueprintPure, Category = "Skills") FText GetCardName(FName CardRow, uint8 Table) const;

	/**
	 * THE number function. Tuning row + every pick on this skill + hero gear attributes (ASC may be null for UI previews).
	 * Area rule (Whitie): each area pick adds max(MinAreaStep, Value*Falloff^(n-1)) so it always grows by at least +10%.
	 */
	FDLSkillParams ResolveParams(FName Skill, const TArray<FDLCardPick>& AllPicks, const UAbilitySystemComponent* ASC) const;

	const TArray<FName>& GetAllSkillNames() const { return AllSkills; }

private:
	void BuildIndexes();
	/** Clients only: loads every DT_VFXSlots asset in the background at startup, so the first cast of a spell
	 *  does not hitch on a synchronous load. The handle keeps them resident for the game instance. */
	void PreloadVFXSlots();
	TSharedPtr<FStreamableHandle> VFXPreloadHandle;

	UPROPERTY() TObjectPtr<UDataTable> Tuning;
	UPROPERTY() TObjectPtr<UDataTable> SkillCards;
	UPROPERTY() TObjectPtr<UDataTable> GeneralCards;
	UPROPERTY() TObjectPtr<UDataTable> CursedCards;
	UPROPERTY() TObjectPtr<UDataTable> UltUpgrades;
	UPROPERTY() TObjectPtr<UDataTable> Quality;
	UPROPERTY() TObjectPtr<UDataTable> Schedule;
	UPROPERTY() TObjectPtr<UDataTable> Statuses;
	UPROPERTY() TObjectPtr<UDataTable> VFXSlots;
	UPROPERTY() TObjectPtr<UDataTable> VFXOverrides;
	UPROPERTY() TSubclassOf<UGameplayAbility> DefaultAbility;
	UPROPERTY() mutable TMap<FName, TSubclassOf<UGameplayAbility>> AbilityClassCache;

	TArray<FName> AllSkills;
	TMap<FName, TArray<FName>> CardsBySkill;
	TMap<FName, TArray<FName>> StartingByWeapon;
	TMap<FName, TArray<FName>> WeaponPoolByWeapon;
	TArray<FName> GeneralPool;
	TArray<FName> AllStarting;
	TArray<FName> AllWeaponPool;
	TMap<FName, TArray<FName>> UltimatesByBoss;
	TMap<FName, FGameplayTagContainer> CardFlagCache;
	TArray<FName> GeneralCardRows;
	TArray<FName> CursedCardRows;
	TArray<FDLCardQualityRow> QualityByEnum; // index = EDLCardQuality
	TArray<FName> NoCards;
};
