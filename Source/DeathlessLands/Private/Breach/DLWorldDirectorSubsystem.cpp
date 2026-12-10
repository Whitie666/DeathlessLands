#include "Breach/DLWorldDirectorSubsystem.h"

#include "Core/DLBalance.h"
#include "Breach/DLBreachAnchor.h"
#include "Breach/DLBreachPortal.h"
#include "Breach/DLBreachSettings.h"
#include "Breach/DLBreachSpawn.h"
#include "Breach/DLTown.h"
#include "Breach/DLTownRaid.h"
#include "Breach/DLWorldEventsComponent.h"
#include "Breach/DLWorldEventsSave.h"
#include "AI/DLEnemyBrainComponent.h"
#include "World/WorldTypes.h"   // FWorldRegionsRow, FWorldBossesRow (world pack)
#include "Quests/DLQuestEvents.h" // quests pack: CloseBreach objectives
#include "Social/DLSocialSettings.h" // social pack: WorldBoss actor tag
#include "Inventory/DLLootDistributionSubsystem.h"
#include "Characters/DLCharacterBase.h"
#include "Game/DLMenuGameMode.h"
#include "CoreSystems/DLCoreTypes.h" // DLSave::WorldSlot

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"

#define LOCTEXT_NAMESPACE "DLBreach"

DECLARE_CYCLE_STAT(TEXT("DL World Director"), STAT_DLWorldDirector, STATGROUP_Game);

// ---- Lifetime --------------------------------------------------------------------------------------

UDLWorldDirectorSubsystem* UDLWorldDirectorSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLWorldDirectorSubsystem>() : nullptr;
}

bool UDLWorldDirectorSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void UDLWorldDirectorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	SlotsInUse.Init(false, FMath::Max(1, UDLBreachSettings::Get()->MaxSlots));
}

void UDLWorldDirectorSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// The main-menu world (ADLMenuGameMode) is a standalone Game world too: it must never load, tick or save the
	// world-events state (it has no towns, so its save would wipe them). The GameMode exists before BeginPlay.
	const bool bMenuWorld = InWorld.GetAuthGameMode() && InWorld.GetAuthGameMode()->IsA<ADLMenuGameMode>();
	bServer = InWorld.GetNetMode() != NM_Client && !bMenuWorld;
	if (!bServer)
	{
		return;
	}
	LoadTables();
	BuildRegionGraph();
	Load();
	TearDownHandle = FWorldDelegates::OnWorldBeginTearDown.AddUObject(this, &UDLWorldDirectorSubsystem::HandleWorldBeginTearDown);
	GetEvents();   // make sure the GameState has the replicated component
}

void UDLWorldDirectorSubsystem::HandleWorldBeginTearDown(UWorld* InWorld)
{
	if (InWorld != GetWorld() || bShutdownSaved)
	{
		return;
	}
	if (bServer && bLoaded)
	{
		SaveNow(true);
		bShutdownSaved = true;
	}
}

void UDLWorldDirectorSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldBeginTearDown.Remove(TearDownHandle);
	TearDownHandle.Reset();
	if (bServer && bLoaded && !bShutdownSaved)
	{
		SaveNow(true);
	}
	Anchors.Reset();
	Breaches.Reset();
	Portals.Reset();
	Towns.Reset();
	Lanes.Reset();
	Raids.Reset();
	Bosses.Reset();
	PlayerPawns.Reset();
	Super::Deinitialize();
}

TStatId UDLWorldDirectorSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLWorldDirectorSubsystem, STATGROUP_Tickables);
}

void UDLWorldDirectorSubsystem::LoadTables()
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	TiersTable = S->TiersTable.LoadSynchronous();
	ModifiersTable = S->ModifiersTable.LoadSynchronous();
	ThemesTable = S->ThemesTable.LoadSynchronous();
	RoomsTable = S->RoomsTable.LoadSynchronous();
	DefensesTable = S->DefensesTable.LoadSynchronous();
	DefenseBehavioursTable = S->DefenseBehavioursTable.LoadSynchronous();
	ServicesTable = S->TownServicesTable.LoadSynchronous();
	RareBossTable = S->RareBossesTable.LoadSynchronous();
	RegionsTable = S->RegionsTable.LoadSynchronous();
	WorldBossTable = S->WorldBossesTable.LoadSynchronous();
	if (!TiersTable || !ThemesTable || !RoomsTable || !RegionsTable)
	{
		UE_LOG(LogTemp, Error, TEXT("DL World Director: set the Breach tables in Project Settings > Game > DeathlessLands Breaches & Raids"));
	}
}

UDLWorldEventsComponent* UDLWorldDirectorSubsystem::GetEvents() const
{
	UWorld* World = GetWorld();
	AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	if (!GS)
	{
		return nullptr;
	}
	UDLWorldEventsComponent* C = GS->FindComponentByClass<UDLWorldEventsComponent>();
	if (!C && bServer)
	{
		// Runtime-added replicated component (works, but adding it to BP_GameState is cleaner).
		C = NewObject<UDLWorldEventsComponent>(GS, TEXT("DLWorldEvents"));
		C->SetIsReplicated(true);
		C->RegisterComponent();
	}
	return C;
}

// ---- Tables ------------------------------------------------------------------------------------------

const FDLBreachTierRow* UDLWorldDirectorSubsystem::GetTierRow(EDLBreachTier Tier) const
{
	return TiersTable ? TiersTable->FindRow<FDLBreachTierRow>(DLBreach::TierRowName(Tier), TEXT("DLDirector"), false) : nullptr;
}

const FDLBreachModifierRow* UDLWorldDirectorSubsystem::GetModifierRow(FName Id) const
{
	return ModifiersTable ? ModifiersTable->FindRow<FDLBreachModifierRow>(Id, TEXT("DLDirector"), false) : nullptr;
}

const FDLBreachThemeRow* UDLWorldDirectorSubsystem::GetThemeRow(FName Id) const
{
	return ThemesTable ? ThemesTable->FindRow<FDLBreachThemeRow>(Id, TEXT("DLDirector"), false) : nullptr;
}

const FWorldRegionsRow* UDLWorldDirectorSubsystem::GetRegionRow(FName RegionId) const
{
	return RegionsTable ? RegionsTable->FindRow<FWorldRegionsRow>(RegionId, TEXT("DLDirector"), false) : nullptr;
}

// ---- Regions -------------------------------------------------------------------------------------------

FName UDLWorldDirectorSubsystem::GetRegionAt(const FVector& Location) const
{
	// Table metres: X east, Y north. UE cm: (X*100, -Y*100).
	const double Xm = Location.X / 100.0;
	const double Ym = -Location.Y / 100.0;
	FName Best;
	double BestArea = TNumericLimits<double>::Max();
	if (!RegionsTable)
	{
		return Best;
	}
	for (const TPair<FName, uint8*>& It : RegionsTable->GetRowMap())
	{
		const FWorldRegionsRow* R = reinterpret_cast<const FWorldRegionsRow*>(It.Value);
		if (Xm >= R->XMin && Xm <= R->XMax && Ym >= R->YMin && Ym <= R->YMax)
		{
			const double Area = double(R->XMax - R->XMin) * double(R->YMax - R->YMin);
			if (Area < BestArea) { BestArea = Area; Best = It.Key; }
		}
	}
	return Best;
}

void UDLWorldDirectorSubsystem::BuildRegionGraph()
{
	RegionIds.Reset();
	RegionNeighbours.Reset();
	if (!RegionsTable)
	{
		return;
	}
	TArray<TPair<FName, const FWorldRegionsRow*>> Rows;
	for (const TPair<FName, uint8*>& It : RegionsTable->GetRowMap())
	{
		Rows.Add({ It.Key, reinterpret_cast<const FWorldRegionsRow*>(It.Value) });
		RegionIds.Add(It.Key);
	}
	// Two regions touch when their boxes share an edge at least 100 m long (50 m tolerance for gaps).
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		for (int32 j = i + 1; j < Rows.Num(); ++j)
		{
			const FWorldRegionsRow& A = *Rows[i].Value;
			const FWorldRegionsRow& B = *Rows[j].Value;
			const int32 GapX = FMath::Max(A.XMin - B.XMax, B.XMin - A.XMax);
			const int32 GapY = FMath::Max(A.YMin - B.YMax, B.YMin - A.YMax);
			const int32 OverlapX = FMath::Min(A.XMax, B.XMax) - FMath::Max(A.XMin, B.XMin);
			const int32 OverlapY = FMath::Min(A.YMax, B.YMax) - FMath::Max(A.YMin, B.YMin);
			const bool bTouch = (GapX <= 50 && OverlapY > 100) || (GapY <= 50 && OverlapX > 100);
			if (bTouch)
			{
				RegionNeighbours.FindOrAdd(Rows[i].Key).AddUnique(Rows[j].Key);
				RegionNeighbours.FindOrAdd(Rows[j].Key).AddUnique(Rows[i].Key);
			}
		}
	}
}

