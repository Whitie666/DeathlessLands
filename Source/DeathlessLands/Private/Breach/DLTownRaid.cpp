#include "Breach/DLTownRaid.h"

#include "Core/DLBalance.h"
#include "Breach/DLBreachSettings.h"
#include "Breach/DLBreachSpawn.h"
#include "Breach/DLTown.h"
#include "Breach/DLRaidNativeDriver.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "Breach/DLWorldEventsComponent.h"
#include "AI/DLEnemyBrainComponent.h"
#include "AI/DLEnemyBehaviour.h"
#include "Loot/DLLootSubsystem.h"
#include "Quests/DLQuestEvents.h"

#include "AbilitySystemComponent.h"
#include "Algo/BinarySearch.h"
#include "AbilitySystemGlobals.h"
#include "GameplayEffect.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "StateTree.h"

#define LOCTEXT_NAMESPACE "DLTownRaid"

DECLARE_CYCLE_STAT(TEXT("DL Town Raid Tick"), STAT_DLTownRaidTick, STATGROUP_Game);

namespace
{
	bool IsPlayerAlive(const APawn* P)
	{
		if (!IsValid(P)) { return false; }
		const FGameplayTag Dead = UDLBreachSettings::Get()->GetPlayerDeadTag();
		const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(P);
		return !(ASC && Dead.IsValid() && ASC->HasMatchingGameplayTag(Dead));
	}

	float SegDist2D(const FVector& P, const FVector& A, const FVector& B)
	{
		const FVector2D P2(P), A2(A), B2(B);
		const FVector2D AB = B2 - A2;
		const float L2 = AB.SizeSquared();
		const float T = L2 > KINDA_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(P2 - A2, AB) / L2, 0.f, 1.f) : 0.f;
		return FVector2D::Distance(P2, A2 + AB * T);
	}
}

// =====================================================================================================
// UDLRaidMemberComponent
// =====================================================================================================

UDLRaidMemberComponent::UDLRaidMemberComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(false);   // server bookkeeping only
}

// =====================================================================================================
// ADLTownRaid
// =====================================================================================================

ADLTownRaid::ADLTownRaid()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	bReplicates = false;
	SetCanBeDamaged(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ADLTownRaid::Begin(const FDLRaidSpec& InSpec, ADLTown* InTown, ADLRaidLane* InLane, bool bFromSave)
{
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	Spec = InSpec;
	Town = InTown;
	MainLane = InLane;
	Rand.Initialize(Spec.RaidId * 7919 + 17);
	LastActiveNow = D ? D->GetActiveTime() : 0.0;

	// Lanes into this town: the main lane gets most raiders, the others flank.
	WaveLanes.Reset();
	if (D && InTown)
	{
		for (const TWeakObjectPtr<ADLRaidLane>& W : D->GetLanes())
		{
			if (W.IsValid() && W->TownId == InTown->TownId) { WaveLanes.Add(W); }
		}
	}
	if (WaveLanes.IsEmpty() && InLane) { WaveLanes.Add(InLane); }

	// Theme: who raids, which Warden / Paragon leads it.
	if (const FDLBreachThemeRow* Theme = D ? D->GetThemeRow(Spec.ThemeId) : nullptr)
	{
		DLBreach::ParseThemeEnemies(Theme->Enemies, ThemeEnemies);
		TArray<FName> Bosses;
		DLBreach::ParseNameList(Spec.Tier == EDLBreachTier::SS ? Theme->ParagonBosses : Theme->Wardens, Bosses);
		if (Bosses.IsEmpty()) { DLBreach::ParseNameList(Theme->Wardens, Bosses); }
		if (!Bosses.IsEmpty()) { BossEnemyId = Bosses[Rand.RandHelper(Bosses.Num())]; }
	}
	if (ThemeEnemies.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("DL Raid %d: theme %s has no enemies, using the generic Breach raiders"), Spec.RaidId, *Spec.ThemeId.ToString());
		DLBreach::ParseThemeEnemies(TEXT("Mob_BreachRaider:Fodder;Mob_BreachCrawler:Fodder;Mob_BreachRaiderBrute:Brute;Elite_BreachWarlordLesser:Elite"), ThemeEnemies);
	}
	if (BossEnemyId.IsNone()) { BossEnemyId = TEXT("Elite_BreachWarlordLesser"); }
	RollBossAffixes();   // before any announcement, so the horn can name the boss

	// Breach modifiers follow the army out of the Breach.
	for (const FName& M : Spec.Modifiers)
	{
		if (const FDLBreachModifierRow* Row = D ? D->GetModifierRow(M) : nullptr)
		{
			if (TSubclassOf<UGameplayEffect> GE = Row->EnemyEffect.LoadSynchronous()) { ModifierEffects.Add(GE); }
		}
	}

	const FDLBreachTierRow* Tier = D ? D->GetTierRow(Spec.Tier) : nullptr;
	MarchDuration_s = FMath::Max(60.f, (Tier ? Tier->March_min : 30.f) * 60.f);
	MarkerId = D ? D->AllocateEventId() : Spec.RaidId;

	if (Spec.Phase == EDLRaidPhase::March)
	{
		BuildRoute();
		MarchClock = Spec.MarchProgress * MarchDuration_s;
		ScheduledDistance = MarchDistance = Spec.MarchProgress * RouteLength;
		SpawnMarch();
		if (!bFromSave)
		{
			if (UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this))
			{
				E->Announce(EDLWorldAnnouncement::MarchBegun, FText::Format(LOCTEXT("March", "{2} leads an SS army on {0}! It arrives in {1} minutes."),
					InTown ? InTown->DisplayName : FText::GetEmpty(), FText::AsNumber(FMath::RoundToInt(MarchDuration_s / 60.f)), Spec.BossDisplayName), Spec.Origin);
			}
		}
	}
	else if (Spec.Phase == EDLRaidPhase::Warning)
	{
		if (bFromSave && Spec.PhaseEndsAt > LastActiveNow)
		{
			if (InTown) { InTown->SetUnderAttack(true); }
		}
		else
		{
			EnterPhase(EDLRaidPhase::Warning);
		}
	}
	else if (Spec.Phase == EDLRaidPhase::Waves)
	{
		// Raiders are not saved: everything still alive goes back into the plan, plus one more wave.
		Spec.WaveIndex = FMath::Min(Spec.WaveIndex, FMath::Max(0, Spec.WavesTotal - 1));
		if (InTown) { InTown->SetUnderAttack(true); }
		EnterPhase(EDLRaidPhase::Waves);
	}
	UpdateMarker();
	SetActorTickEnabled(true);
}

