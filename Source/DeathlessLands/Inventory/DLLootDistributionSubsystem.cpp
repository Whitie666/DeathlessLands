#include "Inventory/DLLootDistributionSubsystem.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryRules.h"
#include "Inventory/DLInventorySettings.h"
#include "Inventory/DLInventoryData.h"
#include "Inventory/DLLootDropActor.h"

#include "Loot/DLLootSubsystem.h"
#include "Loot/DLLootSettings.h"
#include "Breach/DLBossAffixComponent.h"   // g7 R5: boss affix loot bonus on kills outside a Breach
#include "Breach/DLBreachSettings.h"
#include "Online/DLPartyComponent.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "Traversal/DLMountLibrary.h"
#include "Abilities/DLAttributeSet.h"
#include "AI/DLEnemyAITypes.h"
#include "CoreSystems/DLCoreTypes.h"
#include "Breach/DLBossAffixComponent.h"
#include "Social/DLSocialEvents.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "CollisionQueryParams.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLLootDist, Log, All);

namespace DLLootDistPrivate
{
	static float LootDistNow(const UWorld* W)
	{
		const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
		return GS ? GS->GetServerWorldTimeSeconds() : (W ? W->GetTimeSeconds() : 0.f);
	}

	static bool LootDistIsAlive(const APlayerState* PS)
	{
		const APawn* P = PS ? PS->GetPawn() : nullptr;
		if (!P) return false;
		const UDLDeathComponent* D = UDLDeathComponent::FindFor(P);
		return !D || D->IsAliveState();
	}

	/** DT_LootSources row for an enemy from its rank. Critters keep the normal rows (gold min 100 per mob). */
	static FName LootDistEnemySource(const FDLEnemySpawnInit& E)
	{
		switch (E.Rank)
		{
		case EDLEnemyRank::Boss: return FName(TEXT("LS_RareBoss"));
		case EDLEnemyRank::Elite: return FName(TEXT("LS_Elite"));
		case EDLEnemyRank::Named: return FName(TEXT("LS_Named"));
		default: break;
		}
		if (E.bPassive) return FName(TEXT("LS_Passive"));
		return E.PrefixId.IsNone() ? FName(TEXT("LS_Normal")) : FName(TEXT("LS_Prefixed"));
	}
}

using namespace DLLootDistPrivate;

bool UDLLootDistributionSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void UDLLootDistributionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Rng.GenerateNewSeed();
}

void UDLLootDistributionSubsystem::Deinitialize()
{
	if (UWorld* W = GetWorld())
	{
		for (TPair<int32, FDLActiveRoll>& It : Rolls) W->GetTimerManager().ClearTimer(It.Value.Timer);
	}
	Rolls.Reset();
	LiveIds.Reset();
	GearRoundRobinTurn.Reset();
	Super::Deinitialize();
}

UDLInventoryComponent* UDLLootDistributionSubsystem::InvOf(APlayerState* PS)
{
	return PS ? PS->FindComponentByClass<UDLInventoryComponent>() : nullptr;
}

// ================================================================================================ anti-dupe registry

bool UDLLootDistributionSubsystem::ClaimUniqueId(const FGuid& Id, UObject* NewOwner)
{
	if (!Id.IsValid()) return false;
	if (TWeakObjectPtr<UObject>* Existing = LiveIds.Find(Id))
	{
		if (Existing->IsValid() && Existing->Get() != NewOwner)
		{
			UE_LOG(LogDLLootDist, Warning, TEXT("Item %s is already held by %s, refused for %s (dupe?)"), *Id.ToString(), *GetNameSafe(Existing->Get()), *GetNameSafe(NewOwner));
			return false;
		}
	}
	LiveIds.Add(Id, NewOwner);
	return true;
}

void UDLLootDistributionSubsystem::ReleaseUniqueId(const FGuid& Id)
{
	LiveIds.Remove(Id);
}

// ================================================================================================ group

TArray<APlayerState*> UDLLootDistributionSubsystem::GetLootGroup(APlayerState* Killer, const FVector& Location) const
{
	TArray<APlayerState*> Out;
	if (!Killer) return Out;
	Out.Add(Killer);
	const UDLPartyComponent* Parties = UDLPartyComponent::Get(this);
	if (!Parties) return Out;

	const float Radius = DLInvData::Global(TEXT("GroupShareRadius_m"), 60.f) * 100.f;
	for (APlayerState* PS : Parties->GetGroupMembers(Killer, UDLInventorySettings::Get()->bAllianceSharesLoot))
	{
		if (!PS || PS == Killer || !LootDistIsAlive(PS)) continue;
		const APawn* P = PS->GetPawn();
		if (P && FVector::DistSquared(P->GetActorLocation(), Location) <= FMath::Square(Radius)) Out.Add(PS);
	}
	return Out;
}

