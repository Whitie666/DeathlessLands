#include "Game/DLHeroSafetySubsystem.h"

#include "Characters/DLHeroCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/DLGameMode.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "Traversal/DLFallDamageComponent.h"
#include "WaterBodyActor.h"
#include "World/DLWorldSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLHeroSafety, Log, All);

namespace DLHeroSafetyPrivate
{
	static FAutoConsoleCommandWithWorld CmdStats(
		TEXT("dl.HeroSafety.Stats"), TEXT("Hero safe spots, rescues and holds."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UDLHeroSafetySubsystem* S = UDLHeroSafetySubsystem::Get(World))
			{
				UE_LOG(LogDLHeroSafety, Display, TEXT("%s"), *S->BuildStatsString());
			}
		}));

	static FAutoConsoleCommandWithWorld CmdRescue(
		TEXT("dl.HeroSafety.Rescue"), TEXT("Test: puts every hero back on its last safe ground now (server)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			UDLHeroSafetySubsystem* S = UDLHeroSafetySubsystem::Get(World);
			for (TActorIterator<ADLHeroCharacter> It(World); S && It; ++It)
			{
				S->RescueHero(*It, TEXT("console"));
			}
		}));

	/** Landscape actors by class name: avoids a dependency on the Landscape module for one IsA. */
	static bool IsLandscape(const AActor* Actor)
	{
		static const FName LandscapeProxy(TEXT("LandscapeProxy"));
		for (const UClass* Class = Actor ? Actor->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
		{
			if (Class->GetFName() == LandscapeProxy)
			{
				return true;
			}
		}
		return false;
	}
}

UDLHeroSafetySubsystem* UDLHeroSafetySubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UDLHeroSafetySubsystem>() : nullptr;
}

bool UDLHeroSafetySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

TStatId UDLHeroSafetySubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLHeroSafetySubsystem, STATGROUP_Tickables);
}

float UDLHeroSafetySubsystem::GetKillLineZ() const
{
	float Z = UDLHeroSafetySettings::Get()->UnderWorldZ_cm;
	if (const AWorldSettings* WS = GetWorld() ? GetWorld()->GetWorldSettings() : nullptr)
	{
		if (WS->bEnableWorldBoundsChecks)
		{
			Z = FMath::Max(Z, WS->KillZ + 1000.f);   // act before the engine's KillZ destroys the hero
		}
	}
	return Z;
}

void UDLHeroSafetySubsystem::Tick(float DeltaTime)
{
	const UDLHeroSafetySettings* S = UDLHeroSafetySettings::Get();
	UWorld* World = GetWorld();
	if (!S->bEnabled || !World || World->GetNetMode() == NM_Client)
	{
		return;
	}
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(World);
	if (!WorldRules || !WorldRules->IsOpenWorld())
	{
		return;
	}
	CheckTimer -= DeltaTime;
	if (CheckTimer > 0.f)
	{
		return;
	}
	CheckTimer = S->CheckInterval_s;

	const double Now = World->GetTimeSeconds();
	for (TActorIterator<ADLHeroCharacter> It(World); It; ++It)
	{
		CheckHero(*It, Heroes.FindOrAdd(TWeakObjectPtr<ADLHeroCharacter>(*It)), Now);
	}
	for (auto It = Heroes.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

bool UDLHeroSafetySubsystem::IsUnderTerrain(const FVector& Feet, float& OutTerrainZ) const
{
	// Everything static from the sky down to just above the feet. Object queries report every hit, so a landscape in
	// that list is terrain at least UnderTerrainDepth above the feet. Landscapes have no overhangs; caves go through
	// landscape holes, where the trace finds no landscape.
	TArray<FHitResult> Hits;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLHeroUnderTerrain), false);
	const float TopZ = Feet.Z + UDLHeroSafetySettings::Get()->UnderTerrainDepth_cm;
	GetWorld()->LineTraceMultiByObjectType(Hits, FVector(Feet.X, Feet.Y, 260000.f), FVector(Feet.X, Feet.Y, TopZ),
		FCollisionObjectQueryParams(ECC_WorldStatic), Params);
	for (const FHitResult& Hit : Hits)
	{
		if (DLHeroSafetyPrivate::IsLandscape(Hit.GetActor()))
		{
			OutTerrainZ = Hit.ImpactPoint.Z;
			return true;
		}
	}
	return false;
}

