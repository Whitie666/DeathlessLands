#include "AI/DLEnemySpawner.h"

#include "AI/DLEnemyAIController.h"
#include "AI/DLEnemyAISettings.h"
#include "AI/DLEnemyBrainComponent.h"
#include "AI/DLEnemyBehaviour.h"
#include "AI/DLEnemyDirectorSubsystem.h"
#include "Breach/DLBreachSpawn.h"   // ApplyPrototypeEnemyInit
#include "World/SATypes.h"   // FSA_EnemiesRow (starting-area/cpp/SATypes.h)
#include "World/DLWorldSubsystem.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/DataTable.h"
#include "GameFramework/Character.h"
#include "NavigationSystem.h"
#include "StateTree.h"
#include "WaterBodyActor.h"
#include "Perf/DLAssetKeepAlive.h"
#include "Misc/ConfigCacheIni.h"

namespace DLEnemySpawnerPrivate
{
	/**
	 * campaign_place (6 Dec): spawn rows that belong inside a town by design (Undercroft rats under Hearthmere until its
	 * sub-level is built, the training-yard dummies, the wake brawl, Fenhollow's stall imps, scripted Defend waves).
	 * DefaultGame.ini, section [/Script/DeathlessLands.DLEnemyAISettings]: +InTownSpawnRows=<DT_WorldSpawns row name>.
	 * Read once with GConfig, so no header changes.
	 */
	static bool IsInTownRowAllowed(FName SourceRow)
	{
		static TSet<FName> Allowed;
		static bool bLoaded = false;
		if (!bLoaded)
		{
			bLoaded = true;
			TArray<FString> Rows;
			if (GConfig)
			{
				GConfig->GetArray(TEXT("/Script/DeathlessLands.DLEnemyAISettings"), TEXT("InTownSpawnRows"), Rows, GGameIni);
			}
			for (const FString& Row : Rows)
			{
				const FString Trimmed = Row.TrimStartAndEnd();
				if (!Trimmed.IsEmpty()) Allowed.Add(FName(*Trimmed));
			}
		}
		return !SourceRow.IsNone() && Allowed.Contains(SourceRow);
	}

	/**
	 * Spawn rules (5 Dec, Whitie): nothing from a spawner inside a safe town (enemies, named, animals), except in a
	 * sub-level under it; named monsters and level 50+ enemies only in their own region. Open world only.
	 */
	static bool IsSpawnRefused(const ADLEnemySpawner* Spawner, const FDLEnemySpawnInit& Init, const FVector& Location, FString& OutWhy)
	{
		const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(Spawner);
		const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
		if (!WorldRules || !WorldRules->IsOpenWorld())
		{
			return false;
		}
		if (S->bNoSpawnsInTowns && !IsInTownRowAllowed(Spawner->SourceRow))
		{
			if (const FDLWorldPlace* Town = WorldRules->FindSafeTownAt(Location, S->TownSafeMargin_m * 100.f))
			{
				float SurfaceZ = 0.f;
				const bool bSubLevel = WorldRules->FindUndergroundPlaceAt(Location) && WorldRules->FindGround(FVector2D(Location), SurfaceZ)
					&& Location.Z < SurfaceZ - S->TownSubLevelDepth_m * 100.f;
				if (!bSubLevel)
				{
					OutWhy = FString::Printf(TEXT("inside the safe town %s"), *Town->DisplayName);
					return true;
				}
			}
		}
		const bool bStrong = !Init.NamedId.IsNone() || (S->OwnRegionOnlyFromLevel > 0 && Init.Level >= S->OwnRegionOnlyFromLevel);
		if (bStrong && !Init.bPassive)
		{
			const FName Here = WorldRules->GetRegionAt(Location);
			if (!Here.IsNone() && Here != Spawner->RegionId && Init.Level > WorldRules->GetRegionMinLevel(Here) + S->OutOfRegionLevelSlack)
			{
				OutWhy = FString::Printf(TEXT("belongs to %s but stands in %s (level %d+)"), *Spawner->RegionId.ToString(), *Here.ToString(), WorldRules->GetRegionMinLevel(Here));
				return true;
			}
		}
		return false;
	}