void ADLTownRaid::StackBudget(float ExtraBudget)
{
	const float Add = ExtraBudget;   // the director already added the +25% stacking bonus
	Spec.BudgetTotal += Add;
	Spec.BudgetLeft += Add;
	if (Spec.Phase == EDLRaidPhase::Waves)
	{
		if (Spec.WaveIndex >= Spec.WavesTotal) { ++Spec.WavesTotal; }
		PlanWaves();
	}
	if (UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this))
	{
		E->Announce(EDLWorldAnnouncement::RaidHorn, LOCTEXT("Stack", "Another Breach spilled over. The raid grows stronger!"), Town.IsValid() ? Town->GetActorLocation() : GetActorLocation());
	}
	UpdateMarker();
}

void ADLTownRaid::AdminSkipPhase()
{
	switch (Spec.Phase)
	{
	case EDLRaidPhase::March:
		MarchClock = MarchDuration_s;
		ScheduledDistance = MarchDistance = RouteLength;
		if (APawn* L = MarchLeader.Get()) { L->SetActorLocation(DLBreachSpawn::ProjectToGround(GetWorld(), Route.Last(), 2000.f, 100.f)); }
		break;
	case EDLRaidPhase::Warning: Spec.PhaseEndsAt = 0.0; break;
	case EDLRaidPhase::Waves:   NextWaveAt = 0.0; break;
	default: break;
	}
}

// ---- Tick --------------------------------------------------------------------------------------------------

void ADLTownRaid::Tick(float DeltaSeconds)
{
	SCOPE_CYCLE_COUNTER(STAT_DLTownRaidTick);
	Super::Tick(DeltaSeconds);
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	if (!D || IsFinished()) { return; }
	if (!Town.IsValid()) { Finish(EDLRaidPhase::Defeat); return; }

	const double Now = D->GetActiveTime();
	const float Dt = static_cast<float>(FMath::Max(0.0, Now - LastActiveNow));
	LastActiveNow = Now;
	if (Dt <= 0.f) { return; }   // nobody online: everything waits

	// Raiders that vanished without dying (destroyed by something else) leave the budget.
	for (int32 i = Raiders.Num() - 1; i >= 0; --i)
	{
		if (!Raiders[i].Pawn.IsValid())
		{
			Spec.BudgetLeft = FMath::Max(0.f, Spec.BudgetLeft - Raiders[i].Cost);
			Raiders.RemoveAtSwap(i);
		}
	}

	switch (Spec.Phase)
	{
	case EDLRaidPhase::March:
		TickMarch(Now, Dt);
		break;
	case EDLRaidPhase::Warning:
		if (Now >= Spec.PhaseEndsAt) { EnterPhase(EDLRaidPhase::Waves); }
		break;
	case EDLRaidPhase::Waves:
		TickWaves(Now);
		break;
	default:
		break;
	}

	if (!IsFinished() && Now >= NextMarkerUpdate)
	{
		NextMarkerUpdate = Now + 2.0;
		UpdateMarker();
	}
}

void ADLTownRaid::EnterPhase(EDLRaidPhase NewPhase)
{
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	const double Now = D ? D->GetActiveTime() : 0.0;
	Spec.Phase = NewPhase;
	ADLTown* T = Town.Get();

	switch (NewPhase)
	{
	case EDLRaidPhase::Warning:
		Spec.PhaseEndsAt = Now + S->WarningSeconds;
		if (T) { T->SetUnderAttack(true); }
		if (UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this))
		{
			E->Announce(EDLWorldAnnouncement::RaidHorn, FText::Format(LOCTEXT("Horn", "The horn sounds! Raiders will reach {0} in {1} seconds."),
				T ? T->DisplayName : FText::GetEmpty(), FText::AsNumber(FMath::RoundToInt(S->WarningSeconds))), T ? T->GetActorLocation() : GetActorLocation());
		}
		break;
	case EDLRaidPhase::Waves:
		WavesStartedAt = Now;
		NextWaveAt = Now;
		AbandonedSince = -1.0;
		PlanWaves();
		break;
	default:
		break;
	}
	if (D) { D->RequestSave(); }
	UpdateMarker();
}

// ---- March -------------------------------------------------------------------------------------------------

void ADLTownRaid::BuildRoute()
{
	Route.Reset();
	RouteCum.Reset();
	const ADLTown* T = Town.Get();
	const FVector Gate = MainLane.IsValid() ? MainLane->GetGateLocation() : (T ? T->GetActorLocation() : Spec.Origin);
	TArray<FVector> LanePts;
	if (ADLRaidLane* L = MainLane.Get()) { L->Sample(3000.f, LanePts); }
	const FVector JoinAt = LanePts.Num() > 0 ? LanePts[0] : Gate;

	// Cross-country leg: straight line from the Breach to the far end of the lane, sampled every 50 m.
	// (A road-graph route can replace this later; the AI paths locally between samples.)
	const float Cross = FVector::Dist2D(Spec.Origin, JoinAt);
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Cross / 5000.f));
	for (int32 i = 0; i < Steps; ++i) { Route.Add(FMath::Lerp(Spec.Origin, JoinAt, static_cast<float>(i) / Steps)); }
	if (LanePts.Num() > 0) { Route.Append(LanePts); } else { Route.Add(Gate); }

	RouteCum.Add(0.f);
	for (int32 i = 1; i < Route.Num(); ++i) { RouteCum.Add(RouteCum.Last() + FVector::Dist2D(Route[i - 1], Route[i])); }
	RouteLength = FMath::Max(1.f, RouteCum.Last());
}

FVector ADLTownRaid::RoutePointAt(float Distance_cm, FVector* OutDir) const
{
	if (Route.Num() == 0) { return GetActorLocation(); }
	if (Route.Num() == 1) { return Route[0]; }
	Distance_cm = FMath::Clamp(Distance_cm, 0.f, RouteLength);
	int32 Hi = Algo::LowerBound(RouteCum, Distance_cm);
	Hi = FMath::Clamp(Hi, 1, Route.Num() - 1);
	const int32 Lo = Hi - 1;
	const float Seg = FMath::Max(1.f, RouteCum[Hi] - RouteCum[Lo]);
	const float A = FMath::Clamp((Distance_cm - RouteCum[Lo]) / Seg, 0.f, 1.f);
	if (OutDir) { *OutDir = (Route[Hi] - Route[Lo]).GetSafeNormal2D(); }
	return FMath::Lerp(Route[Lo], Route[Hi], A);
}