int32 UDLWorldDirectorSubsystem::RegionDistance(FName A, FName B) const
{
	if (A == B)
	{
		return 0;
	}
	TMap<FName, int32> Dist;
	TArray<FName> Queue;
	Dist.Add(A, 0);
	Queue.Add(A);
	for (int32 Head = 0; Head < Queue.Num(); ++Head)
	{
		const FName Cur = Queue[Head];
		const int32 D = Dist[Cur];
		if (const TArray<FName>* N = RegionNeighbours.Find(Cur))
		{
			for (const FName& Next : *N)
			{
				if (Dist.Contains(Next)) { continue; }
				if (Next == B) { return D + 1; }
				Dist.Add(Next, D + 1);
				Queue.Add(Next);
			}
		}
	}
	return INDEX_NONE;
}

// ---- Players ---------------------------------------------------------------------------------------------

void UDLWorldDirectorSubsystem::RefreshPlayers()
{
	PlayerPawns.Reset();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (PC && PC->GetPawn())
		{
			PlayerPawns.Add(PC->GetPawn());
		}
	}
}

int32 UDLWorldDirectorSubsystem::GetHeroLevel(const APawn* Pawn) const
{
	if (!Pawn)
	{
		return 1;
	}
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	if (S->PlayerLevelAttribute.IsValid())
	{
		if (const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn))
		{
			bool bFound = false;
			const float L = ASC->GetGameplayAttributeValue(S->PlayerLevelAttribute, bFound);
			if (bFound) { return FMath::Max(1, FMath::RoundToInt(L)); }
		}
	}
	const UObject* Sources[] = { Pawn->GetPlayerState(), Pawn };
	for (const UObject* Src : Sources)
	{
		if (Src && Src->GetClass()->ImplementsInterface(UDLPlayerLevelSource::StaticClass()))
		{
			return FMath::Max(1, IDLPlayerLevelSource::Execute_GetHeroLevel(Src));
		}
	}
	// Prototype heroes: the server-authoritative CharacterLevel (no IDLPlayerLevelSource implementer exists).
	if (const ADLCharacterBase* Hero = Cast<ADLCharacterBase>(Pawn))
	{
		return FMath::Max(1, Hero->GetCharacterLevel());
	}
	return 1;
}

int32 UDLWorldDirectorSubsystem::GetHighestHeroLevel() const
{
	int32 Best = 1;
	for (const TWeakObjectPtr<APawn>& W : PlayerPawns)
	{
		Best = FMath::Max(Best, GetHeroLevel(W.Get()));
	}
	return Best;
}

bool UDLWorldDirectorSubsystem::IsBreachGateOpen() const
{
	return PassesBreachLevelGate(GetHighestHeroLevel(), UDLBreachSettings::Get()->MinHeroLevelForBreaches);
}

float UDLWorldDirectorSubsystem::DistanceToNearestPlayer(const FVector& Location) const
{
	float Best = TNumericLimits<float>::Max();
	for (const TWeakObjectPtr<APawn>& W : PlayerPawns)
	{
		if (const APawn* P = W.Get()) { Best = FMath::Min(Best, static_cast<float>(FVector::Dist(P->GetActorLocation(), Location))); }
	}
	return Best;
}

bool UDLWorldDirectorSubsystem::IsRegionOccupiedNearby(FName RegionId) const
{
	for (const TWeakObjectPtr<APawn>& W : PlayerPawns)
	{
		if (const APawn* P = W.Get())
		{
			const int32 D = RegionDistance(GetRegionAt(P->GetActorLocation()), RegionId);
			if (D != INDEX_NONE && D <= 1) { return true; }
		}
	}
	return false;
}

// ---- Tick ------------------------------------------------------------------------------------------------

void UDLWorldDirectorSubsystem::Tick(float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_DLWorldDirector);
	if (!bServer)
	{
		return;
	}
	UWorld* World = GetWorld();
	const double Real = World->GetTimeSeconds();
	if (Real >= NextPlayerRefresh)
	{
		NextPlayerRefresh = Real + 0.5;
		RefreshPlayers();
	}
	if (!bLoaded)
	{
		ApplyLoaded();
		bLoaded = true;
	}

	const int32 Online = PlayerPawns.Num();
	if (Online > 0 && LastOnlineCount == 0)
	{
		SessionStart = ActiveTime;   // a new session: the 15-minute no-raid window starts again
	}
	if (Online == 0 && LastOnlineCount > 0)
	{
		SaveNow();                   // last player left: everything pauses, save the paused state
	}
	LastOnlineCount = Online;
	if (Online == 0)
	{
		return;                      // Whitie: nobody online = nothing progresses
	}
	ActiveTime += DeltaTime;

	for (const TWeakObjectPtr<APawn>& W : PlayerPawns)
	{
		if (const APawn* P = W.Get())
		{
			const FName R = GetRegionAt(P->GetActorLocation());
			if (!R.IsNone()) { RegionClocks.FindOrAdd(R).LastOccupied = ActiveTime; }
		}
	}

	TickRegions();
	TickBreaches(DeltaTime);

	for (int32 i = PendingRaids.Num() - 1; i >= 0; --i)
	{
		if (GetSessionAge() >= UDLBreachSettings::Get()->NoRaidFirstSessionSeconds)
		{
			FDLBreachSpec Fake;
			Fake.BreachId = PendingRaids[i].SourceBreachId;
			Fake.Tier = PendingRaids[i].Tier;
			Fake.Level = PendingRaids[i].Level;
			Fake.ThemeId = PendingRaids[i].ThemeId;
			Fake.Modifiers = PendingRaids[i].Modifiers;
			Fake.Location = PendingRaids[i].Origin;
			Fake.RegionId = GetRegionAt(Fake.Location);
			PendingRaids.RemoveAt(i);
			StartRaid(Fake);
		}
	}

	TickRareBosses();
	TickWorldBosses();

	Raids.RemoveAll([](const TWeakObjectPtr<ADLTownRaid>& R) { return !R.IsValid(); });
	for (const TWeakObjectPtr<ADLTown>& T : Towns)
	{
		if (ADLTown* Town = T.Get()) { Town->ServerTick(ActiveTime); }
	}

	if (ActiveTime >= NextMarkerRefresh)
	{
		NextMarkerRefresh = ActiveTime + 1.0;
		for (const FDLBreachSpec& B : Breaches) { UpdateBreachMarker(B); }
	}
	// Timed autosave, plus an early save after important changes (at most one every 5 s, writes are async).
	if (ActiveTime >= NextAutoSave || (bSaveDirty && ActiveTime >= LastSaveAt + 5.0))
	{
		NextAutoSave = ActiveTime + UDLBreachSettings::Get()->AutoSaveInterval_s;
		LastSaveAt = ActiveTime;
		SaveNow();
	}
}

void UDLWorldDirectorSubsystem::TickRegions()
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	const double Period = FMath::Max(60.f, S->RegionRollPeriod_s);
	// Level gate (Whitie 7 Dec): no hero at MinHeroLevelForBreaches online = no new Breach (incl. S/SS and the raids they start).
	const bool bGateOpen = IsBreachGateOpen();
	if (bGateOpen != bLastBreachGateOpen)
	{
		bLastBreachGateOpen = bGateOpen;
		UE_LOG(LogTemp, Log, TEXT("DL Director: Breach level gate %s (highest hero online %d, needs %d)"),
			bGateOpen ? TEXT("OPEN") : TEXT("CLOSED"), GetHighestHeroLevel(), S->MinHeroLevelForBreaches);
	}
	for (const FName& Region : RegionIds)
	{
		FRegionClock& C = RegionClocks.FindOrAdd(Region);
		if (C.PeriodStart <= 0.0 && C.RollOffset <= 0.0)
		{
			C.PeriodStart = ActiveTime;
			C.RollOffset = FMath::FRandRange(0.0, Period);
		}
		if (ActiveTime >= C.PeriodStart + Period)
		{
			C.PeriodStart += Period * FMath::FloorToDouble((ActiveTime - C.PeriodStart) / Period);
			C.RollOffset = FMath::FRandRange(0.0, Period);
			C.bRolledThisPeriod = false;
		}
		if (C.bRolledThisPeriod || ActiveTime < C.PeriodStart + C.RollOffset)
		{
			continue;
		}
		// Not occupied at the moment of the roll: keep waiting until someone comes back this hour.
		if (ActiveTime - C.LastOccupied > S->OccupiedGrace_s)
		{
			continue;
		}
		// Gate closed: same as "not occupied", the roll waits inside this hour and fires once a hero reaches the level.
		// The next period resets bRolledThisPeriod, so missed hours are never banked (max one roll per region per hour).
		if (!bGateOpen)
		{
			continue;
		}
		C.bRolledThisPeriod = true;
		int32 Owned = 0;
		for (const FDLBreachSpec& B : Breaches)
		{
			if (B.OwnerRegionId == Region && B.State == EDLBreachState::Open) { ++Owned; }
		}
		if (Owned < S->MaxOpenPerRegion)
		{
			OpenBreach(Region);
		}
	}
}

