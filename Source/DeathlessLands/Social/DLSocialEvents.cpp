#include "Social/DLSocialEvents.h"
#include "Social/DLHeroStatsComponent.h"
#include "Social/DLSocialHeroInterface.h"
#include "Social/DLSocialSettings.h"
#include "Social/DLSocialRecordsSubsystem.h"

#include "AI/DLEnemyBrainComponent.h"
#include "Breach/DLTown.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/DLCoreTypes.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Online/DLPartyComponent.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"

namespace DLSocialEventsPrivate
{
	const FName EvKills(TEXT("Kills"));
	const FName EvElite(TEXT("EliteKills"));
	const FName EvNamed(TEXT("NamedKills"));
	const FName EvBoss(TEXT("BossKills"));
	const FName EvWorldBoss(TEXT("WorldBossKills"));
	const FName EvGoblin(TEXT("LootGoblinKills"));
	const FName EvNaked(TEXT("BossKillsNoArmor"));
	const FName EvMarch(TEXT("SSMarchesBroken"));
	const FName EvAccBoss(TEXT("Acc_BossKills"));
	const FName EvDamage(TEXT("DamageDealt"));
	const FName EvBiggest(TEXT("BiggestHit"));
	const FName EvOverkill(TEXT("OverkillHits"));
	const FName EvTaken(TEXT("DamageTaken"));
	const FName EvHealing(TEXT("HealingDone"));
	const FName EvLongestFall(TEXT("LongestFall"));
	const FName EvFall50(TEXT("FallsSurvived50m"));
	const FName EvBreaches(TEXT("BreachesClosed"));
	const FName EvBreachesS(TEXT("BreachesClosedS"));
	const FName EvTownDef(TEXT("TownDefenses"));
	const FName EvSSHeld(TEXT("SSRaidsHeld"));
	const FName MarchBossTag(TEXT("SSMarchBoss"));

	/** Killer's party members (incl. the killer) within range of the kill. Solo = just the killer. */
	TArray<UDLHeroStatsComponent*> GroupCredit(AActor* Killer, const FVector& Where)
	{
		TArray<UDLHeroStatsComponent*> Out;
		UDLHeroStatsComponent* KStats = UDLHeroStatsComponent::FindFor(Killer);
		APlayerState* KPS = KStats ? KStats->GetPlayerState() : nullptr;
		if (!KPS) { return Out; }
		Out.Add(KStats);
		const UDLPartyComponent* Parties = UDLPartyComponent::Get(KPS);
		if (!Parties) { return Out; }
		const float R2 = FMath::Square(UDLSocialSettings::Get()->GroupCreditRange_m * 100.f);
		for (APlayerState* PS : Parties->GetGroupMembers(KPS, false))
		{
			if (!PS || PS == KPS || !PS->GetPawn()) { continue; }
			if (FVector::DistSquared(PS->GetPawn()->GetActorLocation(), Where) > R2) { continue; }
			if (UDLHeroStatsComponent* S = UDLHeroStatsComponent::FindFor(PS)) { Out.AddUnique(S); }
		}
		return Out;
	}
}
using namespace DLSocialEventsPrivate;

// ============================================================================ kills

void UDLSocialEvents::ReportEnemyKilled(const UDLEnemyBrainComponent* Brain, AActor* Killer)
{
	if (!Brain || !Killer || !Brain->GetOwner() || !Brain->GetOwner()->HasAuthority()) { return; }
	const FName EnemyId = !Brain->GetSpawnInit().EnemyId.IsNone() ? Brain->GetSpawnInit().EnemyId : Brain->PlacedEnemyId;
	ReportEnemyKilledByRank(Brain->GetOwner(), (uint8)Brain->GetRank(), EnemyId, Killer);
}

