#include "WorldSpawn/DLWorldSpawnSubsystem.h"
#include "WorldSpawn/DLAmbientAgent.h"
#include "AmbientLife/DLAmbientLifeSubsystem.h"   // ambient_life: birds and swarms leave the walking agents
#include "WorldSpawn/DLTownNPC.h"
#include "WorldSpawn/DLWorldSpawnPOI.h"
#include "WorldSpawn/DLWorldSpawnSettings.h"

#include "AI/DLEnemyDirectorSubsystem.h"
#include "AI/DLEnemySpawner.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestHooks.h"
#include "Quests/DLQuestNPCComponent.h"
#include "Quests/DLQuestPOIComponent.h"
#include "Quests/DLQuestSystemTypes.h"
#include "Quests/DLQuestWorldSubsystem.h"
#include "World/SATypes.h"   // FSA_NamedMonstersRow
#include "World/DLWorldSubsystem.h"
#include "Townsfolk/DLTownsfolkSubsystem.h"
#include "Townsfolk/DLTownsfolkSettings.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CollisionQueryParams.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "NavigationData.h"
#include "NavigationSystem.h"
#include "Templates/TypeHash.h"
#include "WaterBodyActor.h"

DECLARE_CYCLE_STAT(TEXT("DL World Spawns"), STAT_DLWorldSpawn, STATGROUP_Game);

namespace DLWorldSpawnSubsystemPrivate
{
	static const TCHAR* WorldSpawnContext = TEXT("DLWorldSpawn");
	static constexpr int32 WorldSpawnMaxMissingLogs = 25;
	/** Ungrounded spawns are traced again once a player is this close (their terrain cell is streamed in by then). */
	static constexpr float GroundRetryRadius_cm = 20000.f;

	static int32 WorldSpawnKindIndex(EDLWorldSpawnKind Kind)
	{
		return FMath::Clamp(static_cast<int32>(Kind), 0, 7);
	}

	static FString WorldSpawnKindName(EDLWorldSpawnKind Kind)
	{
		const UEnum* E = StaticEnum<EDLWorldSpawnKind>();
		return E ? E->GetNameStringByValue(static_cast<int64>(Kind)) : FString::FromInt(static_cast<int32>(Kind));
	}

	static FDLWorldSpawnDayParts WorldSpawnDayParts()
	{
		const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
		FDLWorldSpawnDayParts P;
		P.DawnStart = S->DawnStartHour;
		P.DawnEnd = S->DawnEndHour;
		P.DuskStart = S->DuskStartHour;
		P.DuskEnd = S->DuskEndHour;
		return P;
	}
}

// =============================================================================================
// Lifetime
// =============================================================================================

UDLWorldSpawnSubsystem* UDLWorldSpawnSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UDLWorldSpawnSubsystem>() : nullptr;
}

bool UDLWorldSpawnSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE) && UDLWorldSpawnSettings::Get()->bEnabled;
}

void UDLWorldSpawnSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UDLWorldSpawnSubsystem::Deinitialize()
{
	// The world is going away and destroys every actor itself: only drop our references here.
	if (LevelAddedHandle.IsValid())
	{
		FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedHandle);
		LevelAddedHandle.Reset();
	}
	if (UDLEnemyDirectorSubsystem* D = NightDirector.Get())
	{
		D->OnNightChanged.RemoveDynamic(this, &UDLWorldSpawnSubsystem::HandleDirectorNightChanged);
	}
	NightDirector.Reset();
	bDirectorNightKnown = false;
	GatheredPointPaths.Reset();
	Pending.Reset();
	PendingCursor = 0;
	Records.Reset();
	RecordsById.Reset();
	Areas.Reset();
	PlayerLocations.Reset();
	PlacedSpawnerRows.Reset();
	NamedInGroups.Reset();
	SpawnedPOIIds.Reset();
	WeatherRegions.Reset();
	BodyPatternCache.Reset();
	SpawnTable = nullptr;
	NamedTable = nullptr;
	TotalAgents = 0;
	bStarted = false;
	Super::Deinitialize();
}

TStatId UDLWorldSpawnSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLWorldSpawnSubsystem, STATGROUP_Tickables);
}

void UDLWorldSpawnSubsystem::LoadTables()
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	SpawnTable = S->WorldSpawnsTable.LoadSynchronous();
	NamedTable = S->NamedMonstersTable.IsNull() ? nullptr : S->NamedMonstersTable.LoadSynchronous();
	if (SpawnTable && SpawnTable->GetRowStruct() != FDLWorldSpawnRow::StaticStruct())
	{
		UE_LOG(LogDLWorldSpawn, Error, TEXT("World spawns: %s does not use the DLWorldSpawnRow row struct."), *SpawnTable->GetName());
		SpawnTable = nullptr;
	}
	if (NamedTable && NamedTable->GetRowStruct() != FSA_NamedMonstersRow::StaticStruct())
	{
		UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: %s is not an SA_NamedMonstersRow table, ignored."), *NamedTable->GetName());
		NamedTable = nullptr;
	}
}

void UDLWorldSpawnSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client)
	{
		return;   // server only: clients receive the replicated actors
	}
	LoadTables();
	if (!SpawnTable)
	{
		UE_LOG(LogDLWorldSpawn, Error, TEXT("World spawns: set DT_WorldSpawns in Project Settings > Game > DeathlessLands World Spawns. Nothing spawned."));
		return;
	}

	// Spawners the editor script already placed (place_enemy_spawners.py): do not double them.
	for (TActorIterator<ADLEnemySpawner> It(&InWorld); It; ++It)
	{
		if (!It->SourceRow.IsNone())
		{
			PlacedSpawnerRows.Add(It->SourceRow);
		}
	}

	// Named monsters that a Group composition already spawns (NM_SC_Widowmaker + Mob_BreachRaider x2) get no own spawner.
	SpawnTable->ForeachRow<FDLWorldSpawnRow>(DLWorldSpawnSubsystemPrivate::WorldSpawnContext, [this](const FName& Key, const FDLWorldSpawnRow& Row)
	{
		if (FDLWorldSpawnParse::ParseKind(Row.Kind.ToString()) != EDLWorldSpawnKind::Group)
		{
			return;
		}
		TArray<FDLWorldSpawnCompositionEntry> Comp;
		FDLWorldSpawnParse::ParseComposition(Row.Label, 1, 1, Comp);
		for (const FDLWorldSpawnCompositionEntry& E : Comp)
		{
			if (E.bNamed) { NamedInGroups.Add(E.EnemyId); }
		}
	});

	GatherPoints(InWorld);
	StartupBeganAt = InWorld.GetTimeSeconds();
	bStarted = true;
	ScheduleTimer = 0.f;

	// World Partition: cells (and classic streaming levels) that load after begin play bring their spawn points later.
	if (!LevelAddedHandle.IsValid())
	{
		LevelAddedHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &UDLWorldSpawnSubsystem::HandleLevelAddedToWorld);
	}

	// Day/night comes from the enemy director's flag, which UDLWorldEnvironmentComponent::ServerSyncEnemyDirector sets
	// (and dl.EnemyAI.Night overrides): the same flag that Night spawners, NamedNightOnly and night modifiers read.
	if (UDLEnemyDirectorSubsystem* D = UDLEnemyDirectorSubsystem::Get(this))
	{
		NightDirector = D;
		D->OnNightChanged.AddUniqueDynamic(this, &UDLWorldSpawnSubsystem::HandleDirectorNightChanged);
	}
	UE_LOG(LogDLWorldSpawn, Log, TEXT("World spawns: %d spawn points found, %d enemy spawners already placed, %d rows in %s."),
		Pending.Num(), PlacedSpawnerRows.Num(), SpawnTable->GetRowMap().Num(), *SpawnTable->GetName());
}

void UDLWorldSpawnSubsystem::GatherPoints(UWorld& World)
{
	Pending.Reset();
	PendingCursor = 0;
	int32 Broken = 0;
	for (TActorIterator<ATargetPoint> It(&World); It; ++It)
	{
		AddPendingPoint(*It, Broken);
	}
}

bool UDLWorldSpawnSubsystem::AddPendingPoint(ATargetPoint* TP, int32& InOutBroken)
{
	const FName Tag = UDLWorldSpawnSettings::Get()->SpawnPointTag;
	if (!TP || !TP->ActorHasTag(Tag))
	{
		return false;
	}
	bMapHasSpawnPoints = true;
	FPendingPoint P;
	P.Point = TP;
	if (!FDLWorldSpawnParse::ParsePointTags(TP->Tags, Tag, P.TagKind, P.Id, P.Region))
	{
		if (++InOutBroken <= DLWorldSpawnSubsystemPrivate::WorldSpawnMaxMissingLogs)
		{
			UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: %s has the %s tag but no Id:<Name> tag."), *TP->GetName(), *Tag.ToString());
		}
		return false;
	}
	// Id, region and position stay the same when a World Partition cell unloads and loads again (the actor object and
	// its cell package name may not): one record per point.
	const FVector Loc = TP->GetActorLocation();
	P.Path = FString::Printf(TEXT("%s|%s|%d|%d|%d"), *P.Id.ToString(), *P.Region.ToString(),
		FMath::RoundToInt(Loc.X / 10.0), FMath::RoundToInt(Loc.Y / 10.0), FMath::RoundToInt(Loc.Z / 10.0));
	bool bAlreadyGathered = false;
	GatheredPointPaths.Add(P.Path, &bAlreadyGathered);
	if (bAlreadyGathered)
	{
		return false;
	}
	Pending.Add(P);
	return true;
}

