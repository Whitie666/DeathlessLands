#include "Characters/DLRagdollSubsystem.h"
#include "Characters/DLRagdollSettings.h"

#include "Animation/AnimInstance.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "PhysicsEngine/PhysicsAsset.h"

DECLARE_CYCLE_STAT(TEXT("DL Ragdolls"), STAT_DLRagdolls, STATGROUP_Game);
DEFINE_LOG_CATEGORY_STATIC(LogDLRagdoll, Log, All);

namespace DLRagdollPrivate
{
	static TAutoConsoleVariable<int32> CVarRagdollMax(
		TEXT("dl.Ragdoll.Max"), -1,
		TEXT("Ragdolls simulating at once on this machine (-1 = DLRagdollSettings.MaxSimulatingRagdolls). Older ones sleep."),
		ECVF_Scalability);

	static FAutoConsoleCommandWithWorld CmdRagdollStats(
		TEXT("dl.Ragdoll.Stats"), TEXT("Ragdoll budget and the bodies it tracks."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UDLRagdollSubsystem* R = UDLRagdollSubsystem::Get(World))
			{
				UE_LOG(LogDLRagdoll, Display, TEXT("%s"), *R->BuildStatsString());
			}
		}));

	/** A bone a little above the pelvis, so the push tips the body over instead of sliding it. */
	static FName FindUpperBodyBone(const USkeletalMeshComponent* Mesh)
	{
		static const FName Candidates[] = { TEXT("spine_03"), TEXT("spine_02"), TEXT("spine_01"), TEXT("Spine2"), TEXT("Spine1"), TEXT("spine") };
		for (const FName& Bone : Candidates)
		{
			if (Mesh->GetBoneIndex(Bone) != INDEX_NONE)
			{
				return Bone;
			}
		}
		return NAME_None;
	}
}

UDLRagdollSubsystem* UDLRagdollSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UDLRagdollSubsystem>() : nullptr;
}

bool UDLRagdollSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

TStatId UDLRagdollSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLRagdollSubsystem, STATGROUP_Tickables);
}

int32 UDLRagdollSubsystem::MaxSimulating() const
{
	const int32 FromCVar = DLRagdollPrivate::CVarRagdollMax.GetValueOnGameThread();
	return FromCVar >= 0 ? FromCVar : FMath::Max(0, UDLRagdollSettings::Get()->MaxSimulatingRagdolls);
}

float UDLRagdollSubsystem::DistanceToViewSq(const FVector& Location) const
{
	const UWorld* World = GetWorld();
	float Best = TNumericLimits<float>::Max();
	if (!World)
	{
		return Best;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* PC = It->Get();
		if (PC && PC->IsLocalController())
		{
			const FVector View = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation()
				: (PC->GetPawn() ? PC->GetPawn()->GetActorLocation() : FVector::ZeroVector);
			Best = FMath::Min(Best, static_cast<float>(FVector::DistSquared(View, Location)));
		}
	}
	return Best;
}