void UDLLootDistributionSubsystem::FillFindStats(APlayerState* PS, FDLLootContext& Ctx) const
{
	if (const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS))
	{
		bool b = false;
		// Attributes hold percent points (+64% = 64); the roller wants 1.0 = 100%.
		Ctx.MagicFind = ASC->GetGameplayAttributeValue(UDLAttributeSet::GetMagicFindAttribute(), b) / 100.f;
		Ctx.GoldFind = ASC->GetGameplayAttributeValue(UDLAttributeSet::GetGoldFindAttribute(), b) / 100.f;
		Ctx.MaterialFind = ASC->GetGameplayAttributeValue(UDLAttributeSet::GetMaterialFindAttribute(), b) / 100.f;
		// DT_ExtremeEvents reward: +5% item rarity while outdoors and protected during an extreme event.
		if (ASC->HasMatchingGameplayTag(DLTags::State_Weather_Protected)) Ctx.MagicFind += 0.05f;
	}
	if (const UDLInventoryComponent* Inv = InvOf(PS)) Ctx.LegendaryDryDrops = Inv->GetLegendaryDryDrops();
}

// ================================================================================================ distribute

namespace
{
	/** Boss affix bonus on top of the roller's own find stats (FillFindStats overwrites the context first). */
	void LootDistApplyAffixBonus(const FDLKillLootRequest& Req, FDLLootContext& Ctx)
	{
		Ctx.MagicFind += Req.AffixRarityBonus;
		Ctx.GoldFind += FMath::Max(0.f, Req.AffixGoldMult - 1.f);
	}

	/** Boss affix quantity bonus: whole extra rolls plus a chance at one more, appended to R (items, stacks, gold). */
	void LootDistAffixExtraRolls(const FDLKillLootRequest& Req, const FDLLootContext& Ctx, UDLLootSubsystem& Loot, FRandomStream& Stream, FDLLootResult& R)
	{
		if (Req.AffixQuantityBonus <= 0.f) { return; }
		int32 Extra = FMath::FloorToInt(Req.AffixQuantityBonus);
		if (Stream.FRand() < Req.AffixQuantityBonus - Extra) { ++Extra; }
		for (int32 i = 0; i < FMath::Min(Extra, 5); ++i)
		{
			const FDLLootResult More = Loot.RollLoot(Ctx);
			R.Items.Append(More.Items);
			R.Stacks.Append(More.Stacks);
			R.Gold += More.Gold;
		}
	}
}

void UDLLootDistributionSubsystem::DistributeKill(const FDLKillLootRequest& Req)
{
	DistributeKillInternal(Req, nullptr);
}

