#include "World/DLWaterLife.h"
#include "World/DLWorldSubsystem.h"
#include "DeathlessLands.h"
#include "BuoyancyComponent.h"
#include "Characters/DLCharacterBase.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Movement/DLCharacterMovementComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "WaterBodyActor.h"
#include "WaterBodyComponent.h"
#include "WaterSplineComponent.h"

namespace DLWaterLife
{
	struct FVariant
	{
		const TCHAR* Mesh;
		FVector HalfSize;   // collision box, cm
		float MassKg;
	};
	static const FVariant Variants[] = {
		{ TEXT("/Game/AdvancedVillagePack/Meshes/SM_Barrel.SM_Barrel"), FVector(40.f, 40.f, 48.f), 35.f },
		{ TEXT("/Game/AdvancedVillagePack/Meshes/SM_Crate_Closed.SM_Crate_Closed"), FVector(45.f, 45.f, 40.f), 30.f },
		{ TEXT("/Game/AdvancedVillagePack/Meshes/SM_Log_Var02.SM_Log_Var02"), FVector(110.f, 18.f, 18.f), 45.f },
	};
	static constexpr int32 MaxDebris = 10;
	static constexpr float SpawnRangeCm = 9000.f;     // look for water this close to the player
	static constexpr float DespawnCm = 22000.f;
	static constexpr float MaxAgeS = 240.f;
	static constexpr float RippleRangeCm = 4000.f;    // interactive surface only when the player is this close to water
	static const TCHAR* RippleSystem = TEXT("/WaterAdvanced/Niagara/Systems/Grid2D_SW_WaterBody.Grid2D_SW_WaterBody");
}

ADLFloatingDebris::ADLFloatingDebris()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 1.f;
	SetReplicates(false);

	Body = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
	Body->SetCollisionProfileName(TEXT("PhysicsActor"));
	Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);        // local-only: never blocks a hero
	Body->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Body->SetGenerateOverlapEvents(true);                              // buoyancy finds the water body by overlap
	Body->SetLinearDamping(0.2f);
	Body->SetAngularDamping(0.8f);
	RootComponent = Body;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Body);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(true);
	Mesh->SetCachedMaxDrawDistance(20000.f);

	Buoyancy = CreateDefaultSubobject<UBuoyancyComponent>(TEXT("Buoyancy"));
}

bool ADLFloatingDebris::Init(int32 Variant)
{
	const DLWaterLife::FVariant& V = DLWaterLife::Variants[FMath::Abs(Variant) % UE_ARRAY_COUNT(DLWaterLife::Variants)];
	UStaticMesh* StaticMesh = LoadObject<UStaticMesh>(nullptr, V.Mesh, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!StaticMesh)
	{
		return false;
	}
	Mesh->SetStaticMesh(StaticMesh);
	// Centre the mesh in the box (pack meshes sit on their pivot).
	const FBox Bounds = StaticMesh->GetBoundingBox();
	Mesh->SetRelativeLocation(-Bounds.GetCenter());
	Body->SetBoxExtent(V.HalfSize, false);
	Body->SetMassOverrideInKg(NAME_None, V.MassKg, true);

	// Pontoons at the ends of the long axis (and the middle), so logs roll and pitch on the waves.
	FBuoyancyData& Data = Buoyancy->BuoyancyData;
	Data.Pontoons.Reset();
	const bool bLong = V.HalfSize.X > V.HalfSize.Y * 1.8f;
	const float R = FMath::Min3(V.HalfSize.X, V.HalfSize.Y, V.HalfSize.Z);
	for (const float T : bLong ? TArray<float>{ -0.75f, 0.f, 0.75f } : TArray<float>{ -0.5f, 0.5f })
	{
		FSphericalPontoon P;
		P.RelativeLocation = bLong ? FVector(V.HalfSize.X * T, 0.f, 0.f) : FVector(V.HalfSize.X * T, V.HalfSize.Y * T * (T > 0 ? 1.f : -1.f), 0.f);
		P.Radius = R;
		Data.Pontoons.Add(P);
	}
	Data.bCenterPontoonsOnCOM = true;
	Data.BuoyancyCoefficient = 0.35f;
	Data.BuoyancyDamp = 800.f;
	Data.bApplyDragForcesInWater = true;
	Data.DragCoefficient = 8.f;
	Data.bApplyRiverForces = true;
	Data.WaterVelocityStrength = 0.03f;
	Data.MaxWaterForce = 20000.f;
	Data.bApplyDownstreamAngularRotation = bLong;
	Data.DownstreamAxisOfRotation = FVector(1.f, 0.f, 0.f);
	Buoyancy->UpdatePontoonCoefficients();

	SpawnZ = GetActorLocation().Z - 60.f;
	Body->SetSimulatePhysics(true);
	return true;
}

