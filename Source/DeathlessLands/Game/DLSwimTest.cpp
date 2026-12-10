#include "Game/DLSwimTest.h"
#include "World/DLWildlife.h"
#include "World/DLWaterLife.h"
#include "Characters/DLEnemyCharacter.h"
#include "EngineUtils.h"

#include "Characters/DLCharacterBase.h"
#include "DeathlessLands.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Paths.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "UnrealClient.h"
#include "World/DLWorldSubsystem.h"
#include "Traversal/DLFallDamageComponent.h"

ADLSwimTest::ADLSwimTest()
{
	PrimaryActorTick.bCanEverTick = true;
}

void ADLSwimTest::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	ADLCharacterBase* Hero = PC ? Cast<ADLCharacterBase>(PC->GetPawn()) : nullptr;
	UDLCharacterMovementComponent* Move = Hero ? Hero->GetDLMovement() : nullptr;
	if (!Move)
	{
		if (Time > 60.f)
		{
			UE_LOG(LogDeathless, Warning, TEXT("SwimTest: no hero, giving up"));
			FPlatformMisc::RequestExit(false);
		}
		return;
	}

	// -DLSpawnShot: just report where the hero landed after spawning, take a shot from its camera and quit.
	if (FParse::Param(FCommandLine::Get(), TEXT("DLSpawnShot")))
	{
		LogTime += DeltaSeconds;
		if (LogTime >= 2.f)
		{
			LogTime = 0.f;
			FFindFloorResult Floor;
			Move->FindFloor(Hero->GetActorLocation(), Floor, false);
			UE_LOG(LogDeathless, Log, TEXT("SpawnShot: t=%.0f at %s mode %d floor=%s walkable=%d dist=%.0f"), Time, *Hero->GetActorLocation().ToString(),
				(int32)Move->MovementMode.GetValue(), *GetNameSafe(Floor.HitResult.GetActor()), Floor.IsWalkableFloor() ? 1 : 0, Floor.FloorDist);
			USkeletalMeshComponent* MeshComp = Hero->GetMesh();
			static bool bSwapped = false;
			if (MeshComp && FParse::Param(FCommandLine::Get(), TEXT("DLAlwaysRefresh")))
			{
				MeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
				if (!MeshComp->GetDisablePostProcessBlueprint())
				{
					UE_LOG(LogDeathless, Log, TEXT("SpawnShot: post process ABP %s, disabling"), *GetNameSafe(MeshComp->GetSkeletalMeshAsset() ? MeshComp->GetSkeletalMeshAsset()->GetPostProcessAnimBlueprint() : nullptr));
					MeshComp->SetDisablePostProcessBlueprint(true);
				}
			}
			if (!bSwapped && MeshComp && FParse::Param(FCommandLine::Get(), TEXT("DLMannyTest")))
			{
				bSwapped = true;
				MeshComp->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/FreeAnimationsPack/Demo/Characters/Mannequins/Meshes/SKM_Manny.SKM_Manny")));
			}
			const UAnimInstance* Anim = MeshComp ? MeshComp->GetAnimInstance() : nullptr;
			UE_LOG(LogDeathless, Log, TEXT("SpawnShot: mesh %s animclass %s instance %s mode %d tickopt %d paused %d ticking %d montage %d"),
				*GetNameSafe(MeshComp ? MeshComp->GetSkeletalMeshAsset() : nullptr), *GetNameSafe(MeshComp ? MeshComp->GetAnimClass() : nullptr),
				*GetNameSafe(Anim), MeshComp ? (int32)MeshComp->GetAnimationMode() : -1, MeshComp ? (int32)MeshComp->VisibilityBasedAnimTickOption : -1,
				MeshComp && MeshComp->bPauseAnims ? 1 : 0, MeshComp && MeshComp->IsComponentTickEnabled() ? 1 : 0, Anim && Anim->IsAnyMontagePlaying() ? 1 : 0);
			if (MeshComp)
			{
				UE_LOG(LogDeathless, Log, TEXT("SpawnShot: hand_r %s calf_l %s bones %d"),
					*MeshComp->GetBoneLocation(TEXT("hand_r"), EBoneSpaces::ComponentSpace).ToString(),
					*MeshComp->GetBoneLocation(TEXT("calf_l"), EBoneSpaces::ComponentSpace).ToString(), MeshComp->GetNumBones());
			}
		}
		if (Time > 7.f && !bShotSurface)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/Spawn.png"), false, false);
			bShotSurface = true;
		}
		if (Time > 8.f)
		{
			// Run towards Ember Square (world origin) so the shots show the street, not a wall.
			const FVector ToSquare = (FVector::ZeroVector - Hero->GetActorLocation()).GetSafeNormal2D();
			if (APlayerController* RunPC = Cast<APlayerController>(Hero->GetController()))
			{
				RunPC->SetControlRotation(FRotator(-12.f, ToSquare.Rotation().Yaw + 35.f, 0.f));
			}
			Hero->AddMovementInput(ToSquare, 1.f);   // run to show the locomotion
		}
		if (Time > 11.f && !bShotUnder)
		{
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/Spawn_run.png"), false, false);
			bShotUnder = true;
		}
		if (Time > 9.5f && !bRolled)
		{
			bRolled = true;
			if (UDLCharacterMovementComponent* DodgeMove = Cast<UDLCharacterMovementComponent>(Hero->GetCharacterMovement()))
			{
				DodgeMove->RequestDodge();
			}
		}
		if (Time > 9.75f && !bShotRoll)
		{
			bShotRoll = true;
			FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/Spawn_roll.png"), false, false);
		}
		if (Time > 15.f && !bLoggedLife)
		{
			bLoggedLife = true;
			int32 Animals = 0;
			for (TActorIterator<ADLAmbientAnimal> It(GetWorld()); It; ++It)
			{
				++Animals;
				UE_LOG(LogDeathless, Log, TEXT("SpawnShot: animal %d at %s (%.0f m from hero)"), (int32)It->GetKind(), *It->GetActorLocation().ToString(), FVector::Dist2D(It->GetActorLocation(), Hero->GetActorLocation()) / 100.f);
			}
			for (TActorIterator<ADLEnemyCharacter> It(GetWorld()); It; ++It)
			{
				UE_LOG(LogDeathless, Log, TEXT("SpawnShot: enemy %s at %s"), *It->GetDisplayName(), *It->GetActorLocation().ToString());
			}
			UE_LOG(LogDeathless, Log, TEXT("SpawnShot: %d ambient animals"), Animals);
		}
		if (Time > 16.f)
		{
			FPlatformMisc::RequestExit(false);
		}
		return;
	}

	// Witchlight Pool: data (-1100, -320) m, radius 80 m.
	const FVector2D Pool(-110000.f, 32000.f);
	if (Step == 0)
	{
		float GroundZ = 0.f;
		const UDLWorldSubsystem* Rules = UDLWorldSubsystem::Get(this);
		if (!(Rules && Rules->FindGround(Pool, GroundZ)) && Time < 40.f)
		{
			Hero->SetActorLocation(FVector(Pool.X, Pool.Y, 60000.f));
			Move->StopMovementImmediately();
			// The hero hangs at 600 m while the ground streams in: that must not count as a fall.
			if (UDLFallDamageComponent* Fall = UDLFallDamageComponent::FindFor(Hero))
			{
				Fall->ResetFallStart();
			}
			return;
		}
		Hero->SetActorLocation(FVector(Pool.X, Pool.Y, GroundZ + 1200.f), false, nullptr, ETeleportType::ResetPhysics);
		Move->StopMovementImmediately();
		Move->SetMovementMode(MOVE_Falling);
		if (UDLFallDamageComponent* Fall = UDLFallDamageComponent::FindFor(Hero))
		{
			Fall->ResetFallStart();
		}
		UE_LOG(LogDeathless, Log, TEXT("SwimTest: dropped at ground %.0f + 12 m"), GroundZ);
		Step = 1;
		Time = 0.f;
		return;
	}

	// 1: fall in and float (0-6 s). 2: swim forward and hold C to dive (6-12 s). 3: stay down (12-20 s). 4: rise (20-28 s).
	const float StepEnd[] = { 0.f, 6.f, 12.f, 20.f, 28.f };
	if (Step <= 4 && Time > StepEnd[Step])
	{
		++Step;
	}
	Move->bWantsToCrouch = (Step == 2 || Step == 3);
	Move->bWantsToClimb = (Step == 4);
	if (Step == 2)
	{
		PC->SetIgnoreMoveInput(false);
		Hero->AddMovementInput(FVector(-1.f, 0.f, 0.f), 1.f);
	}
	PC->SetControlRotation(FRotator(-10.f, 180.f, 0.f));

	LogTime += DeltaSeconds;
	if (LogTime >= 1.f)
	{
		LogTime = 0.f;
		UE_LOG(LogDeathless, Log, TEXT("SwimTest: t=%.0f step %d mode %d/%d swim=%d under=%d breath=%.2f z=%.0f vz=%.0f hp=%.0f"),
			Time, Step, (int32)Move->MovementMode.GetValue(), (int32)Move->CustomMovementMode, Move->IsSwimmingDL() ? 1 : 0,
			Move->IsUnderwater() ? 1 : 0, Move->GetBreathAlpha(), Hero->GetActorLocation().Z, Move->Velocity.Z, Hero->GetHealth());
	}
	if (Step == 1 && Time > 5.f && !bShotSurface)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/Swim_surface.png"), false, false);
		bShotSurface = true;
	}
	if (Step == 3 && Time > 17.f && !bShotUnder)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/Swim_under.png"), false, false);
		bShotUnder = true;
	}
	if (Step == 5)
	{
		for (TActorIterator<ADLFloatingDebris> DIt(GetWorld()); DIt; ++DIt)
		{
			UE_LOG(LogDeathless, Log, TEXT("SwimTest: debris at %s vel %s"), *DIt->GetActorLocation().ToString(), *DIt->GetVelocity().ToString());
		}
		UE_LOG(LogDeathless, Log, TEXT("SwimTest: done"));
		FPlatformMisc::RequestExit(false);
		Step = 6;
	}
}