// ---- Breach rolls ---------------------------------------------------------------------------------------

void UDLWorldDirectorSubsystem::RegisterAnchor(ADLBreachAnchor* Anchor) { Anchors.AddUnique(Anchor); }
void UDLWorldDirectorSubsystem::UnregisterAnchor(ADLBreachAnchor* Anchor) { Anchors.Remove(Anchor); }

FName UDLWorldDirectorSubsystem::PickRegionNear(FName FromRegion, FRandomStream& Rand) const
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	// Regions that have at least one usable anchor, bucketed by graph distance.
	TMap<int32, TArray<FName>> Buckets;
	TSet<FName> WithAnchors;
	for (const TWeakObjectPtr<ADLBreachAnchor>& W : Anchors)
	{
		if (const ADLBreachAnchor* A = W.Get(); A && A->bEnabled) { WithAnchors.Add(A->RegionId); }
	}
	for (const FName& R : WithAnchors)
	{
		const int32 D = RegionDistance(FromRegion, R);
		if (D != INDEX_NONE && D <= S->MaxRegionDistance) { Buckets.FindOrAdd(D).Add(R); }
	}
	float Total = 0.f;
	for (const TPair<int32, TArray<FName>>& B : Buckets)
	{
		Total += S->RegionDistanceWeights.IsValidIndex(B.Key) ? S->RegionDistanceWeights[B.Key] : 0.f;
	}
	if (Total <= 0.f)
	{
		return WithAnchors.Contains(FromRegion) ? FromRegion : NAME_None;
	}
	float Roll = Rand.FRandRange(0.f, Total);
	for (const TPair<int32, TArray<FName>>& B : Buckets)
	{
		Roll -= S->RegionDistanceWeights.IsValidIndex(B.Key) ? S->RegionDistanceWeights[B.Key] : 0.f;
		if (Roll <= 0.f) { return B.Value[Rand.RandRange(0, B.Value.Num() - 1)]; }
	}
	return FromRegion;
}

ADLBreachAnchor* UDLWorldDirectorSubsystem::PickAnchor(FName RegionId, FRandomStream& Rand, bool bRareBossOnly) const
{
	const float MinD = UDLBreachSettings::Get()->MinAnchorDistance_m * 100.f;
	TArray<ADLBreachAnchor*> Candidates;
	for (const TWeakObjectPtr<ADLBreachAnchor>& W : Anchors)
	{
		ADLBreachAnchor* A = W.Get();
		if (!A || !A->bEnabled || A->RegionId != RegionId || (bRareBossOnly && !A->bRareBossSpot))
		{
			continue;
		}
		const FVector L = A->GetActorLocation();
		if (DistanceToNearestPlayer(L) < MinD)
		{
			continue;
		}
		bool bTooClose = false;
		for (const FDLBreachSpec& B : Breaches)
		{
			if (B.AnchorName == A->GetFName() || FVector::Dist(B.Location, L) < MinD) { bTooClose = true; break; }
		}
		if (!bTooClose) { Candidates.Add(A); }
	}
	return Candidates.Num() > 0 ? Candidates[Rand.RandRange(0, Candidates.Num() - 1)] : nullptr;
}

bool UDLWorldDirectorSubsystem::RollTier(FName RegionId, EDLBreachTier& OutTier, FRandomStream& Rand) const
{
	if (!TiersTable)
	{
		return false;
	}
	const FWorldRegionsRow* Region = GetRegionRow(RegionId);
	const bool bElite = Region && Region->EliteRegion;
	float Total = 0.f;
	for (const TPair<FName, uint8*>& It : TiersTable->GetRowMap())
	{
		const FDLBreachTierRow* T = reinterpret_cast<const FDLBreachTierRow*>(It.Value);
		Total += T->RollWeight * (bElite ? T->EliteRegionWeightMult : 1.f);
	}
	float Roll = Rand.FRandRange(0.f, Total);
	for (const TPair<FName, uint8*>& It : TiersTable->GetRowMap())
	{
		const FDLBreachTierRow* T = reinterpret_cast<const FDLBreachTierRow*>(It.Value);
		Roll -= T->RollWeight * (bElite ? T->EliteRegionWeightMult : 1.f);
		if (Roll <= 0.f) { OutTier = T->Tier; return true; }
	}
	OutTier = EDLBreachTier::I;
	return true;
}

int32 UDLWorldDirectorSubsystem::ComputeLevel(FName RegionId, EDLBreachTier Tier) const
{
	const FDLBreachTierRow* T = GetTierRow(Tier);
	const FWorldRegionsRow* R = GetRegionRow(RegionId);
	const int32 Highest = GetHighestHeroLevel();
	const int32 Base = FMath::Max(R ? R->MinLevel : 1, Highest);
	const int32 Level = Base + (T ? T->LevelBonus : 0);
	const int32 Cap = Highest + (T ? T->MaxAboveHighestHero : 10);
	return FMath::Max(1, FMath::Min(Level, Cap));
}

FName UDLWorldDirectorSubsystem::RollTheme(FName RegionId, FRandomStream& Rand) const
{
	if (!ThemesTable)
	{
		return NAME_None;
	}
	TArray<TPair<FName, float>> Cands;
	float Total = 0.f;
	for (const TPair<FName, uint8*>& It : ThemesTable->GetRowMap())
	{
		const FDLBreachThemeRow* T = reinterpret_cast<const FDLBreachThemeRow*>(It.Value);
		if (DLBreach::ListAllows(T->Regions, RegionId) && T->RollWeight > 0.f)
		{
			Cands.Add({ It.Key, T->RollWeight });
			Total += T->RollWeight;
		}
	}
	float Roll = Rand.FRandRange(0.f, Total);
	for (const TPair<FName, float>& C : Cands)
	{
		Roll -= C.Value;
		if (Roll <= 0.f) { return C.Key; }
	}
	return Cands.Num() > 0 ? Cands.Last().Key : NAME_None;
}

void UDLWorldDirectorSubsystem::RollModifiers(EDLBreachTier Tier, FRandomStream& Rand, TArray<FName>& Out) const
{
	Out.Reset();
	const FDLBreachTierRow* T = GetTierRow(Tier);
	if (!ModifiersTable || !T || T->ModifiersMax <= 0)
	{
		return;
	}
	const int32 Count = Rand.RandRange(0, T->ModifiersMax);
	TSet<FName> Groups;
	for (int32 n = 0; n < Count; ++n)
	{
		TArray<TPair<FName, float>> Cands;
		float Total = 0.f;
		for (const TPair<FName, uint8*>& It : ModifiersTable->GetRowMap())
		{
			const FDLBreachModifierRow* M = reinterpret_cast<const FDLBreachModifierRow*>(It.Value);
			if (Out.Contains(It.Key) || M->MinTierIndex > DLBreach::TierIndex(Tier) || M->RollWeight <= 0.f) { continue; }
			if (!M->ExclusiveGroup.IsNone() && Groups.Contains(M->ExclusiveGroup)) { continue; }
			Cands.Add({ It.Key, M->RollWeight });
			Total += M->RollWeight;
		}
		if (Cands.IsEmpty()) { break; }
		float Roll = Rand.FRandRange(0.f, Total);
		for (const TPair<FName, float>& C : Cands)
		{
			Roll -= C.Value;
			if (Roll <= 0.f || &C == &Cands.Last())
			{
				Out.Add(C.Key);
				if (const FDLBreachModifierRow* M = GetModifierRow(C.Key); M && !M->ExclusiveGroup.IsNone()) { Groups.Add(M->ExclusiveGroup); }
				break;
			}
		}
	}
}

