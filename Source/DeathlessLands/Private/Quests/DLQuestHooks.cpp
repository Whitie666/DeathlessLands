#include "Quests/DLQuestHooks.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLQuestHeroInterface.h"
#include "Quests/DLQuestSettings.h"
#include "Quests/DLQuestSystemTypes.h"
#include "Online/DLPartyComponent.h"
#include "AI/DLEnemySpawner.h"
#include "WorldSpawn/DLWorldSpawnSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLQuestHooks, Log, All);

namespace DLQuestHooksPrivate
{
	const FName NAME_HookCollect(TEXT("Collect"));
	const FName NAME_SrcKill(TEXT("Kill"));
	const FName NAME_SrcKillRank(TEXT("KillRank"));
	const FName NAME_SrcPickup(TEXT("Pickup"));
	const FName NAME_SrcGive(TEXT("Give"));
	const FName NAME_HookSurvive(TEXT("Survive"));
	// campaign_place (6 Dec): the same step-spawn credit also counts for "Defend <target>" steps (Rekindle Q_Y44,
	// festival lanterns, the Stonecutter). Only town raids reported Defend before, so those steps could never finish.
	const FName NAME_HookDefend(TEXT("Defend"));
	const TArray<const FDLQuestItemSourceRow*> GNoSources;
	const TArray<const FDLQuestStepSpawnRow*> GNoStepSpawns;

	template <typename RowT>
	UDataTable* LoadHookTable(const TSoftObjectPtr<UDataTable>& Soft, const TCHAR* What)
	{
		if (Soft.IsNull())
		{
			UE_LOG(LogDLQuestHooks, Warning, TEXT("Quest settings: table %s is not set (Project Settings > Game > DeathlessLands Quests)."), What);
			return nullptr;
		}
		UDataTable* T = Soft.LoadSynchronous();
		if (!T)
		{
			UE_LOG(LogDLQuestHooks, Error, TEXT("Quest settings: table %s failed to load."), What);
			return nullptr;
		}
		if (T->GetRowStruct() != RowT::StaticStruct())
		{
			UE_LOG(LogDLQuestHooks, Error, TEXT("%s uses row struct %s, expected %s."), *T->GetName(), *GetNameSafe(T->GetRowStruct()), *RowT::StaticStruct()->GetName());
			return nullptr;
		}
		return T;
	}

	FVector HookHeroLocation(const APlayerState* PS)
	{
		const APawn* Pawn = PS ? PS->GetPawn() : nullptr;
		return Pawn ? Pawn->GetActorLocation() : FVector(FLT_MAX);
	}

	/** The objective when the hero's current step of Row.QuestId is 'Collect Row.ItemId', else null. */
	const FQuestObjective* CurrentCollect(const UDLQuestComponent* Q, const FDLQuestItemSourceRow& Row)
	{
		const UDLQuestDatabase* D = Q ? UDLQuestDatabase::Get(Q) : nullptr;
		const FDLQuestProgress* P = D ? Q->FindProgress(Row.QuestId) : nullptr;
		if (!P || P->State != EDLQuestState::Active) return nullptr;
		const FQuestObjective* O = D->FindObjective(Row.QuestId, P->Step);
		return (O && O->Type == NAME_HookCollect && O->Target == Row.ItemId) ? O : nullptr;
	}

	/** Grants up to Amount, never past the step's Count. Returns how many were given. */
	int32 GrantUpTo(UDLQuestComponent* Q, const FQuestObjective& O, const FDLQuestItemSourceRow& Row, int32 Amount)
	{
		UObject* Hero = IDLQuestHeroInterface::FindImplementer(Q->GetPlayerState());
		if (!Hero || Amount <= 0) return 0;
		const int32 Have = IDLQuestHeroInterface::Execute_CountItem(Hero, Row.ItemId);
		const int32 Give = FMath::Min(Amount, O.Count - Have);
		if (Give <= 0) return 0;
		IDLQuestHeroInterface::Execute_GrantItemById(Hero, Row.ItemId, Give, Row.QuestId);
		UE_LOG(LogDLQuestHooks, Verbose, TEXT("%s: +%d %s for %s (%s %s)"), *GetNameSafe(Q->GetPlayerState()), Give,
			*Row.ItemId.ToString(), *Row.QuestId.ToString(), *Row.SourceType.ToString(), *Row.SourceId);
		Q->RecheckObjectives();   // the Collect step completes now instead of on the next exploration tick
		return Give;
	}

