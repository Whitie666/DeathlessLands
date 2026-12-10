#include "AmbientLife/DLBirdFlock.h"
#include "AmbientLife/DLAmbientLifeTypes.h"

#include "Animation/AnimSequenceBase.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "WaterBodyActor.h"

ADLBirdFlock::ADLBirdFlock()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;
	SetCanBeDamaged(false);
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

void ADLBirdFlock::Start(const FDLBirdSpecies& Species, USkeletalMesh* Mesh, UMaterialInterface* Material, const FDLBirdClips& Clips,
	float MeshYaw, int32 Count, const FVector& InCenter, float HeightAboveGround_cm, const FVector& CrossDir, int32 Seed)
{
	Rng.Initialize(Seed);
	FlockClips = Clips;
	MeshYawOffset = MeshYaw;
	Speed = FMath::Max(200.f, Species.Speed_cms) * Rng.FRandRange(0.9f, 1.1f);
	FlapRate = FMath::Max(0.1f, Species.FlapRate);
	GlideShare = FMath::Clamp(Species.GlideShare, 0.f, 1.f);
	Flutter = FMath::Max(0.f, Species.Flutter);
	Height = HeightAboveGround_cm;
	Center = InCenter;
	bCircling = Species.CircleMax_m > 0.f && Rng.FRand() < Species.CircleChance;
	Radius = FMath::Max(800.f, Rng.FRandRange(Species.CircleMin_m, Species.CircleMax_m) * 100.f);
	Angle = Rng.FRandRange(0.f, UE_TWO_PI);
	AngularSign = Rng.FRand() < 0.5f ? -1.f : 1.f;
	Dir = CrossDir.GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		Dir = FVector(1.f, 0.f, 0.f);
	}
	GroundZ = TargetGroundZ = GroundBelow(Center);

	const float Spacing = FMath::Max(0.5f, Species.Spacing_m) * 100.f;
	const float Scale = Rng.FRandRange(Species.ScaleMin, Species.ScaleMax);
	Count = FMath::Clamp(Count, 1, 40);
	for (int32 i = 0; i < Count; ++i)
	{
		USkeletalMeshComponent* B = NewObject<USkeletalMeshComponent>(this, NAME_None, RF_Transient);
		B->SetupAttachment(Root);
		B->SetSkeletalMeshAsset(Mesh);
		if (Material)
		{
			for (int32 m = 0; m < B->GetNumMaterials(); ++m)
			{
				B->SetMaterial(m, Material);
			}
		}
		B->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		B->SetGenerateOverlapEvents(false);
		B->SetCanEverAffectNavigation(false);
		B->SetCastShadow(false);
		B->bReceivesDecals = false;
		B->bEnableUpdateRateOptimizations = true;
		B->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		B->SetRelativeScale3D(FVector(Scale * Rng.FRandRange(0.92f, 1.08f)));
		B->RegisterComponent();
		Birds.Add(B);

		// Loose V / blob: leader in front, the rest behind and to the sides.
		const int32 Row = (i + 1) / 2;
		const float Side = (i % 2 == 0) ? 1.f : -1.f;
		Offsets.Add(FVector(-Row * Spacing * Rng.FRandRange(0.7f, 1.3f),
			Side * Row * Spacing * Rng.FRandRange(0.5f, 1.1f) + Rng.FRandRange(-Spacing, Spacing) * 0.4f,
			Rng.FRandRange(-Spacing, Spacing) * 0.6f));
		Phases.Add(Rng.FRandRange(0.f, UE_TWO_PI));
	}
	// Leaders 0 and 1 animate; the others copy one of them.
	for (int32 i = 0; i < Birds.Num(); ++i)
	{
		if (i < 2)
		{
			Birds[i]->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		}
		else
		{
			Birds[i]->SetLeaderPoseComponent(Birds[i % 2]);
		}
	}
	SetGlide(false);
	PhaseLength = Rng.FRandRange(2.f, 4.f);
}