FVector UDLRagdollSubsystem::ComputeDeathImpulse(const ACharacter* Victim, const AActor* Killer)
{
	if (!Victim)
	{
		return FVector::ZeroVector;
	}
	const UDLRagdollSettings* S = UDLRagdollSettings::Get();
	const AActor* Source = Killer;
	if (const AController* C = Cast<AController>(Killer))
	{
		Source = C->GetPawn();
	}
	FVector Dir = Source ? (Victim->GetActorLocation() - Source->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
	if (Dir.IsNearlyZero())
	{
		Dir = -Victim->GetActorForwardVector();   // no killer (fall, bleed): fall backwards
	}
	// Big bodies (bosses, dragons) get a smaller kick: they are heavier.
	const float HalfHeight = Victim->GetCapsuleComponent() ? Victim->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 92.f;
	const float SizeScale = FMath::Clamp(92.f / FMath::Max(HalfHeight, 1.f), 0.3f, 1.25f);
	return (Dir * S->KillImpulse_cms + FVector::UpVector * S->KillUpImpulse_cms) * SizeScale;
}

bool UDLRagdollSubsystem::IsRagdoll(const ACharacter* Character) const
{
	for (const FEntry& E : Entries)
	{
		if (E.Character.Get() == Character)
		{
			return E.bPhysics;
		}
	}
	return false;
}

int32 UDLRagdollSubsystem::NumSimulating() const
{
	int32 N = 0;
	for (const FEntry& E : Entries)
	{
		if (E.bPhysics && !E.bAsleep && !E.bDone && E.Mesh.IsValid())
		{
			++N;
		}
	}
	return N;
}

FString UDLRagdollSubsystem::BuildStatsString() const
{
	int32 Physics = 0, Asleep = 0, Collapsed = 0, Sinking = 0;
	for (const FEntry& E : Entries)
	{
		if (E.bPhysics) { ++Physics; } else { ++Collapsed; }
		if (E.bAsleep) { ++Asleep; }
		if (E.bSinking) { ++Sinking; }
	}
	return FString::Printf(TEXT("Ragdolls: %d tracked, %d physics (%d simulating, %d asleep), %d collapsed, %d sinking, budget %d"),
		Entries.Num(), Physics, NumSimulating(), Asleep, Collapsed, Sinking, MaxSimulating());
}

bool UDLRagdollSubsystem::StartDeath(ACharacter* Character, const FVector& Impulse, bool bOwnDeathAnimation, bool bHero)
{
	const UDLRagdollSettings* S = UDLRagdollSettings::Get();
	UWorld* World = GetWorld();
	USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
	if (!S->bEnabled || !World || !Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return false;
	}
	if (World->GetNetMode() == NM_DedicatedServer && !S->bSimulateOnDedicatedServer)
	{
		return false;
	}
	for (const FEntry& Existing : Entries)
	{
		if (Existing.Character.Get() == Character)
		{
			return Existing.bPhysics;   // OnRep_Dead after the server's own call (listen host): once is enough
		}
	}

	FEntry& E = Entries.AddDefaulted_GetRef();
	E.Character = Character;
	E.Mesh = Mesh;
	E.StartTime = World->GetTimeSeconds();
	E.SinkDelay = bHero ? S->HeroCorpseSinkDelay_s : S->CorpseSinkDelay_s;

	const bool bNear = DistanceToViewSq(Mesh->GetComponentLocation()) <= FMath::Square(S->MaxRagdollDistance_m * 100.f);
	const bool bBudget = MaxSimulating() > 0;
	if (bNear && bBudget && Mesh->GetPhysicsAsset() && StartPhysics(E, Character, Mesh, Impulse))
	{
		EnforceBudget();
		return true;
	}
	if (!bOwnDeathAnimation)
	{
		StartCollapse(E, Character, Mesh, Impulse);
	}
	return false;
}

bool UDLRagdollSubsystem::StartPhysics(FEntry& E, ACharacter* Character, USkeletalMeshComponent* Mesh, const FVector& Impulse)
{
	const UDLRagdollSettings* S = UDLRagdollSettings::Get();
	if (UAnimInstance* Anim = Mesh->GetAnimInstance())
	{
		Anim->StopAllMontages(0.f);
	}
	Mesh->SetCollisionProfileName(S->RagdollCollisionProfile);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	// Living heroes and enemies walk through corpses; cameras ignore them.
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Mesh->SetComponentTickEnabled(true);
	Mesh->SetAllBodiesSimulatePhysics(true);
	Mesh->SetSimulatePhysics(true);
	if (!Mesh->IsSimulatingPhysics())
	{
		return false;   // physics asset without bodies for this mesh: collapse instead
	}
	Mesh->WakeAllRigidBodies();
	Mesh->bBlendPhysics = true;

	const FVector Inherit = Character->GetVelocity() * S->InheritVelocity;
	Mesh->SetAllPhysicsLinearVelocity(Inherit);
	if (!Impulse.IsNearlyZero())
	{
		// Mostly on the upper body (tips the body over), a little on the root (moves it).
		const FName Upper = DLRagdollPrivate::FindUpperBodyBone(Mesh);
		if (!Upper.IsNone())
		{
			Mesh->AddImpulseToAllBodiesBelow(Impulse, Upper, /*bVelChange*/ true, /*bIncludeSelf*/ true);
			Mesh->AddImpulse(Impulse * 0.35f, NAME_None, true);
		}
		else
		{
			Mesh->AddImpulse(Impulse, NAME_None, true);
		}
	}
	E.bPhysics = true;
	return true;
}

void UDLRagdollSubsystem::StartCollapse(FEntry& E, ACharacter* Character, USkeletalMeshComponent* Mesh, const FVector& Impulse)
{
	// Topple over the feet, away from the killer. The mesh origin is at the feet (capsule bottom), so the rotation
	// pivots there and the body ends up lying on the ground.
	Mesh->bPauseAnims = true;
	FVector Dir = Impulse.GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		Dir = -Character->GetActorForwardVector();
	}
	const FVector Axis = FVector::CrossProduct(FVector::UpVector, Dir).GetSafeNormal();
	E.CollapseFrom = Mesh->GetComponentQuat();
	E.CollapseTo = FQuat(Axis, FMath::DegreesToRadians(82.f)) * E.CollapseFrom;
	E.RelLocStart = Mesh->GetRelativeLocation();
	E.CollapseDrop = 8.f;
	E.bPhysics = false;
}

