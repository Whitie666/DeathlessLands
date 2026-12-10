#include "World/DLWildlife.h"
#include "World/DLWorldSubsystem.h"
#include "WorldSpawn/DLWorldSpawnSubsystem.h"
#include "Characters/DLHeroCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSequenceBase.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	struct FDLAnimalLook
	{
		const TCHAR* Mesh;
		const TCHAR* AnimDir;
		const TCHAR* Prefix;
		const TCHAR* Idles[4];
		const TCHAR* Walk;
		const TCHAR* Run;
		float WalkSpeed;
		float RunSpeed;
		float FearDistance;
		float Scale;
	};

#define DL_AVP TEXT("/Game/AnimalVarietyPack/")
	// Indexed by EDLAnimalKind.
	const FDLAnimalLook Looks[] =
	{
		{ DL_AVP TEXT("DeerStagAndDoe/Meshes/SK_DeerDoe"), DL_AVP TEXT("DeerStagAndDoe/Animations"), TEXT("ANIM_DeerDoe_"),
			{ TEXT("IdleGraze"), TEXT("IdleLookAround"), TEXT("IdleChew"), TEXT("IdleBreathe") }, TEXT("Walk"), TEXT("Run"), 110.f, 900.f, 2600.f, 1.f },
		{ DL_AVP TEXT("DeerStagAndDoe/Meshes/SK_DeerStag"), DL_AVP TEXT("DeerStagAndDoe/Animations"), TEXT("ANIM_DeerStag_"),
			{ TEXT("IdleLookAround"), TEXT("IdleGraze"), TEXT("IdleChew"), TEXT("IdleBreathe") }, TEXT("Walk"), TEXT("Run"), 110.f, 900.f, 2800.f, 1.f },
		{ DL_AVP TEXT("Fox/Meshes/SK_Fox"), DL_AVP TEXT("Fox/Animations"), TEXT("ANIM_Fox_"),
			{ TEXT("IdleLookAround"), TEXT("IdleBreathe"), nullptr, nullptr }, TEXT("Walk"), TEXT("Run"), 140.f, 800.f, 1800.f, 1.f },
		{ DL_AVP TEXT("Crow/Meshes/SK_Crow"), DL_AVP TEXT("Crow/Animations"), TEXT("ANIM_Crow_"),
			{ TEXT("IdleLookAround"), TEXT("EatSomething"), TEXT("IdleScratchWing"), TEXT("IdleStretchWings") }, TEXT("Hop"), TEXT("Fly"), 60.f, 900.f, 900.f, 1.f },
		{ DL_AVP TEXT("Pig/Meshes/SK_Pig"), DL_AVP TEXT("Pig/Animations"), TEXT("ANIM_Pig_"),
			{ TEXT("SniffleforFood"), TEXT("IdleBreathe"), TEXT("Chew"), TEXT("IdleLookAround") }, TEXT("Walk"), TEXT("Run"), 80.f, 450.f, 350.f, 1.f },
	};

	UAnimSequenceBase* LoadClip(const FDLAnimalLook& Look, const TCHAR* Name)
	{
		if (!Name)
		{
			return nullptr;
		}
		const FString Asset = FString(Look.Prefix) + Name;
		const FString Path = FString::Printf(TEXT("%s/%s.%s"), Look.AnimDir, *Asset, *Asset);
		return Cast<UAnimSequenceBase>(StaticLoadObject(UAnimSequenceBase::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
	}

	// Hearthmere sits at the world origin; its wall is about 220 m out.
	constexpr float TownWallCm = 24000.f;
	constexpr float WildMaxCm = 140000.f;		// animals live in the fields and woods out to 1.4 km
	constexpr int32 MaxAnimals = 24;
	constexpr float DespawnCm = 22000.f;		// removed beyond 220 m from the player
}

ADLAmbientAnimal::ADLAmbientAnimal()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.f;
	SetReplicates(false);
	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCastShadow(true);
	Mesh->bCastDynamicShadow = true;
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Mesh->SetCullDistance(16000.f);
	Mesh->bEnableUpdateRateOptimizations = true;
}

