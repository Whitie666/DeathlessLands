#include "AI/DLEnemyDirectorSubsystem.h"

#include "AI/DLEnemyAISettings.h"
#include "AI/DLEnemyBrainComponent.h"
#include "AI/DLEnemyAIController.h"
#include "AI/DLEnemyBehaviour.h"
#include "Characters/DLEnemyCharacter.h"
#include "World/WorldTypes.h"   // FWorldRegionsRow, FNightModifiersRow
#include "World/SATypes.h"      // FSA_EnemiesRow
#include "WorldSpawn/DLWorldSpawnSettings.h"   // RegionIdByCode (GV -> R_Greenvale)
#include "Misc/PackageName.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "EngineUtils.h"

DECLARE_CYCLE_STAT(TEXT("DL Enemy Director"), STAT_DLEnemyDirector, STATGROUP_Game);

UDLEnemyDirectorSubsystem* UDLEnemyDirectorSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UDLEnemyDirectorSubsystem>() : nullptr;
}

bool UDLEnemyDirectorSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void UDLEnemyDirectorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TraceDelegate.BindUObject(this, &ThisClass::OnLOSTraceDone);
	LoadTables();
}

void UDLEnemyDirectorSubsystem::Deinitialize()
{
	TraceDelegate.Unbind();
	PendingTraces.Reset();
	Brains.Reset();
	Grid.Reset();
	Tokens.Reset();
	Players.Reset();
	Super::Deinitialize();
}

TStatId UDLEnemyDirectorSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLEnemyDirectorSubsystem, STATGROUP_Tickables);
}

void UDLEnemyDirectorSubsystem::LoadTables()
{
	const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
	EnemiesTable = S->EnemiesTable.LoadSynchronous();
	AggroTable = S->AggroProfilesTable.LoadSynchronous();
	ArchetypeTable = S->ArchetypesTable.LoadSynchronous();
	AbilityTable = S->AbilitiesTable.LoadSynchronous();
	PrefixesTable = S->PrefixesTable.LoadSynchronous();
	NightTable = S->NightModifiersTable.LoadSynchronous();

	// Each region's own enemies table sits next to the composite (import_tables_v2.py: /Game/Data/Enemies/DT_<CODE>_Enemies).
	RegionEnemiesTables.Reset();
	if (EnemiesTable)
	{
		const FString Folder = FPackageName::GetLongPackagePath(EnemiesTable->GetPackage()->GetName());
		for (const TPair<FName, FName>& It : UDLWorldSpawnSettings::Get()->RegionIdByCode)
		{
			const FString Name = FString::Printf(TEXT("DT_%s_Enemies"), *It.Key.ToString());
			const FString Path = FString::Printf(TEXT("%s/%s.%s"), *Folder, *Name, *Name);
			if (UDataTable* T = LoadObject<UDataTable>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				RegionEnemiesTables.Add(It.Key, T);     // spawn code (GV)
				RegionEnemiesTables.Add(It.Value, T);   // DT_WorldRegions row (R_Greenvale)
			}
		}
		UE_LOG(LogTemp, Log, TEXT("DLEnemyDirector: %d region enemy tables found next to %s"), RegionEnemiesTables.Num() / 2, *EnemiesTable->GetName());
	}

	RegionToNightRule.Reset();
	if (UDataTable* Regions = S->RegionsTable.LoadSynchronous())
	{
		Regions->ForeachRow<FWorldRegionsRow>(TEXT("DLEnemyDirector"), [this](const FName& Key, const FWorldRegionsRow& Row)
		{
			RegionToNightRule.Add(Key, Row.NightRule);
		});
	}
}

UDataTable* UDLEnemyDirectorSubsystem::GetRegionEnemiesTable(FName RegionId) const
{
	const TObjectPtr<UDataTable>* Found = RegionId.IsNone() ? nullptr : RegionEnemiesTables.Find(RegionId);
	return Found ? Found->Get() : nullptr;
}

