#include "Game/DLGameMode.h"
#include <initializer_list>
#include "Game/DLTestArena.h"
#include "Characters/DLHeroCharacter.h"
#include "Characters/DLEnemyCharacter.h"
#include "UI/DLHUD.h"
#include "Game/DLPlayerController.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "Game/DLPlayerController.h"
#include "CharacterCreator/DLCreatorSave.h"
#include "CharacterCreator/DLAppearanceComponent.h"
#include "HAL/IConsoleManager.h"

namespace DLRespawnHold
{
	static TAutoConsoleVariable<float> CVarMinDelay(
		TEXT("dl.Respawn.MinDelay"), 6.f,
		TEXT("Seconds on the death screen before the next hero can rise after a permanent death."));
	static TAutoConsoleVariable<float> CVarCreatorTimeout(
		TEXT("dl.Respawn.CreatorTimeout"), 180.f,
		TEXT("Seconds the server waits for a player in the character creator after a permanent death; then a random hero rises."));
}
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "DeathlessLands.h"
#include "Core/DLGameData.h"
#include "Game/DLWorldShots.h"
#include "Game/DLSwimTest.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "CollisionQueryParams.h"
#include "World/DLWorldSubsystem.h"
#include "World/WorldTypes.h"
#include "Engine/DataTable.h"
#include "Integration/DLPlayerState.h"
#include "Integration/DLGameState.h"
#include "AI/DLEnemySpawner.h"
#include "Online/DLEOSSubsystem.h"
#include "Engine/GameInstance.h"

ADLGameMode::ADLGameMode()
{
	DefaultPawnClass = ADLHeroCharacter::StaticClass();
	HUDClass = ADLHUD::StaticClass();
	PlayerControllerClass = ADLPlayerController::StaticClass();
	PlayerStateClass = ADLPlayerState::StaticClass();
	GameStateClass = ADLGameState::StaticClass();
}

bool ADLGameMode::IsOpenWorld() const
{
	// The big world map is the only partitioned one; the test arena is built on an engine template map.
	return GetWorld() && GetWorld()->IsPartitionedWorld();
}

void ADLGameMode::EnsureArena()
{
	if (bWorldReady)
	{
		return;
	}
	bWorldReady = true;
	if (!IsOpenWorld())
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Arena = GetWorld()->SpawnActor<ADLTestArena>(ADLTestArena::StaticClass(), FVector(0.f, 0.f, ADLTestArena::GroundZ), FRotator::ZeroRotator, Params);
	}
	SetupSpawnPoints();
}