float ADLTownRaid::DistanceToRoute(const FVector& Location) const
{
	float Best = TNumericLimits<float>::Max();
	for (int32 i = 1; i < Route.Num(); ++i) { Best = FMath::Min(Best, SegDist2D(Location, Route[i - 1], Route[i])); }
	return Route.Num() == 1 ? FVector::Dist2D(Location, Route[0]) : Best;
}

void ADLTownRaid::SpawnMarch()
{
	const FVector Start = DLBreachSpawn::ProjectToGround(GetWorld(), RoutePointAt(MarchDistance), 2000.f, 0.f);
	bool bRetry = false;
	APawn* Leader = SpawnRaider(BossEnemyId, EDLRaidRole::Paragon, Start, true, bRetry);
	if (!Leader)
	{
		UE_LOG(LogTemp, Warning, TEXT("DL Raid %d: could not spawn the march boss %s, skipping straight to the town raid"), Spec.RaidId, *BossEnemyId.ToString());
		Spec.Phase = EDLRaidPhase::Warning;
		EnterPhase(EDLRaidPhase::Warning);
		return;
	}
	MarchLeader = Leader;
	if (UDLRaidMemberComponent* M = Leader->FindComponentByClass<UDLRaidMemberComponent>()) { M->bMarchLeader = true; }
	bBossSpawned = true;
	LeaderBestDistance = MarchDistance;
	LeaderStuckSince = -1.0;

	const float EscortPts = FMath::Min(Spec.BudgetLeft, Spec.BudgetTotal * UDLBreachSettings::Get()->EscortBudgetFrac);
	SpawnEscort(EscortPts);
}

void ADLTownRaid::SpawnEscort(float Points)
{
	// Escort: the theme's line troops, no elites (they come with the waves).
	TArray<FDLThemeEnemy> Pool = ThemeEnemies.FilterByPredicate([](const FDLThemeEnemy& E) { return E.Role != EDLRaidRole::Elite && E.Role != EDLRaidRole::Warden && E.Role != EDLRaidRole::Paragon; });
	if (Pool.IsEmpty()) { return; }
	int32 Index = 0;
	int32 Guard = 0;
	while (Points >= 1.f && Guard++ < 200)
	{
		const FDLThemeEnemy& Pick = Pool[Rand.RandHelper(Pool.Num())];
		const float Cost = DLBreach::RoleCost(Pick.Role);
		if (Cost > Points) { if (Cost <= 1.f) { break; } continue; }
		const FVector At = DLBreachSpawn::ProjectToGround(GetWorld(), GetEscortSlot(Index), 2000.f, 0.f);
		bool bRetry = false;
		if (APawn* P = SpawnRaider(Pick.EnemyId, Pick.Role, At, true, bRetry))
		{
			if (UDLRaidMemberComponent* M = P->FindComponentByClass<UDLRaidMemberComponent>())
			{
				M->bEscort = true;
				M->FormationIndex = Index;
			}
			++Index;
			Points -= Cost;
		}
		else if (!bRetry)
		{
			Points -= Cost;   // missing row: skip it
		}
		else
		{
			break;            // spawn budget used up: the rest walk with the waves instead
		}
	}
}

FVector ADLTownRaid::GetMarchGoal(const APawn* Leader) const
{
	// Walk up to where the schedule says the army should be, a little ahead so the path keeps flowing.
	return RoutePointAt(FMath::Max(ScheduledDistance, MarchDistance) + 1500.f);
}

FVector ADLTownRaid::GetEscortSlot(int32 FormationIndex) const
{
	const APawn* L = MarchLeader.Get();
	FVector Dir;
	const FVector Center = L ? L->GetActorLocation() : RoutePointAt(MarchDistance, &Dir);
	if (L) { Dir = L->GetActorForwardVector().GetSafeNormal2D(); }
	if (Dir.IsNearlyZero()) { Dir = FVector::ForwardVector; }
	// Ring after ring behind the boss: 8 per ring.
	const float Spacing = UDLBreachSettings::Get()->EscortSpacing_m * 100.f;
	const int32 Ring = FormationIndex / 8;
	const float Angle = FMath::DegreesToRadians(90.f + (FormationIndex % 8) * (180.f / 7.f));   // a half-circle behind
	const float Radius = Spacing * (1.5f + Ring);
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Dir);
	return Center + (Dir * FMath::Cos(Angle) + Right * FMath::Sin(Angle)) * Radius;
}