void UDLWorldSpawnSubsystem::HandleLevelAddedToWorld(ULevel* Level, UWorld* InWorld)
{
	UWorld* World = GetWorld();
	if (!bStarted || !Level || !World || InWorld != World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	int32 Broken = 0;
	int32 Added = 0;
	for (AActor* Actor : Level->Actors)
	{
		if (ATargetPoint* TP = Cast<ATargetPoint>(Actor))
		{
			if (AddPendingPoint(TP, Broken))
			{
				++Added;
			}
		}
	}
	if (Added > 0)
	{
		UE_LOG(LogDLWorldSpawn, Log, TEXT("World spawns: %d spawn points streamed in with %s."), Added, *GetNameSafe(Level->GetOuter()));
	}
}

void UDLWorldSpawnSubsystem::HandleDirectorNightChanged(bool bIsNight)
{
	bDirectorNightKnown = true;
	ScheduleTimer = 0.f;   // re-sample on the next tick instead of waiting for ScheduleCheckInterval_s
}

bool UDLWorldSpawnSubsystem::OwnsAmbientAnimals() const
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	if (!S->bWorldSpawnOwnsAnimals || !S->bEnabled || !S->bSpawnWildlife)
	{
		return false;
	}
	if (bMapHasSpawnPoints)
	{
		return true;
	}
	// Clients never gather points (server only), so look for the level's points (they load on clients too) or for
	// agents the server already replicated. A map with neither keeps the old wildlife.
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const double Now = World->GetTimeSeconds();
	if (Now < NextSpawnPointScanAt)
	{
		return false;
	}
	NextSpawnPointScanAt = Now + 5.0;
	for (TActorIterator<ATargetPoint> It(World); It; ++It)
	{
		if (It->ActorHasTag(S->SpawnPointTag))
		{
			bMapHasSpawnPoints = true;
			return true;
		}
	}
	TActorIterator<ADLAmbientAgent> AgentIt(World);
	if (AgentIt)
	{
		bMapHasSpawnPoints = true;
		return true;
	}
	return false;
}

bool UDLWorldSpawnSubsystem::DoesWorldSpawnOwnAnimals(const UObject* WorldContext)
{
	const UDLWorldSpawnSubsystem* Sub = Get(WorldContext);
	return Sub && Sub->OwnsAmbientAnimals();
}

// =============================================================================================
// Tick
// =============================================================================================

void UDLWorldSpawnSubsystem::Tick(float DeltaTime)
{
	if (!bStarted)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	SCOPE_CYCLE_COUNTER(STAT_DLWorldSpawn);
	PathQueriesThisFrame = 0;

	TickSchedules(DeltaTime);   // first: freshly spawned rows read the clock sample

	if (PendingCursor < Pending.Num())
	{
		ProcessPendingPoints(FMath::Max(1, UDLWorldSpawnSettings::Get()->PointsPerTick));
		if (PendingCursor >= Pending.Num())
		{
			Pending.Reset();   // the weak point list is no longer needed (points streamed in later queue here again)
			PendingCursor = 0;
			if (!bSummaryLogged)
			{
				bSummaryLogged = true;
				LogSummary();
			}
		}
	}

	TickAreas(DeltaTime);
	TickGrounding(DeltaTime);
}

void UDLWorldSpawnSubsystem::ProcessPendingPoints(int32 Budget)
{
	while (Budget-- > 0 && PendingCursor < Pending.Num())
	{
		ProcessPoint(Pending[PendingCursor++]);
	}
}

const FDLWorldSpawnRow* UDLWorldSpawnSubsystem::FindRow(FName Id, FName Region, FName& OutRowKey) const
{
	if (!SpawnTable || Id.IsNone())
	{
		return nullptr;
	}
	const FString IdStr = Id.ToString();
	const FName Plain = FDLWorldSpawnParse::MakeRowKey(IdStr, FString(), false);
	const FDLWorldSpawnRow* Row = SpawnTable->FindRow<FDLWorldSpawnRow>(Plain, DLWorldSpawnSubsystemPrivate::WorldSpawnContext, false);
	if (Row && (Region.IsNone() || Row->Region.IsNone() || Row->Region == Region))
	{
		OutRowKey = Plain;
		return Row;
	}
	// Names used in several regions are stored as "<Name>__<Region>".
	if (!Region.IsNone())
	{
		const FName Keyed = FDLWorldSpawnParse::MakeRowKey(IdStr, Region.ToString(), true);
		if (const FDLWorldSpawnRow* RegionRow = SpawnTable->FindRow<FDLWorldSpawnRow>(Keyed, DLWorldSpawnSubsystemPrivate::WorldSpawnContext, false))
		{
			OutRowKey = Keyed;
			return RegionRow;
		}
	}
	if (Row)
	{
		OutRowKey = Plain;   // region tag disagrees with the row: trust the row
	}
	return Row;
}

void UDLWorldSpawnSubsystem::ProcessPoint(const FPendingPoint& P)
{
	const ATargetPoint* TP = P.Point.Get();
	if (!TP)
	{
		GatheredPointPaths.Remove(P.Path);   // its cell unloaded before we got to it: take it when it streams in again
		return;
	}
	FName RowKey;
	const FDLWorldSpawnRow* Row = FindRow(P.Id, P.Region, RowKey);
	if (!Row)
	{
		if (++MissingRows <= DLWorldSpawnSubsystemPrivate::WorldSpawnMaxMissingLogs)
		{
			UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: no DT_WorldSpawns row for '%s' (region %s, point %s)."),
				*P.Id.ToString(), *P.Region.ToString(), *TP->GetName());
		}
		return;
	}

	EDLWorldSpawnKind Kind = FDLWorldSpawnParse::ParseKind(Row->Kind.ToString());
	if (Kind == EDLWorldSpawnKind::Unknown)
	{
		Kind = P.TagKind;
	}
	if (P.TagKind != EDLWorldSpawnKind::Unknown && P.TagKind != Kind)
	{
		++KindMismatches;
		UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: '%s' is tagged %s but its row says %s; using the row."),
			*P.Id.ToString(), *DLWorldSpawnSubsystemPrivate::WorldSpawnKindName(P.TagKind), *DLWorldSpawnSubsystemPrivate::WorldSpawnKindName(Kind));
	}

	FRecord R;
	R.Id = P.Id;
	R.RowKey = RowKey;
	R.RegionCode = !Row->Region.IsNone() ? Row->Region : P.Region;
	R.EnvRegion = RegionIdFor(R.RegionCode);
	R.Kind = Kind;
	R.Schedule = FDLWorldSpawnParse::ParseSchedule(Row->Schedule);
	R.Transform = TP->GetActorTransform();
	if (!R.Schedule.bRecognised)
	{
		++UnknownSchedules;
		UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: '%s' schedule '%s' not understood, treated as Always."), *R.Id.ToString(), *Row->Schedule);
	}
	if (R.Schedule.IsWeather())
	{
		if (R.EnvRegion.IsNone() || R.EnvRegion == R.RegionCode)
		{
			if (const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this))
			{
				R.EnvRegion = Env->GetRegionAt(R.Transform.GetLocation());
			}
		}
		WeatherRegions.Add(R.EnvRegion);
	}

	const int32 Index = Records.Add(R);
	RecordsById.Add(R.Id, Index);
	++CountByKind[DLWorldSpawnSubsystemPrivate::WorldSpawnKindIndex(Kind)];
	if (UDLWorldSpawnSettings::Get()->bLogEveryPoint)
	{
		UE_LOG(LogDLWorldSpawn, Verbose, TEXT("World spawns: %s %s (%s)"), *DLWorldSpawnSubsystemPrivate::WorldSpawnKindName(Kind), *R.Id.ToString(), *R.RegionCode.ToString());
	}
	Dispatch(Index, *Row);
}