const FSA_EnemiesRow* UDLEnemyDirectorSubsystem::FindEnemyRow(FName EnemyId, FName RegionId) const
{
	if (const UDataTable* Regional = GetRegionEnemiesTable(RegionId))
	{
		if (const FSA_EnemiesRow* Row = Regional->FindRow<FSA_EnemiesRow>(EnemyId, TEXT("DLEnemyDirector"), false))
		{
			return Row;
		}
	}
	return EnemiesTable ? EnemiesTable->FindRow<FSA_EnemiesRow>(EnemyId, TEXT("DLEnemyDirector"), false) : nullptr;
}

const FDLEnemyAggroProfileRow* UDLEnemyDirectorSubsystem::FindAggroProfile(FName Name) const
{
	return AggroTable ? AggroTable->FindRow<FDLEnemyAggroProfileRow>(Name, TEXT(""), false) : nullptr;
}

const FDLEnemyArchetypeRow* UDLEnemyDirectorSubsystem::FindArchetype(FName EnemyId) const
{
	return ArchetypeTable ? ArchetypeTable->FindRow<FDLEnemyArchetypeRow>(EnemyId, TEXT(""), false) : nullptr;
}

const FDLEnemyAbilityRow* UDLEnemyDirectorSubsystem::FindAbility(FName AbilityId) const
{
	return AbilityTable ? AbilityTable->FindRow<FDLEnemyAbilityRow>(AbilityId, TEXT(""), false) : nullptr;
}

const FNightModifiersRow* UDLEnemyDirectorSubsystem::GetNightRuleForRegion(FName RegionId) const
{
	const FName* Rule = RegionToNightRule.Find(RegionId);
	return (Rule && NightTable) ? NightTable->FindRow<FNightModifiersRow>(*Rule, TEXT(""), false) : nullptr;
}

// ---------------------------------------------------------------------------------------------

void UDLEnemyDirectorSubsystem::RegisterBrain(UDLEnemyBrainComponent* Brain)
{
	Brains.AddUnique(Brain);
}

void UDLEnemyDirectorSubsystem::UnregisterBrain(UDLEnemyBrainComponent* Brain)
{
	Brains.RemoveSingleSwap(Brain);
	ReleaseAttackToken(Brain);
}

FIntPoint UDLEnemyDirectorSubsystem::CellOf(const FVector& Loc) const
{
	return FIntPoint(FMath::FloorToInt(Loc.X / CellSize_cm), FMath::FloorToInt(Loc.Y / CellSize_cm));
}

float UDLEnemyDirectorSubsystem::DistanceToNearestPlayerSq(const FVector& Loc) const
{
	float Best = TNumericLimits<float>::Max();
	for (const TWeakObjectPtr<APawn>& P : Players)
	{
		if (const APawn* Pawn = P.Get())
		{
			Best = FMath::Min(Best, static_cast<float>(FVector::DistSquared(Loc, Pawn->GetActorLocation())));
		}
	}
	return Best;
}

bool UDLEnemyDirectorSubsystem::ConsumeSpawnBudget()
{
	const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
	if (SpawnsThisFrame >= S->SpawnsPerFrame)
	{
		return false;
	}
	// Live cap (global and per hero). Brains = every registered enemy, corpses included until they are destroyed.
	int32 Cap = S->MaxLiveEnemies > 0 ? S->MaxLiveEnemies : MAX_int32;
	if (S->MaxLiveEnemiesPerPlayer > 0)
	{
		Cap = FMath::Min(Cap, S->MaxLiveEnemiesPerPlayer * FMath::Max(1, Players.Num()));
	}
	if (Brains.Num() >= Cap)
	{
		if (!bLoggedSpawnCap)
		{
			bLoggedSpawnCap = true;
			UE_LOG(LogTemp, Warning, TEXT("DLEnemyDirector: live enemy cap reached (%d enemies, cap %d for %d players); spawners wait."),
				Brains.Num(), Cap, Players.Num());
		}
		return false;
	}
	bLoggedSpawnCap = false;
	++SpawnsThisFrame;
	return true;
}

// ---------------------------------------------------------------------------------------------
// Tick
// ---------------------------------------------------------------------------------------------