void ADLTownRaid::TickMarch(double Now, float Dt)
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	APawn* Leader = MarchLeader.Get();
	if (!Leader || DLBreachSpawn::IsPawnDead(Leader))
	{
		if (!Leader && !bBossSpawned) { SpawnMarch(); }
		else if (!Leader)
		{
			// The champion vanished without a death broadcast (fell below KillZ after a virtual move, destroyed by a
			// despawn or an admin): the army reaches the town without it, like a march whose boss could not spawn,
			// instead of staying in March forever and swallowing later overflow raids.
			UE_LOG(LogTemp, Warning, TEXT("DL Raid %d: march leader vanished without dying, skipping to the town raid"), Spec.RaidId);
			EnterPhase(EDLRaidPhase::Warning);
		}
		else if (Spec.Phase == EDLRaidPhase::March)
		{
			// Dead, but the brain never broadcast OnDied (HandleRaiderDied normally breaks the march first).
			Finish(EDLRaidPhase::Broken);
		}
		return;
	}

	const UDLEnemyBrainComponent* Brain = Leader->FindComponentByClass<UDLEnemyBrainComponent>();
	const bool bFighting = Brain && (Brain->GetAIState() == EDLEnemyAIState::Combat || Brain->GetAIState() == EDLEnemyAIState::Alert);
	if (!(bFighting && S->bPauseMarchInCombat)) { MarchClock += Dt; }
	ScheduledDistance = RouteLength * FMath::Clamp(static_cast<float>(MarchClock / MarchDuration_s), 0.f, 1.f);

	const bool bVirtual = D && D->DistanceToNearestPlayer(Leader->GetActorLocation()) > S->VirtualMarchBeyond_m * 100.f;
	if (bVirtual)
	{
		// Nobody watching: the army moves along the route on schedule (no pathfinding, the AI is dormant anyway).
		MarchDistance = ScheduledDistance;
		if (Now >= NextVirtualMove)
		{
			NextVirtualMove = Now + 1.0;
			FVector Dir;
			const FVector P = DLBreachSpawn::ProjectToGround(GetWorld(), RoutePointAt(MarchDistance, &Dir), 3000.f, 100.f);
			Leader->SetActorLocationAndRotation(P, Dir.Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
			for (const FLiveRaider& R : Raiders)
			{
				APawn* E = R.Pawn.Get();
				const UDLRaidMemberComponent* M = E ? E->FindComponentByClass<UDLRaidMemberComponent>() : nullptr;
				if (M && M->bEscort)
				{
					E->SetActorLocation(DLBreachSpawn::ProjectToGround(GetWorld(), GetEscortSlot(M->FormationIndex), 3000.f, 90.f), false, nullptr, ETeleportType::TeleportPhysics);
				}
			}
		}
		LeaderStuckSince = -1.0;
	}
	else
	{
		// Players nearby: the real AI walks (the StateTree's DL Raid Advance task). Track how far it got.
		float Best = TNumericLimits<float>::Max();
		float At = MarchDistance;
		const FVector Loc = Leader->GetActorLocation();
		const float From = FMath::Max(0.f, MarchDistance - 5000.f), To = FMath::Min(RouteLength, MarchDistance + 10000.f);
		for (float Dd = From; Dd <= To; Dd += 250.f)
		{
			const float Dist = FVector::Dist2D(Loc, RoutePointAt(Dd));
			if (Dist < Best) { Best = Dist; At = Dd; }
		}
		MarchDistance = FMath::Max(MarchDistance, At);

		// Stuck (river, cliff, broken nav): hop forward when nobody is right next to it.
		if (!bFighting && ScheduledDistance - MarchDistance > 3000.f)
		{
			if (MarchDistance > LeaderBestDistance + 200.f) { LeaderBestDistance = MarchDistance; LeaderStuckSince = Now; }
			else if (LeaderStuckSince < 0.0) { LeaderStuckSince = Now; }
			else if (Now - LeaderStuckSince > 20.0 && D && D->DistanceToNearestPlayer(Loc) > 4000.f)
			{
				MarchDistance = FMath::Min(RouteLength, MarchDistance + 2000.f);
				Leader->SetActorLocation(DLBreachSpawn::ProjectToGround(GetWorld(), RoutePointAt(MarchDistance), 3000.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
				LeaderStuckSince = Now;
				LeaderBestDistance = MarchDistance;
			}
		}
		else
		{
			LeaderStuckSince = -1.0;
		}
	}

	Spec.MarchProgress = FMath::Clamp(MarchDistance / RouteLength, 0.f, 1.f);

	// Arrived at the gate (or well past the schedule while still on the last stretch).
	const bool bAtGate = MarchDistance >= RouteLength - 1500.f;
	const bool bLate = MarchClock >= MarchDuration_s + 300.0;
	if (bAtGate || bLate)
	{
		if (bLate && !bAtGate)
		{
			Leader->SetActorLocation(DLBreachSpawn::ProjectToGround(GetWorld(), Route.Last(), 3000.f, 100.f), false, nullptr, ETeleportType::TeleportPhysics);
		}
		Spec.MarchProgress = 1.f;
		for (const FLiveRaider& R : Raiders)
		{
			if (UDLRaidMemberComponent* M = R.Pawn.IsValid() ? R.Pawn->FindComponentByClass<UDLRaidMemberComponent>() : nullptr) { M->Lane = MainLane; }
		}
		if (UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this))
		{
			E->Announce(EDLWorldAnnouncement::MarchArrived, FText::Format(LOCTEXT("Arrived", "The army has reached {0}!"), Town->DisplayName), Leader->GetActorLocation());
		}
		EnterPhase(EDLRaidPhase::Warning);
	}
}

// ---- Waves -------------------------------------------------------------------------------------------------

float ADLTownRaid::LiveCost() const
{
	float C = 0.f;
	for (const FLiveRaider& R : Raiders) { C += R.Cost; }
	return C;
}

float ADLTownRaid::QueuedCost() const
{
	float C = 0.f;
	for (const FQueuedRaider& Q : Queue) { C += DLBreach::RoleCost(Q.Role); }
	return C;
}

void ADLTownRaid::PlanWaves()
{
	// Everything not alive and not already queued is spread over the waves still to come, growing wave by wave.
	WavePlan.Reset();
	const int32 Left = FMath::Max(1, Spec.WavesTotal - Spec.WaveIndex);
	float Points = FMath::Max(0.f, Spec.BudgetLeft - LiveCost() - QueuedCost());
	const bool bBossInPlan = !bBossSpawned && !BossEnemyId.IsNone();
	const EDLRaidRole BossRole = Spec.Tier == EDLBreachTier::SS ? EDLRaidRole::Paragon : EDLRaidRole::Warden;
	if (bBossInPlan) { Points -= DLBreach::RoleCost(BossRole); }

	TMap<EDLRaidRole, TArray<FName>> ByRole;
	for (const FDLThemeEnemy& E : ThemeEnemies) { ByRole.FindOrAdd(E.Role).Add(E.EnemyId); }
	auto PickOf = [&](EDLRaidRole WantRole, EDLRaidRole& OutRole) -> FName
	{
		const EDLRaidRole Tries[] = { WantRole, EDLRaidRole::Fodder, EDLRaidRole::Ranged, EDLRaidRole::Brute };
		for (EDLRaidRole R : Tries)
		{
			if (const TArray<FName>* L = ByRole.Find(R); L && L->Num() > 0) { OutRole = R; return (*L)[Rand.RandHelper(L->Num())]; }
		}
		OutRole = ThemeEnemies[0].Role;
		return ThemeEnemies[0].EnemyId;
	};

	float WeightSum = 0.f;
	for (int32 i = 0; i < Left; ++i) { WeightSum += 1.f + 0.25f * i; }

	auto LaneFor = [&](int32 n) -> TWeakObjectPtr<ADLRaidLane>
	{
		// Half go down the main lane, the rest spread over the other gates.
		if (WaveLanes.IsEmpty()) { return MainLane; }
		if (MainLane.IsValid() && (n % 2 == 0)) { return MainLane; }
		return WaveLanes[Rand.RandHelper(WaveLanes.Num())];
	};

	for (int32 w = 0; w < Left; ++w)
	{
		TArray<FQueuedRaider>& Wave = WavePlan.AddDefaulted_GetRef();
		float P = (w == Left - 1) ? Points : FMath::FloorToFloat(Points * (1.f + 0.25f * w) / WeightSum);
		WeightSum -= 1.f + 0.25f * w;
		Points -= P;
		int32 n = 0;

		if (w == Left - 1 && bBossInPlan)
		{
			Wave.Add({ BossEnemyId, BossRole, MainLane.IsValid() ? MainLane : LaneFor(0) });
		}
		// Mix: elites ~1 per 60 points, brutes ~20%, ranged / casters ~30%, the rest fodder.
		const int32 Elites = FMath::FloorToInt(P / 60.f);
		for (int32 e = 0; e < Elites && P >= 10.f; ++e) { EDLRaidRole R; const FName Id = PickOf(EDLRaidRole::Elite, R); Wave.Add({ Id, R, LaneFor(n++) }); P -= DLBreach::RoleCost(R); }
		float Brute = P * 0.2f, Ranged = P * 0.3f;
		while (Brute >= 4.f) { EDLRaidRole R; const FName Id = PickOf(EDLRaidRole::Brute, R); Wave.Add({ Id, R, LaneFor(n++) }); Brute -= DLBreach::RoleCost(R); P -= DLBreach::RoleCost(R); }
		while (Ranged >= 2.f) { EDLRaidRole R; const FName Id = PickOf(Rand.FRand() < 0.5f ? EDLRaidRole::Ranged : EDLRaidRole::Caster, R); Wave.Add({ Id, R, LaneFor(n++) }); Ranged -= DLBreach::RoleCost(R); P -= DLBreach::RoleCost(R); }
		int32 Guard = 0;
		while (P >= 1.f && Guard++ < 500) { EDLRaidRole R; const FName Id = PickOf(EDLRaidRole::Fodder, R); Wave.Add({ Id, R, LaneFor(n++) }); P -= FMath::Max(1.f, DLBreach::RoleCost(R)); }
		Points += FMath::Max(0.f, P);   // leftovers roll into the next wave
	}
}

void ADLTownRaid::TickWaves(double Now)
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	ADLTown* T = Town.Get();

	// Release the next wave.
	const int32 Live = LiveCount();
	if (Spec.WaveIndex < Spec.WavesTotal)
	{
		if (Live == 0 && Queue.IsEmpty()) { NextWaveAt = FMath::Min(NextWaveAt, Now + S->WaveClearedNext_s); }
		if (Now >= NextWaveAt)
		{
			const int32 PlanIdx = WavePlan.Num() - (Spec.WavesTotal - Spec.WaveIndex);
			if (WavePlan.IsValidIndex(PlanIdx)) { Queue.Append(WavePlan[PlanIdx]); }
			++Spec.WaveIndex;
			NextWaveAt = Now + Rand.FRandRange(S->WaveIntervalMin_s, S->WaveIntervalMax_s);
			if (UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this))
			{
				const bool bLast = Spec.WaveIndex == Spec.WavesTotal;
				E->Announce(EDLWorldAnnouncement::WaveIncoming,
					bLast ? (Spec.BossDisplayName.IsEmpty() ? LOCTEXT("LastWave", "The final wave! Their champion leads it.")
					                                       : FText::Format(LOCTEXT("LastWaveNamed", "The final wave! {0} leads it."), Spec.BossDisplayName))
					      : FText::Format(LOCTEXT("Wave", "Wave {0} of {1} is coming!"), FText::AsNumber(Spec.WaveIndex), FText::AsNumber(Spec.WavesTotal)),
					T->GetActorLocation());
			}
			UpdateMarker();
		}
	}
	SpawnQueued();

	// Who is defending (cache recipients).
	bool bAnyone = false;
	if (const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this))
	{
		for (const TWeakObjectPtr<APawn>& W : D->GetPlayerPawns())
		{
			APawn* P = W.Get();
			if (IsPlayerAlive(P) && T->IsInside(P->GetActorLocation())) { Defenders.Add(P); bAnyone = true; }
		}
	}
	bAnyBuildingLost |= T->NumBuildingsRuined() > 0;

	// Outcomes.
	if (Spec.WaveIndex >= Spec.WavesTotal && Queue.IsEmpty() && LiveCount() == 0)
	{
		Finish(EDLRaidPhase::Victory);
		return;
	}
	if (T->AllBuildingsRuined())
	{
		Finish(EDLRaidPhase::Defeat);
		return;
	}
	if (!bAnyone && LiveCount() > 0)
	{
		if (AbandonedSince < 0.0) { AbandonedSince = Now; }
		else if (Now - AbandonedSince >= S->AbandonedSeconds) { Finish(EDLRaidPhase::Defeat); return; }
	}
	else
	{
		AbandonedSince = -1.0;
	}
	if (Now - WavesStartedAt >= S->MaxWavesPhase_s)
	{
		Finish(EDLRaidPhase::Defeat);
	}
}

