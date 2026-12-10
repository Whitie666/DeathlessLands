// Holds a boss's rolled prefix / postfix (shared roller: code/boss-affixes, UDLBossAffixLibrary).
// Added by DLBreachSpawn::SpawnEnemy only when the request carries a rolled FDLBossAffixRoll, so
// normal, elite and named enemies never have one. Replicated for the boss health bar and tooltip.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Bosses/DLBossAffixTypes.h"
#include "DLBossAffixComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnBossAffixChanged);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLBossAffixComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLBossAffixComponent();

	/** Server: store the roll (call before or right after the pawn finishes spawning). */
	void SetRoll(const FDLBossAffixRoll& InRoll, FName InContext, FName InTier, int32 InSeed);

	/** The boss bar reads these. */
	UFUNCTION(BlueprintPure, Category = "Boss Affixes") FText GetDisplayName() const { return DisplayName; }
	UFUNCTION(BlueprintPure, Category = "Boss Affixes") FText GetSubTitle() const { return SubTitle; }
	UFUNCTION(BlueprintPure, Category = "Boss Affixes") FLinearColor GetNameColour() const { return NameColour; }
	UFUNCTION(BlueprintPure, Category = "Boss Affixes") const TArray<FText>& GetHints() const { return Hints; }
	UFUNCTION(BlueprintPure, Category = "Boss Affixes") FName GetPrefixId() const { return PrefixId; }
	UFUNCTION(BlueprintPure, Category = "Boss Affixes") FName GetSuffixId() const { return SuffixId; }

	/** Server only: full roll (loot bonuses, effects). */
	const FDLBossAffixRoll& GetRoll() const { return Roll; }

	/** Loot bonus of any actor (0 / 0 / 1 when it has no affixes). For the loot-on-kill code and the Heart chest. */
	UFUNCTION(BlueprintPure, Category = "Boss Affixes")
	static void GetLootBonus(const AActor* Boss, float& RarityBonus, float& QuantityBonus, float& GoldMult);

	/** Name to show for any enemy: the rolled boss name if it has one, else Fallback. */
	static FText GetBossName(const AActor* Boss, const FText& Fallback);

	UPROPERTY(BlueprintAssignable, Category = "Boss Affixes") FDLOnBossAffixChanged OnAffixChanged;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION() void OnRep_Affix();

	UPROPERTY(ReplicatedUsing = OnRep_Affix) FText DisplayName;
	UPROPERTY(ReplicatedUsing = OnRep_Affix) FText SubTitle;
	UPROPERTY(ReplicatedUsing = OnRep_Affix) FLinearColor NameColour = FLinearColor::White;
	UPROPERTY(ReplicatedUsing = OnRep_Affix) TArray<FText> Hints;
	UPROPERTY(Replicated) FName PrefixId;
	UPROPERTY(Replicated) FName SuffixId;

	// Server only.
	FDLBossAffixRoll Roll;
	FName Context;
	FName Tier;
	int32 Seed = 0;
};
