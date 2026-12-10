#include "AmbientLife/DLAmbientBird.h"
#include "AmbientLife/DLAmbientLifeTypes.h"

#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInterface.h"

ADLAmbientBird::ADLAmbientBird()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = false;
	SetCanBeDamaged(false);

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->bReceivesDecals = false;
	Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Mesh->bEnableUpdateRateOptimizations = true;
	Mesh->SetCastShadow(false);
	Mesh->SetHiddenInGame(true);
}

void ADLAmbientBird::Wake(const FDLBirdSpecies& Species, USkeletalMesh* InMesh, UMaterialInterface* Material, const FDLBirdClips& InClips,
	float MeshYaw, const FVector& Location, float Yaw, bool bOnWater, bool bShadows, int32 Seed)
{
	Rng.Initialize(Seed);
	Clips = InClips;
	MeshYawOffset = MeshYaw;
	FleeDistance_cm = FMath::Max(1.f, Species.FleeDistance_m) * 100.f;
	FlapRate = FMath::Max(0.1f, Species.FlapRate);
	FlySpeed = FMath::Max(200.f, Species.Speed_cms);
	bFloats = bOnWater && Species.bFloats;

	if (Mesh->GetSkeletalMeshAsset() != InMesh)
	{
		Mesh->SetSkeletalMeshAsset(InMesh);
	}
	const int32 NumMats = Mesh->GetNumMaterials();
	for (int32 i = 0; i < NumMats; ++i)
	{
		Mesh->SetMaterial(i, Material);   // nullptr = back to the mesh's own material
	}
	Mesh->SetCastShadow(bShadows);
	SetActorScale3D(FVector(Rng.FRandRange(Species.ScaleMin, Species.ScaleMax)));
	SetActorLocationAndRotation(Location, FRotator(0.f, Yaw + MeshYawOffset, 0.f));
	BaseZ = Location.Z;
	BobPhase = Rng.FRandRange(0.f, UE_TWO_PI);
	Mesh->SetHiddenInGame(false);
	SetActorTickEnabled(true);
	CurrentClip = nullptr;
	EnterIdle();
}

void ADLAmbientBird::Sleep()
{
	State = EState::Asleep;
	Mesh->Stop();
	Mesh->SetHiddenInGame(true);
	SetActorTickEnabled(false);
	CurrentClip = nullptr;
}

void ADLAmbientBird::PlayOnce(UAnimSequenceBase* Clip, float Rate)
{
	if (!Clip)
	{
		return;
	}
	CurrentClip = Clip;
	Mesh->PlayAnimation(Clip, false);
	Mesh->SetPlayRate(Rate);
}

void ADLAmbientBird::PlayLoop(UAnimSequenceBase* Clip, float Rate)
{
	if (!Clip)
	{
		return;
	}
	if (CurrentClip != Clip)
	{
		CurrentClip = Clip;
		Mesh->PlayAnimation(Clip, true);
		// Desync birds of one group.
		Mesh->SetPosition(Rng.FRandRange(0.f, Clip->GetPlayLength()), false);
	}
	Mesh->SetPlayRate(Rate);
}

void ADLAmbientBird::EnterIdle()
{
	State = EState::Idle;
	StateTime = 0.f;
	if (Clips.Idles.Num() > 0)
	{
		UAnimSequenceBase* Clip = Clips.Idles[Rng.RandRange(0, Clips.Idles.Num() - 1)];
		PlayOnce(Clip, Rng.FRandRange(0.85f, 1.15f));
		StateDuration = Clip ? Clip->GetPlayLength() / FMath::Max(0.1f, Mesh->GetPlayRate()) : 2.f;
	}
	else
	{
		StateDuration = 2.f;
	}
	StateDuration += Rng.FRandRange(0.f, 1.5f);
}