	/** Terrain or static mesh under Point (10 m above to 60 m below), water surfaces skipped. */
	static bool TraceGround(const UWorld* World, const FVector& Point, FVector& OutGround)
	{
		if (!World)
		{
			return false;
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(DLEnemySpawnerGround), false);
		const FCollisionObjectQueryParams Objects(ECC_WorldStatic);
		const FVector Start = Point + FVector(0.f, 0.f, 1000.f);
		const FVector End = Point - FVector(0.f, 0.f, 6000.f);
		for (int32 Attempt = 0; Attempt < 4; ++Attempt)
		{
			FHitResult Hit;
			if (!World->LineTraceSingleByObjectType(Hit, Start, End, Objects, Params))
			{
				return false;
			}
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
}

ADLEnemySpawner::ADLEnemySpawner()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 1.0f;   // spawners think once a second
	bReplicates = false;                    // server-only bookkeeping
	SetHidden(true);
	// A root component is required: an actor without one has no transform, so SpawnActor's location is dropped and
	// GetActorLocation() returns (0,0,0). Every world-spawn spawner then sat at the world origin (45 m under Hearthmere's
	// Ember Square), woke as soon as a hero logged in there and spawned the whole world's enemies under the town.
	USceneComponent* SpawnerRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SpawnerRoot->SetMobility(EComponentMobility::Movable);
	RootComponent = SpawnerRoot;
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false;             // World Partition: keep spawners always loaded on the server (they are tiny)
#endif
}

void ADLEnemySpawner::BeginPlay()
{
	Super::BeginPlay();
	if (!HasAuthority())
	{
		SetActorTickEnabled(false);
		return;
	}
	// Fixed slot list: counts are rolled once, respawns refill the same slots.
	Slots.Reset();
	for (int32 i = 0; i < Entries.Num(); ++i)
	{
		const int32 Count = FMath::RandRange(FMath::Max(1, Entries[i].CountMin), FMath::Max(Entries[i].CountMin, Entries[i].CountMax));
		for (int32 c = 0; c < Count; ++c)
		{
			FSlot& S = Slots.AddDefaulted_GetRef();
			S.EntryIndex = i;
		}
	}
	// Spread the first ticks of all spawners over a second.
	PrimaryActorTick.TickInterval = 1.0f;
	SetActorTickInterval(FMath::FRandRange(0.8f, 1.2f));
}

void ADLEnemySpawner::EndPlay(const EEndPlayReason::Type Reason)
{
	if (HasAuthority())
	{
		for (FSlot& S : Slots)
		{
			if (APawn* P = S.Pawn.Get()) { P->Destroy(); }
		}
	}
	Slots.Reset();
	Super::EndPlay(Reason);
}

bool ADLEnemySpawner::ScheduleAllows(const FDLSpawnEntry& Entry) const
{
	const UDLEnemyDirectorSubsystem* D = UDLEnemyDirectorSubsystem::Get(this);
	if (!D)
	{
		return false;
	}
	if (Entry.IsNamed() && Entry.NamedNightOnly && !D->IsNight())
	{
		return false;
	}
	switch (Schedule)
	{
	case EDLSpawnSchedule::Day:     return !D->IsNight();
	case EDLSpawnSchedule::Night:   return D->IsNight();
	case EDLSpawnSchedule::Event:   return D->IsEventActive(ScheduleKey);
	case EDLSpawnSchedule::Weather: return D->IsWeatherActive(ScheduleKey);
	default:                        return true;
	}
}

bool ADLEnemySpawner::AnyMemberFighting() const
{
	for (const FSlot& S : Slots)
	{
		if (const APawn* P = S.Pawn.Get())
		{
			const UDLEnemyBrainComponent* B = P->FindComponentByClass<UDLEnemyBrainComponent>();
			if (B && (B->GetAIState() == EDLEnemyAIState::Combat || B->GetAIState() == EDLEnemyAIState::Alert || B->GetAIState() == EDLEnemyAIState::Evading))
			{
				return true;
			}
		}
	}
	return false;
}

void ADLEnemySpawner::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UDLEnemyDirectorSubsystem* D = UDLEnemyDirectorSubsystem::Get(this);
	if (!D)
	{
		return;
	}
	const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
	const double Now = GetWorld()->GetTimeSeconds();
	const float ActR = (ActivateRadiusOverride_m > 0.f ? ActivateRadiusOverride_m : S->SpawnerActivateRadius_m) * 100.f;
	const float DeactR = FMath::Max(ActR + 2000.f, S->SpawnerDeactivateRadius_m * 100.f);
	const float NearestSq = D->DistanceToNearestPlayerSq(GetActorLocation());