bool UDLLootDistributionSubsystem::DistributeEnemyKill(APlayerState* Killer, const FVector& Location, const FDLEnemySpawnInit& Enemy, const FText& SourceName, TArray<FDLItemInstance>* OutGear,
	const AActor* EnemyActor)
{
	UWorld* World = GetWorld();
	UDLLootSubsystem* Loot = World ? World->GetSubsystem<UDLLootSubsystem>() : nullptr;
	if (!Loot || World->GetNetMode() == NM_Client || !Killer || !InvOf(Killer)) return false;
	if (!Loot->HasItemTables())
	{
		// loot_verify: say it once, loudly; the caller falls back to the prototype roller (gold, mount, gear still drop).
		static bool bSaidNoTables = false;
		if (!bSaidNoTables)
		{
			bSaidNoTables = true;
			UE_LOG(LogDLLootDist, Error, TEXT("[DLLoot] Loot tables not loaded (DT_LootSources / DT_ItemBases / DT_Rarity): kills use the prototype fallback. Run /loot audit."));
		}
		return false;
	}

	FDLKillLootRequest Req;
	Req.Killer = Killer;
	Req.Location = Location;
	Req.SourceName = SourceName;
	Req.Context.Level = FMath::Max(1, Enemy.Level);
	Req.Context.Region = Enemy.RegionId;
	// LootTable is either a DT_LootSources row (Breach mobs, rare and world boss spawns set one) or the DT_MobFamilyLoot
	// row of the region enemy tables (its own LootSource column, when set, wins inside RollLoot). Breach / town raid
	// bosses carry their tier's chest source (Tier BreachBoss): that loot comes out of the Heart chest / Defender's cache,
	// so the kill itself rolls by rank and no kill drops a second chest.
	const FDLLootSourceRow* Carried = Loot->FindLootSource(Enemy.LootTable);
	if (Carried && Carried->Tier != TEXT("BreachBoss"))
	{
		Req.Context.LootSource = Enemy.LootTable;
	}
	else
	{
		if (!Carried) Req.Context.FamilyRow = Enemy.LootTable;
		Req.Context.LootSource = LootDistEnemySource(Enemy);
		if (!Loot->IsLootSource(Req.Context.LootSource)) Req.Context.LootSource = FName(TEXT("LS_Normal"));
		// loot_verify: a LootTable that is neither a loot source nor a DT_MobFamilyLoot row still drops by rank; log it
		// once per id so /loot audit and the log show which enemy rows point at a missing table.
		const UDataTable* FamTable = Loot->GetFamilyTable();
		if (!Carried && !Enemy.LootTable.IsNone() && (!FamTable || !FamTable->GetRowMap().Contains(Enemy.LootTable)))
		{
			static TSet<FName> SaidMissing;
			if (!SaidMissing.Contains(Enemy.LootTable))
			{
				SaidMissing.Add(Enemy.LootTable);
				UE_LOG(LogDLLootDist, Warning, TEXT("[DLLoot] %s: LootTable '%s' is not in DT_LootSources or DT_MobFamilyLoot, dropping by rank (%s)."),
					*Enemy.EnemyId.ToString(), *Enemy.LootTable.ToString(), *Req.Context.LootSource.ToString());
			}
		}
	}
	Req.NamedItem = Enemy.NamedItem;
	Req.NamedItemDropChance = Enemy.NamedItemDropChance;
	// loot_verify: a named monster with an item but no chance in its spawn data still drops it sometimes.
	if (!Req.NamedItem.IsNone() && Req.NamedItemDropChance <= 0.f)
	{
		Req.NamedItemDropChance = GetDefault<UDLLootSettings>()->DefaultNamedItemDropChance;
	}
	// Boss affixes add loot on the kill of rare / world bosses. Breach and town raid bosses (tier BreachBoss source) put
	// theirs into the Heart chest / Defender's cache instead (ADLBreachPortal::OnRoomEnemyDied, ADLTownRaid::Reward).
	if (EnemyActor && !(Carried && Carried->Tier == TEXT("BreachBoss")))
	{
		UDLBossAffixComponent::GetLootBonus(EnemyActor, Req.AffixRarityBonus, Req.AffixQuantityBonus, Req.AffixGoldMult);
	}
	DistributeKillInternal(Req, OutGear);
	return true;
}