void UDLWorldSpawnSubsystem::Dispatch(int32 RecordIndex, const FDLWorldSpawnRow& Row)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	FRecord& R = Records[RecordIndex];
	const int32 K = DLWorldSpawnSubsystemPrivate::WorldSpawnKindIndex(R.Kind);
	bool bSpawned = false;

	switch (R.Kind)
	{
	case EDLWorldSpawnKind::Group:
	case EDLWorldSpawnKind::Named:
	{
		const bool bEnabled = R.Kind == EDLWorldSpawnKind::Group ? S->bSpawnGroups : S->bSpawnNamed;
		if (!bEnabled)
		{
			break;
		}
		if (S->bSkipRowsWithPlacedSpawner && PlacedSpawnerRows.Contains(R.Id))
		{
			UE_LOG(LogDLWorldSpawn, Verbose, TEXT("World spawns: %s already has a placed spawner."), *R.Id.ToString());
			break;
		}
		if (R.Kind == EDLWorldSpawnKind::Named && NamedInGroups.Contains(R.Id))
		{
			UE_LOG(LogDLWorldSpawn, Verbose, TEXT("World spawns: named %s spawns with its group, no own spawner."), *R.Id.ToString());
			break;
		}
		if (R.Schedule.IsEvent())
		{
			R.bEventPending = true;
			break;
		}
		bSpawned = SpawnEnemySpawner(RecordIndex, Row, false);
		break;
	}
	case EDLWorldSpawnKind::Settlement:
		// Camps are built from their Group rows (and DT_EnemySettlements by the enemy-ai pack). Nothing to spawn.
		UE_LOG(LogDLWorldSpawn, Verbose, TEXT("World spawns: settlement %s '%s' (%s), radius %.0f m: outline only."),
			*R.Id.ToString(), *Row.Label, *Row.Role, Row.Radius_m);
		break;
	case EDLWorldSpawnKind::NPC:
		if (!S->bSpawnNPCs)
		{
			break;
		}
		if (R.Schedule.IsEvent())
		{
			R.bEventPending = true;
			break;
		}
		bSpawned = SpawnTownNPC(RecordIndex, Row);
		break;
	case EDLWorldSpawnKind::Crowd:
	case EDLWorldSpawnKind::Wildlife:
		if ((R.Kind == EDLWorldSpawnKind::Crowd && !S->bSpawnCrowds) || (R.Kind == EDLWorldSpawnKind::Wildlife && !S->bSpawnWildlife))
		{
			break;
		}
		bSpawned = CreateArea(RecordIndex, Row);
		break;
	case EDLWorldSpawnKind::Objective:
		if (S->bSpawnObjectivePOIs)
		{
			bSpawned = SpawnObjectivePOI(RecordIndex, Row);
		}
		break;
	default:
		UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: '%s' has an unknown kind '%s'."), *R.Id.ToString(), *Row.Kind.ToString());
		break;
	}

	if (bSpawned) { ++SpawnedByKind[K]; }
	else { ++SkippedByKind[K]; }
}

// =============================================================================================
// Group / Named -> ADLEnemySpawner
// =============================================================================================

bool UDLWorldSpawnSubsystem::BuildNamedEntry(FName NamedId, int32 Count, const FDLWorldSpawnRow* NamedRow, FDLSpawnEntry& Out) const
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	Out = FDLSpawnEntry();
	Out.NamedId = NamedId;
	Out.CountMin = Out.CountMax = FMath::Max(1, Count);
	bool bHasBase = false;

	if (const FSA_NamedMonstersRow* N = NamedTable ? NamedTable->FindRow<FSA_NamedMonstersRow>(NamedId, DLWorldSpawnSubsystemPrivate::WorldSpawnContext, false) : nullptr)
	{
		const FString Base = N->BaseMob.TrimStartAndEnd();
		bHasBase = !Base.IsEmpty();
		if (bHasBase) { Out.EnemyId = FName(*Base); }
		Out.NamedDisplayName = N->DisplayName;
		Out.NamedMeshScale = N->MeshScale > 0.f ? N->MeshScale : S->NamedFallbackMeshScale;
		Out.NamedLevel = N->Level;
		if (N->Stars > 0) { Out.NamedStars = N->Stars; }
		if (N->HPMult > 0.f) { Out.NamedHPMult = N->HPMult; }
		if (N->DamageMult > 0.f) { Out.NamedDamageMult = N->DamageMult; }
		if (N->RespawnMin_min > 0) { Out.NamedRespawnMin_min = float(N->RespawnMin_min); }
		if (N->RespawnMax_min > 0) { Out.NamedRespawnMax_min = float(N->RespawnMax_min); }
		if (!N->NamedItem.IsEmpty()) { Out.NamedItem = FName(*N->NamedItem); }
		if (N->NamedItemDropChance > 0.f) { Out.NamedItemDropChance = N->NamedItemDropChance; }
		if (!N->AggroProfile.IsEmpty()) { Out.NamedAggroProfile = FName(*N->AggroProfile); }
		if (!N->NameColour.IsEmpty()) { Out.NamedColour = N->NameColour; }
		Out.NamedNightOnly = N->NightOnly;
	}
	else
	{
		Out.NamedMeshScale = S->NamedFallbackMeshScale;
	}

	// The world thread's Named row wins for what it carries: base model, name, level, respawn, named item.
	if (NamedRow)
	{
		const FString Model = NamedRow->Model.TrimStartAndEnd();
		if (!Model.IsEmpty())
		{
			Out.EnemyId = FName(*Model);
			bHasBase = true;
		}
		if (!NamedRow->Label.IsEmpty()) { Out.NamedDisplayName = NamedRow->Label; }
		int32 L0 = 0, L1 = 0;
		if (FDLWorldSpawnParse::ParseRange(NamedRow->Level, L0, L1)) { Out.NamedLevel = L1; }
		float R0 = 0.f, R1 = 0.f;
		if (FDLWorldSpawnParse::ParseDurationRange(NamedRow->Respawn_s, R0, R1) && R1 > 0.f)
		{
			Out.NamedRespawnMin_min = R0 / 60.f;
			Out.NamedRespawnMax_min = R1 / 60.f;
		}
		const FString Item = NamedRow->Note.TrimStartAndEnd();
		if (!Item.IsEmpty()) { Out.NamedItem = FName(*Item); }
	}
	if (Out.NamedDisplayName.IsEmpty())
	{
		Out.NamedDisplayName = NamedId.ToString();
	}
	return bHasBase && !Out.EnemyId.IsNone();
}

bool UDLWorldSpawnSubsystem::BuildGroupEntries(const FDLWorldSpawnRow& Row, FName Id, TArray<FDLSpawnEntry>& OutEntries) const
{
	int32 GMin = 1, GMax = 1;
	FDLWorldSpawnParse::ParseRange(Row.Count, GMin, GMax);
	TArray<FDLWorldSpawnCompositionEntry> Comp;
	TArray<FString> Skipped;
	FDLWorldSpawnParse::ParseComposition(Row.Label, GMin, GMax, Comp, &Skipped);
	for (const FString& Part : Skipped)
	{
		UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: group %s: part '%s' of '%s' not understood, skipped."), *Id.ToString(), *Part, *Row.Label);
	}
	for (const FDLWorldSpawnCompositionEntry& C : Comp)
	{
		if (C.bNamed)
		{
			const FDLWorldSpawnRow* NamedRow = SpawnTable ? SpawnTable->FindRow<FDLWorldSpawnRow>(C.EnemyId, DLWorldSpawnSubsystemPrivate::WorldSpawnContext, false) : nullptr;
			if (NamedRow && FDLWorldSpawnParse::ParseKind(NamedRow->Kind.ToString()) != EDLWorldSpawnKind::Named)
			{
				NamedRow = nullptr;
			}
			FDLSpawnEntry E;
			if (BuildNamedEntry(C.EnemyId, C.CountMax, NamedRow, E))
			{
				OutEntries.Add(E);
			}
			else
			{
				UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: group %s: named %s has no base mob (set DT_AllNamedMonsters in the settings)."),
					*Id.ToString(), *C.EnemyId.ToString());
			}
			continue;
		}
		FDLSpawnEntry& E = OutEntries.AddDefaulted_GetRef();
		E.EnemyId = C.EnemyId;
		E.CountMin = C.CountMin;
		E.CountMax = C.CountMax;
	}
	return OutEntries.Num() > 0;
}

bool UDLWorldSpawnSubsystem::SpawnEnemySpawner(int32 RecordIndex, const FDLWorldSpawnRow& Row, bool bForEvent)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	TArray<FDLSpawnEntry> Entries;
	int32 LevelMin = 0, LevelMax = 0;
	float RespawnSec = 0.f;
	float Radius_m = Row.Radius_m > 0.f ? Row.Radius_m : 10.f;
	EDLIdleMode Idle = EDLIdleMode::Guard;
	float ActivateRadius_m = 0.f;

	if (Records[RecordIndex].Kind == EDLWorldSpawnKind::Group)
	{
		if (!BuildGroupEntries(Row, Records[RecordIndex].Id, Entries))
		{
			UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: group %s composition '%s' gave no enemies."), *Records[RecordIndex].Id.ToString(), *Row.Label);
			return false;
		}
		if (!FDLWorldSpawnParse::ParseRange(Row.Level, LevelMin, LevelMax))
		{
			LevelMin = LevelMax = 0;   // the enemy rows' own LevelMin/LevelMax
		}
		float R0 = 0.f, R1 = 0.f;
		if (FDLWorldSpawnParse::ParseDurationRange(Row.Respawn_s, R0, R1))
		{
			RespawnSec = R1 <= 0.f ? S->NoRespawnSeconds : 0.5f * (R0 + R1);   // "0": one-off wave
			Records[RecordIndex].bOneOffWave = R1 <= 0.f;
		}
		Idle = FDLWorldSpawnParse::RoleToIdleMode(Row.Role);
		if (Row.Role.TrimStartAndEnd().Equals(TEXT("WorldBoss"), ESearchCase::IgnoreCase))
		{
			ActivateRadius_m = S->WorldBossActivateRadius_m;
		}
	}
	else
	{
		FDLSpawnEntry E;
		if (!BuildNamedEntry(Records[RecordIndex].Id, 1, &Row, E))
		{
			UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: named %s has no base mob (Model column empty)."), *Records[RecordIndex].Id.ToString());
			return false;
		}
		// A night-only named monster is gated by our schedule rather than the director's night flag.
		if (E.NamedNightOnly && Records[RecordIndex].Schedule.IsAlways())
		{
			Records[RecordIndex].Schedule.Type = EDLWorldSpawnScheduleType::Night;
		}
		E.NamedNightOnly = false;
		Entries.Add(E);
		Radius_m = Row.Radius_m > 0.f ? Row.Radius_m * 0.5f : 15.f;   // Radius_m is the roam circle
		Idle = EDLIdleMode::Wander;
		ActivateRadius_m = S->NamedActivateRadius_m;
	}

	FRecord& R = Records[RecordIndex];
	bool bGrounded = true;
	const FTransform Xf = MakeSpawnTransform(R, Row, 0.f, &bGrounded);
	ADLEnemySpawner* Spawner = World->SpawnActorDeferred<ADLEnemySpawner>(ADLEnemySpawner::StaticClass(), Xf, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Spawner)
	{
		return false;
	}
	Spawner->RegionId = RegionIdFor(R.RegionCode);
	Spawner->SourceRow = R.Id;
	Spawner->Entries = MoveTemp(Entries);
	Spawner->LevelMin = LevelMin;
	Spawner->LevelMax = LevelMax;
	Spawner->Radius_m = Radius_m;
	Spawner->RespawnSec = RespawnSec;
	Spawner->IdleMode = Idle;
	Spawner->bPassive = false;
	Spawner->ActivateRadiusOverride_m = ActivateRadius_m;

	const bool bGated = !bForEvent && !R.Schedule.IsAlways();
	if (bGated)
	{
		// The spawner's own Event schedule, with a key per row that we switch from the clock and weather.
		R.GateKey = FName(*FString::Printf(TEXT("WS_%s"), *R.Id.ToString()));
		Spawner->Schedule = EDLSpawnSchedule::Event;
		Spawner->ScheduleKey = R.GateKey;
	}
	else
	{
		Spawner->Schedule = EDLSpawnSchedule::Always;
		Spawner->ScheduleKey = NAME_None;
	}
	Spawner->Tags.AddUnique(TEXT("DLWorldSpawn"));
	Spawner->FinishSpawning(Xf);
	R.Actor = Spawner;
	NoteGrounding(RecordIndex, Row.On, 0.f, bGrounded);

	if (bGated)
	{
		R.bScheduleActive = IsRecordActiveNow(R);
		if (UDLEnemyDirectorSubsystem* D = UDLEnemyDirectorSubsystem::Get(this))
		{
			D->SetEventActive(R.GateKey, R.bScheduleActive);
		}
	}
	if (bForEvent)
	{
		Spawner->ForceActivate();
	}
	return true;
}