	if (!bActive)
	{
		if (NearestSq <= ActR * ActR)
		{
			bActive = true;
			FarSince = 0.0;
		}
		else
		{
			return;
		}
	}
	else if (NearestSq > DeactR * DeactR)
	{
		if (FarSince <= 0.0) { FarSince = Now; }
		if (Now - FarSince > S->SpawnerDeactivateDelay_s && !AnyMemberFighting())
		{
			DespawnAll();
			bActive = false;
			return;
		}
	}
	else
	{
		FarSince = 0.0;
	}

	for (FSlot& Slot : Slots)
	{
		APawn* Pawn = Slot.Pawn.Get();
		const FDLSpawnEntry& Entry = Entries[Slot.EntryIndex];
		const bool bAllowed = ScheduleAllows(Entry);

		if (Pawn && !bAllowed)
		{
			// Schedule ended (dawn for night mobs, storm over): leave once out of combat.
			const UDLEnemyBrainComponent* B = Pawn->FindComponentByClass<UDLEnemyBrainComponent>();
			if (!B || B->GetAIState() == EDLEnemyAIState::Idle || B->GetAIState() == EDLEnemyAIState::Dormant)
			{
				Pawn->Destroy();
				Slot.Pawn.Reset();
				Slot.RespawnAt = 0.0;
			}
			continue;
		}
		if (!Pawn && bAllowed && Now >= Slot.RespawnAt && D->ConsumeSpawnBudget())
		{
			SpawnSlot(Slot);
		}
	}
}

void ADLEnemySpawner::ForceActivate()
{
	bActive = true;
	FarSince = 0.0;
}

void ADLEnemySpawner::DespawnAll()
{
	for (FSlot& S : Slots)
	{
		if (APawn* P = S.Pawn.Get())
		{
			P->Destroy();   // living members only; respawn timers of dead ones keep running
			S.RespawnAt = 0.0;
		}
		S.Pawn.Reset();
	}
}

// ---------------------------------------------------------------------------------------------

bool ADLEnemySpawner::BuildInit(const FDLSpawnEntry& Entry, FDLEnemySpawnInit& Out) const
{
	const UDLEnemyDirectorSubsystem* D = UDLEnemyDirectorSubsystem::Get(this);
	// Region's own table first: shared ids (Mob_RiftHorror...) have different stats per region.
	const FSA_EnemiesRow* Row = D ? D->FindEnemyRow(Entry.EnemyId, RegionId) : nullptr;
	if (!Row)
	{
		UE_LOG(LogTemp, Warning, TEXT("DLEnemySpawner %s: enemy '%s' not in the enemies table"), *GetName(), *Entry.EnemyId.ToString());
		return false;
	}
	const FDLEnemyArchetypeRow* Arch = D->FindArchetype(Entry.EnemyId);

	Out.EnemyId = Entry.EnemyId;
	Out.RegionId = RegionId;
	Out.DisplayName = Row->DisplayName;
	Out.Family = Row->Family;
	const int32 LMin = LevelMin > 0 ? LevelMin : Row->LevelMin;
	const int32 LMax = LevelMax > 0 ? LevelMax : Row->LevelMax;
	Out.Level = FMath::RandRange(FMath::Max(1, LMin), FMath::Max(LMin, LMax));
	Out.Stars = Row->Stars;
	Out.Rank = Arch ? Arch->Rank : (Row->Stars >= 3 ? EDLEnemyRank::Boss : Row->Stars == 2 ? EDLEnemyRank::Elite : Row->Stars == 1 ? EDLEnemyRank::Normal : EDLEnemyRank::Critter);
	Out.AggroProfile = FName(*Row->AggroProfile);
	Out.bPassive = Row->Passive || bPassive;
	Out.HPMult = Row->HPMult;
	Out.DamageMult = Row->DamageMult;
	Out.XPFracAtLevel = Row->XPFracAtLevel;
	Out.MoveSpeed_cms = Row->MoveSpeed_cms > 0 ? Row->MoveSpeed_cms : 450.f;
	Out.AttackInterval_s = Row->AttackInterval_s;
	Out.LootTable = FName(*Row->LootTable);
	Out.NameColour = FLinearColor::White;
	TArray<FString> Abilities;
	Row->Abilities.ParseIntoArray(Abilities, TEXT(";"));
	for (const FString& A : Abilities) { Out.Abilities.Add(FName(*A.TrimStartAndEnd())); }

	Out.IdleMode = IdleMode;
	Out.WanderRadius_m = Radius_m;

	if (Entry.IsNamed())
	{
		// Same model as the local mob, but bigger, with its own name and a unique named item.
		Out.NamedId = Entry.NamedId;
		Out.DisplayName = Entry.NamedDisplayName;
		Out.Scale = Entry.NamedMeshScale;
		if (Entry.NamedLevel > 0) { Out.Level = Entry.NamedLevel; }
		Out.Stars = Entry.NamedStars;
		Out.Rank = EDLEnemyRank::Named;
		Out.HPMult *= Entry.NamedHPMult;
		Out.DamageMult *= Entry.NamedDamageMult;
		Out.AggroProfile = Entry.NamedAggroProfile;
		Out.NamedItem = Entry.NamedItem;
		Out.NamedItemDropChance = Entry.NamedItemDropChance;
		Out.NameColour = DLEnemyAI::ParseHexColour(Entry.NamedColour, FLinearColor(0.8f, 0.6f, 0.2f));
		Out.bPassive = false;
	}
	return true;
}

