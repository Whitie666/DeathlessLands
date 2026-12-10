#include "World/DLWorldSubsystem.h"
#include "Core/DLBalance.h"
#include "WaterBodyActor.h"
#include "WorldPartition/WorldPartitionSubsystem.h"
#include "WorldPartition/WorldPartitionRuntimeCell.h"
#include "WorldPartition/WorldPartitionStreamingSource.h"

#include "Characters/DLHeroCharacter.h"
#include "DeathlessLands.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Glitchless.h"
#include "TimerManager.h"
#include "World/WorldTypes.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLExplorationComponent.h"

UDLWorldSubsystem* UDLWorldSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLWorldSubsystem>() : nullptr;
}

bool UDLWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UDLWorldSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

	// Only the big world map is partitioned; the menu backdrop and the test arena are not.
	if (!InWorld.IsPartitionedWorld())
	{
		return;
	}
	RegionMap = LoadObject<UDLRegionMap>(nullptr, TEXT("/Game/Data/World/DA_RegionMap.DA_RegionMap"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	RegionTable = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/World/DT_WorldRegions.DT_WorldRegions"));
	bOpenWorld = true;
	if (!RegionMap || RegionMap->Size <= 0 || RegionMap->Cells.Num() != RegionMap->Size * RegionMap->Size)
	{
		UE_LOG(LogDeathless, Warning, TEXT("World: region map missing or broken, regions are unknown."));
		RegionMap = nullptr;
	}

	if (const UDataTable* LocationTable = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/World/DT_WorldLocations.DT_WorldLocations")))
	{
		for (const TPair<FName, uint8*>& Pair : LocationTable->GetRowMap())
		{
			const FWorldLocationsRow* Row = reinterpret_cast<const FWorldLocationsRow*>(Pair.Value);
			FDLWorldPlace Place;
			Place.Id = Pair.Key;
			Place.DisplayName = Row->LocationName;
			Place.Kind = Row->Kind;
			Place.Location = FVector(Row->UE_X_cm, Row->UE_Y_cm, Row->UE_Z_cm);
			Place.RadiusCm = Row->DiscoverRadius_m * 100.f;
			Place.XPFrac = Row->DiscoverXPFrac;
			if (Pair.Key == TEXT("T_Hearthmere"))
			{
				StartLocation = Place.Location;
			}
			Places.Add(MoveTemp(Place));
		}
	}
	// New heroes arrive in Ember Square by the Hearth, facing the Cathedral of the Cold Flame.
	const FDLWorldPlace* Cathedral = Places.FindByPredicate([](const FDLWorldPlace& P) { return P.Id == TEXT("L_HM_Cathedral"); });
	if (Cathedral)
	{
		const FVector ToSquare = (StartLocation - Cathedral->Location).GetSafeNormal2D();
		if (!ToSquare.IsNearlyZero())
		{
			// In Ember Square, 16 m from the Hearth, looking up at the cathedral and the High Bell behind it.
			StartYaw = (-ToSquare).Rotation().Yaw;
			StartLocation = StartLocation - ToSquare * 1600.f;
		}
	}
	UE_LOG(LogDeathless, Log, TEXT("World: open world, %d places, region map %d"), Places.Num(), RegionMap ? RegionMap->Size : 0);

	InWorld.GetTimerManager().SetTimer(RulesTimer, this, &UDLWorldSubsystem::TickWorldRules, 1.f, true);
}

FName UDLWorldSubsystem::GetRegionAt(const FVector& Location) const
{
	if (!RegionMap)
	{
		return NAME_None;
	}
	const float Span = RegionMap->HalfSizeCm * 2.f;
	const int32 Col = FMath::FloorToInt((Location.X + RegionMap->HalfSizeCm) / Span * RegionMap->Size);
	const int32 Row = FMath::FloorToInt((Location.Y + RegionMap->HalfSizeCm) / Span * RegionMap->Size);
	if (Col < 0 || Row < 0 || Col >= RegionMap->Size || Row >= RegionMap->Size)
	{
		return NAME_None;
	}
	const uint8 Index = RegionMap->Cells[Row * RegionMap->Size + Col];
	return RegionMap->RegionIds.IsValidIndex(Index) ? RegionMap->RegionIds[Index] : NAME_None;
}

FString UDLWorldSubsystem::GetRegionDisplayName(FName RegionId) const
{
	const FWorldRegionsRow* Row = RegionTable ? RegionTable->FindRow<FWorldRegionsRow>(RegionId, TEXT("World"), false) : nullptr;
	return Row ? Row->RegionName : RegionId.ToString();
}

int32 UDLWorldSubsystem::GetRegionMinLevel(FName RegionId) const
{
	const FWorldRegionsRow* Row = RegionTable ? RegionTable->FindRow<FWorldRegionsRow>(RegionId, TEXT("World"), false) : nullptr;
	return Row ? Row->MinLevel : 1;
}

bool UDLWorldSubsystem::FindGround(const FVector2D& XY, float& OutZ) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLFindGround), false);
	// Static geometry and terrain only (by object type): a channel trace also hits pawn capsules, ragdolls and physics
	// debris, which would put a held hero on top of its own capsule over unstreamed terrain.
	const FCollisionObjectQueryParams GroundObjectParams(ECC_WorldStatic);
	// The terrain spans roughly -55 m (sea floor) to 2.1 km. Water surfaces are not ground: skip them and look again
	// (otherwise a hero spawned before the terrain streams in lands on the sea level under the town).
	for (int32 Attempt = 0; Attempt < 6; ++Attempt)
	{
		if (!World->LineTraceSingleByObjectType(Hit, FVector(XY.X, XY.Y, 260000.f), FVector(XY.X, XY.Y, -20000.f), GroundObjectParams, Params))
		{
			return false;
		}
		const AActor* HitActor = Hit.GetActor();
		if (HitActor && HitActor->IsA<AWaterBody>())
		{
			Params.AddIgnoredActor(HitActor);
			continue;
		}
		OutZ = Hit.ImpactPoint.Z;
		return true;
	}
	return false;
}