void ADLGameMode::SetupSpawnPoints()
{
	SpawnPoints.Reset();
	const float Z = ADLTestArena::GroundZ + 250.f;
	// Open world: until the settlements from DT_EnemySettlements are placed, the same camps stand east of
	// Hearthmere's wall. Heights are found on the terrain when each enemy spawns.
	const FVector2D Origin = IsOpenWorld() ? FVector2D(45000.f, 0.f) : FVector2D::ZeroVector;

	// Normal enemies come back after about a minute; elites a little later; bosses rarely.
	auto Add = [this, Z, Origin](float X, float Y, EDLEnemyRank Rank, int32 LevelOffset, const FDLEnemySetup& Setup)
	{
		FDLEnemySpawnPoint P;
		P.Location = FVector(X + Origin.X, Y + Origin.Y, Z);
		P.Rank = Rank;
		P.LevelOffset = LevelOffset;
		P.RespawnDelay = Rank == EDLEnemyRank::Boss ? 300.f : (Rank == EDLEnemyRank::Elite ? 90.f : 60.f);
		P.Setup = Setup;
		SpawnPoints.Add(P);
	};
	auto Guard = [](int32 Group, float Yaw, bool bAllRound = false)
	{
		FDLEnemySetup S;
		S.Behavior = EDLEnemyBehavior::Guard;
		S.GroupId = Group;
		S.FacingYaw = Yaw;
		S.bFullCircleAggro = bAllRound;
		return S;
	};
	auto Patrol = [Z, Origin](int32 Group, std::initializer_list<FVector2D> Route)
	{
		FDLEnemySetup S;
		S.Behavior = EDLEnemyBehavior::Patrol;
		S.GroupId = Group;
		for (const FVector2D& P : Route)
		{
			S.PatrolPoints.Add(FVector(P.X + Origin.X, P.Y + Origin.Y, Z));
		}
		return S;
	};
	auto Wanderer = [](bool bAggressive)
	{
		FDLEnemySetup S;
		S.Behavior = EDLEnemyBehavior::Wander;
		S.bAggressive = bAggressive;
		return S;
	};

	// Camp 1 (east, close): three guards watching the road from the west. Sneak round the back to skip them.
	Add(2600, 300, EDLEnemyRank::Normal, 0, Guard(1, 180.f));
	Add(2900, -200, EDLEnemyRank::Normal, 0, Guard(1, 200.f));
	Add(3100, 500, EDLEnemyRank::Normal, 0, Guard(1, 150.f));

	// A lone sentry walking the road between the first two camps.
	Add(3600, -500, EDLEnemyRank::Normal, 0, Patrol(0, { FVector2D(3600, -500), FVector2D(4200, 200), FVector2D(3700, 900) }));

	// Camp 2 (east): a pack around an elite that senses in every direction.
	Add(4600, -900, EDLEnemyRank::Normal, 1, Guard(2, 180.f));
	Add(4800, -400, EDLEnemyRank::Normal, 1, Guard(2, 160.f));
	Add(5000, -1100, EDLEnemyRank::Normal, 1, Patrol(2, { FVector2D(5000, -1100), FVector2D(5400, -600), FVector2D(4700, -1300) }));
	Add(4900, -700, EDLEnemyRank::Elite, 1, Guard(2, 180.f, true));

	// Camp 3 (south-east): two patrols circling an elite guard.
	Add(5200, 2200, EDLEnemyRank::Normal, 2, Patrol(3, { FVector2D(5200, 2200), FVector2D(5900, 2700), FVector2D(6000, 1900) }));
	Add(5500, 2600, EDLEnemyRank::Normal, 2, Patrol(3, { FVector2D(5500, 2600), FVector2D(5000, 1800), FVector2D(5800, 1700) }));
	Add(5700, 2000, EDLEnemyRank::Elite, 2, Guard(3, 200.f));

	// Boss, far east behind the wall. Senses all around. Rare respawn.
	Add(8500, 0, EDLEnemyRank::Boss, 3, Guard(0, 180.f, true));

	// Parkour district: harmless wanderers that only fight back, and one hostile loner.
	Add(-2400, 3300, EDLEnemyRank::Normal, 0, Wanderer(false));
	Add(-800, 3300, EDLEnemyRank::Normal, 0, Wanderer(false));
	Add(800, 3300, EDLEnemyRank::Normal, 1, Wanderer(true));

	if (IsOpenWorld())
	{
		// Wolf packs in the woods outside Hearthmere's wall: the first hunt for new heroes. Roaming, aggressive,
		// each pack fights together. The north-west pack has an alpha.
		auto Wolf = [this](float X, float Y, int32 Group, bool bAlpha)
		{
			FDLEnemySpawnPoint P;
			P.Location = FVector(X, Y, 0.f);
			P.Rank = bAlpha ? EDLEnemyRank::Elite : EDLEnemyRank::Normal;
			P.FixedLevel = bAlpha ? 3 : 2;
			P.RespawnDelay = bAlpha ? 180.f : 75.f;
			P.Look = bAlpha ? TEXT("Alpha wolf") : TEXT("Grey wolf");
			P.FixedName = bAlpha ? TEXT("Alpha Wolf") : TEXT("Grey Wolf");
			P.Setup.Behavior = EDLEnemyBehavior::Wander;
			P.Setup.bAggressive = true;
			P.Setup.bFullCircleAggro = true;
			P.Setup.GroupId = Group;
			SpawnPoints.Add(P);
		};
		Wolf(-30000.f, -27000.f, 40, false);
		Wolf(-31500.f, -25500.f, 40, false);
		Wolf(-29000.f, -25000.f, 40, false);
		Wolf(-30500.f, -26200.f, 40, true);
		Wolf(31000.f, 24000.f, 41, false);
		Wolf(32500.f, 25500.f, 41, false);
		Wolf(-26000.f, 30000.f, 42, false);
		Wolf(-27500.f, 31500.f, 42, false);
		// The pack's placed spawners are built from the same DT_EnemySettlements rows; spawning both
		// would put two populations on every camp. Only use the prototype settlements without them.
		bool bPackSpawnersPlaced = false;
		for (TActorIterator<ADLEnemySpawner> SpawnerIt(GetWorld()); SpawnerIt; ++SpawnerIt)
		{
			bPackSpawnersPlaced = true;
			break;
		}
		if (!bPackSpawnersPlaced)
		{
			SetupSettlementSpawns();
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("DLGameMode: pack enemy spawners found, prototype settlement spawns skipped."));
		}
	}
}