void UDLHeroSafetySubsystem::CheckHero(ADLHeroCharacter* Hero, FHeroState& State, double Now)
{
	const UDLHeroSafetySettings* S = UDLHeroSafetySettings::Get();
	UCharacterMovementComponent* Move = Hero ? Hero->GetCharacterMovement() : nullptr;
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(this);
	if (!Move || !WorldRules || Hero->IsDead())
	{
		return;
	}
	const FVector Location = Hero->GetActorLocation();
	const float HalfHeight = Hero->GetCapsuleComponent() ? Hero->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
	const FVector Feet = Location - FVector(0.f, 0.f, HalfHeight);

	// Our own hold over unloaded terrain: let go once the cells are in (or after MaxHold_s).
	if (State.bHeld)
	{
		if (WorldRules->IsAreaStreamedIn(Location) || Now - State.HeldSince > S->MaxHold_s)
		{
			State.bHeld = false;
			Move->SetMovementMode(MOVE_Falling);
			UE_LOG(LogDLHeroSafety, Log, TEXT("%s: terrain below is in (%.1f s), falling on"), *Hero->GetName(), Now - State.HeldSince);
		}
		return;
	}
	if (Move->MovementMode == MOVE_None)
	{
		return;   // held by ADLGameMode::HoldUntilGround (start / respawn) or a cutscene
	}

	if (Feet.Z < GetKillLineZ())
	{
		RescueHero(Hero, TEXT("below the world"));
		return;
	}

	float TerrainZ = 0.f;
	if (IsUnderTerrain(Feet, TerrainZ) && !WorldRules->FindUndergroundPlaceAt(Location))
	{
		if (++State.UnderTerrainCount >= S->UnderTerrainChecks)
		{
			UE_LOG(LogDLHeroSafety, Warning, TEXT("%s: feet %.0f cm under the terrain at %s"), *Hero->GetName(), TerrainZ - Feet.Z, *Location.ToString());
			RescueHero(Hero, TEXT("under the terrain"));
		}
		return;
	}
	State.UnderTerrainCount = 0;

	if (Move->IsMovingOnGround())
	{
		State.bHoldUsed = false;
		const FFindFloorResult& Floor = Move->CurrentFloor;
		const AActor* FloorActor = Floor.HitResult.GetActor();
		const UPrimitiveComponent* FloorComp = Floor.HitResult.GetComponent();
		const bool bSolidFloor = Floor.IsWalkableFloor() && FloorComp && FloorComp->Mobility != EComponentMobility::Movable
			&& !(FloorActor && (FloorActor->IsA<APawn>() || FloorActor->IsA<AWaterBody>()));
		if (bSolidFloor && Now - State.SafeSpotTime >= S->SafeSpotInterval_s && WorldRules->IsAreaStreamedIn(Location))
		{
			State.SafeSpot = Location + FVector(0.f, 0.f, 5.f);
			State.SafeRotation = Hero->GetActorRotation();
			State.bHasSafeSpot = true;
			State.SafeSpotTime = Now;
		}
		return;
	}

	// A fast fall over cells that are not streamed in yet: hang here until they are, instead of falling through.
	// Normal jumps never get this fast (about -700 cm/s at most); a hold is used once per fall.
	if (S->bHoldOverUnloadedTerrain && !State.bHoldUsed && Move->IsFalling() && Move->Velocity.Z < -1500.f
		&& !WorldRules->IsAreaStreamedIn(Location))
	{
		Move->StopMovementImmediately();
		Move->SetMovementMode(MOVE_None);
		State.bHeld = true;
		State.bHoldUsed = true;
		State.HeldSince = Now;
		++NumHolds;
		UE_LOG(LogDLHeroSafety, Log, TEXT("%s: falling over unloaded terrain at %s, holding"), *Hero->GetName(), *Location.ToString());
	}
}

bool UDLHeroSafetySubsystem::RescueHero(ADLHeroCharacter* Hero, const TCHAR* Why)
{
	UCharacterMovementComponent* Move = Hero ? Hero->GetCharacterMovement() : nullptr;
	if (!Move || !Hero->HasAuthority() || Hero->IsDead())
	{
		return false;
	}
	FHeroState& State = Heroes.FindOrAdd(TWeakObjectPtr<ADLHeroCharacter>(Hero));
	State.UnderTerrainCount = 0;
	State.bHeld = false;
	++NumRescues;

	if (UDLFallDamageComponent* Fall = UDLFallDamageComponent::FindFor(Hero))
	{
		Fall->CancelNextFallDamage();
		Fall->ResetFallStart();
	}
	Move->StopMovementImmediately();

	if (!State.bHasSafeSpot)
	{
		// Never stood anywhere safe (fell through right after spawning): same hold as a new hero, at the start town.
		if (ADLGameMode* GameMode = GetWorld()->GetAuthGameMode<ADLGameMode>())
		{
			UE_LOG(LogDLHeroSafety, Warning, TEXT("%s %s at %s, no safe spot yet: back to the start town"), *Hero->GetName(), Why, *Hero->GetActorLocation().ToString());
			GameMode->HoldUntilGround(Hero);
			Hero->ForceNetUpdate();
			return true;
		}
		return false;
	}
	UE_LOG(LogDLHeroSafety, Warning, TEXT("%s %s at %s: back to %s"), *Hero->GetName(), Why, *Hero->GetActorLocation().ToString(), *State.SafeSpot.ToString());
	Hero->SetActorLocationAndRotation(State.SafeSpot, State.SafeRotation, false, nullptr, ETeleportType::TeleportPhysics);
	Move->bJustTeleported = true;
	Move->SetMovementMode(MOVE_Falling);
	Hero->ForceNetUpdate();
	return true;
}

FString UDLHeroSafetySubsystem::BuildStatsString() const
{
	FString Out = FString::Printf(TEXT("Hero safety: %d heroes, %d rescues, %d holds over unloaded terrain, kill line Z %.0f"),
		Heroes.Num(), NumRescues, NumHolds, GetKillLineZ());
	for (const TPair<TWeakObjectPtr<ADLHeroCharacter>, FHeroState>& Pair : Heroes)
	{
		if (const ADLHeroCharacter* Hero = Pair.Key.Get())
		{
			Out += FString::Printf(TEXT("\n  %s at %s, safe spot %s%s"), *Hero->GetName(), *Hero->GetActorLocation().ToString(),
				Pair.Value.bHasSafeSpot ? *Pair.Value.SafeSpot.ToString() : TEXT("none"), Pair.Value.bHeld ? TEXT(" (held)") : TEXT(""));
		}
	}
	return Out;
}