	int32 RollPerKill(const FString& PerKill)
	{
		FString A, B;
		if (PerKill.Split(TEXT("-"), &A, &B))
		{
			const int32 Lo = FMath::Max(1, FCString::Atoi(*A));
			return FMath::RandRange(Lo, FMath::Max(Lo, FCString::Atoi(*B)));
		}
		return FMath::Max(1, FCString::Atoi(*PerKill));
	}

	/** KillRank tokens: Elite (Elite_* or any named), Boss (Boss_*, RB_*), BreachBoss (Warden_*, Paragon_*), Named, or an id prefix. */
	bool MatchesRank(const FString& Token, const FDLQuestKillInfo& K)
	{
		const FString E = K.EnemyId.ToString();
		if (Token.Equals(TEXT("Elite"), ESearchCase::IgnoreCase)) return E.StartsWith(TEXT("Elite_")) || !K.NamedId.IsNone();
		if (Token.Equals(TEXT("Boss"), ESearchCase::IgnoreCase)) return E.StartsWith(TEXT("Boss_")) || E.StartsWith(TEXT("RB_"));
		if (Token.Equals(TEXT("BreachBoss"), ESearchCase::IgnoreCase)) return E.StartsWith(TEXT("Warden_")) || E.StartsWith(TEXT("Paragon_"));
		if (Token.Equals(TEXT("Named"), ESearchCase::IgnoreCase)) return !K.NamedId.IsNone();
		return !Token.IsEmpty() && E.StartsWith(Token + TEXT("_"));
	}

	bool KillMatches(const FDLQuestItemSourceRow& Row, const FDLQuestKillInfo& K)
	{
		if (Row.MinLevel > 0 && K.Level < Row.MinLevel) return false;
		if (Row.SourceType == NAME_SrcKill)
		{
			const FName Id(*Row.SourceId.TrimStartAndEnd());
			return !Id.IsNone() && (Id == K.EnemyId || Id == K.NamedId);
		}
		if (Row.SourceType == NAME_SrcKillRank)
		{
			TArray<FString> Tokens;
			Row.SourceId.ParseIntoArray(Tokens, TEXT("|"), true);
			for (FString& T : Tokens)
			{
				if (MatchesRank(T.TrimStartAndEnd(), K)) return true;
			}
		}
		return false;
	}
}

using namespace DLQuestHooksPrivate;

// =============================================================================================
// UDLQuestHookData
// =============================================================================================

UDLQuestHookData* UDLQuestHookData::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UDLQuestHookData>() : nullptr;
}