ADLBreachPortal* UDLWorldDirectorSubsystem::OpenBreach(FName OwnerRegion, FName ForcedRegion, bool bForceTier, EDLBreachTier ForcedTier)
{
	const int32 Seed = FMath::RandHelper(MAX_int32 - 1) ^ (LastEventId * 7919);
	FRandomStream Rand(Seed);

	FName Region = ForcedRegion;
	ADLBreachAnchor* Anchor = nullptr;
	for (int32 Try = 0; Try < 6 && !Anchor; ++Try)
	{
		if (ForcedRegion.IsNone()) { Region = PickRegionNear(OwnerRegion, Rand); }
		if (!Region.IsNone()) { Anchor = PickAnchor(Region, Rand); }
		if (!ForcedRegion.IsNone() && !Anchor) { break; }
	}
	if (!Anchor)
	{
		UE_LOG(LogTemp, Log, TEXT("DL Director: no free Breach anchor near %s (place anchors with code/breaches/ue_python/place_breach_world.py)"), *OwnerRegion.ToString());
		return nullptr;
	}

	FDLBreachSpec Spec;
	Spec.BreachId = AllocateEventId();
	Spec.Seed = Seed;
	if (bForceTier) { Spec.Tier = ForcedTier; }
	else if (!RollTier(Region, Spec.Tier, Rand)) { return nullptr; }
	Spec.Tier = static_cast<EDLBreachTier>(FMath::Clamp(DLBreach::TierIndex(Spec.Tier), Anchor->MinTierIndex, Anchor->MaxTierIndex));
	Spec.OpenedTier = Spec.Tier;
	Spec.RegionId = Region;
	Spec.OwnerRegionId = OwnerRegion.IsNone() ? Region : OwnerRegion;
	Spec.AnchorName = Anchor->GetFName();
	Spec.Location = Anchor->GetActorLocation();
	Spec.Level = ComputeLevel(Region, Spec.Tier);
	Spec.ThemeId = RollTheme(Region, Rand);
	RollModifiers(Spec.Tier, Rand, Spec.Modifiers);
	const FDLBreachTierRow* T = GetTierRow(Spec.Tier);
	Spec.OpenedAt = ActiveTime;
	Spec.ExpiresAt = ActiveTime + (T ? T->Timer_min : 20.f) * 60.0;
	Spec.State = EDLBreachState::Open;

	Breaches.Add(Spec);
	ADLBreachPortal* Portal = SpawnPortal(Spec);
	UpdateBreachMarker(Spec);
	if (UDLWorldEventsComponent* E = GetEvents())
	{
		const FText Text = FText::Format(LOCTEXT("BreachOpened", "A Tier {0} Breach (level {1}) has opened."),
			FText::FromName(DLBreach::TierRowName(Spec.Tier)), FText::AsNumber(Spec.Level));
		E->Announce(DLBreach::IsRanked(Spec.Tier) ? EDLWorldAnnouncement::RankedBreachOpened : EDLWorldAnnouncement::BreachOpened, Text, Spec.Location);
	}
	OnBreachOpened.Broadcast(Spec);
	RequestSave();
	return Portal;
}

ADLBreachPortal* UDLWorldDirectorSubsystem::OpenScriptedBreach(FName QuestTag, FVector Location, EDLBreachTier Tier, int32 Level, float Timer_min)
{
	if (!bServer) { return nullptr; }
	for (const FDLBreachSpec& B : Breaches)
	{
		if (B.QuestTag == QuestTag && B.State == EDLBreachState::Open) { return FindPortal(B.BreachId); }
	}
	if (UDLBreachSettings::Get()->bGateScriptedBreaches && !IsBreachGateOpen())
	{
		return nullptr;   // off by default: campaign / quest Breaches ignore the level gate
	}
	FDLBreachSpec Spec;
	Spec.BreachId = AllocateEventId();
	Spec.Seed = FMath::RandHelper(MAX_int32 - 1);
	FRandomStream Rand(Spec.Seed);
	Spec.Tier = Tier;
	Spec.OpenedTier = Tier;
	Spec.RegionId = GetRegionAt(Location);
	Spec.OwnerRegionId = NAME_None;   // does not use up a region's hourly Breach
	Spec.Location = Location;
	Spec.Level = Level > 0 ? Level : ComputeLevel(Spec.RegionId, Tier);
	Spec.ThemeId = RollTheme(Spec.RegionId, Rand);
	Spec.OpenedAt = ActiveTime;
	Spec.ExpiresAt = ActiveTime + Timer_min * 60.0;
	Spec.State = EDLBreachState::Open;
	Spec.QuestTag = QuestTag;
	Breaches.Add(Spec);
	ADLBreachPortal* Portal = SpawnPortal(Spec);
	UpdateBreachMarker(Spec);
	OnBreachOpened.Broadcast(Spec);
	RequestSave();
	return Portal;
}

ADLBreachPortal* UDLWorldDirectorSubsystem::SpawnPortal(const FDLBreachSpec& Spec)
{
	UClass* Cls = UDLBreachSettings::Get()->PortalClass.LoadSynchronous();
	if (!Cls) { Cls = ADLBreachPortal::StaticClass(); }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADLBreachPortal* Portal = GetWorld()->SpawnActor<ADLBreachPortal>(Cls, FTransform(Spec.Location), P);
	if (Portal)
	{
		Portal->InitFromSpec(Spec);
		Portals.Add(Spec.BreachId, Portal);
	}
	return Portal;
}

void UDLWorldDirectorSubsystem::UpdateBreachMarker(const FDLBreachSpec& Spec)
{
	UDLWorldEventsComponent* E = GetEvents();
	if (!E)
	{
		return;
	}
	if (Spec.State != EDLBreachState::Open)
	{
		E->RemoveMarker(Spec.BreachId);
		return;
	}
	FDLWorldEventMarker M;
	M.Id = Spec.BreachId;
	M.Kind = EDLWorldEventKind::Breach;
	M.Location = Spec.Location;
	M.RegionId = Spec.RegionId;
	M.Tier = Spec.Tier;
	M.Level = Spec.Level;
	M.Modifiers = Spec.Modifiers;
	M.RemainingSeconds = static_cast<float>(FMath::Max(0.0, Spec.ExpiresAt - ActiveTime));
	const FDLBreachTierRow* T = GetTierRow(Spec.Tier);
	const FDLBreachThemeRow* Th = GetThemeRow(Spec.ThemeId);
	M.Label = FText::Format(LOCTEXT("BreachLabel", "{0}: {1}"), T ? T->DisplayName : FText::FromName(DLBreach::TierRowName(Spec.Tier)), Th ? Th->DisplayName : FText::GetEmpty());
	// Only push when something a player can see changed (whole seconds), not every tick.
	FDLWorldEventMarker Old;
	if (E->FindMarker(M.Id, Old) && Old.Level == M.Level && Old.Tier == M.Tier && FMath::Abs(Old.RemainingSeconds - M.RemainingSeconds) < 10.f)
	{
		return;   // clients count down locally; resync every 10 s
	}
	E->UpsertMarker(M);
}

void UDLWorldDirectorSubsystem::TickBreaches(float DeltaActive)
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	for (int32 i = Breaches.Num() - 1; i >= 0; --i)
	{
		FDLBreachSpec& B = Breaches[i];
		ADLBreachPortal* Portal = FindPortal(B.BreachId);
		if (B.State == EDLBreachState::Cleared)
		{
			if (ActiveTime >= B.ExpiresAt)
			{
				if (Portal) { Portal->CloseAndEject(EDLBreachState::Cleared); }
				OnBreachClosed.Broadcast(B);
				Portals.Remove(B.BreachId);
				Breaches.RemoveAt(i);
				RequestSave();
			}
			else if (Portal)
			{
				Portal->SetRemainingSeconds(static_cast<float>(B.ExpiresAt - ActiveTime));
			}
			continue;
		}
		if (S->bTimerOnlyWhenRegionOccupied && !IsRegionOccupiedNearby(B.RegionId))
		{
			B.ExpiresAt += DeltaActive;
		}
		const FDLBreachTierRow* T = GetTierRow(B.Tier);
		const double Total = FMath::Max(1.0, B.ExpiresAt - B.OpenedAt);
		const double Elapsed = ActiveTime - B.OpenedAt;
		if (!B.bSwelled && B.QuestTag.IsNone() && T && T->SwellAtFrac > 0.f && Elapsed / Total >= T->SwellAtFrac && !DLBreach::IsRanked(B.Tier))
		{
			SwellBreach(B);
		}
		if (Portal) { Portal->SetRemainingSeconds(static_cast<float>(B.ExpiresAt - ActiveTime)); }
		if (ActiveTime >= B.ExpiresAt)
		{
			ExpireBreach(i);
		}
	}
}