void UDLLootDistributionSubsystem::DistributeKillInternal(const FDLKillLootRequest& Req, TArray<FDLItemInstance>* OutGear)
{
	UWorld* World = GetWorld();
	UDLLootSubsystem* Loot = World ? World->GetSubsystem<UDLLootSubsystem>() : nullptr;
	if (!Loot || World->GetNetMode() == NM_Client || !Req.Killer) return;

	const TArray<APlayerState*> Group = GetLootGroup(Req.Killer, Req.Location);

	const FDLLootSourceRow* Source = nullptr;
	if (UDataTable* T = GetDefault<UDLLootSettings>()->LootSources.LoadSynchronous())
	{
		Source = T->FindRow<FDLLootSourceRow>(Req.Context.LootSource, TEXT("LootDist"), false);
	}

	// The named monster's unique item (DT_NamedItems): one roll per kill, shared with the group like any other gear
	// (round-robin below the Need / Greed threshold, a roll from it up).
	FDLLootResult Named;
	if (!Req.NamedItem.IsNone() && Req.NamedItemDropChance > 0.f && Rng.FRand() < Req.NamedItemDropChance)
	{
		FDLItemInstance Item = Loot->RollNamedItem(Req.NamedItem, Req.Context.Level);
		if (Item.IsValid()) Named.Items.Add(MoveTemp(Item));
	}

	if (Source && Source->PersonalLoot)
	{
		// World bosses etc.: everyone rolls their own loot with their own Magic Find and bad-luck counter.
		for (APlayerState* PS : Group)
		{
			FDLLootContext Ctx = Req.Context;
			Ctx.NearbyPlayers = 1; // no group multiplier on personal rolls
			FillFindStats(PS, Ctx);
			LootDistApplyAffixBonus(Req, Ctx);
			FDLLootResult R = Loot->RollLoot(Ctx);
			LootDistAffixExtraRolls(Req, Ctx, *Loot, Rng, R);
			if (UDLInventoryComponent* Inv = InvOf(PS)) Inv->SetLegendaryDryDrops(R.DryDropsAfter);
			GiveShared({ PS }, PS, Req.Location, R, Req.SourceName);
			if (OutGear) OutGear->Append(R.Items);
		}
		if (Named.Items.Num() > 0)
		{
			GiveShared(Group, Req.Killer, Req.Location, Named, Req.SourceName);
			if (OutGear) OutGear->Append(Named.Items);
		}
	}
	else
	{
		FDLLootContext Ctx = Req.Context;
		Ctx.NearbyPlayers = Group.Num();
		FillFindStats(Req.Killer, Ctx);
		LootDistApplyAffixBonus(Req, Ctx);
		FDLLootResult R = Loot->RollLoot(Ctx);
		LootDistAffixExtraRolls(Req, Ctx, *Loot, Rng, R);
		if (UDLInventoryComponent* Inv = InvOf(Req.Killer)) Inv->SetLegendaryDryDrops(R.DryDropsAfter);
		R.Items.Append(Named.Items);
		GiveShared(Group, Req.Killer, Req.Location, R, Req.SourceName);
		if (OutGear) OutGear->Append(R.Items);
	}

	// Group play only: each nearby member's personal bonus, straight into their own bag.
	if (Group.Num() > 1)
	{
		const int32 BonusRolls = Source ? FMath::Max(1, Source->PersonalBonusRolls) : 1;
		for (APlayerState* PS : Group)
		{
			FDLLootContext Ctx = Req.Context;
			Ctx.NearbyPlayers = Group.Num();
			FillFindStats(PS, Ctx);
			LootDistApplyAffixBonus(Req, Ctx);   // boss affix bonus on the personal roll too
			const FDLLootResult Bonus = Loot->RollPersonalBonus(Ctx, BonusRolls);
			UDLInventoryComponent* Inv = InvOf(PS);
			if (!Inv) continue;
			if (Bonus.Gold > 0) Inv->AddGold(Bonus.Gold, TEXT("PersonalBonus"));
			for (const FDLStackDrop& S : Bonus.Stacks) Inv->AddOrDrop(FDLInventoryEntry::MakeStack(S.ItemId, S.Count, S.Level));
		}
	}
}

void UDLLootDistributionSubsystem::DistributeResult(APlayerState* Killer, const FVector& Location, const FDLLootResult& Result, const FText& SourceName)
{
	if (!Killer || GetWorld()->GetNetMode() == NM_Client) return;
	GiveShared(Result.bPersonal ? TArray<APlayerState*>{ Killer } : GetLootGroup(Killer, Location), Killer, Location, Result, SourceName);
}

void UDLLootDistributionSubsystem::DistributeResultToGroup(const TArray<APlayerState*>& Group, APlayerState* Lead, const FVector& Location, const FDLLootResult& Result, const FText& SourceName)
{
	if (GetWorld()->GetNetMode() == NM_Client) return;
	TArray<APlayerState*> Members;
	for (APlayerState* PS : Group)
	{
		if (IsValid(PS)) Members.AddUnique(PS);
	}
	if (Members.Num() == 0) return;
	if (!Lead || !Members.Contains(Lead)) Lead = Members[0];
	GiveShared(Result.bPersonal ? TArray<APlayerState*>{ Lead } : Members, Lead, Location, Result, SourceName);
}