bool ADLAmbientAnimal::Init(EDLAnimalKind InKind, const FVector& InHome, float InWanderRadius, int32 Seed)
{
	const FDLAnimalLook& Look = Looks[(int32)InKind];
	const FString MeshPath = FString::Printf(TEXT("%s.%s"), Look.Mesh, *FPaths::GetBaseFilename(Look.Mesh));
	USkeletalMesh* Model = Cast<USkeletalMesh>(StaticLoadObject(USkeletalMesh::StaticClass(), nullptr, *MeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet));
	if (!Model)
	{
		return false;
	}
	Kind = InKind;
	Home = InHome;
	WanderRadius = InWanderRadius;
	Rng.Initialize(Seed);
	WalkSpeed = Look.WalkSpeed;
	RunSpeed = Look.RunSpeed;
	FearDistance = Look.FearDistance;
	// The pack's animals face +Y in their mesh space.
	YawOffset = -90.f;

	Mesh->SetSkeletalMeshAsset(Model);
	Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	SetActorScale3D(FVector(Look.Scale * Rng.FRandRange(0.9f, 1.1f)));
	for (const TCHAR* Name : Look.Idles)
	{
		if (UAnimSequenceBase* Clip = LoadClip(Look, Name))
		{
			Idles.Add(Clip);
		}
	}
	WalkAnim = LoadClip(Look, Look.Walk);
	RunAnim = LoadClip(Look, Look.Run);
	if (Kind == EDLAnimalKind::Crow)
	{
		TakeOffAnim = LoadClip(Look, TEXT("TakeOff"));
		FlyAnim = RunAnim;
	}
	SetActorRotation(FRotator(0.f, Rng.FRandRange(0.f, 360.f) + YawOffset, 0.f));
	StateTime = 0.f;
	SetState(EState::Idle);
	return true;
}

void ADLAmbientAnimal::PlayLoop(UAnimSequenceBase* Anim, float Rate)
{
	if (!Anim)
	{
		return;
	}
	if (CurrentLoop != Anim)
	{
		CurrentLoop = Anim;
		Mesh->PlayAnimation(Anim, true);
		// Start herds out of step with each other.
		Mesh->SetPosition(Rng.FRandRange(0.f, Anim->GetPlayLength()), false);
	}
	Mesh->SetPlayRate(Rate);
}

void ADLAmbientAnimal::PlayOnce(UAnimSequenceBase* Anim)
{
	if (Anim)
	{
		CurrentLoop = nullptr;
		Mesh->PlayAnimation(Anim, false);
		Mesh->SetPlayRate(1.f);
	}
}

void ADLAmbientAnimal::SetState(EState NewState)
{
	State = NewState;
	StateTime = 0.f;
	switch (NewState)
	{
	case EState::Idle:
		StateDuration = Rng.FRandRange(4.f, 12.f);
		if (Idles.Num() > 0)
		{
			PlayLoop(Idles[Rng.RandRange(0, Idles.Num() - 1)]);
		}
		break;
	case EState::Walk:
	{
		const float Angle = Rng.FRandRange(0.f, UE_TWO_PI);
		const float Dist = Rng.FRandRange(0.2f, 1.f) * WanderRadius;
		Target = FVector2D(Home) + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Dist;
		StateDuration = 20.f;
		PlayLoop(WalkAnim ? WalkAnim.Get() : (Idles.Num() ? Idles[0].Get() : nullptr));
		break;
	}
	case EState::Flee:
		StateDuration = Rng.FRandRange(4.f, 6.f);
		PlayLoop(RunAnim);
		break;
	case EState::TakeOff:
		StateDuration = TakeOffAnim ? FMath::Min(TakeOffAnim->GetPlayLength(), 1.2f) : 0.2f;
		PlayOnce(TakeOffAnim);
		break;
	case EState::Fly:
		StateDuration = 10.f;
		PlayLoop(FlyAnim);
		break;
	}
}

const AActor* ADLAmbientAnimal::FindNearestHero(float& OutDistance) const
{
	const AActor* Nearest = nullptr;
	OutDistance = TNumericLimits<float>::Max();
	for (TActorIterator<ADLHeroCharacter> It(GetWorld()); It; ++It)
	{
		const float D = FVector::Dist2D(It->GetActorLocation(), GetActorLocation());
		if (D < OutDistance)
		{
			OutDistance = D;
			Nearest = *It;
		}
	}
	return Nearest;
}

bool ADLAmbientAnimal::StepTowards(const FVector2D& Goal, float Speed, float DeltaSeconds)
{
	const FVector Loc = GetActorLocation();
	const FVector2D To = Goal - FVector2D(Loc);
	const float Dist = To.Size();
	if (Dist < 40.f)
	{
		return true;
	}
	const FVector2D Dir = To / Dist;
	const float WantYaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)) + YawOffset;
	const FRotator Rot = FMath::RInterpConstantTo(GetActorRotation(), FRotator(0.f, WantYaw, 0.f), DeltaSeconds, 240.f);
	SetActorRotation(Rot);
	const FVector2D Step = Dir * FMath::Min(Speed * DeltaSeconds, Dist);
	FVector NewLoc(Loc.X + Step.X, Loc.Y + Step.Y, Loc.Z);

	// Follow the ground a few times a second (cheap; the terrain is smooth at this scale).
	GroundCheckTime -= DeltaSeconds;
	if (GroundCheckTime <= 0.f && State != EState::Fly)
	{
		GroundCheckTime = 0.25f;
		float GroundZ = 0.f;
		if (const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(this))
		{
			if (WorldRules->FindGround(FVector2D(NewLoc), GroundZ))
			{
				if (GroundZ < 50.f || GroundZ - Loc.Z > 120.f)
				{
					return true;	// water or a cliff ahead: stop here
				}
				NewLoc.Z = GroundZ;
			}
		}
	}
	SetActorLocation(NewLoc);
	return false;
}