void ADLGameMode::SetupSettlementSpawns()
{
	Settlements.Reset();
	const UDataTable* Table = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/World/DT_EnemySettlements.DT_EnemySettlements"));
	if (!Table)
	{
		UE_LOG(LogDeathless, Warning, TEXT("DT_EnemySettlements not found: the open world has no enemy settlements."));
		return;
	}
	const int32 FirstPoint = SpawnPoints.Num();
	for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
	{
		const FEnemySettlementsRow* Row = reinterpret_cast<const FEnemySettlementsRow*>(Pair.Value);
		const int32 SettlementIndex = Settlements.Num();
		FDLSettlementState& State = Settlements.AddDefaulted_GetRef();
		State.Id = Pair.Key;
		State.DisplayName = Row->DisplayName;
		// Data is metres with Y north; Unreal is cm with Y south.
		State.Centre = FVector2D(Row->X_m * 100.f, -Row->Y_m * 100.f);
		State.RadiusCm = FMath::Max(Row->Radius_m, 30) * 100.f;

		// "6-9" -> levels 6 to 9.
		int32 MinLevel = 1, MaxLevel = 1;
		FString Low, High;
		if (Row->LevelBand.Split(TEXT("-"), &Low, &High))
		{
			MinLevel = FMath::Max(1, FCString::Atoi(*Low));
			MaxLevel = FMath::Max(MinLevel, FCString::Atoi(*High));
		}
		else
		{
			MinLevel = MaxLevel = FMath::Max(1, FCString::Atoi(*Row->LevelBand));
		}

		// Same layout every time the server starts, so players can learn a camp.
		FRandomStream Random(GetTypeHash(Pair.Key));
		const int32 Total = FMath::Clamp(Row->Population, 1, 20);
		const int32 Elites = FMath::Clamp(Row->Elites, 0, Total - 1);
		const float Z = Row->Z_m * 100.f + 150.f;
		const float RespawnDelay = FMath::Max(Row->RespawnMinutes, 1) * 60.f;

		for (int32 i = 0; i < Total; ++i)
		{
			FDLEnemySpawnPoint P;
			P.Settlement = SettlementIndex;
			P.RespawnDelay = RespawnDelay;
			P.Setup.GroupId = 1000 + SettlementIndex * 8 + i / 4; // packs of four help each other

			if (i == 0)
			{
				// The chief stands in the middle and notices everything.
				P.Location = FVector(State.Centre.X, State.Centre.Y, Z);
				P.Rank = EDLEnemyRank::Elite;
				P.FixedLevel = MaxLevel + 1;
				P.FixedName = Row->Chief;
				int32 Paren = INDEX_NONE;
				if (P.FixedName.FindChar(TEXT('('), Paren))
				{
					P.FixedName = P.FixedName.Left(Paren).TrimEnd();
				}
				P.FixedName.ReplaceInline(TEXT("Elite_"), TEXT(""));
				P.Setup.Behavior = EDLEnemyBehavior::Guard;
				P.Setup.bFullCircleAggro = true;
				P.Setup.FacingYaw = Random.FRandRange(0.f, 360.f);
			}
			else
			{
				const float Angle = Random.FRandRange(0.f, 2.f * PI);
				const float Dist = FMath::Sqrt(Random.FRand()) * State.RadiusCm * 0.85f;
				P.Location = FVector(State.Centre.X + FMath::Cos(Angle) * Dist, State.Centre.Y + FMath::Sin(Angle) * Dist, Z);
				P.Rank = i <= Elites ? EDLEnemyRank::Elite : EDLEnemyRank::Normal;
				P.FixedLevel = Random.RandRange(MinLevel, MaxLevel);
				const int32 Duty = i % 4;
				if (Duty == 0)
				{
					// Walks a triangle around the edge of the settlement.
					P.Setup.Behavior = EDLEnemyBehavior::Patrol;
					for (int32 k = 0; k < 3; ++k)
					{
						const float A = Angle + k * (2.f * PI / 3.f);
						P.Setup.PatrolPoints.Add(FVector(State.Centre.X + FMath::Cos(A) * State.RadiusCm * 0.9f, State.Centre.Y + FMath::Sin(A) * State.RadiusCm * 0.9f, Z));
					}
				}
				else if (Duty == 1)
				{
					P.Setup.Behavior = EDLEnemyBehavior::Wander;
				}
				else
				{
					// Guards look away from the middle.
					P.Setup.Behavior = EDLEnemyBehavior::Guard;
					P.Setup.FacingYaw = FMath::RadiansToDegrees(Angle);
				}
			}
			SpawnPoints.Add(P);
		}
	}
	UE_LOG(LogDeathless, Log, TEXT("World: %d enemy settlements, %d spawn points"), Settlements.Num(), SpawnPoints.Num() - FirstPoint);
}

