#include "Quests/DLQuestEvents.h"
#include "Codex/DLCodexComponent.h"
#include "Engine/Engine.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestSettings.h"
#include "Quests/DLQuestHooks.h"
#include "Online/DLPartyComponent.h"
#include "AI/DLEnemyBrainComponent.h"
#include "Quests/DLQuestRulesSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "RedUltimates/DLRedUltimateRuntime.h"   // boss_ultimates

namespace
{
	FVector HeroLocation(const APlayerState* PS)
	{
		const APawn* Pawn = PS ? PS->GetPawn() : nullptr;
		return Pawn ? Pawn->GetActorLocation() : FVector(FLT_MAX);
	}
}

APlayerState* UDLQuestEvents::ResolveHero(AActor* Actor)
{
	for (int32 Guard = 0; Actor && Guard < 4; ++Guard)
	{
		if (APlayerState* PS = Cast<APlayerState>(Actor)) return PS;
		if (const APawn* Pawn = Cast<APawn>(Actor)) { if (Pawn->GetPlayerState()) return Pawn->GetPlayerState(); }
		if (const AController* C = Cast<AController>(Actor)) { if (C->PlayerState) return C->PlayerState; }
		Actor = Actor->GetInstigator() ? Cast<AActor>(Actor->GetInstigator()) : Actor->GetOwner();
	}
	return nullptr;
}

void UDLQuestEvents::Fanout(APlayerState* Hero, const FDLQuestEvent& Event, bool bGroup, const FVector* Origin)
{
	if (!Hero || !Hero->HasAuthority()) return;
	if (UDLQuestComponent* Self = UDLQuestComponent::FindFor(Hero))
	{
		Self->ApplyEvent(Event, EDLCreditRelation::Self);
	}
	if (!bGroup) return;

	UDLPartyComponent* Parties = UDLPartyComponent::Get(Hero);
	if (!Parties) return;
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	const FVector At = Origin ? *Origin : HeroLocation(Hero);
	const float PartyRangeSq = FMath::Square(S->PartyCreditRange_m * 100.f);
	const float AllyRangeSq = FMath::Square(S->AllianceCreditRange_m * 100.f);

	for (APlayerState* Member : Parties->GetGroupMembers(Hero, /*bWholeAlliance*/ true))
	{
		if (!Member || Member == Hero) continue;
		const bool bSameParty = Parties->AreInSameParty(Hero, Member);
		const float DistSq = FVector::DistSquared(At, HeroLocation(Member));
		if (DistSq > (bSameParty ? PartyRangeSq : AllyRangeSq)) continue;
		if (UDLQuestComponent* Q = UDLQuestComponent::FindFor(Member))
		{
			Q->ApplyEvent(Event, bSameParty ? EDLCreditRelation::Party : EDLCreditRelation::Alliance);
		}
	}
}

void UDLQuestEvents::ReportEvent(APlayerState* Hero, FName Type, FName Target, int32 Count, FName Location)
{
	FDLQuestEvent E;
	E.Types = { Type };
	E.Targets = { Target, FName(TEXT("Any")) };
	E.Count = Count;
	E.Location = Location;
	Fanout(Hero, E, false, nullptr);
}

void UDLQuestEvents::ReportGroupEvent(APlayerState* Hero, FName Type, FName Target, int32 Count, FName Location)
{
	FDLQuestEvent E;
	E.Types = { Type };
	E.Targets = { Target, FName(TEXT("Any")) };
	E.Count = Count;
	E.Location = Location;
	Fanout(Hero, E, true, nullptr);
}

void UDLQuestEvents::ReportAreaEvent(const UObject* WorldContext, FVector Origin, float Radius_m, FName Type, FName Target, int32 Count)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	if (!GS || !GS->HasAuthority()) return;
	FDLQuestEvent E;
	E.Types = { Type };
	E.Targets = { Target, FName(TEXT("Any")) };
	E.Count = Count;
	const float RSq = FMath::Square(Radius_m * 100.f);
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (PS && FVector::DistSquared(Origin, HeroLocation(PS)) <= RSq)
		{
			if (UDLQuestComponent* Q = UDLQuestComponent::FindFor(PS)) Q->ApplyEvent(E, EDLCreditRelation::Self);
		}
	}
}