void UDLLootDistributionSubsystem::GiveShared(const TArray<APlayerState*>& Group, APlayerState* Killer, const FVector& Location, const FDLLootResult& R, const FText& SourceName)
{
	if (Group.Num() == 0) return;

	// Gold: split evenly, remainder to the killer.
	if (R.Gold > 0)
	{
		const int64 Each = R.Gold / Group.Num();
		const int64 Rest = R.Gold - Each * Group.Num();
		for (APlayerState* PS : Group)
		{
			if (UDLInventoryComponent* Inv = InvOf(PS)) Inv->AddGold(Each + (PS == Killer ? Rest : 0), TEXT("Kill"));
		}
	}

	// Stacks: round-robin (or a copy each).
	const bool bRR = UDLInventorySettings::Get()->bRoundRobinStacks;
	for (const FDLStackDrop& S : R.Stacks)
	{
		if (S.ItemId.IsNone() || S.Count <= 0) continue;
		if (bRR || Group.Num() == 1)
		{
			APlayerState* PS = Group[RoundRobin++ % Group.Num()];
			if (UDLInventoryComponent* Inv = InvOf(PS)) Inv->AddOrDrop(FDLInventoryEntry::MakeStack(S.ItemId, S.Count, S.Level));
		}
		else
		{
			for (APlayerState* PS : Group) { if (UDLInventoryComponent* Inv = InvOf(PS)) Inv->AddOrDrop(FDLInventoryEntry::MakeStack(S.ItemId, S.Count, S.Level)); }
		}
	}

	// Items, mount, relic: gear below the Need / Greed threshold into a bag (round-robin), the rest on the ground (roll in a group).
	int32 Index = 0;
	for (const FDLItemInstance& Item : R.Items) HandOutItem(Group, Killer, Location, FDLInventoryEntry::MakeGear(Item), SourceName, Index++);
	if (R.bMount)
	{
		const FDLInventoryEntry Mount = MakeMountEntry(); // empty when DT_Mounts is missing or nothing could be picked
		if (Mount.IsValid()) HandOutItem(Group, Killer, Location, Mount, SourceName, Index++);
	}
	if (R.bRelicSpell)
	{
		const FDLInventoryEntry Relic = MakeRelicEntry();
		if (Relic.IsValid()) HandOutItem(Group, Killer, Location, Relic, SourceName, Index++);
	}
}

void UDLLootDistributionSubsystem::HandOutItem(const TArray<APlayerState*>& Group, APlayerState* Killer, const FVector& Location, const FDLInventoryEntry& Entry, const FText& SourceName, int32 DropIndex)
{
	const UDLInventorySettings* S = UDLInventorySettings::Get();
	// Scatter in a ring so beams don't overlap.
	const float Angle = DropIndex * 2.39996f; // golden angle
	const float Radius = S->ScatterRadius * FMath::Sqrt((DropIndex + 1) / 6.f);
	const FVector At = Location + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius;

	// Owner decision 3: gear below NeedGreedMinRarity (default Rare: Common and Magic) goes straight into a bag,
	// round-robin among the eligible group members; solo, into the killer's bag. A full bag leaves it on the ground
	// reserved for that player (AddOrDrop).
	const bool bRollRarity = UDLInventoryRules::GetEntryRarity(Entry) >= S->NeedGreedMinRarity;
	if (Entry.Kind == EDLEntryKind::Gear && !bRollRarity)
	{
		APlayerState* To = Group.Num() <= 1 ? Killer : PickRoundRobinGear(Group);
		if (UDLInventoryComponent* Inv = InvOf(To))
		{
			Inv->AddOrDrop(Entry);
			return;
		}
		// No pack inventory on that player: the ground rules below.
	}

	if (Group.Num() <= 1)
	{
		SpawnDrop(Entry, At, { Killer }, 0.f); // solo: reserved for the killer until it despawns
		return;
	}
	if (bRollRarity)
	{
		if (ADLLootDropActor* Drop = SpawnDrop(Entry, At, Group, 0.f)) StartRoll(Group, Drop, Entry, SourceName);
		return;
	}
	SpawnDrop(Entry, At, Group, S->OwnerLockSeconds);
}

APlayerState* UDLLootDistributionSubsystem::PickRoundRobinGear(const TArray<APlayerState*>& Group)
{
	APlayerState* Best = nullptr;
	int64 BestTurn = 0;
	for (APlayerState* PS : Group)
	{
		if (!PS) continue;
		const int64* Found = GearRoundRobinTurn.Find(TWeakObjectPtr<APlayerState>(PS));
		const int64 Turn = Found ? *Found : -1;
		if (!Best || Turn < BestTurn || (Turn == BestTurn && PS->GetPlayerId() < Best->GetPlayerId()))
		{
			Best = PS;
			BestTurn = Turn;
		}
	}
	if (Best) GearRoundRobinTurn.Add(TWeakObjectPtr<APlayerState>(Best), ++GearRoundRobinSeq);
	return Best;
}