void ADLAmbientBird::Scare(const FVector& From)
{
	if (State == EState::Asleep || State == EState::TakeOff || State == EState::Fly)
	{
		return;
	}
	FVector Away = GetActorLocation() - From;
	Away.Z = 0.f;
	Away = Away.GetSafeNormal();
	if (Away.IsNearlyZero())
	{
		Away = FVector(FMath::Cos(Rng.FRandRange(0.f, UE_TWO_PI)), FMath::Sin(Rng.FRandRange(0.f, UE_TWO_PI)), 0.f).GetSafeNormal();
	}
	// Spread the group: each bird bends its escape a little.
	Away = Away.RotateAngleAxis(Rng.FRandRange(-40.f, 40.f), FVector::UpVector);
	FlyDir = (Away + FVector(0.f, 0.f, Rng.FRandRange(0.45f, 0.8f))).GetSafeNormal();
	SetActorRotation(FRotator(0.f, Away.Rotation().Yaw + MeshYawOffset, 0.f));
	State = EState::TakeOff;
	StateTime = 0.f;
	// A short random delay so a group does not lift as one.
	StateDuration = Rng.FRandRange(0.f, 0.35f) + (Clips.TakeOff ? Clips.TakeOff->GetPlayLength() * 0.6f : 0.3f);
	PlayOnce(Clips.TakeOff ? Clips.TakeOff.Get() : Clips.Fly.Get(), 1.2f);
}

void ADLAmbientBird::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	StateTime += DeltaSeconds;

	switch (State)
	{
	case EState::Idle:
		if (bFloats)
		{
			// Gentle bob on the water; floating birds never hop.
			FVector L = GetActorLocation();
			L.Z = BaseZ + FMath::Sin(StateTime * 1.7f + BobPhase) * 3.f;
			SetActorLocation(L);
		}
		if (StateTime > StateDuration)
		{
			if (!bFloats && Clips.Hop && Rng.FRand() < 0.35f)
			{
				State = EState::Hop;
				StateTime = 0.f;
				StateDuration = Clips.Hop->GetPlayLength();
				HopFrom = GetActorLocation();
				const float Yaw = Rng.FRandRange(0.f, 360.f);
				HopTo = HopFrom + FRotator(0.f, Yaw, 0.f).Vector() * Rng.FRandRange(25.f, 70.f);
				SetActorRotation(FRotator(0.f, Yaw + MeshYawOffset, 0.f));
				PlayOnce(Clips.Hop);
			}
			else
			{
				EnterIdle();
			}
		}
		break;
	case EState::Hop:
	{
		const float A = FMath::Clamp(StateTime / FMath::Max(0.05f, StateDuration), 0.f, 1.f);
		SetActorLocation(FMath::Lerp(HopFrom, HopTo, A));   // short hops on near-flat ground: no trace needed
		if (A >= 1.f)
		{
			EnterIdle();
		}
		break;
	}
	case EState::TakeOff:
		AddActorWorldOffset(FlyDir * FlySpeed * 0.35f * DeltaSeconds);
		if (StateTime > StateDuration)
		{
			State = EState::Fly;
			StateTime = 0.f;
			StateDuration = Rng.FRandRange(6.f, 9.f);
			PlayLoop(Clips.Fly, FlapRate);
		}
		break;
	case EState::Fly:
	{
		// Climb steeply first, then level out as it gets away.
		const float Speed = FMath::Min(FlySpeed, FlySpeed * (0.5f + StateTime));
		FVector Dir = FlyDir;
		Dir.Z = FMath::Max(0.12f, FlyDir.Z * FMath::Max(0.f, 1.f - StateTime * 0.15f));
		AddActorWorldOffset(Dir.GetSafeNormal() * Speed * DeltaSeconds);
		const float Pitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Dir.GetSafeNormal().Z, -1.f, 1.f)));
		// The mesh faces +Y: pitch is a roll of the actor around its own X.
		SetActorRotation(FRotator(0.f, FlyDir.Rotation().Yaw + MeshYawOffset, -Pitch * 0.6f));
		if (StateTime > StateDuration)
		{
			Sleep();
		}
		break;
	}
	default:
		break;
	}
}