void UDLWorldDirectorSubsystem::SwellBreach(FDLBreachSpec& B)
{
	B.bSwelled = true;
	if (B.Tier >= EDLBreachTier::V)
	{
		return;   // swelling stops at V; it never turns into S/SS
	}
	const FDLBreachTierRow* Old = GetTierRow(B.Tier);
	B.Tier = static_cast<EDLBreachTier>(DLBreach::TierIndex(B.Tier) + 1);
	const FDLBreachTierRow* New = GetTierRow(B.Tier);
	const int32 Cap = GetHighestHeroLevel() + (New ? New->MaxAboveHighestHero : 10);
	B.Level = FMath::Min(B.Level + (New ? New->LevelBonus : 0) - (Old ? Old->LevelBonus : 0), FMath::Max(B.Level, Cap));
	if (ADLBreachPortal* Portal = FindPortal(B.BreachId)) { Portal->UpdateSpec(B); }
	UpdateBreachMarker(B);
	if (UDLWorldEventsComponent* E = GetEvents())
	{
		E->Announce(EDLWorldAnnouncement::BreachSwelled, FText::Format(LOCTEXT("Swell", "An ignored Breach swelled to Tier {0}."), FText::FromName(DLBreach::TierRowName(B.Tier))), B.Location);
	}
	RequestSave();
}

void UDLWorldDirectorSubsystem::ExpireBreach(int32 Index)
{
	FDLBreachSpec B = Breaches[Index];
	const FDLBreachTierRow* T = GetTierRow(B.Tier);
	const bool bOverflow = B.QuestTag.IsNone() && T && T->OverflowChance > 0.f && FMath::FRand() < T->OverflowChance;
	ADLBreachPortal* Portal = FindPortal(B.BreachId);
	UDLWorldEventsComponent* E = GetEvents();
	if (bOverflow)
	{
		B.State = EDLBreachState::Overflowed;
		if (Portal) { Portal->CloseAndEject(EDLBreachState::Overflowed); }
		if (GetSessionAge() < UDLBreachSettings::Get()->NoRaidFirstSessionSeconds)
		{
			FDLRaidSpec Pending;
			Pending.SourceBreachId = B.BreachId;
			Pending.Tier = B.Tier;
			Pending.Level = B.Level;
			Pending.ThemeId = B.ThemeId;
			Pending.Modifiers = B.Modifiers;
			Pending.Origin = B.Location;
			PendingRaids.Add(Pending);
		}
		else
		{
			StartRaid(B);
		}
	}
	else
	{
		B.State = EDLBreachState::Collapsed;
		if (Portal) { Portal->CloseAndEject(EDLBreachState::Collapsed); }
		if (E) { E->Announce(EDLWorldAnnouncement::BreachCollapsed, LOCTEXT("Collapsed", "A Breach collapsed. Its loot is gone."), B.Location); }
	}
	if (E) { E->RemoveMarker(B.BreachId); }
	OnBreachClosed.Broadcast(B);
	Portals.Remove(B.BreachId);
	Breaches.RemoveAt(Index);
	RequestSave();
}

void UDLWorldDirectorSubsystem::NotifyBreachCleared(ADLBreachPortal* Portal, const TArray<APawn*>& Players)
{
	if (!Portal)
	{
		return;
	}
	for (FDLBreachSpec& B : Breaches)
	{
		if (B.BreachId != Portal->GetBreachId() || B.State != EDLBreachState::Open)
		{
			continue;
		}
		B.State = EDLBreachState::Cleared;
		B.ExpiresAt = ActiveTime + UDLBreachSettings::Get()->ClearedGrace_s;
		if (UDLWorldEventsComponent* E = GetEvents())
		{
			E->RemoveMarker(B.BreachId);
			E->Announce(EDLWorldAnnouncement::BreachCleared, FText::Format(LOCTEXT("Cleared", "A Tier {0} Breach was cleared."), FText::FromName(DLBreach::TierRowName(B.Tier))), B.Location);
		}
		const FDLBreachTierRow* T = GetTierRow(B.Tier);
		OnBreachCleared.Broadcast(B, Players);
		// Quests: everyone inside closed it (personal events, so party members are not counted twice).
		const FName QuestTarget = B.QuestTag.IsNone() ? FName(TEXT("Breach_Any")) : B.QuestTag;
		for (APawn* P : Players)
		{
			if (APlayerState* PS = P ? P->GetPlayerState() : nullptr) { UDLQuestEvents::ReportEvent(PS, TEXT("CloseBreach"), QuestTarget); }
		}
		const float XPUnits = T ? T->ClearXPLevelFrac : 1.5f;   // flat units now (I 1.5 ... SS 60)
		DLBalance::GrantFlatXPToPawns(Players, B.Level, XPUnits);
		OnXPReward.Broadcast(Players, B.Level, XPUnits, TEXT("BreachClear"));
		RequestSave();
		return;
	}
}

void UDLWorldDirectorSubsystem::ForceExpire(int32 BreachId)
{
	for (int32 i = 0; i < Breaches.Num(); ++i)
	{
		if (Breaches[i].BreachId == BreachId && Breaches[i].State == EDLBreachState::Open)
		{
			ExpireBreach(i);
			return;
		}
	}
}

ADLBreachPortal* UDLWorldDirectorSubsystem::FindPortal(int32 BreachId) const
{
	const TWeakObjectPtr<ADLBreachPortal>* P = Portals.Find(BreachId);
	return P ? P->Get() : nullptr;
}

int32 UDLWorldDirectorSubsystem::AcquireInteriorSlot()
{
	for (int32 i = 0; i < SlotsInUse.Num(); ++i)
	{
		if (!SlotsInUse[i]) { SlotsInUse[i] = true; return i; }
	}
	return INDEX_NONE;
}

void UDLWorldDirectorSubsystem::ReleaseInteriorSlot(int32 Slot)
{
	if (SlotsInUse.IsValidIndex(Slot)) { SlotsInUse[Slot] = false; }
}

FVector UDLWorldDirectorSubsystem::GetSlotOrigin(int32 Slot) const
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	const int32 Cols = FMath::Max(1, S->SlotColumns);
	return S->InteriorOrigin + FVector((Slot % Cols) * S->SlotSpacing_cm, (Slot / Cols) * S->SlotSpacing_cm, 0.f);
}

// ---- Towns and raids ------------------------------------------------------------------------------------

void UDLWorldDirectorSubsystem::RegisterTown(ADLTown* Town)
{
	Towns.AddUnique(Town);
	if (Town) { DepartedTowns.Remove(Town->TownId); }
}

void UDLWorldDirectorSubsystem::UnregisterTown(ADLTown* Town)
{
	// Keep its state: actors EndPlay before Deinitialize, and a save without it would reset a wiped town.
	if (bServer && bLoaded && Town && !Town->TownId.IsNone()) { DepartedTowns.Add(Town->TownId, MakeTownSave(Town)); }
	Towns.Remove(Town);
}
void UDLWorldDirectorSubsystem::RegisterLane(ADLRaidLane* Lane) { Lanes.AddUnique(Lane); }
void UDLWorldDirectorSubsystem::UnregisterLane(ADLRaidLane* Lane) { Lanes.Remove(Lane); }

ADLTown* UDLWorldDirectorSubsystem::FindTown(FName TownId) const
{
	for (const TWeakObjectPtr<ADLTown>& W : Towns)
	{
		if (ADLTown* T = W.Get(); T && T->TownId == TownId) { return T; }
	}
	return nullptr;
}

ADLTown* UDLWorldDirectorSubsystem::PickTownForRaid(const FVector& From, FName RegionId) const
{
	ADLTown* BestSame = nullptr;
	ADLTown* BestAny = nullptr;
	double DSame = TNumericLimits<double>::Max(), DAny = TNumericLimits<double>::Max();
	for (const TWeakObjectPtr<ADLTown>& W : Towns)
	{
		ADLTown* T = W.Get();
		if (!T || !T->bRaidable) { continue; }
		const double D = FVector::Dist2D(From, T->GetActorLocation());
		if (T->RegionId == RegionId && D < DSame) { DSame = D; BestSame = T; }
		if (D < DAny) { DAny = D; BestAny = T; }
	}
	return BestSame ? BestSame : BestAny;
}