ADLLootDropActor* UDLLootDistributionSubsystem::SpawnDrop(const FDLInventoryEntry& Entry, const FVector& Near, const TArray<APlayerState*>& Allowed, float LockSeconds)
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return nullptr;
	const UDLInventorySettings* S = UDLInventorySettings::Get();

	// Snap to the ground under the point.
	FVector Loc = Near;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLLootDropGround), false);
	if (World->LineTraceSingleByChannel(Hit, Near + FVector(0, 0, 200), Near - FVector(0, 0, 800), ECC_Visibility, Params)) Loc = Hit.ImpactPoint + FVector(0, 0, 10);

	UClass* Cls = S->LootDropClass.LoadSynchronous();
	if (!Cls) Cls = ADLLootDropActor::StaticClass();
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADLLootDropActor* Drop = World->SpawnActor<ADLLootDropActor>(Cls, Loc, FRotator(0, Rng.FRandRange(0, 360), 0), SP);
	if (!Drop) return nullptr;
	if (Entry.Kind != EDLEntryKind::Stack && !ClaimUniqueId(Entry.EntryId, Drop))
	{
		Drop->Destroy();
		return nullptr;
	}
	Drop->InitDrop(Entry, Allowed, LockSeconds, S->DespawnSeconds);
	return Drop;
}

FDLInventoryEntry UDLLootDistributionSubsystem::MakeMountEntry()
{
	const FDLMountInstance Mount = UDLMountLibrary::RollMount(Rng);
	if (!Mount.IsValid()) return FDLInventoryEntry(); // no ghost 'None' mount in anyone's Stable bag
	return FDLInventoryEntry::MakeMount(Mount);
}

FDLInventoryEntry UDLLootDistributionSubsystem::MakeRelicEntry()
{
	const TArray<FName>& Rows = DLInvData::RelicRows();
	if (Rows.Num() == 0) return FDLInventoryEntry();
	return FDLInventoryEntry::MakeRelic(Rows[Rng.RandRange(0, Rows.Num() - 1)]);
}

// ================================================================================================ Need / Greed

void UDLLootDistributionSubsystem::StartRoll(const TArray<APlayerState*>& Group, ADLLootDropActor* Drop, const FDLInventoryEntry& Entry, const FText& SourceName)
{
	const float Seconds = DLInvData::Global(TEXT("NeedGreedSeconds"), 20.f);
	FDLActiveRoll& Roll = Rolls.Add(NextRollId);
	Roll.RollId = NextRollId++;
	Roll.Drop = Drop;
	Roll.Entry = Entry;
	Roll.SourceName = SourceName;
	for (APlayerState* PS : Group) { Roll.Eligible.Add(PS); Roll.Choices.Add(EDLRollChoice::None); }
	Drop->SetRolling(true);

	FDLLootRollView View;
	View.RollId = Roll.RollId;
	View.Entry = Entry;
	View.Duration = Seconds;
	View.EndServerTime = LootDistNow(GetWorld()) + Seconds;
	View.Eligible = Group.Num();
	View.SourceName = SourceName;
	for (APlayerState* PS : Group) { if (UDLInventoryComponent* Inv = InvOf(PS)) Inv->SendRollStarted(View); }

	FTimerDelegate D = FTimerDelegate::CreateUObject(this, &UDLLootDistributionSubsystem::ResolveRoll, Roll.RollId);
	GetWorld()->GetTimerManager().SetTimer(Roll.Timer, D, Seconds, false);
}

void UDLLootDistributionSubsystem::SubmitRollChoice(APlayerState* Player, int32 RollId, EDLRollChoice Choice)
{
	FDLActiveRoll* Roll = Rolls.Find(RollId);
	if (!Roll || !Player || Choice == EDLRollChoice::None) return;
	const int32 Idx = Roll->Eligible.IndexOfByPredicate([Player](const TWeakObjectPtr<APlayerState>& P) { return P.Get() == Player; });
	if (Idx == INDEX_NONE || Roll->Choices[Idx] != EDLRollChoice::None) return; // not eligible / already chose (no changing your mind)
	Roll->Choices[Idx] = Choice;
	if (!Roll->Choices.Contains(EDLRollChoice::None)) ResolveRoll(RollId);
}

