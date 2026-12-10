// DeathlessLands - who gets what from a kill or chest (server). Sits on top of UDLLootSubsystem::RollLoot.
//
// Whitie's rules (multiplayer + loot docs):
//  - Shared drops (owner decision 3). Gear below UDLInventorySettings::NeedGreedMinRarity (default Rare, so Common and
//    Magic) goes straight into a bag, round-robin among the eligible group members (bag full = on the ground for that
//    member). Rare and better start a Need / Greed / Pass roll for everyone in the group within 60 m
//    (20 s, Need beats Greed, 1-100, ties re-roll). The winner gets it in the bag (or reserved on the ground if full).
//    Everyone passes = it stays on the ground for the group. Mounts and relics below the threshold lie on the ground
//    reserved for the group for 60 s, then they are public.
//  - Gold is split evenly; materials, stones, scrolls go round-robin to one nearby member each (setting).
//  - Group play only: every kill also gives each nearby member a personal bonus (RollPersonalBonus), straight to the bag.
//  - Personal-loot sources (world bosses: DT_LootSources.PersonalLoot) roll separately for every member.
//  - Solo: everything is the killer's (gear below the threshold straight into the bag, the rest on the ground reserved for them).
//  - Enemy kills: DistributeEnemyKill (ADLEnemyCharacter::HandleDeath, and the enemy brain for pack pawns) = one roll per
//    kill, including the named monster's unique item (DT_NamedItems) through the same split.
//  - The grave after permadeath is NOT handled here: core-systems' ADLGraveActor (first to press Loot claims it).
//
// Also keeps a registry of live unique item ids (anti-dupe): an id can exist in only one bag or on the ground at a time.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Math/RandomStream.h"
#include "Inventory/DLInventoryTypes.h"
#include "DLLootDistributionSubsystem.generated.h"

class APlayerState;
class AActor;
class ADLLootDropActor;
class UDLInventoryComponent;
struct FDLEnemySpawnInit;
class AActor;

/** One kill / chest to hand out. */
USTRUCT(BlueprintType)
struct FDLKillLootRequest
{
	GENERATED_BODY()
	/** Who landed the kill (or opened the chest). Their group shares the loot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TObjectPtr<APlayerState> Killer = nullptr;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FVector Location = FVector::ZeroVector;
	/** LootSource, FamilyRow, Region, Level (the rest is filled in here: nearby players, find stats, dry drops). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FDLLootContext Context;
	/** For the roll window: "Gravewind Matriarch". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FText SourceName;
	/** Named monster: its unique item (DT_NamedItems row) and the chance it drops on this kill (0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FName NamedItem;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float NamedItemDropChance = 0.f;
	/** Boss affixes (UDLBossAffixComponent::GetLootBonus) of a rare / world boss outside a Breach: added on top of each
	 *  roller's own find stats. Quantity 0.35 = one extra roll 35% of the time. Gold 1.25 = +25% gold find. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AffixRarityBonus = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AffixQuantityBonus = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AffixGoldMult = 1.f;
};

USTRUCT()
struct FDLActiveRoll
{
	GENERATED_BODY()
	int32 RollId = 0;
	TWeakObjectPtr<ADLLootDropActor> Drop;
	FDLInventoryEntry Entry;
	TArray<TWeakObjectPtr<APlayerState>> Eligible;
	TArray<EDLRollChoice> Choices;
	FText SourceName;
	FTimerHandle Timer;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnLootRollResolved, const FDLLootRollResult&, Result);

UCLASS()
class DEATHLESSLANDS_API UDLLootDistributionSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Server: roll and hand out the loot of one kill or chest. Call from the enemy's death (after XP). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	void DistributeKill(const FDLKillLootRequest& Request);

	/** Server: the loot of one enemy death, from its spawn data (rank / prefix / passive -> DT_LootSources row, or the
	 *  LootTable it carries; family loot row, region, level, named item + chance), through DistributeKill: one roll per
	 *  kill. Returns false and hands out nothing when the pack item tables are not loaded or Killer has no pack inventory,
	 *  so the caller can use its own fallback. OutGear (optional) receives every gear item that was handed out. */
	bool DistributeEnemyKill(APlayerState* Killer, const FVector& Location, const FDLEnemySpawnInit& Enemy, const FText& SourceName, TArray<FDLItemInstance>* OutGear = nullptr,
		const AActor* EnemyActor = nullptr);

	/** Server: hand out an already-rolled result (quest chests, Breach rewards, scripted drops) with the same rules. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	void DistributeResult(APlayerState* Killer, const FVector& Location, const FDLLootResult& Result, const FText& SourceName);

	/** Server: hand out an already-rolled result to an explicit group (Breach chest: everyone inside; town raid
	 *  Defender's cache: the defenders), same gold split / Need-Greed rules. Lead gets the gold remainder
	 *  (null or not in Group = the first member). bPersonal results go to Lead alone. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	void DistributeResultToGroup(const TArray<APlayerState*>& Group, APlayerState* Lead, const FVector& Location, const FDLLootResult& Result, const FText& SourceName);

	/** Everyone who shares loot with Killer: party (or alliance) members within GroupShareRadius_m, alive. Always includes Killer. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Loot")
	TArray<APlayerState*> GetLootGroup(APlayerState* Killer, const FVector& Location) const;

	/** Server: spawn a ground item. Allowed empty = public. */
	ADLLootDropActor* SpawnDrop(const FDLInventoryEntry& Entry, const FVector& Near, const TArray<APlayerState*>& Allowed, float LockSeconds);

	void SubmitRollChoice(APlayerState* Player, int32 RollId, EDLRollChoice Choice);
	void HandlePlayerLeft(APlayerState* Player);

	/** Anti-dupe registry. Claim fails if another live owner holds the id. */
	bool ClaimUniqueId(const FGuid& Id, UObject* NewOwner);
	void ReleaseUniqueId(const FGuid& Id);

	UPROPERTY(BlueprintAssignable, Category = "Loot") FDLOnLootRollResolved OnRollResolved;

private:
	void DistributeKillInternal(const FDLKillLootRequest& Request, TArray<FDLItemInstance>* OutGear);
	/** Next member for a round-robin gear item: the one whose last round-robin item is the oldest (never = first),
	 *  ties to the lowest PlayerId, so each group rotates on its own whoever lands the kills. */
	APlayerState* PickRoundRobinGear(const TArray<APlayerState*>& Group);
	void GiveShared(const TArray<APlayerState*>& Group, APlayerState* Killer, const FVector& Location, const FDLLootResult& R, const FText& SourceName);
	void HandOutItem(const TArray<APlayerState*>& Group, APlayerState* Killer, const FVector& Location, const FDLInventoryEntry& Entry, const FText& SourceName, int32 DropIndex);
	void StartRoll(const TArray<APlayerState*>& Group, ADLLootDropActor* Drop, const FDLInventoryEntry& Entry, const FText& SourceName);
	void ResolveRoll(int32 RollId);
	void FillFindStats(APlayerState* PS, FDLLootContext& Ctx) const;
	FDLInventoryEntry MakeMountEntry();
	FDLInventoryEntry MakeRelicEntry();
	static UDLInventoryComponent* InvOf(APlayerState* PS);

	TMap<int32, FDLActiveRoll> Rolls;
	int32 NextRollId = 1;
	int32 RoundRobin = 0;
	TMap<TWeakObjectPtr<APlayerState>, int64> GearRoundRobinTurn;
	int64 GearRoundRobinSeq = 0;
	TMap<FGuid, TWeakObjectPtr<UObject>> LiveIds;
	FRandomStream Rng;
};