void UDLQuestEvents::GetKillTargets(const FDLQuestKillInfo& Kill, TArray<FName>& Out)
{
	if (!Kill.EnemyId.IsNone()) Out.Add(Kill.EnemyId);
	// HF1: "Hearthmere Stands" asks for Boss_BreachWarlord: the Warden or Paragon leading the town raid.
	if (Kill.EnemyId.ToString().StartsWith(TEXT("Warden_")) || Kill.EnemyId.ToString().StartsWith(TEXT("Paragon_")))
	{
		Out.Add(FName(TEXT("Boss_BreachWarlord")));
	}
	if (!Kill.NamedId.IsNone())
	{
		Out.Add(Kill.NamedId);
		Out.Add(FName(TEXT("Elite_RandomNamed"))); // "Wanted" bounties: any named monster
	}
	if (!Kill.Family.IsEmpty())
	{
		Out.Add(FName(*Kill.Family));
		Out.Add(FName(*(TEXT("Family_") + Kill.Family)));
	}
	if (!Kill.RegionId.IsNone())
	{
		// "Family_Greenvale" in the quest tables = any enemy of that region's family.
		FString R = Kill.RegionId.ToString();
		R.RemoveFromStart(TEXT("R_"));
		Out.Add(FName(*(TEXT("Family_") + R)));
	}
	TArray<FGameplayTag> Tags;
	Kill.Tags.GetGameplayTagArray(Tags);
	for (const FGameplayTag& T : Tags)
	{
		Out.Add(T.GetTagName());
		// Leaf name too: "Enemy.Family.Wolf" -> "Wolf".
		FString Leaf = T.GetTagName().ToString();
		int32 Dot;
		if (Leaf.FindLastChar(TEXT('.'), Dot)) Out.Add(FName(*Leaf.RightChop(Dot + 1)));
	}
	Out.Add(FName(TEXT("Any")));
}

void UDLQuestEvents::ReportKill(APlayerState* Killer, const FDLQuestKillInfo& Kill)
{
	if (!Killer) return;
	// boss_ultimates: a red omen boss pays its bonus (loot, crystal, core) and gives omen holders in range their
	// DefeatBoss step when this scope ends, after the normal fan-out below. Does nothing for other enemies.
	FDLRedBossKillScope RedBossScope(Killer, Kill);
	FDLQuestEvent E;
	E.Types = { TEXT("Kill"), TEXT("KillTag"), TEXT("DefeatBoss") };
	GetKillTargets(Kill, E.Targets);
	E.Count = 1;
	// campaign_place (6 Dec): dungeon clear first, so the final boss kill clears the dungeon AND credits the
	// "DefeatBoss" step right after "ClearDungeon" (every dungeon quest has that order). Before, it took two kills.
	UDLQuestRulesSubsystem* QuestRules = UDLQuestRulesSubsystem::Get(Killer);
	if (QuestRules) { QuestRules->NotifyDungeonKill(Killer, Kill); }
	Fanout(Killer, E, true, Kill.Location.IsNearlyZero() ? nullptr : &Kill.Location);   // S4 #26: unset location -> hero location
	// Lore codex (R5 g8): report both ids; a kill also means the hero saw it (Named/Boss pages unlock on See).
	for (const FName CodexId : TArray<FName>{ Kill.NamedId, Kill.EnemyId == Kill.NamedId ? NAME_None : Kill.EnemyId })
	{
		if (!CodexId.IsNone())
		{
			UDLCodexComponent::Report(Killer, EDLCodexUnlock::See, CodexId.ToString());
			UDLCodexComponent::Report(Killer, EDLCodexUnlock::Kill, CodexId.ToString());
		}
	}
	// HF1: quest item drops (DT_QuestItemSources). After the fan-out, so a DefeatBoss step has moved on to its Collect step.
	FDLQuestItemHooks::OnKill(Killer, Kill);
	// R5: dungeon / raid clears, camp Break (chief + 80%), Chase and Avoid steps.
	if (QuestRules) { QuestRules->NotifyKill(Killer, Kill, /*bDungeonAlreadyNotified*/ true); }
}

void UDLQuestEvents::ReportEnemyKilled(const UDLEnemyBrainComponent* Brain, AActor* Killer)
{
	if (!Brain || !Brain->GetOwner() || !Brain->GetOwner()->HasAuthority()) return;
	APlayerState* Hero = ResolveHero(Killer);
	if (!Hero) return;

	const FDLEnemySpawnInit& Init = Brain->GetSpawnInit();
	FDLQuestKillInfo K;
	K.EnemyId = Init.EnemyId;
	K.NamedId = Init.NamedId;
	K.Family = Init.Family.IsEmpty() ? Brain->GetArchetype().Family : Init.Family;
	K.RegionId = Init.RegionId;
	K.Level = Init.Level;
	K.Location = Brain->GetOwner()->GetActorLocation();
	K.RankValue = static_cast<uint8>(Brain->GetRank());
	K.DisplayName = Init.DisplayName;
	ReportKill(Hero, K);
}