void UDLQuestHookData::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	const UDLQuestSettings* S = UDLQuestSettings::Get();

	if (UDataTable* T = LoadHookTable<FDLQuestItemSourceRow>(S->QuestItemSources, TEXT("QuestItemSources")))
	{
		KeepAlive.Add(T);
		T->ForeachRow<FDLQuestItemSourceRow>(TEXT("DLQuestHooks"), [&](const FName&, const FDLQuestItemSourceRow& Row)
		{
			if (Row.QuestId.IsNone() || Row.ItemId.IsNone()) return;
			SourcesByQuest.FindOrAdd(Row.QuestId).Add(&Row);
			if (Row.SourceType == NAME_SrcPickup)
			{
				const FName Point(*Row.SourceId.TrimStartAndEnd());
				if (!Point.IsNone()) PickupByPoint.Add(Point, &Row);
			}
		});
	}
	if (UDataTable* T = LoadHookTable<FDLQuestStepSpawnRow>(S->QuestStepSpawns, TEXT("QuestStepSpawns")))
	{
		KeepAlive.Add(T);
		T->ForeachRow<FDLQuestStepSpawnRow>(TEXT("DLQuestHooks"), [&](const FName&, const FDLQuestStepSpawnRow& Row)
		{
			// HF2: rows without a spawn are allowed when they credit by time or distance (lie still in the coffin).
			const bool bTimed = !Row.ReportTarget.IsNone() && (Row.SurviveSeconds > 0.f || Row.EscapeRadius_m > 0.f);
			if (!Row.QuestId.IsNone() && (!Row.SpawnId.IsNone() || bTimed) && Row.Step > 0) SpawnsByQuest.FindOrAdd(Row.QuestId).Add(&Row);
		});
	}
	UE_LOG(LogDLQuestHooks, Log, TEXT("Quest hooks: item sources for %d quests (%d pickup points), step spawns for %d quests."),
		SourcesByQuest.Num(), PickupByPoint.Num(), SpawnsByQuest.Num());
}

void UDLQuestHookData::Deinitialize()
{
	SourcesByQuest.Reset();
	PickupByPoint.Reset();
	SpawnsByQuest.Reset();
	KeepAlive.Reset();
	Super::Deinitialize();
}

const TArray<const FDLQuestItemSourceRow*>& UDLQuestHookData::GetItemSources(FName QuestId) const
{
	const TArray<const FDLQuestItemSourceRow*>* L = SourcesByQuest.Find(QuestId);
	return L ? *L : GNoSources;
}

const FDLQuestItemSourceRow* UDLQuestHookData::FindPickup(FName PointId) const
{
	const FDLQuestItemSourceRow* const* R = PickupByPoint.Find(PointId);
	return R ? *R : nullptr;
}

const TArray<const FDLQuestStepSpawnRow*>& UDLQuestHookData::GetStepSpawns(FName QuestId) const
{
	const TArray<const FDLQuestStepSpawnRow*>* L = SpawnsByQuest.Find(QuestId);
	return L ? *L : GNoStepSpawns;
}

// =============================================================================================
// FDLQuestItemHooks
// =============================================================================================

void FDLQuestItemHooks::OnKill(APlayerState* Killer, const FDLQuestKillInfo& Kill)
{
	if (!Killer || !Killer->HasAuthority()) return;
	const UDLQuestHookData* Data = UDLQuestHookData::Get(Killer);
	if (!Data) return;

	// The killer and party members in credit range (quest items are personal: one roll per hero on the step).
	TArray<APlayerState*> Heroes = { Killer };
	if (UDLPartyComponent* Parties = UDLPartyComponent::Get(Killer))
	{
		const float RangeSq = FMath::Square(UDLQuestSettings::Get()->PartyCreditRange_m * 100.f);
		for (APlayerState* M : Parties->GetGroupMembers(Killer, /*bWholeAlliance*/ false))
		{
			if (M && M != Killer && Parties->AreInSameParty(Killer, M) && FVector::DistSquared(Kill.Location, HookHeroLocation(M)) <= RangeSq)
			{
				Heroes.Add(M);
			}
		}
	}

	for (APlayerState* PS : Heroes)
	{
		UDLQuestComponent* Q = UDLQuestComponent::FindFor(PS);
		if (!Q) continue;
		for (const FDLQuestProgress& P : Q->GetActiveQuests())   // a copy: granting can advance and remove quests
		{
			for (const FDLQuestItemSourceRow* Row : Data->GetItemSources(P.QuestId))
			{
				if (!Row || !KillMatches(*Row, Kill)) continue;
				const FQuestObjective* O = CurrentCollect(Q, *Row);
				if (!O) continue;
				if (Row->Chance < 1.f && FMath::FRand() >= Row->Chance) continue;
				GrantUpTo(Q, *O, *Row, RollPerKill(Row->PerKill));
			}
		}
	}
}