void UDLEnemyDirectorSubsystem::Tick(float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_DLEnemyDirector);
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	TracesThisFrame = 0;
	SpawnsThisFrame = 0;

	if (Now >= NextPlayerRefresh)
	{
		RefreshPlayers();
		NextPlayerRefresh = Now + 0.5;
	}
	if (Now >= NextDormancyPass)
	{
		UpdateDormancyAndGrid();
		NextDormancyPass = Now + 1.0;
	}
	RunPerception(Now);
	if (Now >= NextCombatPass)
	{
		RunCombat(Now);
		NextCombatPass = Now + UDLEnemyAISettings::Get()->CombatUpdateInterval_s;
	}
}

void UDLEnemyDirectorSubsystem::RefreshPlayers()
{
	Players.Reset();
	const FGameplayTag DeadTag = UDLEnemyAISettings::Get()->GetDeadTag();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APawn* Pawn = It->IsValid() ? (*It)->GetPawn() : nullptr;
		if (!Pawn)
		{
			continue;
		}
		if (DeadTag.IsValid())
		{
			const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
			if (ASC && ASC->HasMatchingGameplayTag(DeadTag))
			{
				continue;
			}
		}
		Players.Add(Pawn);
	}
}

void UDLEnemyDirectorSubsystem::UpdateDormancyAndGrid()
{
	const float WakeSq = FMath::Square(UDLEnemyAISettings::Get()->WakeRadius_m * 100.f);
	Grid.Reset();
	AwakeCount = 0;
	for (int32 i = Brains.Num() - 1; i >= 0; --i)
	{
		UDLEnemyBrainComponent* Brain = Brains[i];
		if (!IsValid(Brain) || !Brain->GetOwner())
		{
			Brains.RemoveAtSwap(i);
			continue;
		}
		const FVector Loc = Brain->GetOwner()->GetActorLocation();
		Brain->SetDormant(DistanceToNearestPlayerSq(Loc) > WakeSq);
		if (!Brain->IsDormant())
		{
			Grid.FindOrAdd(CellOf(Loc)).Add(Brain);
			++AwakeCount;
		}
	}
}

void UDLEnemyDirectorSubsystem::RunPerception(double Now)
{
	const int32 Num = Brains.Num();
	if (Num == 0 || Players.IsEmpty())
	{
		return;
	}
	const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
	int32 Checked = 0;
	for (int32 Step = 0; Step < Num && Checked < S->PerceptionChecksPerFrame && TracesThisFrame < S->TracesPerFrame; ++Step)
	{
		PerceptionCursor = (PerceptionCursor + 1) % Num;
		UDLEnemyBrainComponent* Brain = Brains[PerceptionCursor];
		if (!IsValid(Brain) || Brain->GetAIState() != EDLEnemyAIState::Idle || Now < Brain->GetNextPerceptionTime())
		{
			continue;
		}
		++Checked;
		Brain->SetNextPerceptionTime(Now + S->PerceptionInterval_s + FMath::FRandRange(0.0, 0.05));   // jitter spreads the load

		for (const TWeakObjectPtr<APawn>& P : Players)
		{
			APawn* Player = P.Get();
			if (Player && Brain->WantsLOSTo(Player, Player->GetActorLocation()))
			{
				StartLOSTrace(Brain, Player, Player, EDLAggroReason::Sight, -1);
				break;
			}
		}
	}
}