ADLEnemySpawner* UDLWorldSpawnSubsystem::FindSpawnerForRow(FName Id) const
{
	for (TMultiMap<FName, int32>::TConstKeyIterator It = RecordsById.CreateConstKeyIterator(Id); It; ++It)
	{
		if (ADLEnemySpawner* Sp = Cast<ADLEnemySpawner>(Records[It.Value()].Actor.Get()))
		{
			return Sp;
		}
	}
	return nullptr;
}

// =============================================================================================
// NPC -> ADLTownNPC
// =============================================================================================

bool UDLWorldSpawnSubsystem::SpawnTownNPC(int32 RecordIndex, const FDLWorldSpawnRow& Row)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	UWorld* World = GetWorld();
	FRecord& R = Records[RecordIndex];
	if (!World)
	{
		return false;
	}

	// A hand-placed quest NPC with this id near the point wins (our own ADLTownNPCs elsewhere do not count:
	// some ids such as NPC_Fenn are different people in different regions).
	if (const UDLQuestWorldSubsystem* QW = UDLQuestWorldSubsystem::Get(this))
	{
		const UDLQuestNPCComponent* Existing = QW->FindNPC(R.Id);
		const AActor* Owner = Existing ? Existing->GetOwner() : nullptr;
		if (Owner && !Owner->IsA<ADLTownNPC>() && FVector::DistSquared(Owner->GetActorLocation(), R.Transform.GetLocation()) < FMath::Square(5000.f))
		{
			UE_LOG(LogDLWorldSpawn, Verbose, TEXT("World spawns: NPC %s is already placed in the level."), *R.Id.ToString());
			return false;
		}
	}

	const FSoftObjectPath BodyPath = ResolveBody(Row.Body);
	const FString Model = Row.Model.TrimStartAndEnd();
	const bool bBoard = Model.Equals(TEXT("Prop"), ESearchCase::IgnoreCase) || Row.Services.Contains(TEXT("Board")) || R.Id.ToString().EndsWith(TEXT("Board"));
	const float NPCLift = FMath::Max(10.f, S->NPCCapsuleHalfHeight_cm);
	bool bGrounded = true;
	const FTransform Xf = MakeSpawnTransform(R, Row, NPCLift, &bGrounded);
	ADLTownNPC* NPC = World->SpawnActorDeferred<ADLTownNPC>(ADLTownNPC::StaticClass(), Xf, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!NPC)
	{
		return false;
	}
	NPC->InitFromSpawn(R.Id, BodyPath, bBoard, Row.Label, Row.Services);
	if (!bBoard)
	{
		FDLTownsfolkKey Look;
		UDLTownsfolkSubsystem* TF = UDLTownsfolkSubsystem::Get(this);
		if (TF && TF->MakeKeyForSpawn(R.RowKey, R.Id, R.RegionCode, /*bCrowd*/ false, /*Slot*/ 0, Look))
		{
			NPC->SetTownsfolk(Look);
		}
	}
	NPC->FinishSpawning(Xf);
	R.Actor = NPC;
	NoteGrounding(RecordIndex, Row.On, NPCLift, bGrounded);
	return true;
}

// =============================================================================================
// Objective -> ADLWorldSpawnPOI (only when the quest pack has no position)
// =============================================================================================

bool UDLWorldSpawnSubsystem::SpawnObjectivePOI(int32 RecordIndex, const FDLWorldSpawnRow& Row)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	UWorld* World = GetWorld();
	FRecord& R = Records[RecordIndex];
	if (!World)
	{
		return false;
	}
	// Quests resolve objective targets (Target or Location), e.g. Route_TibbsRace, not the objective row id.
	FString Target = Row.Note.TrimStartAndEnd();
	if (Target.IsEmpty())
	{
		Target = R.Id.ToString();
	}
	FName TargetName(*Target);
	FName ObjectiveType(*Row.Label.TrimStartAndEnd());

	// HF1: a Collect step's pickup point (DT_QuestItemSources 'Pickup', SourceId = this point id) is a usable prop:
	// the POI takes the point id, and using it hands over the quest item (FDLQuestItemHooks::OnInteract).
	if (ObjectiveType == FName(TEXT("Collect")) && FDLQuestItemHooks::IsPickupPoint(this, R.Id))
	{
		TargetName = R.Id;
		ObjectiveType = FName(TEXT("Interact"));
		Target = R.Id.ToString();
	}
	else if (S->ObjectiveTypesWithoutPOI.Contains(ObjectiveType))
	{
		return false;
	}
	for (const FString& Prefix : S->NonPlaceTargetPrefixes)
	{
		if (!Prefix.IsEmpty() && Target.StartsWith(Prefix, ESearchCase::CaseSensitive))
		{
			return false;
		}
	}
	if (SpawnedPOIIds.Contains(TargetName))
	{
		return false;   // another objective already made this place
	}
	if (const UDLQuestWorldSubsystem* QW = UDLQuestWorldSubsystem::Get(this))
	{
		if (QW->FindPOI(TargetName) || QW->FindNPC(TargetName))
		{
			return false;   // a live POI / NPC registered by the quest pack
		}
	}
	if (!S->bPOIEvenWithTablePosition)
	{
		if (const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this))
		{
			if (DB->FindPOI(TargetName))
			{
				return false;   // DT_QuestPOIs already places it
			}
		}
	}

	bool bGrounded = true;
	const FTransform Xf = MakeSpawnTransform(R, Row, 0.f, &bGrounded);
	ADLWorldSpawnPOI* POI = World->SpawnActorDeferred<ADLWorldSpawnPOI>(ADLWorldSpawnPOI::StaticClass(), Xf, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!POI)
	{
		return false;
	}
	POI->InitPOI(TargetName, Row.Radius_m, ObjectiveType, R.Id);
	POI->FinishSpawning(Xf);
	R.Actor = POI;
	NoteGrounding(RecordIndex, Row.On, 0.f, bGrounded);
	SpawnedPOIIds.Add(TargetName);
	return true;
}

// =============================================================================================
// Crowd / Wildlife -> areas of ADLAmbientAgent
// =============================================================================================