void ADLEnemySpawner::RollPrefix(FDLEnemySpawnInit& Init) const
{
	const UDLEnemyDirectorSubsystem* D = UDLEnemyDirectorSubsystem::Get(this);
	UDataTable* Prefixes = D ? D->GetPrefixesTable() : nullptr;
	if (!Prefixes || !bAllowPrefix || !Init.NamedId.IsNone() || Init.Rank == EDLEnemyRank::Boss || Init.Rank == EDLEnemyRank::Critter || Init.bPassive)
	{
		return;
	}
	if (FMath::FRand() >= UDLEnemyAISettings::Get()->PrefixChance)
	{
		return;
	}
	TArray<FName> Names = Prefixes->GetRowNames();
	float Total = 0.f;
	for (const FName& N : Names) { Total += Prefixes->FindRow<FDLEnemyPrefixRow>(N, TEXT(""))->Weight; }
	float Roll = FMath::FRand() * Total;
	for (const FName& N : Names)
	{
		const FDLEnemyPrefixRow* P = Prefixes->FindRow<FDLEnemyPrefixRow>(N, TEXT(""));
		Roll -= P->Weight;
		if (Roll > 0.f) { continue; }
		Init.PrefixId = N;
		Init.Level += FMath::RandRange(P->LevelBonusMin, P->LevelBonusMax);
		Init.HPMult *= P->HPMult;
		Init.DamageMult *= P->DamageMult;
		Init.MoveSpeed_cms *= P->MoveSpeedMult;
		Init.Scale *= P->Scale;
		if (!P->AggroProfileOverride.IsNone()) { Init.AggroProfile = P->AggroProfileOverride; }
		Init.DisplayName = P->Prefix + TEXT(" ") + Init.DisplayName;
		Init.NameColour = DLEnemyAI::ParseHexColour(P->NameColour, Init.NameColour);
		return;
	}
}

FVector ADLEnemySpawner::PickSpawnLocation(float HalfHeight) const
{
	// Spread the group: a few tries for a point at least MinMemberSpacing_m from every living member, else the farthest.
	const float MinSpacingSq = FMath::Square(UDLEnemyAISettings::Get()->MinMemberSpacing_m * 100.f);
	FVector Best = FVector::ZeroVector;
	float BestDistSq = -1.f;
	for (int32 Try = 0; Try < 6; ++Try)
	{
		const FVector Candidate = PickSpawnLocationOnce(HalfHeight);
		float NearestSq = TNumericLimits<float>::Max();
		for (const FSlot& Other : Slots)
		{
			if (const APawn* Member = Other.Pawn.Get())
			{
				NearestSq = FMath::Min(NearestSq, static_cast<float>(FVector::DistSquared2D(Member->GetActorLocation(), Candidate)));
			}
		}
		if (NearestSq >= MinSpacingSq)
		{
			return Candidate;
		}
		if (NearestSq > BestDistSq)
		{
			BestDistSq = NearestSq;
			Best = Candidate;
		}
	}
	return Best;
}