void UDLEnemyDirectorSubsystem::RunCombat(double Now)
{
	for (int32 i = Brains.Num() - 1; i >= 0; --i)
	{
		UDLEnemyBrainComponent* Brain = Brains[i];
		if (!IsValid(Brain))
		{
			continue;
		}
		Brain->ProcessQueuedAssist(Now);
		const EDLEnemyAIState State = Brain->GetAIState();
		if (State == EDLEnemyAIState::Combat || State == EDLEnemyAIState::Alert)
		{
			Brain->CombatUpdate(Now);
		}
		else if (State == EDLEnemyAIState::Evading)
		{
			Brain->CheckEvadeWatchdog(Now);   // enemy_ai_fix: never stuck immune
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Async line of sight
// ---------------------------------------------------------------------------------------------

void UDLEnemyDirectorSubsystem::StartLOSTrace(UDLEnemyBrainComponent* Brain, AActor* LookAt, AActor* Target, EDLAggroReason Reason, int32 Hops)
{
	APawn* Pawn = Brain ? Brain->GetPawn() : nullptr;
	if (!Pawn || !LookAt)
	{
		return;
	}
	++TracesThisFrame;

	const uint32 Id = NextTraceId++;
	if (NextTraceId == 0) { NextTraceId = 1; }
	PendingTraces.Add(Id, { Brain, Target, LookAt, Reason, Hops });

	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLEnemyLOS), false);
	Params.AddIgnoredActor(Pawn);
	Params.AddIgnoredActor(LookAt);
	FCollisionObjectQueryParams ObjParams;
	for (const TEnumAsByte<ECollisionChannel>& Channel : UDLEnemyAISettings::Get()->SightBlockingObjectTypes)
	{
		ObjParams.AddObjectTypesToQuery(Channel);
	}
	const FVector Start = Pawn->GetPawnViewLocation();
	const FVector End = LookAt->GetActorLocation() + FVector(0, 0, 50.f);
	GetWorld()->AsyncLineTraceByObjectType(EAsyncTraceType::Single, Start, End, ObjParams, Params, &TraceDelegate, Id);
}

void UDLEnemyDirectorSubsystem::OnLOSTraceDone(const FTraceHandle& Handle, FTraceDatum& Datum)
{
	FPendingTrace P;
	if (!PendingTraces.RemoveAndCopyValue(Datum.UserData, P))
	{
		return;
	}
	const bool bBlocked = Datum.OutHits.ContainsByPredicate([](const FHitResult& H) { return H.bBlockingHit; });
	UDLEnemyBrainComponent* Brain = P.Brain.Get();
	AActor* Target = P.Target.Get();
	if (bBlocked || !Brain || !Target)
	{
		return;
	}
	if (P.Reason == EDLAggroReason::Assist)
	{
		if (Brain->CanAnswerAssist())
		{
			Brain->QueueAssist(Target, P.Hops, GetWorld()->GetTimeSeconds() + Brain->GetProfile().AssistDelay_s);
		}
	}
	else
	{
		Brain->OnSightConfirmed(Target, P.Reason);
	}
}

// ---------------------------------------------------------------------------------------------
// Assist and alarm
// ---------------------------------------------------------------------------------------------

void UDLEnemyDirectorSubsystem::GatherNearby(const FVector& Loc, float Radius_m, TArray<UDLEnemyBrainComponent*>& Out) const
{
	const float RadiusCm = Radius_m * 100.f;
	const FIntPoint Min = CellOf(Loc - FVector(RadiusCm, RadiusCm, 0));
	const FIntPoint Max = CellOf(Loc + FVector(RadiusCm, RadiusCm, 0));
	const float RadiusSq = RadiusCm * RadiusCm;
	for (int32 X = Min.X; X <= Max.X; ++X)
	{
		for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
		{
			if (const TArray<TWeakObjectPtr<UDLEnemyBrainComponent>>* Cell = Grid.Find(FIntPoint(X, Y)))
			{
				for (const TWeakObjectPtr<UDLEnemyBrainComponent>& W : *Cell)
				{
					UDLEnemyBrainComponent* B = W.Get();
					if (B && B->GetOwner() && FVector::DistSquared(B->GetOwner()->GetActorLocation(), Loc) <= RadiusSq)
					{
						Out.Add(B);
					}
				}
			}
		}
	}
}

void UDLEnemyDirectorSubsystem::BroadcastAssist(UDLEnemyBrainComponent* Caller, AActor* Target, int32 HopsLeft)
{
	if (!Caller || !Target || HopsLeft < 0)
	{
		return;
	}
	static constexpr float MaxAssistSearch_m = 30.f;   // biggest AssistRadius_m in the table
	const FVector CallerLoc = Caller->GetOwner()->GetActorLocation();
	TArray<UDLEnemyBrainComponent*, TInlineAllocator<16>> Nearby;
	{
		TArray<UDLEnemyBrainComponent*> Tmp;
		GatherNearby(CallerLoc, MaxAssistSearch_m, Tmp);
		Nearby.Append(Tmp);
	}
	const double Now = GetWorld()->GetTimeSeconds();
	const int32 MaxTraces = UDLEnemyAISettings::Get()->TracesPerFrame;
	for (UDLEnemyBrainComponent* Ally : Nearby)
	{
		// Allies = same assist group (family), or members of the same spawner (poacher + his hounds).
		const bool bSameSpawner = Ally->GetSpawner() && Ally->GetSpawner() == Caller->GetSpawner();
		if (Ally == Caller || !Ally->CanAnswerAssist() || (!bSameSpawner && Ally->GetAssistGroup() != Caller->GetAssistGroup()))
		{
			continue;
		}
		// enemy_ai_fix (Whitie's rule): within AssistRadius and it has to SEE the ally fighting: the ally in its vision cone
		// (360 vision sees all round, CloseSense counts). The player may be outside that cone. Pack mates from the same
		// spawner skip the cone. Facing away now: the next assist pulse (1.5 s) checks again, so a turning guard joins.
		const FDLEnemyAggroProfileRow& P = Ally->GetProfile();
		if (!DLEnemyBehaviour::AssistCanSee(P, Ally->GetOwner()->GetActorLocation(), Ally->GetOwner()->GetActorForwardVector(), CallerLoc,
			bSameSpawner, UDLEnemyAISettings::Get()->bAssistNeedsCone))
		{
			continue;
		}
		if (P.AssistNeedsLOS)
		{
			if (TracesThisFrame < MaxTraces)   // over budget: the next assist pulse tries again
			{
				StartLOSTrace(Ally, Caller->GetOwner(), Target, EDLAggroReason::Assist, HopsLeft);
			}
		}
		else
		{
			Ally->QueueAssist(Target, HopsLeft, Now + P.AssistDelay_s);
		}
	}
}

void UDLEnemyDirectorSubsystem::RaiseAlarm(UDLEnemyBrainComponent* Caller, AActor* Target, float Radius_m)
{
	TArray<UDLEnemyBrainComponent*> Nearby;
	GatherNearby(Caller->GetOwner()->GetActorLocation(), Radius_m, Nearby);
	for (UDLEnemyBrainComponent* Ally : Nearby)
	{
		if (Ally != Caller && Ally->GetDisposition() != EDLEnemyDisposition::Passive && Ally->GetAIState() == EDLEnemyAIState::Idle)
		{
			Ally->Engage(Target, EDLAggroReason::Alarm, 0);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Attack tokens
// ---------------------------------------------------------------------------------------------

bool UDLEnemyDirectorSubsystem::RequestAttackToken(UDLEnemyBrainComponent* Brain, AActor* Target, bool bRanged)
{
	if (!Brain || !Target)
	{
		return false;
	}
	FTokenSet& Set = Tokens.FindOrAdd(Target);
	TArray<TWeakObjectPtr<UDLEnemyBrainComponent>>& List = bRanged ? Set.Ranged : Set.Melee;
	List.RemoveAll([Target](const TWeakObjectPtr<UDLEnemyBrainComponent>& W)
	{
		const UDLEnemyBrainComponent* B = W.Get();
		return !B || B->GetCurrentTarget() != Target || B->GetAIState() != EDLEnemyAIState::Combat;
	});
	if (List.Contains(Brain))
	{
		return true;
	}
	const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
	if (List.Num() >= (bRanged ? S->RangedTokensPerTarget : S->MeleeTokensPerTarget))
	{
		return false;
	}
	ReleaseAttackToken(Brain);   // one token per brain
	Tokens.FindOrAdd(Target);    // (re-find: Release may have compacted the map)
	FTokenSet& SetAgain = Tokens.FindChecked(Target);
	(bRanged ? SetAgain.Ranged : SetAgain.Melee).Add(Brain);
	return true;
}

void UDLEnemyDirectorSubsystem::ReleaseAttackToken(UDLEnemyBrainComponent* Brain)
{
	for (auto It = Tokens.CreateIterator(); It; ++It)
	{
		It->Value.Melee.RemoveSingleSwap(Brain);
		It->Value.Ranged.RemoveSingleSwap(Brain);
		if (!It->Key.IsValid() || (It->Value.Melee.IsEmpty() && It->Value.Ranged.IsEmpty()))
		{
			It.RemoveCurrent();
		}
	}
}

bool UDLEnemyDirectorSubsystem::HasAttackToken(const UDLEnemyBrainComponent* Brain) const
{
	for (const TPair<TWeakObjectPtr<AActor>, FTokenSet>& Pair : Tokens)
	{
		for (const TWeakObjectPtr<UDLEnemyBrainComponent>& W : Pair.Value.Melee) { if (W.Get() == Brain) { return true; } }
		for (const TWeakObjectPtr<UDLEnemyBrainComponent>& W : Pair.Value.Ranged) { if (W.Get() == Brain) { return true; } }
	}
	return false;
}

// ---------------------------------------------------------------------------------------------
// Night, weather, events
// ---------------------------------------------------------------------------------------------

void UDLEnemyDirectorSubsystem::SetNight(bool bInNight, float ExtraMult)
{
	if (bNight == bInNight && FMath::IsNearlyEqual(NightExtraMult, ExtraMult))
	{
		return;
	}
	bNight = bInNight;
	NightExtraMult = ExtraMult;
	for (UDLEnemyBrainComponent* Brain : Brains)
	{
		if (IsValid(Brain) && Brain->GetAIState() != EDLEnemyAIState::Dead)
		{
			Brain->ApplyNight(bNight ? GetNightRuleForRegion(Brain->GetRegionId()) : nullptr, NightExtraMult);
		}
	}
	OnNightChanged.Broadcast(bNight);
}

void UDLEnemyDirectorSubsystem::SetWeatherActive(FName WeatherKey, bool bActive)
{
	if (bActive) { ActiveWeather.Add(WeatherKey); } else { ActiveWeather.Remove(WeatherKey); }
}

void UDLEnemyDirectorSubsystem::SetEventActive(FName EventKey, bool bActive)
{
	if (bActive) { ActiveEvents.Add(EventKey); } else { ActiveEvents.Remove(EventKey); }
}

// ---------------------------------------------------------------------------------------------
// Console
// ---------------------------------------------------------------------------------------------

static FAutoConsoleCommandWithWorld GDLEnemyAIDump(
	TEXT("dl.EnemyAI.Dump"),
	TEXT("Logs enemy director counts (registered, awake, players)."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (const UDLEnemyDirectorSubsystem* D = World ? World->GetSubsystem<UDLEnemyDirectorSubsystem>() : nullptr)
		{
			UE_LOG(LogTemp, Log, TEXT("DL Enemy AI: %d registered, %d awake, %d players, night=%d"),
				D->NumRegistered(), D->NumAwake(), D->GetPlayers().Num(), D->IsNight() ? 1 : 0);
		}
	}));

namespace DLEnemyAIDebug
{
	const TCHAR* StateName(EDLEnemyAIState S)
	{
		switch (S)
		{
		case EDLEnemyAIState::Dormant: return TEXT("Dormant");
		case EDLEnemyAIState::Idle:    return TEXT("Idle");
		case EDLEnemyAIState::Alert:   return TEXT("Alert");
		case EDLEnemyAIState::Combat:  return TEXT("Combat");
		case EDLEnemyAIState::Evading: return TEXT("Evading");
		case EDLEnemyAIState::Dead:    return TEXT("Dead");
		default:                       return TEXT("?");
		}
	}

	const TCHAR* DispositionName(EDLEnemyDisposition D)
	{
		return D == EDLEnemyDisposition::Hostile ? TEXT("Hostile") : (D == EDLEnemyDisposition::Neutral ? TEXT("Neutral") : TEXT("Passive"));
	}
}

// enemy_ai_fix: driver census and a per-enemy readout for the test list (README_enemy_ai_fix.md).
static FAutoConsoleCommandWithWorld GDLEnemyAIDrivers(
	TEXT("dl.EnemyAI.Drivers"),
	TEXT("Logs how many enemies run the native C++ driver, a StateTree, or nothing (server)."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (!World)
		{
			return;
		}
		int32 Native = 0, Tree = 0, None = 0, ProtoDriven = 0;
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			const UDLEnemyBrainComponent* Brain = It->FindComponentByClass<UDLEnemyBrainComponent>();
			if (!Brain)
			{
				continue;
			}
			const ADLEnemyAIController* AIC = Cast<ADLEnemyAIController>(It->GetController());
			if (!AIC) { ++None; }
			else if (AIC->IsNativeDriver()) { ++Native; }
			else { ++Tree; }
			if (const ADLEnemyCharacter* E = Cast<ADLEnemyCharacter>(*It); E && E->IsBrainDriven()) { ++ProtoDriven; }
		}
		UE_LOG(LogTemp, Log, TEXT("DL Enemy AI drivers: native=%d statetree=%d none=%d (prototype pawns driven by their brain: %d)"),
			Native, Tree, None, ProtoDriven);
	}));

static FAutoConsoleCommandWithWorld GDLEnemyAIInspect(
	TEXT("dl.EnemyAI.Inspect"),
	TEXT("Logs the enemy nearest to the first player: brain state, disposition, aggro cone, target, driver (server)."),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		const UDLEnemyDirectorSubsystem* D = World ? World->GetSubsystem<UDLEnemyDirectorSubsystem>() : nullptr;
		const APawn* Player = (D && D->GetPlayers().Num() > 0) ? D->GetPlayers()[0].Get() : nullptr;
		if (!Player)
		{
			UE_LOG(LogTemp, Log, TEXT("dl.EnemyAI.Inspect: no living player"));
			return;
		}
		const UDLEnemyBrainComponent* Best = nullptr;
		double BestSq = TNumericLimits<double>::Max();
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			const UDLEnemyBrainComponent* Brain = It->FindComponentByClass<UDLEnemyBrainComponent>();
			const double Sq = FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation());
			if (Brain && Brain->GetAIState() != EDLEnemyAIState::Dead && Sq < BestSq)
			{
				Best = Brain;
				BestSq = Sq;
			}
		}
		if (!Best)
		{
			UE_LOG(LogTemp, Log, TEXT("dl.EnemyAI.Inspect: no enemy with a brain"));
			return;
		}
		float Radius = 0.f, Half = 0.f;
		Best->GetAggroRing(Radius, Half);
		const APawn* Pawn = Best->GetPawn();
		const ADLEnemyAIController* AIC = Pawn ? Cast<ADLEnemyAIController>(Pawn->GetController()) : nullptr;
		const AActor* Target = Best->GetCurrentTarget();
		const FDLEnemyAggroProfileRow& P = Best->GetProfile();
		UE_LOG(LogTemp, Log, TEXT("dl.EnemyAI.Inspect: %s (%s) %.1f m | state=%s disposition=%s | sight=%.0f m cone=%.0f deg omni=%d close=%.1f m | leash=%.0f s hard=%.0f m | assist r=%.0f m los=%d hops=%d | target=%s | driver=%s | HP %.0f%%"),
			*Best->GetDisplayName(), Pawn ? *Pawn->GetName() : TEXT("?"), FMath::Sqrt(BestSq) / 100.0,
			DLEnemyAIDebug::StateName(Best->GetAIState()), DLEnemyAIDebug::DispositionName(Best->GetDisposition()),
			Radius / 100.f, Half, P.Omni ? 1 : 0, P.CloseSense_m, P.LeashNoHit_s, P.HardLeash_m, P.AssistRadius_m, P.AssistNeedsLOS ? 1 : 0, P.AssistHops,
			Target ? *Target->GetName() : TEXT("none"),
			!AIC ? TEXT("none") : (AIC->IsNativeDriver() ? TEXT("native") : TEXT("statetree")),
			Best->GetHealthFraction() * 100.f);
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLEnemyAINight(
	TEXT("dl.EnemyAI.Night"),
	TEXT("dl.EnemyAI.Night 1|0 [ExtraMult]  Force night on/off for testing (server)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDLEnemyDirectorSubsystem* D = World ? World->GetSubsystem<UDLEnemyDirectorSubsystem>() : nullptr)
		{
			const bool bOn = Args.Num() > 0 && Args[0] == TEXT("1");
			const float Mult = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 1.f;
			D->SetNight(bOn, Mult > 0.f ? Mult : 1.f);
		}
	}));