bool UDLWorldSpawnSubsystem::CreateArea(int32 RecordIndex, const FDLWorldSpawnRow& Row)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	FRecord& R = Records[RecordIndex];

	FArea A;
	A.RecordIndex = RecordIndex;
	A.Id = R.Id;
	A.bCrowd = R.Kind == EDLWorldSpawnKind::Crowd;
	A.bWater = Row.On == FName(TEXT("water"));
	const float Radius_m = Row.Radius_m > 0.f ? Row.Radius_m : (A.bCrowd ? S->CrowdRadius_m : 30.f);
	A.Radius_cm = FMath::Max(1.f, Radius_m) * 100.f;
	A.On = Row.On;
	A.Center = PlaceOnGround(R.Transform.GetLocation(), Row.On, 0.f, &A.bCenterGrounded);
	// ambient_life (8 Dec 2026): birds (crows, gulls, owls...) and swarms (butterflies, koi, embers) are drawn by
	// UDLAmbientLifeSubsystem on each player's machine: flying flocks and perched birds that take off. No walking agent.
	if (UDLAmbientLifeSubsystem::TakesWorldSpawnRow(Row))
	{
		UE_LOG(LogDLWorldSpawn, Verbose, TEXT("World spawns: %s (%s) is drawn by ambient life, no agents."), *R.Id.ToString(), *Row.Label);
		return false;
	}
	A.Body = Row.Body.TrimStartAndEnd();
	const FString Model = Row.Model.TrimStartAndEnd();
	// Particle swarms (pigeons, gulls, bats, fireflies, lanterns) are not walking agents, whatever Body the row names:
	// with a stray Body they walked around town as pigs and crows.
	if (Model.StartsWith(TEXT("Niagara"), ESearchCase::IgnoreCase) || Model.StartsWith(TEXT("ISM"), ESearchCase::IgnoreCase))
	{
		UE_LOG(LogDLWorldSpawn, Verbose, TEXT("World spawns: %s is a particle swarm (%s), no agents."), *R.Id.ToString(), *Model);
		return false;
	}
	A.bAnimal = Model.StartsWith(TEXT("Animal pack"), ESearchCase::IgnoreCase)
		|| A.Body.Contains(TEXT("AnimalVarietyPack")) || A.Body.Contains(TEXT("AfricanAnimalsPack")) || A.Body.Contains(TEXT("Realistic_Cow"));
	if (A.Body.IsEmpty())
	{
		UE_LOG(LogDLWorldSpawn, Verbose, TEXT("World spawns: %s has no Body (particle swarm), skipped."), *R.Id.ToString());
		return false;
	}
	if (A.bCrowd)
	{
		if (!FDLWorldSpawnParse::ParseDayNightCount(Row.Count, A.DayCount, A.NightCount))
		{
			UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: crowd %s count '%s' is not day/night."), *R.Id.ToString(), *Row.Count);
			return false;
		}
	}
	else if (!FDLWorldSpawnParse::ParseRange(Row.Count, A.CountMin, A.CountMax))
	{
		UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: wildlife %s count '%s' is not a range."), *R.Id.ToString(), *Row.Count);
		return false;
	}
	A.bEnabled = !R.Schedule.IsEvent();
	R.bEventPending = R.Schedule.IsEvent();
	R.bScheduleActive = IsRecordActiveNow(R);
	R.AreaIndex = Areas.Add(MoveTemp(A));
	return true;
}

void UDLWorldSpawnSubsystem::RefreshPlayerLocations()
{
	PlayerLocations.Reset();
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (Pawn)
		{
			PlayerLocations.Add(Pawn->GetActorLocation());
		}
	}
}

float UDLWorldSpawnSubsystem::NearestPlayerDistSq(const FVector& Location) const
{
	float Best = TNumericLimits<float>::Max();
	for (const FVector& P : PlayerLocations)
	{
		Best = FMath::Min(Best, static_cast<float>(FVector::DistSquared(P, Location)));
	}
	return Best;
}

void UDLWorldSpawnSubsystem::TickAreas(float DeltaTime)
{
	if (Areas.Num() == 0)
	{
		return;
	}
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	if (!bAreaPassRunning)
	{
		AreaPassTimer += DeltaTime;
		if (AreaPassTimer < S->AreaPassInterval_s)
		{
			return;
		}
		AreaPassTimer = 0.f;
		AreaCursor = 0;
		bAreaPassRunning = true;
		RefreshPlayerLocations();
	}
	int32 SpawnBudget = FMath::Max(1, S->AgentSpawnsPerTick);
	int32 Checks = FMath::Max(1, S->AreasPerTick);
	while (Checks-- > 0 && AreaCursor < Areas.Num())
	{
		UpdateArea(AreaCursor++, SpawnBudget);
	}
	if (AreaCursor >= Areas.Num())
	{
		bAreaPassRunning = false;
	}
}

int32 UDLWorldSpawnSubsystem::DesiredCount(FArea& Area) const
{
	if (!Area.bEnabled || !Records.IsValidIndex(Area.RecordIndex))
	{
		return 0;
	}
	const FRecord& R = Records[Area.RecordIndex];
	if (!R.Schedule.IsEvent() && !R.bScheduleActive)
	{
		return 0;
	}
	if (Area.bBlockedInTown)
	{
		return 0;
	}
	int32 N = 0;
	if (Area.bCrowd)
	{
		N = LastEnv.bNight ? Area.NightCount : Area.DayCount;
		if (Area.CountScale < 1.f && N > 0)
		{
			N = FMath::CeilToInt(N * Area.CountScale);
		}
	}
	else
	{
		if (Area.Rolled < 0)
		{
			Area.Rolled = FMath::RandRange(Area.CountMin, FMath::Max(Area.CountMin, Area.CountMax));
		}
		N = Area.Rolled;
	}
	return FMath::Clamp(N, 0, FMath::Max(0, UDLWorldSpawnSettings::Get()->MaxAgentsPerArea));
}

void UDLWorldSpawnSubsystem::ApplyTownRules(FArea& Area)
{
	// Whitie 5 Dec: no animals or wildlife inside towns, and the start square was far too crowded.
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(this);
	if (!WorldRules || !WorldRules->IsOpenWorld() || WorldRules->GetPlaces().Num() == 0)
	{
		return;   // places not loaded yet: try again next time a player comes near
	}
	Area.bTownRulesChecked = true;
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	if (S->bNoAnimalsInTowns && (!Area.bCrowd || Area.bAnimal))
	{
		if (const FDLWorldPlace* Town = WorldRules->FindSafeTownAt(Area.Center, (S->TownAnimalMargin_m * 100.f) + Area.Radius_cm))
		{
			Area.bBlockedInTown = true;
			++AreasBlockedInTowns;
			UE_LOG(LogDLWorldSpawn, Log, TEXT("World spawns: %s (%s) is inside the safe town %s, kept empty."),
				*Area.Id.ToString(), Area.bCrowd ? TEXT("animals") : TEXT("wildlife"), *Town->DisplayName);
			return;
		}
	}
	if (Area.bCrowd && S->StartCrowdScale < 1.f
		&& FVector::DistSquared2D(Area.Center, WorldRules->GetStartLocation()) <= FMath::Square(S->StartCrowdRadius_m * 100.f))
	{
		Area.CountScale = S->StartCrowdScale;
	}
}

void UDLWorldSpawnSubsystem::UpdateArea(int32 AreaIndex, int32& SpawnBudget)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	FArea& Area = Areas[AreaIndex];

	const int32 Before = Area.Agents.Num();
	Area.Agents.RemoveAll([](const TWeakObjectPtr<ADLAmbientAgent>& A) { return !A.IsValid(); });
	TotalAgents = FMath::Max(0, TotalAgents - (Before - Area.Agents.Num()));

	const float InSq = FMath::Square(S->AgentSpawnDistance_m * 100.f);
	const float OutSq = FMath::Square(FMath::Max(S->AgentDespawnDistance_m, S->AgentSpawnDistance_m) * 100.f);
	const float DistSq = NearestPlayerDistSq(Area.Center);
	if (!Area.bNear)
	{
		if (DistSq > InSq)
		{
			return;
		}
		Area.bNear = true;
		if (!Area.bCenterGrounded && Records.IsValidIndex(Area.RecordIndex))
		{
			// The terrain here was not loaded at startup: put the centre (agents' home) on it now that a player is near.
			Area.Center = PlaceOnGround(Records[Area.RecordIndex].Transform.GetLocation(), Area.On, 0.f, &Area.bCenterGrounded);
		}
		if (!Area.bTownRulesChecked)
		{
			ApplyTownRules(Area);
		}
	}
	else if (DistSq > OutSq)
	{
		ClearArea(Area);
		Area.bNear = false;
		Area.Rolled = -1;
		return;
	}

	const int32 Desired = DesiredCount(Area);
	if (Area.Agents.Num() > Desired)
	{
		// One per pass, so a schedule change thins the crowd out instead of popping everyone at once.
		if (ADLAmbientAgent* Last = Area.Agents.Last().Get())
		{
			Last->Destroy();
		}
		Area.Agents.Pop();
		TotalAgents = FMath::Max(0, TotalAgents - 1);
		return;
	}
	while (Area.Agents.Num() < Desired && SpawnBudget > 0 && TotalAgents < S->MaxAgentsTotal)
	{
		--SpawnBudget;
		if (!SpawnAgent(AreaIndex))
		{
			break;
		}
	}
}