FVector ADLEnemySpawner::PickSpawnLocationOnce(float HalfHeight) const
{
	FVector Origin = GetActorLocation();
	if (const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
	{
		// Table heights are approximate: snap the spawner onto the navmesh first (up to 50 m up/down).
		FNavLocation Projected;
		if (Nav->GetDefaultNavDataInstance() && Nav->ProjectPointToNavigation(Origin, Projected, FVector(500.f, 500.f, 5000.f)))
		{
			Origin = Projected.Location;
			FNavLocation NavLoc;
			if (Nav->GetRandomReachablePointInRadius(Origin, FMath::Max(Radius_m, 1.f) * 100.f, NavLoc))
			{
				return NavLoc.Location + FVector(0, 0, HalfHeight + 5.f);
			}
		}
	}
	// No navmesh here (World Partition navmesh not built / not streamed): a random point in the radius, put on the
	// terrain under it. Spawners wake only with a player within ~180 m, so the ground there is streamed in.
	const FVector2D Offset = FMath::RandPointInCircle(FMath::Max(Radius_m, 1.f) * 100.f * 0.8f);
	FVector Ground;
	if (DLEnemySpawnerPrivate::TraceGround(GetWorld(), Origin + FVector(Offset.X, Offset.Y, 0.f), Ground) ||
		DLEnemySpawnerPrivate::TraceGround(GetWorld(), Origin, Ground))
	{
		return Ground + FVector(0, 0, HalfHeight + 5.f);
	}
	return Origin + FVector(0, 0, HalfHeight + 5.f);
}

void ADLEnemySpawner::SpawnSlot(FSlot& Slot)
{
	const FDLSpawnEntry& Entry = Entries[Slot.EntryIndex];
	FDLEnemySpawnInit Init;
	if (!BuildInit(Entry, Init))
	{
		Slot.RespawnAt = GetWorld()->GetTimeSeconds() + 60.0;   // do not spam the log every second
		return;
	}
	RollPrefix(Init);

	const UDLEnemyDirectorSubsystem* D = UDLEnemyDirectorSubsystem::Get(this);
	const UDLEnemyAISettings* S = UDLEnemyAISettings::Get();
	const FDLEnemyArchetypeRow* Arch = D->FindArchetype(Init.EnemyId);

	// Classes are small and shared by many slots; the place script's README tells you to add them to the
	// Asset Manager's always-loaded list so this sync load is a no-op at runtime.
	TSubclassOf<APawn> PawnClass = (Arch && !Arch->PawnClass.IsNull()) ? Arch->PawnClass.LoadSynchronous() : S->DefaultPawnClass.LoadSynchronous();
	if (!PawnClass)
	{
		Slot.RespawnAt = GetWorld()->GetTimeSeconds() + 60.0;
		return;
	}
	UDLAssetKeepAlive::Keep(this, PawnClass.Get());	// PerfP1: a Blueprint class with no living instance is not GC'd and re-loaded

	float HalfHeight = 90.f;
	if (const ACharacter* CDO = Cast<ACharacter>(PawnClass->GetDefaultObject()))
	{
		HalfHeight = CDO->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * Init.Scale;
	}
	const FVector Loc = PickSpawnLocation(HalfHeight);
	FString Refusal;
	if (DLEnemySpawnerPrivate::IsSpawnRefused(this, Init, Loc, Refusal))
	{
		// Not in a safe town, not out of its region. Checked again in a minute (a misplaced spawner stays quiet).
		static TSet<FName> Logged;
		if (!Logged.Contains(GetFName()))
		{
			Logged.Add(GetFName());
			UE_LOG(LogTemp, Warning, TEXT("DLEnemySpawner %s (%s): %s level %d refused, %s"), *GetName(), *SourceRow.ToString(),
				*Init.EnemyId.ToString(), Init.Level, *Refusal);
		}
		Slot.RespawnAt = GetWorld()->GetTimeSeconds() + 60.0;
		return;
	}
	const FRotator Rot = IdleMode == EDLIdleMode::Guard ? GetActorRotation() : FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f);
	Init.HomeLocation = Loc;
	Init.HomeRotation = Rot;

	APawn* Pawn = GetWorld()->SpawnActorDeferred<APawn>(PawnClass, FTransform(Rot, Loc), this, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (!Pawn)
	{
		Slot.RespawnAt = GetWorld()->GetTimeSeconds() + 10.0;
		return;
	}
	if (!Pawn->AIControllerClass || !Pawn->AIControllerClass->IsChildOf(ADLEnemyAIController::StaticClass()))
	{
		Pawn->AIControllerClass = ADLEnemyAIController::StaticClass();
	}
	Pawn->AutoPossessAI = EAutoPossessAI::Spawned;
	DLBreachSpawn::ApplyPrototypeEnemyInit(Pawn, Init);   // prototype pawn: pack level / rank / name instead of level 1 Normal
	Pawn->FinishSpawning(FTransform(Rot, Loc));

	UDLEnemyBrainComponent* Brain = Pawn->FindComponentByClass<UDLEnemyBrainComponent>();
	if (!Brain)
	{
		Brain = NewObject<UDLEnemyBrainComponent>(Pawn, TEXT("EnemyBrain"));
		Brain->RegisterComponent();
	}
	Brain->InitFromSpawn(Init, this);
	Brain->OnDied.AddUniqueDynamic(this, &ThisClass::HandleMemberDied);

	if (!Init.PrefixId.IsNone() && D->GetPrefixesTable())
	{
		const FDLEnemyPrefixRow* P = D->GetPrefixesTable()->FindRow<FDLEnemyPrefixRow>(Init.PrefixId, TEXT(""), false);
		UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn);
		const FGameplayTag Tag = P ? FGameplayTag::RequestGameplayTag(P->GrantTag, false) : FGameplayTag();
		if (ASC && Tag.IsValid()) { ASC->AddLooseGameplayTag(Tag); }
	}

	if (ADLEnemyAIController* AIC = Cast<ADLEnemyAIController>(Pawn->GetController()))
	{
		// enemy_ai_fix: a tree only when its asset exists; nullptr = the native C++ driver (no load warning per spawn).
		UStateTree* Tree = DLEnemyBehaviour::ResolveTree(Arch, Arch ? Arch->Archetype : EDLBehaviourArchetype::Brute);
		UDLAssetKeepAlive::Keep(this, Tree);	// PerfP1
		AIC->StartEnemyLogic(Tree);
	}
	Slot.Pawn = Pawn;
}