void FDLQuestItemHooks::OnInteract(APlayerState* Hero, FName PointId)
{
	if (!Hero || !Hero->HasAuthority() || PointId.IsNone()) return;
	const UDLQuestHookData* Data = UDLQuestHookData::Get(Hero);
	const FDLQuestItemSourceRow* Row = Data ? Data->FindPickup(PointId) : nullptr;
	UDLQuestComponent* Q = Row ? UDLQuestComponent::FindFor(Hero) : nullptr;
	const FQuestObjective* O = Q ? CurrentCollect(Q, *Row) : nullptr;
	// One point per item: it hands over everything the step still needs (5 journals, 8 kites).
	if (O) GrantUpTo(Q, *O, *Row, O->Count);
}

void FDLQuestItemHooks::OnTalk(UDLQuestComponent* Q, FName NPCId)
{
	if (!Q || !Q->GetOwner() || !Q->GetOwner()->HasAuthority() || NPCId.IsNone()) return;
	const UDLQuestHookData* Data = UDLQuestHookData::Get(Q);
	if (!Data) return;
	for (const FDLQuestProgress& P : Q->GetActiveQuests())
	{
		for (const FDLQuestItemSourceRow* Row : Data->GetItemSources(P.QuestId))
		{
			if (!Row || Row->SourceType != NAME_SrcGive || FName(*Row->SourceId.TrimStartAndEnd()) != NPCId) continue;
			if (const FQuestObjective* O = CurrentCollect(Q, *Row)) GrantUpTo(Q, *O, *Row, O->Count);
		}
	}
}

bool FDLQuestItemHooks::IsPickupForCurrentStep(const UDLQuestComponent* Q, FName PointId)
{
	const UDLQuestHookData* Data = Q ? UDLQuestHookData::Get(Q) : nullptr;
	const FDLQuestItemSourceRow* Row = Data ? Data->FindPickup(PointId) : nullptr;
	return Row && CurrentCollect(Q, *Row) != nullptr;
}

bool FDLQuestItemHooks::IsPickupPoint(const UObject* WorldContext, FName PointId)
{
	const UDLQuestHookData* Data = UDLQuestHookData::Get(WorldContext);
	return Data && Data->FindPickup(PointId) != nullptr;
}

// =============================================================================================
// UDLQuestStepSpawnSubsystem
// =============================================================================================

UDLQuestStepSpawnSubsystem* UDLQuestStepSpawnSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UDLQuestStepSpawnSubsystem>() : nullptr;
}

bool UDLQuestStepSpawnSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UDLQuestStepSpawnSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client) return;
	InWorld.GetTimerManager().SetTimer(ReconcileTimer, FTimerDelegate::CreateUObject(this, &UDLQuestStepSpawnSubsystem::Reconcile),
		ReconcileInterval_s, /*bLoop*/ true);
}

void UDLQuestStepSpawnSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReconcileTimer);
	}
	for (TPair<FName, FActive>& A : Active)
	{
		if (ADLEnemySpawner* Sp = A.Value.Spawner.Get()) Sp->OnEnemyKilled.RemoveDynamic(this, &UDLQuestStepSpawnSubsystem::HandleSpawnerKill);
	}
	Active.Reset();
	Super::Deinitialize();
}