void ADLFloatingDebris::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
}

// ---------------------------------------------------------------------------------------------------------------

bool UDLWaterLifeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

bool UDLWaterLifeSubsystem::IsTickable() const
{
	const UWorld* World = GetWorld();
	return World && World->IsGameWorld() && World->GetNetMode() != NM_DedicatedServer && !IsTemplate();
}

void UDLWaterLifeSubsystem::Deinitialize()
{
	Debris.Reset();
	Bodies.Reset();
	Impactors.Reset();
	Ripples = nullptr;
	Super::Deinitialize();
}

bool UDLWaterLifeSubsystem::FindNearbyWater(const FVector& View, float MaxDist, FVector& OutPoint, AWaterBody*& OutBody, float& OutKey, float& OutDist) const
{
	float Best = MaxDist;
	bool bFound = false;
	for (AWaterBody* WB : Bodies)
	{
		const UWaterBodyComponent* Comp = WB ? WB->GetWaterBodyComponent() : nullptr;
		const UWaterSplineComponent* Spline = Comp ? Comp->GetWaterSpline() : nullptr;
		if (!Spline || Comp->GetWaterBodyType() == EWaterBodyType::Ocean)
		{
			continue;
		}
		const float Key = Spline->FindInputKeyClosestToWorldLocation(View);
		const FVector P = Spline->GetLocationAtSplineInputKey(Key, ESplineCoordinateSpace::World);
		float D = FVector::Dist2D(P, View);
		if (Comp->GetWaterBodyType() == EWaterBodyType::Lake)
		{
			// Inside a lake counts as at the water: distance to its outline only matters from outside.
			const FBoxSphereBounds& B = Spline->Bounds;
			D = FMath::Min(D, FMath::Max(0.f, FVector::Dist2D(View, B.Origin) - FMath::Min(B.BoxExtent.X, B.BoxExtent.Y)));
		}
		if (D < Best)
		{
			Best = D;
			OutPoint = P;
			OutBody = WB;
			OutKey = Key;
			OutDist = D;
			bFound = true;
		}
	}
	return bFound;
}