void ADLGameMode::UpdateSettlementActivity()
{
	if (Settlements.Num() == 0)
	{
		return;
	}
	TArray<FVector2D, TInlineAllocator<16>> Heroes;
	for (TActorIterator<ADLHeroCharacter> It(GetWorld()); It; ++It)
	{
		if (!It->IsDead())
		{
			Heroes.Add(FVector2D(It->GetActorLocation()));
		}
	}
	const float Now = GetWorld()->GetTimeSeconds();
	// Both ranges stay inside the 512 m streaming range, so enemies never stand on terrain the server unloaded.
	const float WakeRange = 20000.f;  // enemies appear when a hero is within 200 m of the edge
	const float SleepRange = 30000.f; // and are removed after 30 s with nobody within 300 m
	for (int32 Index = 0; Index < Settlements.Num(); ++Index)
	{
		FDLSettlementState& State = Settlements[Index];
		float Nearest = TNumericLimits<float>::Max();
		for (const FVector2D& Hero : Heroes)
		{
			Nearest = FMath::Min(Nearest, FVector2D::Distance(Hero, State.Centre) - State.RadiusCm);
		}
		if (Nearest < WakeRange)
		{
			if (!State.bActive)
			{
				UE_LOG(LogDeathless, Log, TEXT("Settlement %s wakes up"), *State.DisplayName);
			}
			State.bActive = true;
		}
		if (Nearest < SleepRange)
		{
			State.LastHeroNearTime = Now;
		}
		else if (State.bActive && Now - State.LastHeroNearTime > 30.f)
		{
			State.bActive = false;
			int32 Removed = 0;
			for (FDLEnemySpawnPoint& Point : SpawnPoints)
			{
				if (Point.Settlement == Index && Point.Enemy.IsValid())
				{
					Point.Enemy->Destroy();
					Point.Enemy = nullptr;
					++Removed;
				}
			}
			UE_LOG(LogDeathless, Log, TEXT("Settlement %s sleeps, %d enemies removed"), *State.DisplayName, Removed);
		}
	}
}

void ADLGameMode::StartPlay()
{
	EnsureArena();
	Super::StartPlay();

	UpdateSpawns();
	GetWorldTimerManager().SetTimer(SpawnTimer, this, &ADLGameMode::UpdateSpawns, 0.5f, true);

	// Test scaffolding: -DLWorldShots flies a camera over the world, saves screenshots and quits.
	if (IsOpenWorld() && FParse::Param(FCommandLine::Get(), TEXT("DLWorldShots")))
	{
		GetWorld()->SpawnActor<ADLWorldShots>();
	}
	if (IsOpenWorld() && (FParse::Param(FCommandLine::Get(), TEXT("DLSwimTest")) || FParse::Param(FCommandLine::Get(), TEXT("DLSpawnShot"))))
	{
		GetWorld()->SpawnActor<ADLSwimTest>();
	}

	// Dedicated server: advertise the world as an online session so "Play Online" can find it without an IP.
	// StartServerSession returns early when not dedicated or when the session already exists (seamless travel).
	if (GetNetMode() == NM_DedicatedServer)
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			if (UDLEOSSubsystem* EOS = GI->GetSubsystem<UDLEOSSubsystem>())
			{
				EOS->StartServerSession();
			}
		}
	}
}

FTransform ADLGameMode::GetPlayerSpawnTransform()
{
	// Spread players in a ring so 16 people don't spawn inside each other.
	const int32 Index = NextPlayerSpawnIndex++;
	const float Angle = (Index % 16) * (2.f * PI / 16.f);
	const float Radius = Index == 0 ? 0.f : 300.f;
	FVector Location(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, ADLTestArena::GroundZ + 150.f);
	FRotator Facing = FRotator::ZeroRotator;
	if (IsOpenWorld())
	{
		// Hearthmere, the start town. The terrain under it may not be streamed in yet; see HoldUntilGround.
		const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(this);
		const FVector Start = WorldRules ? WorldRules->GetStartLocation() : FVector(0.f, 0.f, 4500.f);
		Location += FVector(Start.X, Start.Y, 0.f);
		Facing.Yaw = WorldRules ? WorldRules->GetStartYaw() : 0.f;
		float GroundZ = 0.f;
		Location.Z = (WorldRules && WorldRules->FindLoadedGround(FVector2D(Location), GroundZ)) ? GroundZ + 150.f : Start.Z + 300.f;
	}
	return FTransform(Facing, Location);
}

void ADLGameMode::HoldUntilGround(ADLHeroCharacter* Hero)
{
	if (!Hero)
	{
		return;
	}
	// Always freeze new heroes until the terrain under the start spot is there, then drop them onto it. At login the
	// terrain is usually not streamed in yet, and a hero placed at a guessed height falls through the world.
	Hero->GetCharacterMovement()->StopMovementImmediately();
	Hero->GetCharacterMovement()->SetMovementMode(MOVE_None);
	WaitingForGround.AddUnique(Hero);
	WaitingSince.Add(Hero, GetWorld()->GetTimeSeconds());
	UpdateWaitingForGround();
}