bool UDLWorldSubsystem::IsAreaStreamedIn(const FVector& Location, float RadiusCm) const
{
	const UWorld* World = GetWorld();
	const UWorldPartitionSubsystem* WP = World ? World->GetSubsystem<UWorldPartitionSubsystem>() : nullptr;
	if (!WP || !World->GetWorldPartition())
	{
		return true;   // not a World Partition map: everything is loaded
	}
	// Same query as UDLExplorationComponent::ClientPollStreaming (Return Spell arrival).
	FWorldPartitionStreamingQuerySource Source(Location);
	Source.bSpatialQuery = true;
	Source.bUseGridLoadingRange = false;
	Source.Radius = RadiusCm;
	Source.bDataLayersOnly = false;
	return WP->IsStreamingCompleted(EWorldPartitionRuntimeCellState::Activated, { Source }, /*bExactState*/ false);
}

bool UDLWorldSubsystem::FindLoadedGround(const FVector2D& XY, float& OutZ) const
{
	// Z of the query point does not matter much for a 2D cell grid; use the start town height as a sensible middle.
	return IsAreaStreamedIn(FVector(XY.X, XY.Y, StartLocation.Z)) && FindGround(XY, OutZ);
}

const FDLWorldPlace* UDLWorldSubsystem::FindSafeTownAt(const FVector& Location, float MarginCm) const
{
	static const FName TownKind(TEXT("Town"));
	for (const FDLWorldPlace& P : Places)
	{
		if (P.Kind == TownKind && P.RadiusCm > 0.f && FVector::DistSquared2D(P.Location, Location) <= FMath::Square(P.RadiusCm + MarginCm))
		{
			return &P;
		}
	}
	return nullptr;
}

const FDLWorldPlace* UDLWorldSubsystem::FindUndergroundPlaceAt(const FVector& Location) const
{
	static const FName Dungeon(TEXT("Dungeon")), RedDungeon(TEXT("RedDungeon")), Secret(TEXT("Secret"));
	for (const FDLWorldPlace& P : Places)
	{
		if ((P.Kind == Dungeon || P.Kind == RedDungeon || P.Kind == Secret)
			&& FVector::DistSquared2D(P.Location, Location) <= FMath::Square(FMath::Max(P.RadiusCm, 3000.f)))
		{
			return &P;
		}
	}
	return nullptr;
}

void UDLWorldSubsystem::TickWorldRules()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// Server: location discovery. 197 places x 16 heroes once a second is cheap enough to brute force.
	// Fallback only: when the quest pack's exploration component and DT_WorldLocations are there, it owns discovery
	// (saved per hero, vista climb rule, achievements, discovery XP once). Running both paid XP twice.
	const UDLQuestDatabase* WorldQuestDB = UDLQuestDatabase::Get(World);
	const bool bWorldPackDiscovery = WorldQuestDB && WorldQuestDB->GetAllLocationIds().Num() > 0;
	if (World->GetNetMode() != NM_Client)
	{
		for (TActorIterator<ADLHeroCharacter> It(World); It; ++It)
		{
			ADLHeroCharacter* Hero = *It;
			if (Hero->IsDead())
			{
				continue;
			}
			if (bWorldPackDiscovery && UDLExplorationComponent::FindFor(Hero))
			{
				continue;
			}
			TSet<FName>& Known = Discovered.FindOrAdd(Hero);
			const FVector HeroLocation = Hero->GetActorLocation();
			for (const FDLWorldPlace& Place : Places)
			{
				if (Place.RadiusCm <= 0.f || Known.Contains(Place.Id) || FVector::DistSquared2D(HeroLocation, Place.Location) > FMath::Square(Place.RadiusCm))
				{
					continue;
				}
				Known.Add(Place.Id);
				const int32 XP = FMath::RoundToInt(Place.XPFrac * (float)DLBalance::XPUnit);   // DiscoverXPFrac is flat units now (balance 4 Dec)
				if (XP > 0)
				{
					Hero->Client_Log(FString::Printf(TEXT("Discovered %s (+%d XP)"), *Place.DisplayName, XP), FLinearColor(1.f, 0.85f, 0.35f));
					Hero->AddXP(XP);
				}
				else
				{
					Hero->Client_Log(FString::Printf(TEXT("Discovered %s"), *Place.DisplayName), FLinearColor(1.f, 0.85f, 0.35f));
				}
				FGlitchless::Track(TEXT("location_discovered"), Place.Id.ToString());
			}
		}
		for (auto It = Discovered.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid())
			{
				It.RemoveCurrent();
			}
		}
	}

	// Local player: tell them (and the performance tool) when they cross into another region.
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (ADLHeroCharacter* Hero = PC->IsLocalController() ? Cast<ADLHeroCharacter>(PC->GetPawn()) : nullptr)
		{
			const FName Region = GetRegionAt(Hero->GetActorLocation());
			if (Region != LocalRegion && !Region.IsNone())
			{
				LocalRegion = Region;
				FGlitchless::SetZone(Region.ToString());
				Hero->AddLocalLog(FString::Printf(TEXT("%s (level %d+)"), *GetRegionDisplayName(Region), GetRegionMinLevel(Region)), FLinearColor(0.7f, 0.9f, 1.f));
			}
		}
	}
}