bool UDLWorldSpawnSubsystem::SpawnAgent(int32 AreaIndex)
{
	UWorld* World = GetWorld();
	if (!World || !Areas.IsValidIndex(AreaIndex))
	{
		return false;
	}
	const FSoftObjectPath BodyPath = ResolveBody(Areas[AreaIndex].Body);
	FArea& Area = Areas[AreaIndex];
	if (BodyPath.IsNull())
	{
		UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: area %s body '%s' matches no skeletal mesh; area disabled."), *Area.Id.ToString(), *Area.Body);
		Area.bEnabled = false;
		return false;
	}
	// Townsfolk look first: without one, an old placeholder citizen body is not spawned at all (Whitie 6 Dec).
	FDLTownsfolkKey Look;
	bool bHasLook = false;
	if (Area.bCrowd && Records.IsValidIndex(Area.RecordIndex))
	{
		const FRecord& AR = Records[Area.RecordIndex];
		UDLTownsfolkSubsystem* TF = UDLTownsfolkSubsystem::Get(this);
		bHasLook = TF && TF->MakeKeyForSpawn(AR.RowKey, AR.Id, AR.RegionCode, /*bCrowd*/ true, Area.LookSerial, Look);
	}
	UDLTownsfolkSubsystem* TFCheck = UDLTownsfolkSubsystem::Get(this);
	if (!bHasLook && Area.bCrowd && TFCheck && TFCheck->CanMakeLooks())   // only rows that are really not people; never on a missing table
	{
		const UDLTownsfolkSettings* TS = UDLTownsfolkSettings::Get();
		const FString Body = BodyPath.ToString();
		if (TS->bRetireLegacyCrowdBodies && TS->LegacyCrowdBodyPrefixes.ContainsByPredicate([&Body](const FString& P) { return !P.IsEmpty() && Body.StartsWith(P, ESearchCase::IgnoreCase); }))
		{
			UE_LOG(LogDLWorldSpawn, Log, TEXT("World spawns: area %s uses old citizen body %s and has no townsfolk look; area switched off (bRetireLegacyCrowdBodies)."), *Area.Id.ToString(), *Body);
			Area.bEnabled = false;
			return false;
		}
	}
	FVector Loc;
	if (!PickRandomPointNear(Area.Center, Area.Radius_cm, Area.bWater, Loc))
	{
		Loc = Area.Center;
	}
	const FTransform Xf(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), Loc);
	ADLAmbientAgent* Agent = World->SpawnActorDeferred<ADLAmbientAgent>(ADLAmbientAgent::StaticClass(), Xf, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Agent)
	{
		return false;
	}
	Agent->InitAgent(this, AreaIndex, Area.Id, Area.Center, Area.Radius_cm, BodyPath, Area.bWater, Area.bCrowd);
	if (bHasLook)
	{
		Agent->SetTownsfolk(Look);
		++Area.LookSerial;
	}
	Agent->FinishSpawning(Xf);
	Area.Agents.Add(Agent);
	++TotalAgents;
	return true;
}

void UDLWorldSpawnSubsystem::ClearArea(FArea& Area)
{
	for (const TWeakObjectPtr<ADLAmbientAgent>& W : Area.Agents)
	{
		if (ADLAmbientAgent* A = W.Get())
		{
			A->Destroy();
		}
	}
	TotalAgents = FMath::Max(0, TotalAgents - Area.Agents.Num());
	Area.Agents.Reset();
}

bool UDLWorldSpawnSubsystem::RequestWanderPath(const FVector& From, const FVector& Home, float Radius_cm, bool bWater, TArray<FVector>& OutPoints)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	if (PathQueriesThisFrame >= FMath::Max(1, S->PathQueriesPerTick))
	{
		return false;
	}
	++PathQueriesThisFrame;
	OutPoints.Reset();

	FVector Dest;
	if (bWater)
	{
		if (!PickRandomPointNear(Home, Radius_cm, true, Dest))
		{
			return false;
		}
		OutPoints.Add(From);
		OutPoints.Add(FVector(Dest.X, Dest.Y, Home.Z));
		return true;
	}

	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	const ANavigationData* NavData = Nav ? Nav->GetDefaultNavDataInstance() : nullptr;
	if (Nav && NavData)
	{
		FNavLocation Pick;
		if (Nav->GetRandomPointInNavigableRadius(Home, Radius_cm, Pick))
		{
			Dest = Pick.Location;
			const float MaxLeg = FMath::Max(200.f, S->AgentMaxLeg_cm);
			if (FVector::Dist2D(From, Dest) > MaxLeg)
			{
				// Keep legs short: walk part of the way and pick again next time.
				FNavLocation Mid;
				const FVector Toward = From + (Dest - From).GetSafeNormal2D() * MaxLeg;
				Dest = Nav->ProjectPointToNavigation(Toward, Mid, FVector(200.f, 200.f, 500.f)) ? Mid.Location : Pick.Location;
			}
			FPathFindingQuery Query(this, *NavData, From, Dest);
			const FPathFindingResult Result = Nav->FindPathSync(Query);
			if (Result.IsSuccessful() && Result.Path.IsValid())
			{
				for (const FNavPathPoint& P : Result.Path->GetPathPoints())
				{
					OutPoints.Add(P.Location);
				}
				if (OutPoints.Num() >= 2)
				{
					return true;
				}
			}
			OutPoints.Reset();
		}
	}

	// No navmesh here: straight leg to a ground-traced point.
	if (!PickRandomPointNear(Home, Radius_cm, false, Dest))
	{
		return false;
	}
	OutPoints.Add(From);
	OutPoints.Add(Dest);
	return true;
}

// =============================================================================================
// Schedules
// =============================================================================================

UDLWorldSpawnSubsystem::FEnvSample UDLWorldSpawnSubsystem::SampleEnvironment() const
{
	FEnvSample E;
	E.bValid = true;
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	// Night follows the enemy director's flag (pushed by UDLWorldEnvironmentComponent::ServerSyncEnemyDirector, forced by
	// dl.EnemyAI.Night), the same flag Night spawners and NamedNightOnly read. Until the director has broadcast a change,
	// its flag may not be synced yet, so the environment's own IsNight (its source) is used.
	const UDLEnemyDirectorSubsystem* D = NightDirector.Get();
	if (!Env)
	{
		E.Hour = UDLWorldSpawnSettings::Get()->FallbackHour;
		E.bNight = D ? D->IsNight() : false;   // test maps: dl.EnemyAI.Night still switches night rows
		return E;
	}
	E.Hour = Env->GetTimeOfDayHours();
	E.bNight = (D && bDirectorNightKnown) ? D->IsNight() : Env->IsNight();
	E.Season = static_cast<int32>(Env->GetSeason());
	uint32 Hash = 0;
	for (const FName& Region : WeatherRegions)
	{
		Hash = HashCombine(Hash, GetTypeHash(Env->GetWeatherInRegion(Region)));
	}
	E.WeatherHash = Hash;
	return E;
}

void UDLWorldSpawnSubsystem::TickSchedules(float DeltaTime)
{
	ScheduleTimer -= DeltaTime;
	if (ScheduleTimer > 0.f && LastEnv.bValid)
	{
		return;
	}
	ScheduleTimer = FMath::Max(0.5f, UDLWorldSpawnSettings::Get()->ScheduleCheckInterval_s);
	const FEnvSample Now = SampleEnvironment();
	const bool bChanged = !LastEnv.bValid
		|| FMath::FloorToInt(Now.Hour) != FMath::FloorToInt(LastEnv.Hour)
		|| Now.bNight != LastEnv.bNight
		|| Now.Season != LastEnv.Season
		|| Now.WeatherHash != LastEnv.WeatherHash;
	LastEnv = Now;
	if (bChanged)
	{
		ApplySchedules();
	}
}

bool UDLWorldSpawnSubsystem::IsWeatherOnFor(const FRecord& R) const
{
	if (!R.Schedule.IsWeather())
	{
		return false;
	}
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	if (!Env)
	{
		return false;
	}
	const FName Region = R.EnvRegion.IsNone() ? Env->GetRegionAt(R.Transform.GetLocation()) : R.EnvRegion;
	return UDLWorldSpawnSettings::Get()->WeatherMatchesKeyword(R.Schedule.WeatherKeyword, Env->GetWeatherInRegion(Region));
}

bool UDLWorldSpawnSubsystem::IsRecordActiveNow(const FRecord& R) const
{
	const FEnvSample E = LastEnv.bValid ? LastEnv : SampleEnvironment();
	return R.Schedule.IsActive(E.Hour, E.bNight, IsWeatherOnFor(R), E.Season, DLWorldSpawnSubsystemPrivate::WorldSpawnDayParts());
}

void UDLWorldSpawnSubsystem::ApplySchedules()
{
	UDLEnemyDirectorSubsystem* D = UDLEnemyDirectorSubsystem::Get(this);
	TArray<int32> FreshWaves;
	for (int32 Index = 0; Index < Records.Num(); ++Index)
	{
		FRecord& R = Records[Index];
		if (R.Schedule.IsAlways() || R.Schedule.IsEvent())
		{
			continue;
		}
		const bool bActive = IsRecordActiveNow(R);
		const bool bChanged = bActive != R.bScheduleActive;
		R.bScheduleActive = bActive;
		if (!R.GateKey.IsNone() && D)
		{
			D->SetEventActive(R.GateKey, bActive);   // the spawner removes its idle members itself when this goes off
		}
		if (bChanged && Areas.IsValidIndex(R.AreaIndex))
		{
			Areas[R.AreaIndex].Rolled = -1;          // wildlife rolls a fresh head count
		}
		if (bChanged && bActive && R.bOneOffWave && !R.GateKey.IsNone())
		{
			FreshWaves.Add(Index);
		}
	}

	// Respawn_s "0" = one-off wave per activation: killed members stay dead while the schedule is on (NoRespawnSeconds),
	// and the next activation (next night, next storm) brings a fresh wave from a new spawner. A spawner that still has
	// living members (a fight that outlasted the schedule) is kept.
	for (const int32 Index : FreshWaves)
	{
		ADLEnemySpawner* Old = Cast<ADLEnemySpawner>(Records[Index].Actor.Get());
		if (Old && Old->GetPackLeader())
		{
			continue;
		}
		const FDLWorldSpawnRow* Row = SpawnTable ? SpawnTable->FindRow<FDLWorldSpawnRow>(Records[Index].RowKey, DLWorldSpawnSubsystemPrivate::WorldSpawnContext, false) : nullptr;
		if (!Row)
		{
			continue;
		}
		if (Old)
		{
			Old->Destroy();
		}
		Records[Index].Actor.Reset();
		SpawnEnemySpawner(Index, *Row, false);
	}
}