void ADLTownRaid::SpawnQueued()
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	int32 Live = LiveCount();
	int32 Spawned = 0;
	while (Queue.Num() > 0 && Live < S->LiveRaiderCap && Spawned < 6)   // a few per tick: no hitch
	{
		const FQueuedRaider Q = Queue[0];
		ADLRaidLane* L = Q.Lane.Get();
		FVector Dir = FVector::ForwardVector;
		FVector At;
		if (L)
		{
			const FVector Gate = L->GetGateLocation();
			At = L->GetPointBeforeGate(S->WaveSpawnOutsideGate_m * 100.f);
			Dir = (Gate - At).GetSafeNormal2D();
		}
		else
		{
			const FVector C = Town->GetActorLocation();
			const float Ang = Rand.FRandRange(0.f, 2.f * PI);
			At = C + FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f) * (Town->TownRadius_m + S->WaveSpawnOutsideGate_m) * 100.f;
			Dir = (C - At).GetSafeNormal2D();
		}
		At += FVector(Rand.FRandRange(-800.f, 800.f), Rand.FRandRange(-800.f, 800.f), 0.f);
		bool bRetry = false;
		APawn* P = SpawnRaider(Q.EnemyId, Q.Role, At, false, bRetry);
		if (!P && bRetry) { break; }
		Queue.RemoveAt(0, 1, EAllowShrinking::No);
		if (P)
		{
			if (UDLRaidMemberComponent* M = P->FindComponentByClass<UDLRaidMemberComponent>()) { M->Lane = Q.Lane; }
			P->SetActorRotation(Dir.Rotation());
			++Live;
			++Spawned;
			if (Q.Role == EDLRaidRole::Warden || Q.Role == EDLRaidRole::Paragon) { bBossSpawned = true; }
		}
		else
		{
			Spec.BudgetLeft = FMath::Max(0.f, Spec.BudgetLeft - DLBreach::RoleCost(Q.Role));   // missing row
		}
	}
}