void UDLQuestStepSpawnSubsystem::Reconcile()
{
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client) return;
	const UDLQuestHookData* Data = UDLQuestHookData::Get(this);
	const AGameStateBase* GS = World->GetGameState();
	UDLWorldSpawnSubsystem* WS = UDLWorldSpawnSubsystem::Get(this);
	if (!Data || !GS) return;
	const double Now = World->GetTimeSeconds();

	// What the heroes on the server need right now: SpawnId -> Survive target.
	TMap<FName, FName> Wanted;
	TArray<TPair<APlayerState*, const FDLQuestStepSpawnRow*>> TimedRows;
	for (APlayerState* PS : GS->PlayerArray)
	{
		const UDLQuestComponent* Q = UDLQuestComponent::FindFor(PS);
		if (!Q) continue;
		for (const FDLQuestProgress& P : Q->GetActiveQuests())
		{
			if (P.State != EDLQuestState::Active) continue;
			for (const FDLQuestStepSpawnRow* Row : Data->GetStepSpawns(P.QuestId))
			{
				if (!Row || Row->Step - 1 != P.Step) continue;
				if (!Row->SpawnId.IsNone()) Wanted.FindOrAdd(Row->SpawnId) = Row->ReportTarget;
				if (Row->SurviveSeconds > 0.f || Row->EscapeRadius_m > 0.f) TimedRows.Emplace(PS, Row);
			}
		}
	}

	const bool bSpawnsReady = WS && WS->IsStartupComplete();
	for (const TPair<FName, FName>& W : Wanted)
	{
		FActive* A = Active.Find(W.Key);
		if (A)
		{
			A->UnwantedSince = -1.0;
			A->ReportTarget = W.Value;
			const bool bWaveDue = A->NextWaveAt >= 0.0 && Now >= A->NextWaveAt;
			if (bWaveDue && bSpawnsReady)
			{
				// Next wave of a one-off Event group: remove the spent spawner and spawn the row again.
				A->NextWaveAt = -1.0;
				WS->DespawnEventById(W.Key);
				A->Spawner.Reset();
				A->bSpawnedByUs = WS->SpawnEventById(W.Key) || A->bSpawnedByUs;
			}
			else if (A->Spawner.IsValid() || A->NextWaveAt >= 0.0)
			{
				continue;
			}
		}
		if (!bSpawnsReady) continue;
		if (!A)
		{
			A = &Active.Add(W.Key);
			A->ReportTarget = W.Value;
			A->bSpawnedByUs = WS->SpawnEventById(W.Key);   // false for an always-on row or one spawned by someone else
			UE_LOG(LogDLQuestHooks, Log, TEXT("Quest step spawn %s %s."), *W.Key.ToString(), A->bSpawnedByUs ? TEXT("spawned") : TEXT("watched"));
		}
		else if (!A->bSpawnedByUs)
		{
			A->bSpawnedByUs = WS->SpawnEventById(W.Key);   // its point streamed in late, or it was despawned by hand
		}
		if (ADLEnemySpawner* Sp = WS->FindSpawnerForRow(W.Key))
		{
			A->Spawner = Sp;
			Sp->OnEnemyKilled.AddUniqueDynamic(this, &UDLQuestStepSpawnSubsystem::HandleSpawnerKill);
		}
	}

	for (TMap<FName, FActive>::TIterator It = Active.CreateIterator(); It; ++It)
	{
		if (Wanted.Contains(It.Key())) continue;
		FActive& A = It.Value();
		if (A.UnwantedSince < 0.0)
		{
			A.UnwantedSince = Now;
			continue;
		}
		if (Now - A.UnwantedSince < DespawnGrace_s) continue;
		if (ADLEnemySpawner* Sp = A.Spawner.Get()) Sp->OnEnemyKilled.RemoveDynamic(this, &UDLQuestStepSpawnSubsystem::HandleSpawnerKill);
		if (A.bSpawnedByUs && WS) WS->DespawnEventById(It.Key());
		UE_LOG(LogDLQuestHooks, Log, TEXT("Quest step spawn %s released."), *It.Key().ToString());
		It.RemoveCurrent();
	}

	// HF2: timed / stand-still / escape credit (runs after the spawns, so a fresh spawner can be the anchor).
	TSet<FString> SeenTimers;
	for (const TPair<APlayerState*, const FDLQuestStepSpawnRow*>& T : TimedRows)
	{
		TickHeroTimers(T.Key, *T.Value, T.Value->Step - 1, Now, SeenTimers);
	}
	for (TMap<FString, FHeroTimer>::TIterator It = HeroTimers.CreateIterator(); It; ++It)
	{
		if (!SeenTimers.Contains(It.Key())) It.RemoveCurrent();   // step done, quest dropped or hero gone
	}
}