void ADLBirdFlock::SetGlide(bool bGlide)
{
	bGliding = bGlide && FlockClips.Glide != nullptr;
	UAnimSequenceBase* Clip = bGliding ? FlockClips.Glide.Get() : FlockClips.Fly.Get();
	for (int32 i = 0; i < FMath::Min(2, Birds.Num()); ++i)
	{
		if (Clip)
		{
			Birds[i]->PlayAnimation(Clip, true);
			Birds[i]->SetPosition(Clip->GetPlayLength() * (i == 0 ? 0.f : 0.47f), false);
			Birds[i]->SetPlayRate(bGliding ? 1.f : FlapRate * (i == 0 ? 1.f : 1.07f));
		}
	}
}

void ADLBirdFlock::Leave(const FVector& AwayFrom)
{
	if (bLeaving)
	{
		return;
	}
	bLeaving = true;
	FVector Away = GetActorLocation() - AwayFrom;
	Away.Z = 0.f;
	Dir = Away.GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		Dir = FVector(1.f, 0.f, 0.f);
	}
	bCircling = false;
	Height += 1500.f;   // climb away
}

float ADLBirdFlock::GroundBelow(const FVector& At) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return At.Z - Height;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLBirdFlockGround), false);
	FHitResult Hit;
	const FVector Start(At.X, At.Y, At.Z + 60000.f);
	const FVector End(At.X, At.Y, At.Z - 60000.f);
	if (World->LineTraceSingleByObjectType(Hit, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return Hit.ImpactPoint.Z;   // water counts as ground here: gulls skim the sea
	}
	return GroundZ;
}

void ADLBirdFlock::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;

	// Flap / glide phases.
	PhaseTime += DeltaSeconds;
	if (PhaseTime > PhaseLength)
	{
		PhaseTime = 0.f;
		const bool bGlideNext = Rng.FRand() < GlideShare;
		PhaseLength = bGlideNext ? Rng.FRandRange(3.f, 7.f) : Rng.FRandRange(1.5f, 4.f);
		if (bGlideNext != bGliding)
		{
			SetGlide(bGlideNext);
		}
	}

	// Flock position.
	FVector Pos;
	FVector Forward;
	if (bCircling)
	{
		Angle += AngularSign * (Speed / Radius) * DeltaSeconds;
		Center += FVector(80.f, 40.f, 0.f) * DeltaSeconds;   // slow drift with the wind
		Pos = Center + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Radius;
		Forward = FVector(-FMath::Sin(Angle), FMath::Cos(Angle), 0.f) * AngularSign;
	}
	else
	{
		Pos = GetActorLocation() + Dir * Speed * DeltaSeconds;
		Forward = Dir;
	}

	// Keep the height over hills (re-trace twice a second, ease towards it).
	GroundCheck -= DeltaSeconds;
	if (GroundCheck <= 0.f)
	{
		GroundCheck = 0.5f;
		TargetGroundZ = GroundBelow(Pos);
	}
	GroundZ = FMath::FInterpTo(GroundZ, TargetGroundZ, DeltaSeconds, 0.6f);
	Pos.Z = GroundZ + Height + FMath::Sin(Age * 0.4f) * 150.f;

	const float Yaw = Forward.Rotation().Yaw;
	SetActorLocationAndRotation(Pos, FRotator(0.f, Yaw, 0.f));

	// Birds: formation + wobble, banked into the turn.
	const float Bank = bCircling ? -AngularSign * 18.f : 0.f;
	for (int32 i = 0; i < Birds.Num(); ++i)
	{
		const float P = Phases[i];
		const float W = 60.f + Flutter * 250.f;
		const FVector Wobble(FMath::Sin(Age * 0.9f + P) * W * 0.5f,
			FMath::Sin(Age * (0.7f + Flutter * 4.f) + P * 1.3f) * W,
			FMath::Sin(Age * (1.1f + Flutter * 5.f) + P * 0.7f) * W * 0.6f);
		Birds[i]->SetRelativeLocationAndRotation(Offsets[i] + Wobble, FRotator(Bank, MeshYawOffset, 0.f));
	}
}