int32 ADLTownRaid::LiveCount() const
{
	int32 N = 0;
	for (const FLiveRaider& R : Raiders) { if (R.Pawn.IsValid() && !DLBreachSpawn::IsPawnDead(R.Pawn.Get())) { ++N; } }
	return N;
}

bool ADLTownRaid::AnyPlayerInTown() const
{
	const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	const ADLTown* T = Town.Get();
	if (!D || !T) { return false; }
	for (const TWeakObjectPtr<APawn>& W : D->GetPlayerPawns())
	{
		if (IsPlayerAlive(W.Get()) && T->IsInside(W->GetActorLocation())) { return true; }
	}
	return false;
}

// ---- Raiders -----------------------------------------------------------------------------------------------

void ADLTownRaid::RollBossAffixes()
{
	// One boss per raid: the S Warden of the last wave, or the SS Paragon that leads the march.
	BossAffixSeed = (int32)HashCombine(GetTypeHash(Spec.RaidId), GetTypeHash(Spec.SourceBreachId * 31 + 7));
	FDLBreachSpawnRequest Probe;
	Probe.EnemyId = BossEnemyId;
	if (const ADLTown* T = Town.Get()) { Probe.RegionId = T->RegionId; }
	const FDLBossAffixRoll Roll = Spec.bBossRolled
		? DLBreachSpawn::RestoreBoss(GetWorld(), Probe, TEXT("TownRaidBoss"), DLBreach::TierRowName(Spec.Tier), Spec.ThemeId, BossAffixSeed,
			Spec.BossPrefixId, Spec.BossSuffixId, Spec.BossGivenName)
		: DLBreachSpawn::RollBoss(GetWorld(), Probe, TEXT("TownRaidBoss"), DLBreach::TierRowName(Spec.Tier), Spec.ThemeId, BossAffixSeed);
	Spec.bBossRolled = true;
	Spec.BossPrefixId = Roll.PrefixId;
	Spec.BossSuffixId = Roll.SuffixId;
	Spec.BossGivenName = Roll.GivenName;
	Spec.BossDisplayName = Roll.DisplayName;   // the enemy's own name when the context is off
}

APawn* ADLTownRaid::SpawnRaider(FName EnemyId, EDLRaidRole RaidRole, const FVector& Where, bool bMarch, bool& bOutRetry)
{
	bOutRetry = false;
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	if (!DLBreachSpawn::RowExists(GetWorld(), EnemyId))
	{
		UE_LOG(LogTemp, Warning, TEXT("DL Raid %d: enemy %s is missing from DT_AllEnemies"), Spec.RaidId, *EnemyId.ToString());
		return nullptr;
	}
	const FDLBreachTierRow* Tier = D ? D->GetTierRow(Spec.Tier) : nullptr;

	FDLBreachSpawnRequest Req;
	Req.EnemyId = EnemyId;
	Req.Level = Spec.Level;
	Req.Location = Where;
	if (const ADLTown* T = Town.Get())
	{
		Req.Rotation = (T->GetActorLocation() - Where).GetSafeNormal2D().Rotation();
		Req.RegionId = T->RegionId;   // raiders use the town's region copy of shared ids
	}
	Req.AggroProfileOverride = bMarch ? S->MarcherAggroProfile : S->RaiderAggroProfile;
	Req.StateTreeOverride = DLEnemyBehaviour::LoadTreeIfExists(S->RaiderStateTree);   // enemy_ai_fix: no warning when absent
	Req.ExtraEffects = ModifierEffects;
	Req.IdleMode = EDLIdleMode::Guard;
	Req.LootTableOverride = TEXT("LS_BreachMob");
	if (RaidRole == EDLRaidRole::Warden || RaidRole == EDLRaidRole::Paragon)
	{
		Req.bIgnoreSpawnBudget = true;
		Req.bOverrideRank = true;
		Req.RankOverride = EDLEnemyRank::Boss;
		Req.StarsOverride = RaidRole == EDLRaidRole::Paragon ? 5 : 4;   // S-rank Warden = Champion, SS Paragon = Legend (balance 4 Dec)
		Req.Scale = RaidRole == EDLRaidRole::Paragon ? 2.f : 1.4f;
		Req.HPMult = RaidRole == EDLRaidRole::Paragon ? 80.f : 25.f;
		Req.LootTableOverride = Tier ? Tier->ChestLootSource : NAME_None;
		Req.bStreamingSource = bMarch;   // keep the road loaded around the marching boss on the server
		// Same roll as RollBossAffixes() (seeded from the raid id; saved ids win if the tables changed).
		DLBreachSpawn::RestoreBoss(GetWorld(), Req, TEXT("TownRaidBoss"), DLBreach::TierRowName(Spec.Tier), Spec.ThemeId, BossAffixSeed,
			Spec.BossPrefixId, Spec.BossSuffixId, Spec.BossGivenName);
	}
	else if (RaidRole == EDLRaidRole::Elite)
	{
		Req.bOverrideRank = true;
		Req.RankOverride = EDLEnemyRank::Elite;
		Req.StarsOverride = 2;
	}

	APawn* Pawn = DLBreachSpawn::SpawnEnemy(GetWorld(), Req, this);
	if (!Pawn)
	{
		bOutRetry = !Req.bIgnoreSpawnBudget;   // per-frame spawn budget
		return nullptr;
	}
	UDLRaidMemberComponent* M = NewObject<UDLRaidMemberComponent>(Pawn, TEXT("RaidMember"));
	M->RegisterComponent();
	M->Raid = this;
	M->Role = RaidRole;
	M->Cost = DLBreach::RoleCost(RaidRole);
	M->Lane = MainLane;
	if (!Req.StateTreeOverride) { UDLRaidNativeDriverComponent::AttachTo(Pawn); }   // g7 R5: no ST_Enemy_Raider asset: drive in C++
	Pawn->Tags.Add(TEXT("Raider"));
	if (bMarch && (RaidRole == EDLRaidRole::Warden || RaidRole == EDLRaidRole::Paragon))
	{
		Pawn->Tags.Add(TEXT("SSMarchBoss"));   // social stats: SSMarchesBroken (ACH_MarchBreaker)
	}
	if (UDLEnemyBrainComponent* Brain = Pawn->FindComponentByClass<UDLEnemyBrainComponent>())
	{
		Brain->OnDied.AddUniqueDynamic(this, &ThisClass::HandleRaiderDied);
	}
	Raiders.Add({ Pawn, M->Cost });
	return Pawn;
}