void UDLRagdollSubsystem::Sleep(FEntry& E)
{
	if (USkeletalMeshComponent* Mesh = E.Mesh.Get())
	{
		Mesh->PutAllRigidBodiesToSleep();
	}
	E.bAsleep = true;
}

void UDLRagdollSubsystem::EnforceBudget()
{
	const int32 Max = MaxSimulating();
	int32 Over = NumSimulating() - Max;
	// Entries are in start order: the oldest go to sleep first.
	for (FEntry& E : Entries)
	{
		if (Over <= 0)
		{
			break;
		}
		if (E.bPhysics && !E.bAsleep && !E.bSinking && !E.bDone && E.Mesh.IsValid())
		{
			Sleep(E);
			--Over;
		}
	}
}

void UDLRagdollSubsystem::Tick(float DeltaTime)
{
	SCOPE_CYCLE_COUNTER(STAT_DLRagdolls);
	if (Entries.Num() == 0)
	{
		return;
	}
	const UDLRagdollSettings* S = UDLRagdollSettings::Get();
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	for (int32 i = Entries.Num() - 1; i >= 0; --i)
	{
		FEntry& E = Entries[i];
		ACharacter* Character = E.Character.Get();
		USkeletalMeshComponent* Mesh = E.Mesh.Get();
		if (!Character || !Mesh || E.bDone)
		{
			Entries.RemoveAt(i);
			continue;
		}
		const float Age = static_cast<float>(Now - E.StartTime);

		if (!E.bPhysics && !E.bSinking)
		{
			const float A = FMath::Clamp(Age / FMath::Max(0.05f, S->CollapseTime_s), 0.f, 1.f);
			const float Ease = A * A;   // accelerates like a fall
			Mesh->SetWorldRotation(FQuat::Slerp(E.CollapseFrom, E.CollapseTo, Ease));
			Mesh->SetRelativeLocation(E.RelLocStart - FVector(0.f, 0.f, E.CollapseDrop * Ease));
		}
		if (E.bPhysics && !E.bAsleep && !E.bSinking && Age >= S->SettleTime_s)
		{
			Sleep(E);
		}

		if (!E.bSinking && Age >= E.SinkDelay)
		{
			E.bSinking = true;
			E.SinkStart = Now;
			if (E.bPhysics)
			{
				// Let the body drop through the ground: no world collision any more, a slow push down.
				Mesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Ignore);
				Mesh->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Ignore);
				Mesh->SetEnableGravity(false);
				Mesh->WakeAllRigidBodies();
				Mesh->SetAllPhysicsLinearVelocity(FVector(0.f, 0.f, -60.f));
				Mesh->SetAllPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
				E.bAsleep = false;
			}
			else
			{
				E.RelLocStart = Mesh->GetRelativeLocation();
			}
		}
		if (E.bSinking)
		{
			const float T = static_cast<float>(Now - E.SinkStart);
			if (!E.bPhysics)
			{
				const float A = FMath::Clamp(T / FMath::Max(0.1f, S->SinkDuration_s), 0.f, 1.f);
				Mesh->SetRelativeLocation(E.RelLocStart - FVector(0.f, 0.f, 120.f * A));
			}
			if (T >= S->SinkDuration_s)
			{
				// Gone from view; the actor itself is destroyed by its life span (server) and replication (clients).
				if (E.bPhysics)
				{
					Mesh->SetAllBodiesSimulatePhysics(false);
					Mesh->SetSimulatePhysics(false);
				}
				Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Mesh->SetComponentTickEnabled(false);
				Character->SetActorHiddenInGame(true);
				E.bDone = true;
			}
		}
	}
	EnforceBudget();
}