// =============================================================================================
// Events
// =============================================================================================

bool UDLWorldSpawnSubsystem::SpawnEventById(FName Id)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client || !SpawnTable)
	{
		return false;
	}
	TArray<int32> Indices;
	RecordsById.MultiFind(Id, Indices);
	bool bAny = false;
	for (const int32 Index : Indices)
	{
		if (!Records.IsValidIndex(Index) || !Records[Index].bEventPending)
		{
			continue;
		}
		const FDLWorldSpawnRow* Row = SpawnTable->FindRow<FDLWorldSpawnRow>(Records[Index].RowKey, DLWorldSpawnSubsystemPrivate::WorldSpawnContext, false);
		if (!Row)
		{
			continue;
		}
		bool bOk = false;
		switch (Records[Index].Kind)
		{
		case EDLWorldSpawnKind::Group:
		case EDLWorldSpawnKind::Named:
			bOk = SpawnEnemySpawner(Index, *Row, true);
			break;
		case EDLWorldSpawnKind::NPC:
			bOk = SpawnTownNPC(Index, *Row);
			break;
		case EDLWorldSpawnKind::Crowd:
		case EDLWorldSpawnKind::Wildlife:
			if (Areas.IsValidIndex(Records[Index].AreaIndex))
			{
				Areas[Records[Index].AreaIndex].bEnabled = true;
				bOk = true;
			}
			break;
		default:
			break;
		}
		if (bOk)
		{
			Records[Index].bEventPending = false;
			bAny = true;
		}
	}
	UE_LOG(LogDLWorldSpawn, Log, TEXT("World spawns: event %s %s."), *Id.ToString(), bAny ? TEXT("spawned") : TEXT("not spawned (unknown id, not an Event row, or already up)"));
	return bAny;
}

bool UDLWorldSpawnSubsystem::DespawnEventById(FName Id)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		return false;
	}
	TArray<int32> Indices;
	RecordsById.MultiFind(Id, Indices);
	bool bAny = false;
	for (const int32 Index : Indices)
	{
		if (!Records.IsValidIndex(Index))
		{
			continue;
		}
		FRecord& R = Records[Index];
		if (!R.Schedule.IsEvent() || R.bEventPending)
		{
			continue;
		}
		if (AActor* A = R.Actor.Get())
		{
			A->Destroy();
		}
		R.Actor.Reset();
		if (Areas.IsValidIndex(R.AreaIndex))
		{
			ClearArea(Areas[R.AreaIndex]);
			Areas[R.AreaIndex].bEnabled = false;
			Areas[R.AreaIndex].bNear = false;
		}
		R.bEventPending = true;
		bAny = true;
	}
	return bAny;
}

// =============================================================================================
// Helpers
// =============================================================================================

FName UDLWorldSpawnSubsystem::RegionIdFor(FName RegionCode) const
{
	const FName* Found = UDLWorldSpawnSettings::Get()->RegionIdByCode.Find(RegionCode);
	return Found ? *Found : RegionCode;
}

int32 UDLWorldSpawnSubsystem::FindRecordIndex(FName Id) const
{
	const int32* Found = RecordsById.Find(Id);
	return Found ? *Found : INDEX_NONE;
}

bool UDLWorldSpawnSubsystem::TraceGround(const FVector& Location, FVector& OutGround) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLWorldSpawnGround), false);
	const FCollisionObjectQueryParams Objects(ECC_WorldStatic);
	const FVector Start = Location + FVector(0.f, 0.f, S->GroundSnapUp_cm);
	const FVector End = Location - FVector(0.f, 0.f, S->GroundSnapDown_cm);
	for (int32 Attempt = 0; Attempt < 4; ++Attempt)
	{
		FHitResult Hit;
		if (!World->LineTraceSingleByObjectType(Hit, Start, End, Objects, Params))
		{
			return false;
		}
		// Water is not ground. Over terrain that is not streamed in yet, the only thing under a town is the ocean at
		// sea level: NPCs were put there, 45 m under Hearthmere and at Z = 88 all over the map.
		if (AActor* HitActor = Hit.GetActor(); HitActor && HitActor->IsA<AWaterBody>())
		{
			Params.AddIgnoredActor(HitActor);
			continue;
		}
		OutGround = Hit.ImpactPoint;
		return true;
	}
	return false;
}

FVector UDLWorldSpawnSubsystem::PlaceOnGround(const FVector& Location, FName On, float LiftAbove_cm, bool* bOutGrounded) const
{
	const FVector Lift(0.f, 0.f, LiftAbove_cm);
	if (bOutGrounded)
	{
		*bOutGrounded = true;
	}
	if (On == FName(TEXT("water")) || On == FName(TEXT("table")))
	{
		return Location + Lift;   // water surface / decks, roofs, rails: the table height is the truth
	}
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	UWorld* World = GetWorld();
	if (!World)
	{
		return Location + Lift;
	}
	if (const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		FNavLocation Projected;
		if (Nav->GetDefaultNavDataInstance() &&
			Nav->ProjectPointToNavigation(Location, Projected, FVector(150.f, 150.f, FMath::Max(S->GroundSnapUp_cm, S->GroundSnapDown_cm))))
		{
			return Projected.Location + Lift;
		}
	}
	FVector Ground;
	if (TraceGround(Location, Ground))
	{
		return Ground + Lift;
	}
	// Nothing under the point: its terrain cell is not loaded. The baked table height stands on the carved ground, so
	// keep it; TickGrounding refines it when a player comes near.
	if (bOutGrounded)
	{
		*bOutGrounded = false;
	}
	return Location + Lift;
}

void UDLWorldSpawnSubsystem::NoteGrounding(int32 RecordIndex, FName On, float LiftAbove_cm, bool bGrounded)
{
	if (!Records.IsValidIndex(RecordIndex))
	{
		return;
	}
	FRecord& R = Records[RecordIndex];
	R.On = On;
	R.GroundLift_cm = LiftAbove_cm;
	R.bGrounded = bGrounded;
	if (!bGrounded)
	{
		UngroundedRecords.AddUnique(RecordIndex);
	}
}

void UDLWorldSpawnSubsystem::TickGrounding(float DeltaTime)
{
	if (UngroundedRecords.Num() == 0)
	{
		return;
	}
	GroundingTimer += DeltaTime;
	if (GroundingTimer < 1.f)
	{
		return;
	}
	GroundingTimer = 0.f;
	RefreshPlayerLocations();
	if (PlayerLocations.Num() == 0)
	{
		return;
	}
	// Within this of a player the terrain cells are streamed in (WP loading range of the main grid is larger).
	const float NearSq = FMath::Square(DLWorldSpawnSubsystemPrivate::GroundRetryRadius_cm);
	int32 Budget = 32;
	for (int32 i = UngroundedRecords.Num() - 1; i >= 0 && Budget > 0; --i)
	{
		const int32 Index = UngroundedRecords[i];
		if (!Records.IsValidIndex(Index))
		{
			UngroundedRecords.RemoveAtSwap(i);
			continue;
		}
		FRecord& R = Records[Index];
		AActor* Actor = R.Actor.Get();
		if (!Actor)
		{
			UngroundedRecords.RemoveAtSwap(i);   // despawned (event row ended): its next spawn grounds again
			continue;
		}
		if (NearestPlayerDistSq(R.Transform.GetLocation()) > NearSq)
		{
			continue;
		}
		--Budget;
		bool bGrounded = false;
		const FVector Loc = PlaceOnGround(R.Transform.GetLocation(), R.On, R.GroundLift_cm, &bGrounded);
		if (!bGrounded)
		{
			continue;   // still nothing (a cave mouth, a gap): try again next second
		}
		R.bGrounded = true;
		UngroundedRecords.RemoveAtSwap(i);
		++GroundedLater;
		if (!FVector(Actor->GetActorLocation() - Loc).IsNearlyZero(1.f))
		{
			// Town NPCs do not replicate movement (they never move): switch it on so clients that already received
			// the NPC see the corrected spot too.
			if (Actor->GetIsReplicated() && !Actor->IsReplicatingMovement())
			{
				Actor->SetReplicatingMovement(true);
			}
			Actor->SetActorLocation(Loc, false, nullptr, ETeleportType::TeleportPhysics);
			Actor->ForceNetUpdate();
			UE_LOG(LogDLWorldSpawn, Verbose, TEXT("World spawns: %s put on the ground at %s."), *R.Id.ToString(), *Loc.ToString());
		}
	}
}