ADLRaidLane* UDLWorldDirectorSubsystem::PickLane(ADLTown* Town, const FVector& From, FName FromRegion) const
{
	ADLRaidLane* Best = nullptr;
	double BestScore = TNumericLimits<double>::Max();
	for (const TWeakObjectPtr<ADLRaidLane>& W : Lanes)
	{
		ADLRaidLane* L = W.Get();
		if (!L || !Town || L->TownId != Town->TownId) { continue; }
		double Score = FVector::Dist2D(From, L->GetFarLocation());
		if (L->FromRegions.Contains(FromRegion)) { Score *= 0.25; }   // the lane that faces that region
		if (Score < BestScore) { BestScore = Score; Best = L; }
	}
	return Best;
}

ADLTownRaid* UDLWorldDirectorSubsystem::StartRaid(const FDLBreachSpec& FromBreach, ADLTown* ForcedTown)
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	const FDLBreachTierRow* T = GetTierRow(FromBreach.Tier);
	ADLTown* Town = ForcedTown ? ForcedTown : PickTownForRaid(FromBreach.Location, FromBreach.RegionId);
	if (!T || !Town)
	{
		UE_LOG(LogTemp, Warning, TEXT("DL Director: overflow from Breach %d but no raidable ADLTown is placed"), FromBreach.BreachId);
		return nullptr;
	}
	const int32 Players = FMath::Clamp(NumPlayersOnline(), 1, S->BudgetPlayerCap);
	const float Budget = T->RaidBudget * (1.f + S->BudgetPerExtraPlayer * (Players - 1));

	// A raid on this town is already running: stack onto it.
	for (const TWeakObjectPtr<ADLTownRaid>& W : Raids)
	{
		ADLTownRaid* R = W.Get();
		if (R && R->GetTown() == Town && !R->IsFinished())
		{
			R->StackBudget(Budget * (1.f + S->StackedOverflowBonus));
			return R;
		}
	}

	FDLRaidSpec Spec;
	Spec.RaidId = AllocateEventId();
	Spec.SourceBreachId = FromBreach.BreachId;
	Spec.Tier = FromBreach.Tier;
	Spec.Level = FromBreach.Level;
	Spec.ThemeId = FromBreach.ThemeId;
	Spec.Modifiers = FromBreach.Modifiers;
	Spec.TownId = Town->TownId;
	Spec.Origin = FromBreach.Location;
	Spec.BudgetTotal = Budget;
	Spec.BudgetLeft = Budget;
	Spec.WavesTotal = FMath::Max(1, T->RaidWaves);
	Spec.Phase = T->March_min > 0.f ? EDLRaidPhase::March : EDLRaidPhase::Warning;

	ADLRaidLane* Lane = PickLane(Town, FromBreach.Location, FromBreach.RegionId);
	Spec.LaneId = Lane ? Lane->LaneId : NAME_None;

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADLTownRaid* Raid = GetWorld()->SpawnActor<ADLTownRaid>(ADLTownRaid::StaticClass(), FTransform(Town->GetActorLocation()), P);
	if (!Raid)
	{
		return nullptr;
	}
	Raids.Add(Raid);
	Raid->Begin(Spec, Town, Lane, false);
	OnRaidStarted.Broadcast(Spec);
	RequestSave();
	return Raid;
}

void UDLWorldDirectorSubsystem::NotifyRaidEnded(ADLTownRaid* Raid)
{
	if (!Raid)
	{
		return;
	}
	OnRaidEnded.Broadcast(Raid->GetSpec());
	Raids.Remove(Raid);
	RequestSave();
}

bool UDLWorldDirectorSubsystem::IsNearMarchRoute(const FVector& Location, float Distance_cm) const
{
	for (const TWeakObjectPtr<ADLTownRaid>& W : Raids)
	{
		const ADLTownRaid* R = W.Get();
		if (R && R->IsMarching() && R->DistanceToRoute(Location) <= Distance_cm) { return true; }
	}
	return false;
}

// ---- Rare and world bosses -------------------------------------------------------------------------------

APawn* UDLWorldDirectorSubsystem::SpawnRareBoss(FName RowName)
{
	if (!RareBossTable)
	{
		return nullptr;
	}
	FRandomStream Rand(FMath::Rand());
	// Occupied regions, then a boss allowed there and a free anchor in it.
	TArray<FName> Occupied;
	for (const TPair<FName, FRegionClock>& C : RegionClocks)
	{
		if (ActiveTime - C.Value.LastOccupied < 60.0) { Occupied.Add(C.Key); }
	}
	if (Occupied.IsEmpty())
	{
		return nullptr;
	}
	const FName Region = PickRegionNear(Occupied[Rand.RandRange(0, Occupied.Num() - 1)], Rand);
	const FDLRareBossRow* Row = nullptr;
	if (!RowName.IsNone())
	{
		Row = RareBossTable->FindRow<FDLRareBossRow>(RowName, TEXT("DLDirector"), false);
	}
	else
	{
		TArray<const FDLRareBossRow*> Cands;
		float Total = 0.f;
		for (const TPair<FName, uint8*>& It : RareBossTable->GetRowMap())
		{
			const FDLRareBossRow* R = reinterpret_cast<const FDLRareBossRow*>(It.Value);
			if (DLBreach::ListAllows(R->Regions, Region)) { Cands.Add(R); Total += R->RollWeight; }
		}
		float Roll = Rand.FRandRange(0.f, Total);
		for (const FDLRareBossRow* R : Cands)
		{
			Roll -= R->RollWeight;
			if (Roll <= 0.f) { Row = R; break; }
		}
		if (!Row && Cands.Num() > 0) { Row = Cands.Last(); }
	}
	if (!Row)
	{
		return nullptr;
	}
	ADLBreachAnchor* Anchor = PickAnchor(Region, Rand, true);   // only rare-boss spots, so the roll's odds hold
	if (!Anchor)
	{
		return nullptr;
	}
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	FDLBreachSpawnRequest Req;
	Req.EnemyId = Row->EnemyId;
	Req.RegionId = Region;
	const FWorldRegionsRow* RR = GetRegionRow(Region);
	const int32 Highest = GetHighestHeroLevel();
	Req.Level = FMath::Min(FMath::Max(RR ? RR->MinLevel : 1, Highest) + Row->LevelBonus, Highest + 10);
	Req.Location = Anchor->GetActorLocation();
	Req.bOverrideRank = true;
	Req.RankOverride = EDLEnemyRank::Boss;
	Req.StarsOverride = 3;
	Req.Scale = 2.f;
	Req.AggroProfileOverride = TEXT("AP_Elite");   // open-world rare bosses use the elite leash
	Req.HPMult = 80.f * (1.f + Row->HPMultPerExtraPlayer * (FMath::Clamp(NumPlayersOnline(), 1, 16) - 1));
	Req.LootTableOverride = Row->LootSource;
	Req.bIgnoreSpawnBudget = true;
	Req.IdleMode = EDLIdleMode::Wander;
	Req.WanderRadius_m = 25.f;
	// Random prefix / postfix / given name (shared roller; RareBoss uses its fixed tier from DT_BossAffixContexts).
	const FDLBossAffixRoll Affix = DLBreachSpawn::RollBoss(GetWorld(), Req, TEXT("RareBoss"), TEXT("III"), NAME_None, Rand.RandHelper(MAX_int32));
	const FText BossName = Affix.bRolled ? Affix.DisplayName : Row->DisplayName;
	APawn* Boss = DLBreachSpawn::SpawnEnemy(GetWorld(), Req, nullptr);
	if (!Boss)
	{
		return nullptr;
	}
	FRareBossLive& Live = Bosses.AddDefaulted_GetRef();
	Live.Pawn = Boss;
	Live.MarkerId = AllocateEventId();
	Live.LeaveAt = ActiveTime + Row->LeaveIfIgnored_min * 60.0;
	if (UDLWorldEventsComponent* E = GetEvents())
	{
		FDLWorldEventMarker M;
		M.Id = Live.MarkerId;
		M.Kind = EDLWorldEventKind::RareBoss;
		M.Location = Boss->GetActorLocation();
		M.RegionId = Region;
		M.Level = Req.Level;
		M.Label = BossName;
		M.RemainingSeconds = Row->LeaveIfIgnored_min * 60.f;
		E->UpsertMarker(M);
		E->Announce(EDLWorldAnnouncement::RareBossAppeared, FText::Format(LOCTEXT("RareBoss", "{0} has appeared!"), BossName), M.Location);
	}
	return Boss;
}