void UDLSocialEvents::ReportEnemyKilledByRank(const AActor* Enemy, uint8 RankValue, FName EnemyId, AActor* Killer)
{
	if (!Enemy || !Killer || !Enemy->HasAuthority()) { return; }
	const UDLSocialSettings* S = UDLSocialSettings::Get();
	const EDLEnemyRank Rank = (EDLEnemyRank)RankValue;
	if (Rank == EDLEnemyRank::Critter) { return; } // rabbits don't count

	const bool bWorldBoss = Enemy->ActorHasTag(S->WorldBossActorTag);
	const bool bGoblin = Enemy->ActorHasTag(S->LootGoblinActorTag) || (!EnemyId.IsNone() && S->LootGoblinEnemyIds.Contains(EnemyId));
	const bool bMarchBoss = Enemy->ActorHasTag(MarchBossTag);

	for (UDLHeroStatsComponent* Stats : GroupCredit(Killer, Enemy->GetActorLocation()))
	{
		Stats->AddStat(EvKills, 1);
		if (Rank == EDLEnemyRank::Elite) { Stats->AddStat(EvElite, 1); }
		if (Rank == EDLEnemyRank::Named) { Stats->AddStat(EvNamed, 1); }
		if (bGoblin) { Stats->AddStat(EvGoblin, 1); }
		if (Rank == EDLEnemyRank::Boss || bWorldBoss)
		{
			Stats->AddStat(EvBoss, 1);
			if (bWorldBoss) { Stats->AddStat(EvWorldBoss, 1); }
			if (bMarchBoss) { Stats->AddStat(EvMarch, 1); }
			APlayerState* PS = Stats->GetPlayerState();
			if (UDLSocialRecordsSubsystem* Rec = UDLSocialRecordsSubsystem::Get(PS)) { Rec->ApplyAccountStat(PS, EvAccBoss, 1); }
			if (UObject* Hero = IDLSocialHeroInterface::FindImplementer(PS))
			{
				if (IDLSocialHeroInterface::Execute_IsWearingNoArmor(Hero)) { Stats->AddStat(EvNaked, 1); }
			}
		}
	}
}

// ============================================================================ damage / heal

void UDLSocialEvents::ReportDamage(AActor* Instigator, AActor* Victim, float Damage, float VictimMaxLife, float RawDamage)
{
	if (Damage <= 0.f || !Victim || !Victim->HasAuthority()) { return; }
	UDLHeroStatsComponent* VStats = UDLHeroStatsComponent::FindFor(Victim);
	UDLHeroStatsComponent* IStats = UDLHeroStatsComponent::FindFor(Instigator);

	if (VStats)
	{
		VStats->AddStat(EvTaken, int64(Damage));
		if (Instigator && IStats != VStats) { VStats->NoteDamageFrom(Instigator); }
		else
		{
			// Self-sourced damage while the weather exposure tag is up = the cold / the heat (core-systems hazard).
			const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Victim);
			if (ASC && ASC->HasMatchingGameplayTag(DLTags::State_Weather_Exposed))
			{
				VStats->NoteEnvironmentHit(TEXT("Exposure"), TEXT("The elements"));
			}
		}
	}
	// Damage on other heroes (duels) doesn't count toward the damage boards.
	if (IStats && !VStats)
	{
		IStats->AddStat(EvDamage, int64(Damage));
		IStats->MaxStat(EvBiggest, int64(Damage));
		const float OverkillHit = RawDamage > 0.f ? RawDamage : Damage;
		if (VictimMaxLife > 0.f && OverkillHit >= VictimMaxLife * UDLSocialSettings::Get()->OverkillMultiple) { IStats->AddStat(EvOverkill, 1); }
	}
}

void UDLSocialEvents::ReportHeal(AActor* Healer, AActor* Target, float Amount)
{
	if (Amount <= 0.f) { return; }
	if (UDLHeroStatsComponent* H = UDLHeroStatsComponent::FindFor(Healer)) { H->AddStat(EvHealing, int64(Amount)); }
}

// ============================================================================ falls, environment, generic

