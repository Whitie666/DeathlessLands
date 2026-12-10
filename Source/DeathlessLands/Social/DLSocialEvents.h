// One-line hooks other packs call to feed hero stats (and so achievements, titles and leaderboards).
// All server-only and safe to call with nulls. Breaches, raids and town defenses are bound automatically by
// UDLSocialWorldSubsystem; everything else is a single line at the source (README part B lists every line).
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Subsystems/WorldSubsystem.h"
#include "Breach/DLBreachTypes.h"
#include "DLSocialEvents.generated.h"

class UDLEnemyBrainComponent;
class APawn;

UCLASS()
class DEATHLESSLANDS_API UDLSocialEvents : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Enemy AI pack, end of UDLEnemyBrainComponent::HandleDeath (next to the quest line). Group credit within 60 m. */
	static void ReportEnemyKilled(const UDLEnemyBrainComponent* Brain, AActor* Killer);
	/** Same credit for enemies without the AI pack's brain (prototype ADLEnemyCharacter): Rank (EDLEnemyRank) and an optional id. */
	static void ReportEnemyKilledByRank(const AActor* Enemy, uint8 Rank, FName EnemyId, AActor* Killer);

	/** Abilities pack, UDLAttributeSet::HandleIncomingDamage after the shield (Damage = what hits health, capped at the
	 *  health left; RawDamage = the uncapped hit for the overkill check, < 0 = use Damage). */
	static void ReportDamage(AActor* Instigator, AActor* Victim, float Damage, float VictimMaxLife, float RawDamage = -1.f);
	/** Abilities pack, UDLAttributeSet::HandleIncomingHeal. */
	static void ReportHeal(AActor* Healer, AActor* Target, float Amount);

	/** Traversal pack fall damage: Height in metres, bSurvived = still standing (not downed) after the landing. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Social|Events") static void ReportFall(AActor* Hero, float Height_m, bool bSurvived);
	/** Core-systems hazards (cold, heat, drowning ...): remembered as the killer if the hero dies soon after. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Social|Events") static void ReportEnvironmentHit(AActor* Hero, FName KillerId, const FString& KillerName);

	/** Generic counters: PotionsDrunk, RerollCrystalsUsed, CursedCardsPicked, PairedUltimates, LegendariesFound,
	 *  GoldEarned, QuestsCompleted, DungeonsCleared, RaidsCleared, GraveItemsLooted, ReginaldCredits ... */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Social|Events") static void ReportStat(AActor* Hero, FName Stat, int64 Delta = 1);
	/** Max stats: HighestEnchant, BagFull (1), LongestFall ... */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Social|Events") static void ReportMax(AActor* Hero, FName Stat, int64 Value);
	/** Unique stats: AnimalsPetted with the animal's id. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Social|Events") static void ReportUnique(AActor* Hero, FName Stat, FName Key);
};

/** Binds the Breach director's events (breaches closed, raids won, SS marches) on the server. Nothing to place. */
UCLASS()
class DEATHLESSLANDS_API UDLSocialWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override
	{
		return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
	}

private:
	UFUNCTION() void HandleBreachCleared(const FDLBreachSpec& Spec, const TArray<APawn*>& Players);
	UFUNCTION() void HandleRaidEnded(const FDLRaidSpec& Raid);
};