void UDLWorldDirectorSubsystem::TickRareBosses()
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	if (NextRareBossRoll <= 0.0) { NextRareBossRoll = ActiveTime + S->RareBossRollPeriod_s; }
	if (ActiveTime >= NextRareBossRoll)
	{
		NextRareBossRoll = ActiveTime + S->RareBossRollPeriod_s;
		bool bRoamingAlive = false;
		for (const FRareBossLive& B : Bosses) { bRoamingAlive |= (B.WorldBossRow.IsNone() && B.Pawn.IsValid()); }
		if (!bRoamingAlive && FMath::FRand() < S->RareBossChance)
		{
			SpawnRareBoss();
		}
	}
	UDLWorldEventsComponent* E = GetEvents();
	for (int32 i = Bosses.Num() - 1; i >= 0; --i)
	{
		FRareBossLive& B = Bosses[i];
		APawn* P = B.Pawn.Get();
		const UDLEnemyBrainComponent* Brain = P ? P->FindComponentByClass<UDLEnemyBrainComponent>() : nullptr;
		if (!P || DLBreachSpawn::IsPawnDead(P))
		{
			if (E) { E->RemoveMarker(B.MarkerId); }
			Bosses.RemoveAt(i);
			continue;
		}
		if (Brain && (Brain->GetAIState() == EDLEnemyAIState::Combat || Brain->GetAIState() == EDLEnemyAIState::Alert))
		{
			B.bEngaged = true;
		}
		if (B.WorldBossRow.IsNone() && !B.bEngaged && ActiveTime >= B.LeaveAt)
		{
			if (E)
			{
				E->RemoveMarker(B.MarkerId);
				E->Announce(EDLWorldAnnouncement::RareBossLeft, LOCTEXT("RareBossLeft", "The rare boss grew bored and left."), P->GetActorLocation());
			}
			P->Destroy();
			Bosses.RemoveAt(i);
		}
	}
}

void UDLWorldDirectorSubsystem::TickWorldBosses()
{
	const UDLBreachSettings* S = UDLBreachSettings::Get();
	if (!S->bEnableWorldBossTimers || !WorldBossTable)
	{
		return;
	}
	UDLWorldEventsComponent* E = GetEvents();
	const int32 HighestHeroLevel = GetHighestHeroLevel();   // playtest_8dec world boss level gate
	for (const TPair<FName, uint8*>& It : WorldBossTable->GetRowMap())
	{
		const FWorldBossesRow* Row = reinterpret_cast<const FWorldBossesRow*>(It.Value);
		if (Row->SpawnEveryGameHours <= 0) { continue; }
		const double Period = Row->SpawnEveryGameHours * S->RealSecondsPerGameHour;
		FWorldBossClock& C = WorldBossClocks.FindOrAdd(It.Key);
		// playtest_8dec: no warnings, spawns or "has risen!" for a boss far above every hero online. The clock is reset,
		// so the first spawn after the gate opens is staggered again (no burst of 8 bosses at once).
		if (S->WorldBossMaxLevelGap > 0 && HighestHeroLevel + S->WorldBossMaxLevelGap < Row->Level)
		{
			C.NextSpawnAt = 0.0;
			C.bWarned = false;
			continue;
		}
		if (C.NextSpawnAt <= 0.0)
		{
			C.NextSpawnAt = ActiveTime + Period * FMath::FRandRange(0.25, 1.0);   // stagger the first spawns
		}
		const FVector Loc(Row->X_m * 100.0, -Row->Y_m * 100.0, Row->Z_m * 100.0);
		if (!C.bWarned && Row->Warning_min > 0 && ActiveTime >= C.NextSpawnAt - Row->Warning_min * 60.0)
		{
			C.bWarned = true;
			if (E) { E->Announce(EDLWorldAnnouncement::WorldBossWarning, FText::Format(LOCTEXT("WBWarn", "{0} stirs. It will rise in {1} minutes."), FText::FromString(Row->DisplayName), FText::AsNumber(Row->Warning_min)), Loc); }
		}
		if (ActiveTime < C.NextSpawnAt) { continue; }
		C.NextSpawnAt = ActiveTime + Period;
		C.bWarned = false;
		bool bAlive = false;
		for (const FRareBossLive& B : Bosses) { bAlive |= (B.WorldBossRow == It.Key && B.Pawn.IsValid()); }
		if (bAlive) { continue; }

		FDLBreachSpawnRequest Req;
		Req.EnemyId = It.Key;   // WB_* rows exist in DT_EnemyArchetypes / DT_BreachEnemies
		Req.Level = Row->Level;
		Req.Location = Loc;
		Req.RegionId = GetRegionAt(Loc);
		Req.bOverrideRank = true;
		Req.RankOverride = EDLEnemyRank::Boss;
		Req.StarsOverride = FMath::Max(3, Row->Stars);
		Req.AggroProfileOverride = Row->AggroProfile.IsNone() ? FName(TEXT("AP_Boss")) : Row->AggroProfile;
		Req.HPMult = 80.f * (Row->HPScalesWithPlayers ? (1.f + 0.8f * (FMath::Clamp(NumPlayersOnline(), 1, 16) - 1)) : 1.f);
		Req.LootTableOverride = TEXT("LS_WorldBoss");
		Req.bIgnoreSpawnBudget = true;
		Req.bStreamingSource = false;
		// World bosses: WorldBoss context is OFF in DT_BossAffixContexts (fixed names). Flip it on and this rolls a new name per spawn.
		const FDLBossAffixRoll Affix = DLBreachSpawn::RollBoss(GetWorld(), Req, TEXT("WorldBoss"), TEXT("IV"), NAME_None,
			(int32)HashCombine(GetTypeHash(It.Key), GetTypeHash(FMath::FloorToInt(ActiveTime / 60.0))));
		const FText BossName = Affix.bRolled ? Affix.DisplayName : FText::FromString(Row->DisplayName);
		if (APawn* Boss = DLBreachSpawn::SpawnEnemy(GetWorld(), Req, nullptr))
		{
			Boss->Tags.Add(UDLSocialSettings::Get()->WorldBossActorTag);   // social stats: WorldBossKills
			FRareBossLive& Live = Bosses.AddDefaulted_GetRef();
			Live.Pawn = Boss;
			Live.MarkerId = AllocateEventId();
			Live.WorldBossRow = It.Key;
			if (E)
			{
				FDLWorldEventMarker M;
				M.Id = Live.MarkerId;
				M.Kind = EDLWorldEventKind::WorldBoss;
				M.Location = Loc;
				M.RegionId = Row->Region;
				M.Level = Row->Level;
				M.Label = BossName;
				E->UpsertMarker(M);
				E->Announce(EDLWorldAnnouncement::WorldBossAppeared, FText::Format(LOCTEXT("WBUp", "{0} has risen!"), BossName), Loc);
			}
		}
	}
}

// ---- Loot ------------------------------------------------------------------------------------------------

void UDLWorldDirectorSubsystem::BroadcastLoot(const FDLLootResult& Result, const FVector& Location, const TArray<APawn*>& Recipients, FName SourceTag)
{
	OnLootRolled.Broadcast(Result, Location, Recipients, SourceTag);

	// Hand the loot out here (nothing else binds OnLootRolled; a listener that also grants it would double it):
	// every recipient shares it with the normal rules (gold split, Need/Greed on Rare+). Recipients[0] leads.
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	TArray<APlayerState*> Group;
	for (APawn* P : Recipients)
	{
		if (IsValid(P) && P->GetPlayerState()) { Group.AddUnique(P->GetPlayerState()); }
	}
	if (Group.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("DL Breach loot %s: no recipient with a PlayerState, loot dropped"), *SourceTag.ToString());
		return;
	}
	if (UDLLootDistributionSubsystem* LD = World->GetSubsystem<UDLLootDistributionSubsystem>())
	{
		LD->DistributeResultToGroup(Group, Group[0], Location, Result, FText::FromName(SourceTag));
	}
}

// ---- Save ------------------------------------------------------------------------------------------------

void UDLWorldDirectorSubsystem::Load()
{
	const FString Slot = DLSave::WorldSlot(UDLBreachSettings::Get()->SaveSlot);
	if (UGameplayStatics::DoesSaveGameExist(Slot, 0))
	{
		Loaded = Cast<UDLWorldEventsSave>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
	}
}