void ADLGameMode::UpdateWaitingForGround()
{
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(this);
	for (int32 i = WaitingForGround.Num() - 1; i >= 0; --i)
	{
		ADLHeroCharacter* Hero = WaitingForGround[i].Get();
		if (!Hero || !WorldRules)
		{
			WaitingSince.Remove(WaitingForGround[i]);
			WaitingForGround.RemoveAtSwap(i);
			continue;
		}
		// The start spot (cathedral steps) may not have been known when the hero spawned: move it there now.
		FVector Location = Hero->GetActorLocation();
		const FVector Start = WorldRules->GetStartLocation();
		if (Start.Size2D() < 1.f)
		{
			continue;   // the world's places are not loaded yet
		}
		if (FVector::DistSquared2D(Location, Start) > FMath::Square(1500.f))
		{
			const float Angle = FMath::FRandRange(0.f, 2.f * PI);
			const float Radius = FMath::FRandRange(0.f, 300.f);
			Location.X = Start.X + FMath::Cos(Angle) * Radius;
			Location.Y = Start.Y + FMath::Sin(Angle) * Radius;
			if (AController* Controller = Hero->GetController())
			{
				Controller->SetControlRotation(FRotator(0.f, WorldRules->GetStartYaw(), 0.f));
			}
			Hero->SetActorRotation(FRotator(0.f, WorldRules->GetStartYaw(), 0.f));
		}
		// Only trust the ground once the cells there are streamed in: before that the trace can hit something lower
		// (a deck, a sea-floor mesh) and the town's terrain then loads above the hero. After 30 s take what is there.
		float GroundZ = 0.f;
		const double* Since = WaitingSince.Find(Hero);
		const bool bWaitedTooLong = Since && GetWorld()->GetTimeSeconds() - *Since > 30.0;
		const bool bGround = bWaitedTooLong ? WorldRules->FindGround(FVector2D(Location), GroundZ) : WorldRules->FindLoadedGround(FVector2D(Location), GroundZ);
		if (bGround)
		{
			if (bWaitedTooLong)
			{
				UE_LOG(LogDeathless, Warning, TEXT("World: terrain at %s still streaming after 30 s, placing %s on what is there"), *Location.ToString(), *Hero->GetName());
			}
			// hip_fit_spawn (Whitie 8 Dec: spawned inside the Ember Square market stall): never put a hero into a stall,
			// a prop, under a roof or against a wall; walk out in rings to the nearest clear spot on the town's level.
			if (FVector::DistSquared2D(Location, Start) <= FMath::Square(3000.f))
			{
				const FVector Before = Location;
				float ClearZ = GroundZ;
				if (FindClearStartSpot(Hero, Location, Start.Z, ClearZ))
				{
					GroundZ = ClearZ;
					if (FVector::DistSquared2D(Before, Location) > 1.f)
					{
						UE_LOG(LogDeathless, Log, TEXT("World: start spot of %s moved %.1f m to a clear place"), *Hero->GetName(), FVector::Dist2D(Before, Location) / 100.f);
					}
				}
				else
				{
					UE_LOG(LogDeathless, Warning, TEXT("World: no clear start spot near %s for %s, using it as it is"), *Location.ToString(), *Hero->GetName());
				}
			}
			WaitingSince.Remove(Hero);
			Location.Z = GroundZ + 150.f;
			Hero->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
			Hero->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
			UE_LOG(LogDeathless, Log, TEXT("World: %s placed at %s"), *Hero->GetName(), *Location.ToString());
			WaitingForGround.RemoveAtSwap(i);
		}
		else
		{
			Hero->SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
}

bool ADLGameMode::IsStartSpotClear(const ADLHeroCharacter* Hero, const FVector2D& XY, float GroundZ) const
{
	const UWorld* World = GetWorld();
	if (!World || !Hero)
	{
		return false;
	}
	float Radius = 42.f, HalfHeight = 92.f;
	if (const UCapsuleComponent* Capsule = Hero->GetCapsuleComponent())
	{
		Radius = Capsule->GetScaledCapsuleRadius();
		HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLStartSpot), false, Hero);
	FCollisionQueryParams Complex(SCENE_QUERY_STAT(DLStartSpotComplex), true, Hero);
	const FVector Feet(XY.X, XY.Y, GroundZ);

	// 1) Room for the capsule plus elbow room (simple collision of houses, walls, crates, posts).
	const FVector Centre = Feet + FVector(0.f, 0.f, HalfHeight + 12.f);
	if (World->OverlapBlockingTestByChannel(Centre, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(Radius + 45.f, HalfHeight), Params))
	{
		return false;
	}
	// 2) Nothing over the head up to 4.5 m (stall roofs, arches, balconies, eaves), by triangles so meshes without
	//    simple collision count too.
	if (World->LineTraceTestByChannel(Feet + FVector(0.f, 0.f, 40.f), Feet + FVector(0.f, 0.f, 450.f), ECC_Visibility, Complex))
	{
		return false;
	}
	// 3) The real floor (by triangles) is where the ground trace said: no prop the hero would stand inside.
	FHitResult Floor;
	if (World->LineTraceSingleByChannel(Floor, Feet + FVector(0.f, 0.f, 250.f), Feet - FVector(0.f, 0.f, 60.f), ECC_Visibility, Complex)
		&& FMath::Abs(Floor.ImpactPoint.Z - GroundZ) > 35.f)
	{
		return false;
	}
	// 4) No mesh within arm's reach at knee and chest height, by triangles (goods, counters, posts without simple shapes).
	for (int32 i = 0; i < 8; ++i)
	{
		const float A = i * (2.f * PI / 8.f);
		const FVector Dir(FMath::Cos(A), FMath::Sin(A), 0.f);
		for (const float Z : { 45.f, 130.f })
		{
			const FVector From = Feet + FVector(0.f, 0.f, Z);
			if (World->LineTraceTestByChannel(From, From + Dir * (Radius + 70.f), ECC_Visibility, Complex))
			{
				return false;
			}
		}
	}
	return true;
}

bool ADLGameMode::FindClearStartSpot(const ADLHeroCharacter* Hero, FVector& InOutLocation, float ReferenceZ, float& OutGroundZ) const
{
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(this);
	if (!WorldRules || !Hero)
	{
		return false;
	}
	// Rings of 1.5 m out to 15 m, 12 spots each (the first ring starts toward the original facing).
	const FVector2D Base(InOutLocation);
	const float StartAngle = FMath::DegreesToRadians(WorldRules->GetStartYaw());
	for (int32 Ring = 0; Ring <= 10; ++Ring)
	{
		const int32 Count = Ring == 0 ? 1 : 12;
		for (int32 k = 0; k < Count; ++k)
		{
			const float A = StartAngle + k * (2.f * PI / Count) + (Ring % 2) * (PI / Count);
			const FVector2D XY = Base + FVector2D(FMath::Cos(A), FMath::Sin(A)) * (Ring * 150.f);
			float Z = 0.f;
			if (!WorldRules->FindGround(XY, Z))
			{
				continue;
			}
			// On the town's own level: not on a roof, a wall top or down in a cellar or riverbed.
			if (FMath::Abs(Z - ReferenceZ) > 150.f)
			{
				continue;
			}
			if (IsStartSpotClear(Hero, XY, Z))
			{
				InOutLocation.X = XY.X;
				InOutLocation.Y = XY.Y;
				OutGroundZ = Z;
				return true;
			}
		}
	}
	return false;
}

void ADLGameMode::RestartPlayer(AController* NewPlayer)
{
	if (!NewPlayer || NewPlayer->IsPendingKillPending())
	{
		return;
	}
	EnsureArena();
	RestartPlayerAtTransform(NewPlayer, GetPlayerSpawnTransform());
	if (IsOpenWorld())
	{
		HoldUntilGround(Cast<ADLHeroCharacter>(NewPlayer->GetPawn()));
	}
}

int32 ADLGameMode::GetHighestHeroLevel() const
{
	int32 Highest = 1;
	for (TActorIterator<ADLHeroCharacter> It(GetWorld()); It; ++It)
	{
		if (!It->IsDead())
		{
			Highest = FMath::Max(Highest, It->GetCharacterLevel());
		}
	}
	return Highest;
}

void ADLGameMode::UpdateSpawns()
{
	UpdateWaitingForGround();

	// Test scaffolding: -DLEnemyGallery lines up every enemy model, takes one screenshot per row, then quits.
	static const bool bEnemyGallery = FParse::Param(FCommandLine::Get(), TEXT("DLEnemyGallery"));
	if (bEnemyGallery && GetWorld()->GetTimeSeconds() > 3.f)
	{
		static bool bSpawned = false;
		static int32 Step = 0;
		const int32 Columns = 8;
		const int32 Num = ADLEnemyCharacter::GetNumLooks();
		const int32 Rows = (Num + Columns - 1) / Columns;
		if (!bSpawned)
		{
			bSpawned = true;
			for (int32 i = 0; i < Num; ++i)
			{
				const FVector Location(900.f + (i / Columns) * 5000.f, -1470.f + (i % Columns) * 420.f, ADLTestArena::GroundZ + 300.f);
				const FTransform Transform(FRotator(0.f, 180.f, 0.f), Location);
				ADLEnemyCharacter* Enemy = GetWorld()->SpawnActorDeferred<ADLEnemyCharacter>(ADLEnemyCharacter::StaticClass(), Transform, nullptr, nullptr,
					ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
				if (Enemy)
				{
					FDLEnemySetup Setup;
					Setup.bAggressive = false;
					Setup.FacingYaw = 180.f;
					Enemy->InitEnemy(ADLEnemyCharacter::GetLookRank(i), 1);
					Enemy->InitBehavior(Setup);
					Enemy->DebugForceLook(i);
					Enemy->FinishSpawning(Transform);
					UE_LOG(LogDeathless, Log, TEXT("GALLERY %d %s capsule=%.0fx%.0f"), i, *ADLEnemyCharacter::GetLookName(i),
						Enemy->GetSimpleCollisionRadius(), Enemy->GetSimpleCollisionHalfHeight());
				}
			}
		}
		ADLHeroCharacter* GalleryHero = nullptr;
		for (TActorIterator<ADLHeroCharacter> It(GetWorld()); It; ++It)
		{
			GalleryHero = *It;
			break;
		}
		const int32 Row = Step / 8;
		if (GalleryHero && Row < Rows)
		{
			if (Step % 8 == 0)
			{
				GalleryHero->DebugGalleryView(FVector(-150.f + Row * 5000.f, 0.f, ADLTestArena::GroundZ + 120.f));
			}
			else if (Step % 8 == 6)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") / FString::Printf(TEXT("Enemies_%d.png"), Row), true, false);
			}
			++Step;
		}
		else if (Row >= Rows && ++Step > Rows * 8 + 4)
		{
			FPlatformMisc::RequestExit(false);
		}
	}

	// Test scaffolding: -DLGallery shows every weapon type in the hero's hand, one screenshot each, then quits.
	static const bool bGallery = FParse::Param(FCommandLine::Get(), TEXT("DLGallery"));
	if (bGallery && GetWorld()->GetTimeSeconds() > 4.f)
	{
		static int32 GalleryTick = 0;
		static int32 GalleryIndex = 0;
		const TArray<EDLWeaponType>& Types = DLGameData::GetAllWeaponTypes();
		ADLHeroCharacter* GalleryHero = nullptr;
		for (TActorIterator<ADLHeroCharacter> It(GetWorld()); It; ++It)
		{
			GalleryHero = *It;
			break;
		}
		if (GalleryHero && GalleryIndex < Types.Num())
		{
			if (GalleryTick % 3 == 0)
			{
				GalleryHero->DebugShowWeapon(Types[GalleryIndex]);
			}
			else if (GalleryTick % 3 == 2)
			{
				FString Name = DLGameData::GetWeaponType(Types[GalleryIndex]).DisplayName;
				Name.ReplaceInline(TEXT(" "), TEXT(""));
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") / FString::Printf(TEXT("Gallery_%02d_%s.png"), GalleryIndex, *Name), false, false);
				++GalleryIndex;
			}
			++GalleryTick;
		}
		else if (GalleryIndex >= Types.Num())
		{
			if (++GalleryTick > Types.Num() * 3 + 3)
			{
				FPlatformMisc::RequestExit(false);
			}
		}
	}

	// Test scaffolding: -DLShots saves a few screenshots to Saved/Screenshots and then quits.
	static const bool bShots = FParse::Param(FCommandLine::Get(), TEXT("DLShots"));
	if (bShots)
	{
		if (GetWorld()->GetTimeSeconds() < 8.f)
		{
			for (TActorIterator<ADLHeroCharacter> It(GetWorld()); It; ++It)
			{
				It->AutoTestTargetNearest();
			}
		}
		static const float ShotTimes[] = { 5.f, 14.f, 22.f, 32.f, 45.f };
		static int32 NextShot = 0;
		const float T = GetWorld()->GetTimeSeconds();
		if (NextShot < UE_ARRAY_COUNT(ShotTimes) && T >= ShotTimes[NextShot])
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots") / FString::Printf(TEXT("AutoShot_%d.png"), NextShot), true, false);
			++NextShot;
		}
		else if (NextShot >= UE_ARRAY_COUNT(ShotTimes) && T >= ShotTimes[UE_ARRAY_COUNT(ShotTimes) - 1] + 3.f)
		{
			FPlatformMisc::RequestExit(false);
		}
	}

	static const bool bAutoTest = FParse::Param(FCommandLine::Get(), TEXT("DLAutoTest"));
	if (bAutoTest && (!bShots || GetWorld()->GetTimeSeconds() > 8.f))
	{
		for (TActorIterator<ADLHeroCharacter> It(GetWorld()); It; ++It)
		{
			It->AutoTestAct();
		}
	}

	UpdateSettlementActivity();

	const float Now = GetWorld()->GetTimeSeconds();
	for (FDLEnemySpawnPoint& Point : SpawnPoints)
	{
		if (Point.Settlement != INDEX_NONE && !Settlements[Point.Settlement].bActive)
		{
			continue;
		}
		if (!Point.Enemy.IsValid() && Now >= Point.RespawnAt)
		{
			SpawnEnemyAt(Point);
		}
	}
}