void ADLTownRaid::HandleRaiderDied(UDLEnemyBrainComponent* Brain, AActor* Killer)
{
	APawn* Pawn = Brain ? Cast<APawn>(Brain->GetOwner()) : nullptr;
	if (!Pawn) { return; }
	Brain->OnDied.RemoveDynamic(this, &ThisClass::HandleRaiderDied);
	const int32 Idx = Raiders.IndexOfByPredicate([Pawn](const FLiveRaider& R) { return R.Pawn.Get() == Pawn; });
	if (Idx != INDEX_NONE)
	{
		Spec.BudgetLeft = FMath::Max(0.f, Spec.BudgetLeft - Raiders[Idx].Cost);
		Raiders.RemoveAtSwap(Idx);
	}
	if (Pawn == MarchLeader.Get() && Spec.Phase == EDLRaidPhase::March)
	{
		Finish(EDLRaidPhase::Broken);
	}
}

void ADLTownRaid::ScatterSurvivors(float LifeSeconds)
{
	for (const FLiveRaider& R : Raiders)
	{
		if (APawn* P = R.Pawn.Get())
		{
			if (UDLRaidMemberComponent* M = P->FindComponentByClass<UDLRaidMemberComponent>()) { M->Raid = nullptr; }
			if (UDLEnemyBrainComponent* B = P->FindComponentByClass<UDLEnemyBrainComponent>()) { B->OnDied.RemoveDynamic(this, &ThisClass::HandleRaiderDied); }
			P->SetLifeSpan(LifeSeconds);
		}
	}
	Raiders.Reset();
	Queue.Reset();
}

// ---- Outcome -----------------------------------------------------------------------------------------------

void ADLTownRaid::Reward()
{
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	ADLTown* T = Town.Get();
	if (!D || !T) { return; }
	TArray<APawn*> Recipients;
	for (const TWeakObjectPtr<APawn>& W : Defenders) { if (W.IsValid()) { Recipients.Add(W.Get()); } }
	if (Recipients.IsEmpty())
	{
		for (const TWeakObjectPtr<APawn>& W : D->GetPlayerPawns()) { if (W.IsValid() && T->IsInside(W->GetActorLocation())) { Recipients.Add(W.Get()); } }
	}
	if (Recipients.IsEmpty()) { return; }

	// Defender's cache: a roll at the overflow tier plus the town defence reward table (doc).
	const FDLBreachTierRow* Tier = D->GetTierRow(Spec.Tier);
	if (UDLLootSubsystem* Loot = GetWorld()->GetSubsystem<UDLLootSubsystem>())
	{
		FDLLootContext Ctx;
		Ctx.Level = Spec.Level;
		Ctx.Region = T->RegionId;
		Ctx.NearbyPlayers = Recipients.Num();
		Ctx.MagicFind = Tier ? Tier->LootRarityBonus : 0.f;
		Ctx.LootSource = Tier ? Tier->ChestLootSource : FName(TEXT("LS_BreachBoss_S"));
		// Boss affixes: the raid boss's rolled prefix / suffix add their loot bonus to the cache (same seed = same roll).
		int32 AffixExtraRolls = 0;
		if (Spec.bBossRolled)
		{
			FDLBreachSpawnRequest AffixProbe;
			AffixProbe.EnemyId = BossEnemyId;
			AffixProbe.RegionId = T->RegionId;
			const FDLBossAffixRoll AffixRoll = DLBreachSpawn::RestoreBoss(GetWorld(), AffixProbe, TEXT("TownRaidBoss"), DLBreach::TierRowName(Spec.Tier),
				Spec.ThemeId, BossAffixSeed, Spec.BossPrefixId, Spec.BossSuffixId, Spec.BossGivenName);
			if (AffixRoll.bRolled)
			{
				Ctx.MagicFind += AffixRoll.LootRarityBonus;
				Ctx.GoldFind += FMath::Max(0.f, AffixRoll.GoldMult - 1.f);
				AffixExtraRolls = FMath::FloorToInt(AffixRoll.LootQuantityBonus);
				if (FMath::FRand() < AffixRoll.LootQuantityBonus - AffixExtraRolls) { ++AffixExtraRolls; }
			}
		}
		FDLLootResult Result = Loot->RollLoot(Ctx);
		for (int32 AffixRollIndex = 0; AffixRollIndex < FMath::Min(AffixExtraRolls, 5); ++AffixRollIndex)
		{
			const FDLLootResult AffixMore = Loot->RollLoot(Ctx);
			Result.Items.Append(AffixMore.Items);
			Result.Stacks.Append(AffixMore.Stacks);
			Result.Gold += AffixMore.Gold;
		}
		const FName Extra = UDLBreachSettings::Get()->DefenderCacheLootSource;
		if (!Extra.IsNone())
		{
			Ctx.LootSource = Extra;
			const FDLLootResult More = Loot->RollLoot(Ctx);
			Result.Items.Append(More.Items);
			Result.Stacks.Append(More.Stacks);
			Result.Gold += More.Gold;
		}
		D->BroadcastLoot(Result, T->GetActorLocation(), Recipients, TEXT("DefendersCache"));
	}
	const float XPUnits = Tier ? Tier->ClearXPLevelFrac : 30.f;   // flat units now (S 30, SS 60)
	DLBalance::GrantFlatXPToPawns(Recipients, Spec.Level, XPUnits);
	D->OnXPReward.Broadcast(Recipients, Spec.Level, XPUnits, TEXT("RaidVictory"));
}