void ADLAmbientAnimal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bGone)
	{
		return;
	}
	StateTime += DeltaSeconds;

	// Watch for heroes a few times a second.
	HeroCheckTime -= DeltaSeconds;
	if (HeroCheckTime <= 0.f && State != EState::Fly && State != EState::TakeOff)
	{
		HeroCheckTime = 0.3f;
		float Dist = 0.f;
		if (const AActor* Hero = FindNearestHero(Dist))
		{
			if (Dist < FearDistance)
			{
				if (Kind == EDLAnimalKind::Crow)
				{
					SetState(EState::TakeOff);
				}
				else
				{
					const FVector2D Away = (FVector2D(GetActorLocation()) - FVector2D(Hero->GetActorLocation())).GetSafeNormal();
					const FVector2D Side(-Away.Y, Away.X);
					Target = FVector2D(GetActorLocation()) + (Away * 3000.f + Side * Rng.FRandRange(-900.f, 900.f));
					if (State != EState::Flee)
					{
						SetState(EState::Flee);
					}
					StateTime = 0.f;
				}
			}
		}
	}

	switch (State)
	{
	case EState::Idle:
		if (StateTime > StateDuration)
		{
			SetState(Rng.FRand() < 0.55f ? EState::Walk : EState::Idle);
		}
		break;
	case EState::Walk:
		if (StepTowards(Target, WalkSpeed, DeltaSeconds) || StateTime > StateDuration)
		{
			SetState(EState::Idle);
		}
		break;
	case EState::Flee:
		if (StepTowards(Target, RunSpeed, DeltaSeconds) || StateTime > StateDuration)
		{
			Home = GetActorLocation();
			SetState(EState::Idle);
		}
		break;
	case EState::TakeOff:
		if (StateTime > StateDuration)
		{
			const float Angle = Rng.FRandRange(0.f, UE_TWO_PI);
			Target = FVector2D(GetActorLocation()) + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * 8000.f;
			SetState(EState::Fly);
		}
		break;
	case EState::Fly:
	{
		StepTowards(Target, RunSpeed, DeltaSeconds);
		AddActorWorldOffset(FVector(0.f, 0.f, 380.f * DeltaSeconds));
		if (StateTime > StateDuration)
		{
			bGone = true;
			SetActorHiddenInGame(true);
			SetActorTickEnabled(false);
		}
		break;
	}
	}
}

// ---------------------------------------------------------------------------------------------------------------

bool UDLWildlifeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

bool UDLWildlifeSubsystem::IsTickable() const
{
	const UWorld* World = GetWorld();
	return World && World->IsGameWorld() && World->GetNetMode() != NM_DedicatedServer && !IsTemplate();
}

void UDLWildlifeSubsystem::Deinitialize()
{
	Animals.Reset();
	Super::Deinitialize();
}

void UDLWildlifeSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(World);
	if (!World || !WorldRules || !WorldRules->IsOpenWorld())
	{
		return;
	}
	const float Now = World->GetTimeSeconds();
	if (Now < NextCheck)
	{
		return;
	}
	NextCheck = Now + 1.5f;

	// Owner decision 6: world spawns (DT_WorldSpawns Wildlife rows) place the animals. No second set from here.
	if (bYieldedToWorldSpawn || UDLWorldSpawnSubsystem::DoesWorldSpawnOwnAnimals(World))
	{
		if (!bYieldedToWorldSpawn)
		{
			bYieldedToWorldSpawn = true;
			UE_LOG(LogDLWorldSpawn, Log, TEXT("Wildlife: world spawns own the animals on this map, local ambient animals off (%d removed)."), Animals.Num());
			for (ADLAmbientAnimal* Animal : Animals)
			{
				if (Animal)
				{
					Animal->Destroy();
				}
			}
			Animals.Reset();
		}
		return;
	}

	const APlayerController* PC = World->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}
	const FVector View = Pawn->GetActorLocation();

	// Tidy up: animals that flew off or were left far behind.
	for (int32 i = Animals.Num() - 1; i >= 0; --i)
	{
		ADLAmbientAnimal* Animal = Animals[i];
		const bool bPig = Animal && Animal->GetKind() == EDLAnimalKind::Pig;
		if (!Animal || Animal->IsGone() || (!bPig && FVector::Dist2D(Animal->GetActorLocation(), View) > DespawnCm))
		{
			if (Animal)
			{
				Animal->Destroy();
			}
			Animals.RemoveAtSwap(i);
		}
	}

	SpawnTownPigs();

	const float FromTown = FVector2D(View).Size();
	if (FromTown < WildMaxCm + DespawnCm && Animals.Num() < MaxAnimals)
	{
		SpawnGroup(View);
	}
}