void UDLWorldDirectorSubsystem::ApplyLoaded()
{
	UDLWorldEventsSave* Save = Loaded;
	Loaded = nullptr;
	if (!Save)
	{
		return;
	}
	ActiveTime = Save->ActiveTime;
	SessionStart = ActiveTime;
	LastEventId = Save->LastEventId;
	NextRareBossRoll = Save->NextRareBossRoll;
	for (const FDLRegionClockSave& R : Save->Regions)
	{
		FRegionClock& C = RegionClocks.FindOrAdd(R.RegionId);
		C.PeriodStart = R.PeriodStart;
		C.RollOffset = R.RollOffset;
		C.bRolledThisPeriod = R.bRolledThisPeriod;
	}
	for (const FDLBreachSpec& B : Save->Breaches)
	{
		Breaches.Add(B);
		SpawnPortal(B);
		UpdateBreachMarker(B);
	}
	for (const FDLTownSave& TS : Save->Towns)
	{
		if (ADLTown* Town = FindTown(TS.TownId))
		{
			Town->ApplySave(TS.State, TS.RespawnAt, TS.MoraleUntil);
			// Registered buildings now; the town keeps the rest until their building registers (spatial loading).
			Town->ApplySavedRuins(TS.Ruined);
		}
	}
	for (const FDLRaidSpec& RS : Save->Raids)
	{
		ADLTown* Town = FindTown(RS.TownId);
		if (!Town) { continue; }
		ADLRaidLane* Lane = nullptr;
		for (const TWeakObjectPtr<ADLRaidLane>& W : Lanes) { if (W.IsValid() && W->LaneId == RS.LaneId) { Lane = W.Get(); } }
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ADLTownRaid* Raid = GetWorld()->SpawnActor<ADLTownRaid>(ADLTownRaid::StaticClass(), FTransform(Town->GetActorLocation()), P))
		{
			Raids.Add(Raid);
			Raid->Begin(RS, Town, Lane, true);
		}
	}
	PendingRaids = Save->PendingRaids;
	for (const FDLWorldBossSave& WB : Save->WorldBosses)
	{
		WorldBossClocks.FindOrAdd(WB.Row).NextSpawnAt = WB.NextSpawnAt;
	}
	UE_LOG(LogTemp, Log, TEXT("DL Director: restored %d Breaches, %d raids, active time %.0f s"), Breaches.Num(), Raids.Num(), ActiveTime);
}

FDLTownSave UDLWorldDirectorSubsystem::MakeTownSave(const ADLTown* T)
{
	FDLTownSave TS;
	if (!T)
	{
		return TS;
	}
	TS.TownId = T->TownId;
	TS.State = T->GetTownState() == EDLTownState::UnderAttack ? EDLTownState::Normal : T->GetTownState();
	TS.RespawnAt = T->GetRespawnAt();
	TS.MoraleUntil = T->GetMoraleUntil();
	TS.Ruined = T->GetPendingRuined();   // ruined buildings that are not loaded right now
	for (const TWeakObjectPtr<UDLRaidTargetComponent>& C : T->GetTargets())
	{
		if (!C.IsValid() || !C->GetOwner() || !C->IsBuilding()) { continue; }
		if (C->IsRuined()) { TS.Ruined.Add(C->GetOwner()->GetName(), C->GetAutoRepairAt()); }
		else { TS.Ruined.Remove(C->GetOwner()->GetName()); }
	}
	return TS;
}

void UDLWorldDirectorSubsystem::SaveNow(bool bSync)
{
	if (!bServer)
	{
		return;
	}
	bSaveDirty = false;
	UDLWorldEventsSave* Save = Cast<UDLWorldEventsSave>(UGameplayStatics::CreateSaveGameObject(UDLWorldEventsSave::StaticClass()));
	Save->ActiveTime = ActiveTime;
	Save->LastEventId = LastEventId;
	Save->NextRareBossRoll = NextRareBossRoll;
	for (const TPair<FName, FRegionClock>& C : RegionClocks)
	{
		FDLRegionClockSave& R = Save->Regions.AddDefaulted_GetRef();
		R.RegionId = C.Key;
		R.PeriodStart = C.Value.PeriodStart;
		R.RollOffset = C.Value.RollOffset;
		R.bRolledThisPeriod = C.Value.bRolledThisPeriod;
	}
	Save->Breaches = Breaches;
	for (const TWeakObjectPtr<ADLTownRaid>& W : Raids)
	{
		if (const ADLTownRaid* R = W.Get(); R && !R->IsFinished()) { Save->Raids.Add(R->GetSpec()); }
	}
	Save->PendingRaids = PendingRaids;
	TSet<FName> SavedTowns;
	for (const TWeakObjectPtr<ADLTown>& W : Towns)
	{
		const ADLTown* T = W.Get();
		if (!T) { continue; }
		Save->Towns.Add(MakeTownSave(T));
		SavedTowns.Add(T->TownId);
	}
	for (const TPair<FName, FDLTownSave>& Departed : DepartedTowns)
	{
		if (!SavedTowns.Contains(Departed.Key)) { Save->Towns.Add(Departed.Value); }
	}
	for (const TPair<FName, FWorldBossClock>& C : WorldBossClocks)
	{
		Save->WorldBosses.Add({ C.Key, C.Value.NextSpawnAt });
	}
	if (bSync)
	{
		UGameplayStatics::SaveGameToSlot(Save, DLSave::WorldSlot(UDLBreachSettings::Get()->SaveSlot), 0);
	}
	else
	{
		UGameplayStatics::AsyncSaveGameToSlot(Save, DLSave::WorldSlot(UDLBreachSettings::Get()->SaveSlot), 0);
	}
}

// ---- Debug -----------------------------------------------------------------------------------------------

FString UDLWorldDirectorSubsystem::DebugDump() const
{
	FString Out = FString::Printf(TEXT("Active %.0f s (session %.0f s), players %d, anchors %d, towns %d, lanes %d\n"),
		ActiveTime, GetSessionAge(), PlayerPawns.Num(), Anchors.Num(), Towns.Num(), Lanes.Num());
	Out += FString::Printf(TEXT("  Breach level gate %s: highest hero online %d, needs %d\n"),
		IsBreachGateOpen() ? TEXT("OPEN") : TEXT("CLOSED"), GetHighestHeroLevel(), UDLBreachSettings::Get()->MinHeroLevelForBreaches);
	for (const FDLBreachSpec& B : Breaches)
	{
		Out += FString::Printf(TEXT("  Breach %d  tier %s  lvl %d  %s  theme %s  mods %d  state %d  %.0f s left\n"),
			B.BreachId, *DLBreach::TierRowName(B.Tier).ToString(), B.Level, *B.RegionId.ToString(), *B.ThemeId.ToString(),
			B.Modifiers.Num(), (int32)B.State, B.ExpiresAt - ActiveTime);
	}
	for (const TWeakObjectPtr<ADLTownRaid>& W : Raids)
	{
		if (const ADLTownRaid* R = W.Get())
		{
			const FDLRaidSpec& S = R->GetSpec();
			Out += FString::Printf(TEXT("  Raid %d  %s  phase %d  wave %d/%d  budget %.0f/%.0f  march %.0f%%\n"),
				S.RaidId, *S.TownId.ToString(), (int32)S.Phase, S.WaveIndex, S.WavesTotal, S.BudgetLeft, S.BudgetTotal, S.MarchProgress * 100.f);
		}
	}
	Out += FString::Printf(TEXT("  Pending raids %d, bosses alive %d\n"), PendingRaids.Num(), Bosses.Num());
	return Out;
}

void UDLWorldDirectorSubsystem::AdminAdvance(double Seconds)
{
	ActiveTime += FMath::Max(0.0, Seconds);
}

ADLTownRaid* UDLWorldDirectorSubsystem::AdminStartRaid(EDLBreachTier Tier, FName TownId, const FVector& From)
{
	FRandomStream Rand(FMath::Rand());
	FDLBreachSpec Fake;
	Fake.BreachId = AllocateEventId();
	Fake.Tier = Tier;
	Fake.Location = From;
	Fake.RegionId = GetRegionAt(From);
	Fake.Level = ComputeLevel(Fake.RegionId, Tier);
	Fake.ThemeId = RollTheme(Fake.RegionId, Rand);
	RollModifiers(Tier, Rand, Fake.Modifiers);
	return StartRaid(Fake, TownId.IsNone() ? nullptr : FindTown(TownId));
}

#undef LOCTEXT_NAMESPACE