bool UDLWorldSpawnSubsystem::PickRandomPointNear(const FVector& Home, float Radius_cm, bool bWater, FVector& Out) const
{
	const FVector2D Offset = FMath::RandPointInCircle(FMath::Max(1.f, Radius_cm));
	const FVector Flat = Home + FVector(Offset.X, Offset.Y, 0.f);
	if (bWater)
	{
		Out = Flat;
		return true;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	if (const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		FNavLocation Pick;
		if (Nav->GetDefaultNavDataInstance() && Nav->GetRandomPointInNavigableRadius(Home, Radius_cm, Pick))
		{
			Out = Pick.Location;
			return true;
		}
	}
	FVector Ground;
	if (TraceGround(Flat, Ground))
	{
		Out = Ground;
		return true;
	}
	Out = Flat;
	return true;
}

FTransform UDLWorldSpawnSubsystem::MakeSpawnTransform(const FRecord& R, const FDLWorldSpawnRow& Row, float LiftAbove_cm, bool* bOutGrounded) const
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	const FVector Loc = PlaceOnGround(R.Transform.GetLocation(), Row.On, LiftAbove_cm, bOutGrounded);
	const float PointYaw = static_cast<float>(R.Transform.Rotator().Yaw);
	const float Yaw = (S->bPreferPointRotation && !FMath::IsNearlyZero(PointYaw, 0.01f)) ? PointYaw : S->YawSign * Row.Yaw;
	return FTransform(FRotator(0.f, Yaw, 0.f), Loc);
}

FSoftObjectPath UDLWorldSpawnSubsystem::ResolveBody(const FString& Body)
{
	const FString B = Body.TrimStartAndEnd();
	if (B.IsEmpty())
	{
		return FSoftObjectPath();
	}
	if (!FDLWorldSpawnParse::IsBodyPattern(B))
	{
		TArray<FString> Choices;
		UDLWorldSpawnSettings::Get()->GetBodyChoices(B, Choices);
		return Choices.Num() ? FSoftObjectPath(Choices[FMath::RandHelper(Choices.Num())]) : FSoftObjectPath();
	}

	// "@Folder/Prefix*": every SkeletalMesh in /Game/Folder whose name matches, cached per pattern. BodyVariants may
	// add more patterns or plain meshes to the same body ("SK_citizen_female_*" + "SK_citizen_male_*").
	const TArray<FSoftObjectPath>* Cached = BodyPatternCache.Find(B);
	if (!Cached)
	{
		TArray<FString> Sources;
		Sources.Add(B);
		for (const FDLWorldSpawnBodyVariants& V : UDLWorldSpawnSettings::Get()->BodyVariants)
		{
			if (V.Body.TrimStartAndEnd().Equals(B, ESearchCase::IgnoreCase))
			{
				for (const FString& Alt : V.Alternatives)
				{
					const FString A = Alt.TrimStartAndEnd();
					if (!A.IsEmpty()) { Sources.AddUnique(A); }
				}
				break;
			}
		}

		TArray<FSoftObjectPath> Found;
		IAssetRegistry* AR = IAssetRegistry::Get();
		for (const FString& Source : Sources)
		{
			if (!FDLWorldSpawnParse::IsBodyPattern(Source))
			{
				Found.AddUnique(FSoftObjectPath(FDLWorldSpawnParse::ToObjectPath(Source)));
				continue;
			}
			FString PackagePath, Wildcard;
			if (!AR || !FDLWorldSpawnParse::SplitBodyPattern(Source, PackagePath, Wildcard))
			{
				continue;
			}
			FARFilter Filter;
			Filter.PackagePaths.Add(FName(*PackagePath));
			Filter.ClassPaths.Add(USkeletalMesh::StaticClass()->GetClassPathName());
			Filter.bRecursivePaths = false;
			TArray<FAssetData> Assets;
			AR->GetAssets(Filter, Assets);
			int32 Matches = 0;
			for (const FAssetData& A : Assets)
			{
				if (A.AssetName.ToString().MatchesWildcard(Wildcard))
				{
					Found.AddUnique(A.GetSoftObjectPath());
					++Matches;
				}
			}
			if (Matches == 0 && !AR->IsLoadingAssets())
			{
				UE_LOG(LogDLWorldSpawn, Warning, TEXT("World spawns: body pattern '%s' matches no SkeletalMesh in %s (cooked? see README)."), *Source, *PackagePath);
			}
		}
		Found.Sort([](const FSoftObjectPath& X, const FSoftObjectPath& Y) { return X.ToString() < Y.ToString(); });
		if (Found.Num() == 0 && AR && AR->IsLoadingAssets())
		{
			return FSoftObjectPath();   // editor still scanning: try again later, do not cache the miss
		}
		Cached = &BodyPatternCache.Add(B, MoveTemp(Found));
	}
	return Cached->Num() ? (*Cached)[FMath::RandHelper(Cached->Num())] : FSoftObjectPath();
}

// =============================================================================================
// Stats + console
// =============================================================================================

void UDLWorldSpawnSubsystem::LogSummary() const
{
	const UWorld* World = GetWorld();
	const double Took = World ? World->GetTimeSeconds() - StartupBeganAt : 0.0;
	UE_LOG(LogDLWorldSpawn, Log, TEXT("World spawns: startup done in %.1f s (game time)."), Took);
	TArray<FString> Lines;
	BuildStatsString().ParseIntoArrayLines(Lines);
	for (const FString& L : Lines)
	{
		UE_LOG(LogDLWorldSpawn, Log, TEXT("%s"), *L);
	}
}

FString UDLWorldSpawnSubsystem::BuildStatsString() const
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	FString Out = FString::Printf(TEXT("World spawns: %d records, %d points still queued, %d missing rows, %d kind mismatches, %d unknown schedules\n"),
		Records.Num(), FMath::Max(0, Pending.Num() - PendingCursor), MissingRows, KindMismatches, UnknownSchedules);

	int32 Live[8] = {};
	int32 EventsPending = 0;
	for (const FRecord& R : Records)
	{
		if (R.Actor.IsValid()) { ++Live[DLWorldSpawnSubsystemPrivate::WorldSpawnKindIndex(R.Kind)]; }
		if (R.bEventPending) { ++EventsPending; }
	}
	for (int32 K = 1; K < 8; ++K)
	{
		const EDLWorldSpawnKind Kind = static_cast<EDLWorldSpawnKind>(K);
		Out += FString::Printf(TEXT("  %-10s points %4d  made %4d  skipped %4d  live actors %4d\n"),
			*DLWorldSpawnSubsystemPrivate::WorldSpawnKindName(Kind), CountByKind[K], SpawnedByKind[K], SkippedByKind[K], Live[K]);
	}
	Out += FString::Printf(TEXT("  grounding: %d waiting for their terrain to stream in, %d put on the ground later\n"),
		UngroundedRecords.Num(), GroundedLater);
	Out += FString::Printf(TEXT("  town rules: %d wildlife/animal areas kept out of safe towns\n"), AreasBlockedInTowns);
	int32 Near = 0, Disabled = 0;
	for (const FArea& A : Areas)
	{
		if (A.bNear) { ++Near; }
		if (!A.bEnabled) { ++Disabled; }
	}
	Out += FString::Printf(TEXT("  areas %d (near a player %d, off %d), agents %d / %d, players %d, event rows waiting %d, POIs %d\n"),
		Areas.Num(), Near, Disabled, TotalAgents, S->MaxAgentsTotal, PlayerLocations.Num(), EventsPending, SpawnedPOIIds.Num());
	Out += FString::Printf(TEXT("  clock %.2f h, %s, season %d, weather regions %d, body patterns cached %d\n"),
		LastEnv.Hour, LastEnv.bNight ? TEXT("night") : TEXT("day"), LastEnv.Season, WeatherRegions.Num(), BodyPatternCache.Num());
	Out += FString::Printf(TEXT("  night source %s, animals owned by %s, points gathered %d\n"),
		bDirectorNightKnown ? TEXT("enemy director") : TEXT("environment"),
		OwnsAmbientAnimals() ? TEXT("world spawns (old wildlife off)") : TEXT("old wildlife too"), GatheredPointPaths.Num());
	return Out;
}

static void WorldSpawnConsoleCommand(const TArray<FString>& Args, UWorld* World)
{
	UDLWorldSpawnSubsystem* Sub = World ? World->GetSubsystem<UDLWorldSpawnSubsystem>() : nullptr;
	if (!Sub || World->GetNetMode() == NM_Client)
	{
		UE_LOG(LogDLWorldSpawn, Display, TEXT("DL.Spawns: no world spawns here (they run on the server: use the host or the server console)."));
		return;
	}
	if (Args.Num() >= 2 && Args[0].Equals(TEXT("Event"), ESearchCase::IgnoreCase))
	{
		Sub->SpawnEventById(FName(*Args[1]));
		return;
	}
	if (Args.Num() >= 2 && Args[0].Equals(TEXT("Despawn"), ESearchCase::IgnoreCase))
	{
		const bool bOk = Sub->DespawnEventById(FName(*Args[1]));
		UE_LOG(LogDLWorldSpawn, Display, TEXT("DL.Spawns: despawn %s %s."), *Args[1], bOk ? TEXT("done") : TEXT("found nothing"));
		return;
	}
	TArray<FString> Lines;
	Sub->BuildStatsString().ParseIntoArrayLines(Lines);
	for (const FString& L : Lines)
	{
		UE_LOG(LogDLWorldSpawn, Display, TEXT("%s"), *L);
	}
}

static FAutoConsoleCommandWithWorldAndArgs GDLWorldSpawnStatsCmd(
	TEXT("DL.Spawns"),
	TEXT("World spawn stats. 'DL.Spawns Event <Id>' spawns an Event row, 'DL.Spawns Despawn <Id>' removes it. Server/host only."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&WorldSpawnConsoleCommand));