void UDLQuestStepSpawnSubsystem::TickHeroTimers(APlayerState* PS, const FDLQuestStepSpawnRow& Row, int32 Step, double Now, TSet<FString>& Seen)
{
	const APawn* Pawn = PS ? PS->GetPawn() : nullptr;
	const FString Key = FString::Printf(TEXT("%u#%s#%d"), PS ? PS->GetUniqueID() : 0u, *Row.QuestId.ToString(), Step);
	if (!Pawn) return;   // dead, downed into spectate or loading: the timer starts again when the hero is back
	Seen.Add(Key);
	const FVector Pos = Pawn->GetActorLocation();

	FHeroTimer* T = HeroTimers.Find(Key);
	if (!T)
	{
		T = &HeroTimers.Add(Key);
		T->Start = Now;
		T->Anchor = Pos;
		if (const FActive* A = Row.SpawnId.IsNone() ? nullptr : Active.Find(Row.SpawnId))
		{
			if (const ADLEnemySpawner* Sp = A->Spawner.Get()) T->Anchor = Sp->GetActorLocation();
		}
		T->LastPos = Pos;
	}
	if (T->bReported) return;

	bool bCredit = false;
	if (Row.EscapeRadius_m > 0.f && FVector::Dist2D(Pos, T->Anchor) > Row.EscapeRadius_m * 100.f)
	{
		bCredit = true;   // got away (to the boat)
	}
	if (Row.SurviveSeconds > 0.f)
	{
		const bool bMoved = FVector::Dist(Pos, T->LastPos) > 75.f;
		const bool bOutside = Row.Radius_m > 0.f && FVector::Dist2D(Pos, T->Anchor) > Row.Radius_m * 100.f;
		if ((Row.bStayStill && bMoved) || bOutside)
		{
			T->Start = Now;   // moved in the coffin, or left the fight: count again from now
		}
		else if (Now - T->Start >= Row.SurviveSeconds)
		{
			bCredit = true;
		}
	}
	T->LastPos = Pos;
	if (bCredit)
	{
		T->bReported = true;
		UDLQuestEvents::ReportEvent(PS, NAME_HookSurvive, Row.ReportTarget);
		UDLQuestEvents::ReportEvent(PS, NAME_HookDefend, Row.ReportTarget);
		UE_LOG(LogDLQuestHooks, Verbose, TEXT("%s: Survive %s (%s)"), *GetNameSafe(PS), *Row.ReportTarget.ToString(), *Row.QuestId.ToString());
	}
}

void UDLQuestStepSpawnSubsystem::HandleSpawnerKill(ADLEnemySpawner* Spawner, APawn* Enemy, const FDLEnemySpawnInit& Info, AActor* Killer)
{
	if (!Spawner) return;
	for (TPair<FName, FActive>& A : Active)
	{
		if (A.Value.Spawner.Get() != Spawner) continue;
		if (Spawner->GetPackLeader()) return;   // members still standing: the wave is not cleared yet
		if (!A.Value.ReportTarget.IsNone())
		{
			// Everyone near the fight survived this wave (group objective, no party needed).
			const float Radius_m = FMath::Max(Spawner->Radius_m + 60.f, UDLQuestSettings::Get()->PartyCreditRange_m);
			UDLQuestEvents::ReportAreaEvent(this, Spawner->GetActorLocation(), Radius_m, NAME_HookSurvive, A.Value.ReportTarget, 1);
			UDLQuestEvents::ReportAreaEvent(this, Spawner->GetActorLocation(), Radius_m, NAME_HookDefend, A.Value.ReportTarget, 1);
		}
		if (A.Value.bSpawnedByUs && GetWorld())
		{
			A.Value.NextWaveAt = GetWorld()->GetTimeSeconds() + NextWaveDelay_s;   // only spawned again while still wanted
		}
		return;
	}
}