void UDLWaterLifeSubsystem::UpdateRipples(APawn* Pawn, bool bNearWater)
{
	// The shallow-water grid follows the player (moving window); characters in the water write themselves into it.
	if (bNearWater && !Ripples)
	{
		if (UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, DLWaterLife::RippleSystem, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Ripples = UNiagaraFunctionLibrary::SpawnSystemAttached(System, Pawn->GetRootComponent(), NAME_None, FVector::ZeroVector,
				FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, false, true, ENCPoolMethod::None, true);
			UE_LOG(LogDeathless, Log, TEXT("WaterLife: interactive water surface %s"), Ripples ? TEXT("on") : TEXT("failed"));
			if (Ripples)
			{
				Ripples->SetVariableFloat(TEXT("SecondsUntilDestroyed"), 1.0e9f);
			}
		}
	}
	else if (Ripples && Ripples->GetAttachParent() != Pawn->GetRootComponent())
	{
		Ripples->AttachToComponent(Pawn->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
	}
	if (Ripples)
	{
		Ripples->SetPaused(!bNearWater);
		Ripples->SetVisibility(bNearWater);
	}

	// Who makes waves: every character and floating object near the player (refreshed once a second, fed every frame).
	Impactors.Reset();
	if (bNearWater)
	{
		for (TActorIterator<ADLCharacterBase> It(GetWorld()); It; ++It)
		{
			if (FVector::Dist2D(It->GetActorLocation(), Pawn->GetActorLocation()) < DLWaterLife::RippleRangeCm)
			{
				Impactors.Add(*It);
			}
		}
		for (ADLFloatingDebris* D : Debris)
		{
			if (D && FVector::Dist2D(D->GetActorLocation(), Pawn->GetActorLocation()) < DLWaterLife::RippleRangeCm)
			{
				Impactors.Add(D);
			}
		}
	}
}

void UDLWaterLifeSubsystem::FeedRipples(APawn* Pawn)
{
	if (!Ripples || !Ripples->IsVisible())
	{
		return;
	}
	float SurfaceZ = LastSurfaceZ;
	const UDLCharacterMovementComponent* Move = Cast<UDLCharacterMovementComponent>(Pawn->GetMovementComponent());
	if (Move && Move->QueryWaterSurface(Pawn->GetActorLocation(), SurfaceZ))
	{
		LastSurfaceZ = SurfaceZ;
	}
	ImpactPositions.Reset();
	ImpactRadii.Reset();
	ImpactVelocities.Reset();
	for (const TWeakObjectPtr<AActor>& Weak : Impactors)
	{
		const AActor* A = Weak.Get();
		if (!A)
		{
			continue;
		}
		const FVector L = A->GetActorLocation();
		// Only what touches the surface: from 1.5 m above to 2 m below it.
		if (L.Z > SurfaceZ + 150.f || L.Z < SurfaceZ - 200.f)
		{
			continue;
		}
		ImpactPositions.Add(FVector(L.X, L.Y, SurfaceZ));
		ImpactRadii.Add(A->IsA<ADLFloatingDebris>() ? 40.f : 55.f);
		ImpactVelocities.Add(A->GetVelocity());
	}
	Ripples->SetVariableBool(TEXT("PlayerIsInWater"), Move && Move->IsSwimming());
	Ripples->SetVariableFloat(TEXT("WaterHeightAtParent"), SurfaceZ);
	Ripples->SetVariableBool(TEXT("UseBakedSim"), false);
	Ripples->SetVariableInt(TEXT("MaxImpacts"), ImpactPositions.Num());
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayPosition(Ripples, TEXT("ImpactPositionArray"), ImpactPositions);
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayFloat(Ripples, TEXT("ImpactRadiusArray"), ImpactRadii);
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayVector(Ripples, TEXT("ImpactVelocityArray"), ImpactVelocities);
}

void UDLWaterLifeSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(World);
	if (!World || !WorldRules || !WorldRules->IsOpenWorld())
	{
		return;
	}
	APlayerController* PC = World->GetFirstPlayerController();
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}
	FeedRipples(Pawn);
	const float Now = World->GetTimeSeconds();
	if (Now < NextCheck)
	{
		return;
	}
	NextCheck = Now + 1.f;
	if (!bBodiesFound)
	{
		bBodiesFound = true;
		for (TActorIterator<AWaterBody> It(World); It; ++It)
		{
			Bodies.Add(*It);
		}
	}
	const FVector View = Pawn->GetActorLocation();

	for (int32 i = Debris.Num() - 1; i >= 0; --i)
	{
		ADLFloatingDebris* D = Debris[i];
		if (!D || D->IsStranded() || D->GetAge() > DLWaterLife::MaxAgeS || FVector::Dist2D(D->GetActorLocation(), View) > DLWaterLife::DespawnCm
			|| D->GetActorLocation().Z < -100000.f)
		{
			if (D)
			{
				D->Destroy();
			}
			Debris.RemoveAtSwap(i);
		}
	}

	FVector WaterPoint;
	AWaterBody* WB = nullptr;
	float Key = 0.f, Dist = 0.f;
	const bool bWater = FindNearbyWater(View, DLWaterLife::SpawnRangeCm, WaterPoint, WB, Key, Dist);
	UpdateRipples(Pawn, bWater && Dist < DLWaterLife::RippleRangeCm);

	if (!bWater || Debris.Num() >= DLWaterLife::MaxDebris)
	{
		return;
	}
	// One new piece every few seconds: upstream on rivers so it drifts past, anywhere near the edge on lakes.
	FRandomStream Rng(++SpawnCounter * 4447 + (int32)View.Y);
	if (Rng.FRand() > 0.35f)
	{
		return;
	}
	const UWaterBodyComponent* Comp = WB->GetWaterBodyComponent();
	const UWaterSplineComponent* Spline = Comp->GetWaterSpline();
	FVector P;
	if (Comp->GetWaterBodyType() == EWaterBodyType::River)
	{
		const float UpKey = FMath::Max(0.f, Key - Rng.FRandRange(0.6f, 1.6f));
		P = Spline->GetLocationAtSplineInputKey(UpKey, ESplineCoordinateSpace::World);
		const FVector Right = Spline->GetRightVectorAtSplineInputKey(UpKey, ESplineCoordinateSpace::World);
		P += Right * Rng.FRandRange(-150.f, 150.f);
	}
	else
	{
		const FVector Centre = Spline->Bounds.Origin;
		P = FMath::Lerp(Centre, WaterPoint, Rng.FRandRange(0.3f, 0.8f));
		P.Z = WaterPoint.Z;
	}
	P.Z += 60.f;
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	ADLFloatingDebris* New = World->SpawnActor<ADLFloatingDebris>(ADLFloatingDebris::StaticClass(), P, FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f), Params);
	if (New && New->Init(Rng.RandRange(0, 2)))
	{
		Debris.Add(New);
		UE_LOG(LogDeathless, Log, TEXT("WaterLife: debris %d on %s at %s"), Debris.Num(), *WB->GetName(), *P.ToString());
	}
	else if (New)
	{
		New->Destroy();
	}
}