void ADLEnemySpawner::HandleMemberDied(UDLEnemyBrainComponent* Brain, AActor* Killer)
{
	APawn* Pawn = Brain ? Brain->GetPawn() : nullptr;
	for (FSlot& Slot : Slots)
	{
		if (Slot.Pawn.Get() != Pawn)
		{
			continue;
		}
		const FDLSpawnEntry& Entry = Entries[Slot.EntryIndex];
		const double Now = GetWorld()->GetTimeSeconds();
		if (Entry.IsNamed())
		{
			Slot.RespawnAt = Now + 60.0 * FMath::FRandRange(Entry.NamedRespawnMin_min, FMath::Max(Entry.NamedRespawnMin_min, Entry.NamedRespawnMax_min));
		}
		else
		{
			Slot.RespawnAt = Now + (RespawnSec > 0.f ? RespawnSec : UDLEnemyAISettings::Get()->DefaultRespawn_s);
		}
		Slot.Pawn.Reset();
		OnEnemyKilled.Broadcast(this, Pawn, Brain->GetSpawnInit(), Killer);
		if (Pawn) { Pawn->SetLifeSpan(CorpseLifeSpan_s); }
		return;
	}
}

// ---------------------------------------------------------------------------------------------

APawn* ADLEnemySpawner::GetPackLeader() const
{
	for (const FSlot& S : Slots)
	{
		if (APawn* P = S.Pawn.Get()) { return P; }
	}
	return nullptr;
}

int32 ADLEnemySpawner::GetPackIndex(const APawn* Member) const
{
	int32 Index = 0;
	for (const FSlot& S : Slots)
	{
		if (const APawn* P = S.Pawn.Get())
		{
			if (P == Member) { return Index; }
			++Index;
		}
	}
	return INDEX_NONE;
}

FVector ADLEnemySpawner::GetPatrolPoint(int32 Index) const
{
	return PatrolPoints.IsValidIndex(Index) ? GetActorTransform().TransformPosition(PatrolPoints[Index]) : GetActorLocation();
}