void ADLGameMode::SpawnEnemyAt(FDLEnemySpawnPoint& Point)
{
	static const bool bMoveTest = FParse::Param(FCommandLine::Get(), TEXT("DLMoveTest")) || FParse::Param(FCommandLine::Get(), TEXT("DLGallery")) || FParse::Param(FCommandLine::Get(), TEXT("DLEnemyGallery"));
	if (bMoveTest)
	{
		return;
	}

	if (IsOpenWorld())
	{
		// Stand the enemy and its patrol route on the terrain. Try again shortly if that area is not loaded.
		const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(this);
		// Never inside a safe town (Whitie 5 Dec): a camp point that lands there stays empty.
		if (WorldRules && WorldRules->FindSafeTownAt(Point.Location, 3000.f))
		{
			Point.RespawnAt = GetWorld()->GetTimeSeconds() + 300.f;
			return;
		}
		float GroundZ = 0.f;
		if (!WorldRules || !WorldRules->FindLoadedGround(FVector2D(Point.Location), GroundZ))
		{
			Point.RespawnAt = GetWorld()->GetTimeSeconds() + 2.f;
			return;
		}
		Point.Location.Z = GroundZ + 150.f;
		for (FVector& PatrolPoint : Point.Setup.PatrolPoints)
		{
			float PatrolZ = 0.f;
			PatrolPoint.Z = WorldRules->FindGround(FVector2D(PatrolPoint), PatrolZ) ? PatrolZ + 150.f : Point.Location.Z;
		}
	}

	const FTransform Transform(FRotator(0.f, Point.Setup.FacingYaw, 0.f), Point.Location);
	ADLEnemyCharacter* Enemy = GetWorld()->SpawnActorDeferred<ADLEnemyCharacter>(ADLEnemyCharacter::StaticClass(), Transform, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
	if (Enemy)
	{
		Enemy->InitEnemy(Point.Rank, Point.FixedLevel > 0 ? Point.FixedLevel : GetHighestHeroLevel() + Point.LevelOffset);
		if (!Point.Look.IsEmpty())
		{
			Enemy->ForceLookByName(Point.Look);
		}
		if (!Point.FixedName.IsEmpty())
		{
			Enemy->SetEnemyName(Point.FixedName);
		}
		Enemy->InitBehavior(Point.Setup);
		Enemy->FinishSpawning(Transform);
		Point.Enemy = Enemy;
		UE_LOG(LogDeathless, Log, TEXT("Spawned %s (level %d, %.0f life)"), *Enemy->GetDisplayName(), Enemy->GetCharacterLevel(), Enemy->GetMaxHealth());
	}
}

void ADLGameMode::OnEnemyDied(ADLEnemyCharacter* Enemy, ADLHeroCharacter* Killer)
{
	for (FDLEnemySpawnPoint& Point : SpawnPoints)
	{
		if (Point.Enemy.Get() == Enemy)
		{
			Point.Enemy = nullptr;
			Point.RespawnAt = GetWorld()->GetTimeSeconds() + Point.RespawnDelay;
			break;
		}
	}
}

void ADLGameMode::OnHeroDied(ADLHeroCharacter* Hero)
{
	if (!Hero)
	{
		return;
	}
	// Permadeath: the old hero is gone for good. Its body stays a while, then the
	// player rises as a brand new level 1 hero with a new random kit.
	// (The 1-minute revive window from the design doc comes with the multiplayer work.)
	Hero->SetLifeSpan(45.f);

	TWeakObjectPtr<AController> WeakController = Hero->GetController();
	TWeakObjectPtr<ADLGameMode> WeakThis(this);

	// Players get the character creator for their next hero (Client_OnPermadeath). The respawn waits for their
	// answer (CREATE HERO or RANDOM HERO), at least MinDelay and at most CreatorTimeout seconds.
	if (ADLPlayerController* PC = Cast<ADLPlayerController>(Hero->GetController()))
	{
		const float MinDelay = FMath::Max(0.f, DLRespawnHold::CVarMinDelay.GetValueOnGameThread());
		const float Timeout = FMath::Max(MinDelay, DLRespawnHold::CVarCreatorTimeout.GetValueOnGameThread());
		const double Start = GetWorld()->GetTimeSeconds();
		PC->ClearNewHeroChosen();
		PC->Client_OnPermadeath(Timeout);
		TWeakObjectPtr<ADLPlayerController> WeakPC(PC);
		GetWorldTimerManager().SetTimer(PC->GetRespawnHoldTimer(), FTimerDelegate::CreateWeakLambda(this, [WeakThis, WeakPC, Start, MinDelay, Timeout]()
		{
			ADLGameMode* GM = WeakThis.Get();
			ADLPlayerController* P = WeakPC.Get();
			if (!GM || !P)
			{
				return; // the controller left: its EndPlay clears this timer
			}
			const float Elapsed = (float)(GM->GetWorld()->GetTimeSeconds() - Start);
			if (!DLCreator::ShouldRespawnNow(Elapsed, P->IsNewHeroChosen(), MinDelay, Timeout))
			{
				return;
			}
			GM->GetWorldTimerManager().ClearTimer(P->GetRespawnHoldTimer());
			P->ClearNewHeroChosen();
			P->UnPossess();
			GM->RestartPlayer(P);
			// The client keeps the hero that really rose (chosen, random, or after the timeout) for the next Play.
			const APawn* NewPawn = P->GetPawn();
			if (const UDLAppearanceComponent* Look = NewPawn ? NewPawn->FindComponentByClass<UDLAppearanceComponent>() : nullptr)
			{
				P->Client_OnNewHeroRisen(Look->GetAppearance().Encode());
			}
		}), 0.25f, true);
		return;
	}

	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakThis, WeakController]()
	{
		if (WeakThis.IsValid() && WeakController.IsValid())
		{
			WeakController->UnPossess();
			WeakThis->RestartPlayer(WeakController.Get());
		}
	}), 6.f, false);
}