void ADLTownRaid::Finish(EDLRaidPhase Result)
{
	if (IsFinished()) { return; }
	UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this);
	ADLTown* T = Town.Get();
	const FVector TownLoc = T ? T->GetActorLocation() : GetActorLocation();
	Spec.Phase = Result;

	switch (Result)
	{
	case EDLRaidPhase::Victory:
		if (T) { T->SetUnderAttack(false); T->GrantMorale(); }
		Reward();
		if (T) { UDLQuestEvents::ReportAreaEvent(this, TownLoc, T->TownRadius_m, TEXT("Defend"), T->TownId); }
		if (E) { E->Announce(EDLWorldAnnouncement::RaidVictory, FText::Format(LOCTEXT("Victory", "{0} stands! The raid is broken. Vendors offer a defenders' discount."), T ? T->DisplayName : FText::GetEmpty()), TownLoc); }
		break;
	case EDLRaidPhase::Broken:
	{
		const FVector Where = MarchLeader.IsValid() ? MarchLeader->GetActorLocation() : RoutePointAt(MarchDistance);
		ScatterSurvivors(90.f);   // the army scatters without its champion (guess)
		if (T) { UDLQuestEvents::ReportAreaEvent(this, Where, 150.f, TEXT("Defend"), T->TownId); }
		if (E)
		{
			E->Announce(EDLWorldAnnouncement::MarchBroken, Spec.BossDisplayName.IsEmpty()
				? LOCTEXT("Broken", "The march is broken! Its champion has fallen on the road.")
				: FText::Format(LOCTEXT("BrokenNamed", "The march is broken! {0} has fallen on the road."), Spec.BossDisplayName), Where);
		}
		break;
	}
	case EDLRaidPhase::Defeat:
	default:
		ScatterSurvivors(60.f);   // raiders leave the ruins
		if (T) { T->WipeTown(); }
		if (E) { E->Announce(EDLWorldAnnouncement::RaidDefeat, FText::Format(LOCTEXT("Defeat", "{0} has fallen. Its people are gone until the town is rebuilt."), T ? T->DisplayName : FText::GetEmpty()), TownLoc); }
		break;
	}

	if (E) { E->RemoveMarker(MarkerId); }
	if (D) { D->NotifyRaidEnded(this); D->RequestSave(); }
	SetActorTickEnabled(false);
	SetLifeSpan(2.f);
}

void ADLTownRaid::UpdateMarker()
{
	UDLWorldEventsComponent* E = UDLWorldEventsComponent::GetWorldEvents(this);
	const UDLWorldDirectorSubsystem* D = UDLWorldDirectorSubsystem::Get(this);
	if (!E || IsFinished()) { return; }
	const ADLTown* T = Town.Get();
	const double Now = D ? D->GetActiveTime() : 0.0;

	FDLWorldEventMarker M;
	M.Id = MarkerId;
	M.Tier = Spec.Tier;
	M.Level = Spec.Level;
	M.Modifiers = Spec.Modifiers;
	M.BudgetLeft = Spec.BudgetLeft;
	M.BudgetTotal = Spec.BudgetTotal;
	M.Phase = static_cast<uint8>(Spec.Phase);
	if (Spec.Phase == EDLRaidPhase::March)
	{
		M.Kind = EDLWorldEventKind::RaidMarch;
		M.Location = MarchLeader.IsValid() ? MarchLeader->GetActorLocation() : RoutePointAt(MarchDistance);
		M.Progress = Spec.MarchProgress;
		M.RemainingSeconds = static_cast<float>(FMath::Max(0.0, MarchDuration_s - MarchClock));
		M.Label = FText::Format(LOCTEXT("MarchLabel", "SS army marching on {0}"), T ? T->DisplayName : FText::GetEmpty());
	}
	else
	{
		M.Kind = EDLWorldEventKind::TownRaid;
		M.Location = T ? T->GetActorLocation() : GetActorLocation();
		M.Progress = Spec.WavesTotal > 0 ? static_cast<float>(Spec.WaveIndex) / Spec.WavesTotal : 0.f;
		M.RemainingSeconds = Spec.Phase == EDLRaidPhase::Warning ? static_cast<float>(FMath::Max(0.0, Spec.PhaseEndsAt - Now)) : 0.f;
		M.Label = FText::Format(LOCTEXT("RaidLabel", "{0} under attack"), T ? T->DisplayName : FText::GetEmpty());
	}
	M.RegionId = D ? D->GetRegionAt(M.Location) : NAME_None;
	E->UpsertMarker(M);
}

void ADLTownRaid::EndPlay(const EEndPlayReason::Type Reason)
{
	// Level unload / PIE end: raiders are not saved (the spec is), so let them go with the raid.
	for (const FLiveRaider& R : Raiders)
	{
		if (UDLEnemyBrainComponent* B = R.Pawn.IsValid() ? R.Pawn->FindComponentByClass<UDLEnemyBrainComponent>() : nullptr)
		{
			B->OnDied.RemoveDynamic(this, &ThisClass::HandleRaiderDied);
		}
	}
	Super::EndPlay(Reason);
}

// ---- Structures --------------------------------------------------------------------------------------------

UDLRaidTargetComponent* ADLTownRaid::PickStructure(const APawn* Raider) const
{
	const ADLTown* T = Town.Get();
	if (!T || !Raider) { return nullptr; }
	const FVector Loc = Raider->GetActorLocation();
	UDLRaidTargetComponent* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();
	for (const TWeakObjectPtr<UDLRaidTargetComponent>& W : T->GetTargets())
	{
		UDLRaidTargetComponent* C = W.Get();
		if (!C || C->IsRuined() || !C->GetOwner()) { continue; }
		float Score = FVector::Dist2D(Loc, C->GetOwner()->GetActorLocation()) / FMath::Max(0.1f, C->Priority);
		if (!C->IsBuilding() && Score < 1500.f) { Score *= 0.5f; }   // a defence right in front of it: smash it first
		if (Score < BestScore) { BestScore = Score; Best = C; }
	}
	return Best;
}

float ADLTownRaid::GetStructureDamagePerSec(const UDLRaidMemberComponent* Member) const
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	if (!Member) { return 0.f; }
	if (Member->Role == EDLRaidRole::Warden || Member->Role == EDLRaidRole::Paragon) { return S->BossStructureDamagePerSec; }
	return FMath::Max(1.f, Member->Cost) * S->StructureDamagePerCostPerSec;
}

FVector ADLTownRaid::GetGateFor(const UDLRaidMemberComponent* Member) const
{
	if (Member && Member->Lane.IsValid()) { return Member->Lane->GetGateLocation(); }
	if (MainLane.IsValid()) { return MainLane->GetGateLocation(); }
	return Town.IsValid() ? Town->GetActorLocation() : GetActorLocation();
}

#undef LOCTEXT_NAMESPACE