void UDLLootDistributionSubsystem::HandlePlayerLeft(APlayerState* Player)
{
	GearRoundRobinTurn.Remove(TWeakObjectPtr<APlayerState>(Player));
	for (auto It = GearRoundRobinTurn.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	TArray<int32> Done;
	for (TPair<int32, FDLActiveRoll>& It : Rolls)
	{
		const int32 Idx = It.Value.Eligible.IndexOfByPredicate([Player](const TWeakObjectPtr<APlayerState>& P) { return P.Get() == Player; });
		if (Idx != INDEX_NONE && It.Value.Choices[Idx] == EDLRollChoice::None)
		{
			It.Value.Choices[Idx] = EDLRollChoice::Pass;
			if (!It.Value.Choices.Contains(EDLRollChoice::None)) Done.Add(It.Key);
		}
	}
	for (int32 Id : Done) ResolveRoll(Id);
}

void UDLLootDistributionSubsystem::ResolveRoll(int32 RollId)
{
	FDLActiveRoll Roll;
	if (!Rolls.RemoveAndCopyValue(RollId, Roll)) return;
	GetWorld()->GetTimerManager().ClearTimer(Roll.Timer);

	// No answer = Pass. Players who left or died can't win.
	TArray<EDLRollChoice> Choices = Roll.Choices;
	for (int32 i = 0; i < Choices.Num(); ++i)
	{
		if (Choices[i] == EDLRollChoice::None || !Roll.Eligible[i].IsValid() || !LootDistIsAlive(Roll.Eligible[i].Get())) Choices[i] = EDLRollChoice::Pass;
	}
	TArray<int32> Numbers;
	const int32 Winner = UDLInventoryRules::ResolveRoll(Choices, Rng, Numbers);

	FDLLootRollResult Result;
	Result.RollId = RollId;
	Result.Entry = Roll.Entry;
	for (int32 i = 0; i < Choices.Num(); ++i)
	{
		FDLLootRollLine L;
		L.PlayerName = Roll.Eligible[i].IsValid() ? Roll.Eligible[i]->GetPlayerName() : FString(TEXT("?"));
		L.Choice = Choices[i];
		L.Roll = Numbers[i];
		L.bWinner = i == Winner;
		Result.Lines.Add(L);
	}

	ADLLootDropActor* Drop = Roll.Drop.Get();
	if (Drop) Drop->SetRolling(false);

	TArray<APlayerState*> Group;
	for (const TWeakObjectPtr<APlayerState>& P : Roll.Eligible) { if (P.IsValid()) Group.Add(P.Get()); }

	if (Winner != INDEX_NONE && Drop && !Drop->IsConsumed())
	{
		APlayerState* WinnerPS = Roll.Eligible[Winner].Get();
		Result.WinnerName = WinnerPS->GetPlayerName();
		UDLInventoryComponent* Inv = InvOf(WinnerPS);
		const FDLInventoryEntry Entry = Drop->GetEntry();
		Drop->ConsumeForPickup();
		if (!Inv || !Inv->AddEntry(Entry, true))
		{
			// Bag full: the item waits on the ground for the winner only.
			Drop->RestoreAfterFailedPickup(Entry);
			Drop->Reserve({ WinnerPS }, 0.f);
			Result.bWentToGround = true;
		}
		else if (Entry.Kind == EDLEntryKind::Gear && UDLInventoryRules::GetEntryRarity(Entry) == EDLRarity::Legendary)
		{
			UDLSocialEvents::ReportStat(WinnerPS, TEXT("LegendariesFound"), 1);   // social stat (won the roll)
		}
	}
	else if (Drop && !Drop->IsConsumed())
	{
		// Everyone passed: free for the group for a minute, then public.
		Drop->Reserve(Group, UDLInventorySettings::Get()->OwnerLockSeconds);
	}

	for (APlayerState* PS : Group) { if (UDLInventoryComponent* Inv = InvOf(PS)) Inv->SendRollFinished(Result); }
	OnRollResolved.Broadcast(Result);
	UE_LOG(LogDLLootDist, Log, TEXT("Roll %d for %s -> %s"), RollId, *UDLInventoryRules::GetEntryDisplayName(Roll.Entry).ToString(), Result.WinnerName.IsEmpty() ? TEXT("all passed") : *Result.WinnerName);
}