void UDLSocialEvents::ReportFall(AActor* Hero, float Height_m, bool bSurvived)
{
	UDLHeroStatsComponent* S = UDLHeroStatsComponent::FindFor(Hero);
	if (!S) { return; }
	if (bSurvived)
	{
		S->MaxStat(EvLongestFall, int64(Height_m));
		if (Height_m >= 50.f) { S->AddStat(EvFall50, 1); }
	}
	else
	{
		S->NoteEnvironmentHit(TEXT("Fall"), FString::Printf(TEXT("A %d m fall"), FMath::RoundToInt(Height_m)));
	}
}

void UDLSocialEvents::ReportEnvironmentHit(AActor* Hero, FName KillerId, const FString& KillerName)
{
	if (UDLHeroStatsComponent* S = UDLHeroStatsComponent::FindFor(Hero)) { S->NoteEnvironmentHit(KillerId, KillerName); }
}

void UDLSocialEvents::ReportStat(AActor* Hero, FName Stat, int64 Delta)
{
	if (UDLHeroStatsComponent* S = UDLHeroStatsComponent::FindFor(Hero)) { S->AddStat(Stat, Delta); }
}

void UDLSocialEvents::ReportMax(AActor* Hero, FName Stat, int64 Value)
{
	if (UDLHeroStatsComponent* S = UDLHeroStatsComponent::FindFor(Hero)) { S->MaxStat(Stat, Value); }
}

void UDLSocialEvents::ReportUnique(AActor* Hero, FName Stat, FName Key)
{
	if (UDLHeroStatsComponent* S = UDLHeroStatsComponent::FindFor(Hero)) { S->AddUnique(Stat, Key); }
}

// ============================================================================ Breach director

void UDLSocialWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client) { return; }
	if (UDLWorldDirectorSubsystem* Dir = UDLWorldDirectorSubsystem::Get(&InWorld))
	{
		Dir->OnBreachCleared.AddDynamic(this, &UDLSocialWorldSubsystem::HandleBreachCleared);
		Dir->OnRaidEnded.AddDynamic(this, &UDLSocialWorldSubsystem::HandleRaidEnded);
	}
}

void UDLSocialWorldSubsystem::HandleBreachCleared(const FDLBreachSpec& Spec, const TArray<APawn*>& Players)
{
	const UDLWorldDirectorSubsystem* Dir = UDLWorldDirectorSubsystem::Get(this);
	const bool bS = Spec.Tier == EDLBreachTier::S || Spec.Tier == EDLBreachTier::SS;
	const int32 Party = FMath::Clamp(Players.Num(), 1, 4);
	// Time from the Breach opening to its Heart dying, on the active clock (pauses while the server is empty).
	const int64 Seconds = Dir ? int64(FMath::Max(0.0, Dir->GetActiveTime() - Spec.OpenedAt)) : 0;
	const FName FastestStat(*FString::Printf(TEXT("FastestBreachS_P%d"), Party));

	for (APawn* P : Players)
	{
		UDLHeroStatsComponent* S = UDLHeroStatsComponent::FindFor(P);
		if (!S) { continue; }
		S->AddStat(EvBreaches, 1);
		if (bS)
		{
			S->AddStat(EvBreachesS, 1);
			if (Seconds > 0 && Players.Num() <= 4) { S->MinStat(FastestStat, Seconds); }
		}
	}
}

void UDLSocialWorldSubsystem::HandleRaidEnded(const FDLRaidSpec& Raid)
{
	if (Raid.Phase != EDLRaidPhase::Victory) { return; }
	const UDLWorldDirectorSubsystem* Dir = UDLWorldDirectorSubsystem::Get(this);
	const ADLTown* Town = Dir ? Dir->FindTown(Raid.TownId) : nullptr;
	if (!Dir || !Town) { return; }
	for (const TWeakObjectPtr<APawn>& P : Dir->GetPlayerPawns())
	{
		if (!P.IsValid() || !Town->IsInside(P->GetActorLocation())) { continue; }
		if (UDLHeroStatsComponent* S = UDLHeroStatsComponent::FindFor(P.Get()))
		{
			S->AddStat(EvTownDef, 1);
			if (Raid.Tier == EDLBreachTier::SS) { S->AddStat(EvSSHeld, 1); }
		}
	}
}