void UDLWildlifeSubsystem::SpawnTownPigs()
{
	if (bTownPigsDone)
	{
		return;
	}
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(GetWorld());
	// A pen just outside the east wall, by the farm road.
	const FVector2D Pen(26000.f, 9000.f);
	float GroundZ = 0.f;
	if (!WorldRules->FindGround(Pen, GroundZ))
	{
		return;	// not streamed in yet
	}
	bTownPigsDone = true;
	for (int32 i = 0; i < 4; ++i)
	{
		const FVector2D Offset(FMath::FRandRange(-500.f, 500.f), FMath::FRandRange(-500.f, 500.f));
		float Z = GroundZ;
		WorldRules->FindGround(Pen + Offset, Z);
		const FVector Loc(Pen + Offset, Z);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		if (ADLAmbientAnimal* Pig = GetWorld()->SpawnActor<ADLAmbientAnimal>(ADLAmbientAnimal::StaticClass(), Loc, FRotator::ZeroRotator, Params))
		{
			if (Pig->Init(EDLAnimalKind::Pig, Loc, 600.f, 7100 + i))
			{
				Animals.Add(Pig);
			}
			else
			{
				Pig->Destroy();
			}
		}
	}
}

void UDLWildlifeSubsystem::SpawnGroup(const FVector& ViewLocation)
{
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(GetWorld());
	FRandomStream Rng(++SpawnCounter * 7919 + (int32)ViewLocation.X);

	// A spot 70-170 m away from the player, out in the wild ring around Hearthmere.
	const float Angle = Rng.FRandRange(0.f, UE_TWO_PI);
	const FVector2D Spot = FVector2D(ViewLocation) + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Rng.FRandRange(7000.f, 17000.f);
	const float FromTown = Spot.Size();
	if (FromTown < TownWallCm + 3000.f || FromTown > WildMaxCm)
	{
		return;
	}
	float GroundZ = 0.f;
	if (!WorldRules->FindGround(Spot, GroundZ) || GroundZ < 150.f)
	{
		return;	// not loaded yet, or water
	}

	// What lives here: deer herds most often, then crows, then a lone fox.
	const float Roll = Rng.FRand();
	TArray<EDLAnimalKind> Group;
	if (Roll < 0.45f)
	{
		const int32 Does = Rng.RandRange(2, 4);
		for (int32 i = 0; i < Does; ++i) { Group.Add(EDLAnimalKind::Doe); }
		if (Rng.FRand() < 0.6f) { Group.Add(EDLAnimalKind::Stag); }
	}
	else if (Roll < 0.75f)
	{
		const int32 Crows = Rng.RandRange(3, 6);
		for (int32 i = 0; i < Crows; ++i) { Group.Add(EDLAnimalKind::Crow); }
	}
	else
	{
		Group.Add(EDLAnimalKind::Fox);
	}

	for (int32 i = 0; i < Group.Num() && Animals.Num() < MaxAnimals; ++i)
	{
		const float Spread = Group[i] == EDLAnimalKind::Crow ? 400.f : 900.f;
		const FVector2D XY = Spot + FVector2D(Rng.FRandRange(-Spread, Spread), Rng.FRandRange(-Spread, Spread));
		float Z = GroundZ;
		WorldRules->FindGround(XY, Z);
		const FVector Loc(XY, Z);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Params.ObjectFlags |= RF_Transient;
		ADLAmbientAnimal* Animal = GetWorld()->SpawnActor<ADLAmbientAnimal>(ADLAmbientAnimal::StaticClass(), Loc, FRotator::ZeroRotator, Params);
		if (!Animal)
		{
			continue;
		}
		if (Animal->Init(Group[i], Loc, Group[i] == EDLAnimalKind::Crow ? 500.f : 2500.f, Rng.RandRange(1, 1 << 30)))
		{
			Animals.Add(Animal);
		}
		else
		{
			Animal->Destroy();
		}
	}
}
