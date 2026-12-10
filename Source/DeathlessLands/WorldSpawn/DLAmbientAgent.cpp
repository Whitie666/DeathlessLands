#include "WorldSpawn/DLAmbientAgent.h"
#include "WorldSpawn/DLWorldSpawnBody.h"
#include "WorldSpawn/DLWorldSpawnSettings.h"
#include "WorldSpawn/DLWorldSpawnSubsystem.h"
#include "Townsfolk/DLTownsfolkSubsystem.h"

#include "Animation/AnimSequenceBase.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"

namespace DLAmbientAgentPrivate
{
	static constexpr int32 WorldSpawnMaxLegPoints = 12;
	static constexpr float WorldSpawnTurnRate_degs = 240.f;
}

ADLAmbientAgent::ADLAmbientAgent()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	bReplicates = true;
	SetReplicatingMovement(false);   // every machine follows the replicated leg itself
	SetNetUpdateFrequency(1.f);      // legs are pushed with ForceNetUpdate
	SetCanBeDamaged(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Root);
	Mesh->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Mesh->bEnableUpdateRateOptimizations = true;
}

void ADLAmbientAgent::InitAgent(UDLWorldSpawnSubsystem* InSubsystem, int32 InAreaIndex, FName InAreaId, const FVector& InHome, float InRadius_cm,
	const FSoftObjectPath& InBody, bool bInWater, bool bInTownFolk)
{
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	SpawnSubsystem = InSubsystem;
	AreaIndex = InAreaIndex;
	AreaId = InAreaId;
	Home = InHome;
	Radius_cm = FMath::Max(100.f, InRadius_cm);
	Body = TSoftObjectPtr<USkeletalMesh>(InBody);
	bWater = bInWater;
	const FDLWorldSpawnBodyLook Look = FDLWorldSpawnBodyLook::ForMesh(InBody);
	WalkSpeed_cms = Look.WalkSpeed_cms > 0.f ? Look.WalkSpeed_cms : FMath::Max(10.f, S->AgentWalkSpeed_cms);
	if (bInTownFolk && !S->TownFolkTag.IsNone()) { Tags.AddUnique(S->TownFolkTag); }
	Tags.AddUnique(TEXT("DLWorldSpawn"));
	SetNetCullDistanceSquared(FMath::Square(FMath::Max(1.f, S->AgentNetCullDistance_m) * 100.f));
}

void ADLAmbientAgent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLAmbientAgent, Move);
	DOREPLIFETIME_CONDITION(ADLAmbientAgent, Body, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLAmbientAgent, AreaId, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLAmbientAgent, Townsfolk, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ADLAmbientAgent, bWater, COND_InitialOnly);
}

void ADLAmbientAgent::BeginPlay()
{
	Super::BeginPlay();
	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	if (S->BodyCullDistance_cm > 0.f)
	{
		Mesh->SetCullDistance(S->BodyCullDistance_cm);
	}
	TargetYaw = float(GetActorRotation().Yaw);
	if (GetNetMode() == NM_DedicatedServer)
	{
		Mesh->SetComponentTickEnabled(false);
		SetActorTickInterval(0.2f);   // server only needs the position for relevancy and distance checks
	}
	if (HasAuthority())
	{
		// Spread the first walks so a freshly filled area does not move in lockstep.
		NextThinkTime = NetNow() + FMath::FRandRange(0.5f, FMath::Max(1.f, S->AgentIdleMax_s));
	}
	CacheLegLengths();
	StartBodyLoad();
}

void ADLAmbientAgent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (BodyHandle.IsValid())
	{
		BodyHandle->CancelHandle();
		BodyHandle.Reset();
	}
	IdleClip = nullptr;
	WalkClip = nullptr;
	SwimClip = nullptr;
	IdleVariantClips.Reset();
	SpawnSubsystem.Reset();
	Super::EndPlay(EndPlayReason);
}

double ADLAmbientAgent::NetNow() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS ? GS->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.0);
}

void ADLAmbientAgent::CacheLegLengths()
{
	LegCumulative.Reset(Move.Points.Num());
	float Total = 0.f;
	for (int32 i = 0; i < Move.Points.Num(); ++i)
	{
		if (i > 0) { Total += float(FVector::Dist(Move.Points[i - 1], Move.Points[i])); }
		LegCumulative.Add(Total);
	}
}

bool ADLAmbientAgent::EvaluateMove(double Now, FVector& OutLocation, FVector& OutDirection) const
{
	const int32 N = Move.Points.Num();
	if (N == 0 || LegCumulative.Num() != N)
	{
		OutLocation = GetActorLocation();
		OutDirection = FVector::ZeroVector;
		return false;
	}
	if (N == 1 || Move.Speed <= 0.f)
	{
		OutLocation = Move.Points[N - 1];
		OutDirection = FVector::ZeroVector;
		return false;
	}
	const float Dist = float(FMath::Max(0.0, Now - Move.StartTime)) * Move.Speed;
	if (Dist >= LegCumulative[N - 1])
	{
		OutLocation = Move.Points[N - 1];
		OutDirection = (FVector(Move.Points[N - 1]) - FVector(Move.Points[N - 2])).GetSafeNormal2D();
		return false;
	}
	int32 Seg = 1;
	while (Seg < N - 1 && LegCumulative[Seg] < Dist) { ++Seg; }
	const FVector A = Move.Points[Seg - 1];
	const FVector B = Move.Points[Seg];
	const float SegLen = LegCumulative[Seg] - LegCumulative[Seg - 1];
	const float Alpha = SegLen > KINDA_SMALL_NUMBER ? (Dist - LegCumulative[Seg - 1]) / SegLen : 1.f;
	OutLocation = FMath::Lerp(A, B, FMath::Clamp(Alpha, 0.f, 1.f));
	OutDirection = (B - A).GetSafeNormal2D();
	return true;
}

void ADLAmbientAgent::ServerThink(double Now)
{
	if (Now < NextThinkTime)
	{
		return;
	}
	UDLWorldSpawnSubsystem* Sub = SpawnSubsystem.Get();
	if (!Sub)
	{
		NextThinkTime = Now + 5.0;
		return;
	}
	TArray<FVector> Path;
	if (!Sub->RequestWanderPath(GetActorLocation(), Home, Radius_cm, bWater, Path))
	{
		NextThinkTime = Now + FMath::FRandRange(0.3f, 1.0f);   // budget used up this frame, or no point found
		return;
	}
	if (Path.Num() > DLAmbientAgentPrivate::WorldSpawnMaxLegPoints)
	{
		Path.SetNum(DLAmbientAgentPrivate::WorldSpawnMaxLegPoints);
	}
	Move.Points.Reset(Path.Num());
	for (const FVector& P : Path) { Move.Points.Add(FVector_NetQuantize10(P)); }
	Move.StartTime = Now;
	Move.Speed = WalkSpeed_cms * FMath::FRandRange(0.85f, 1.15f);
	CacheLegLengths();
	ForceNetUpdate();

	const UDLWorldSpawnSettings* S = UDLWorldSpawnSettings::Get();
	const double WalkTime = Move.Speed > 0.f && LegCumulative.Num() > 0 ? double(LegCumulative.Last() / Move.Speed) : 0.0;
	NextThinkTime = Now + WalkTime + FMath::FRandRange(S->AgentIdleMin_s, FMath::Max(S->AgentIdleMin_s, S->AgentIdleMax_s));
}

void ADLAmbientAgent::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const double Now = NetNow();
	if (HasAuthority())
	{
		ServerThink(Now);
	}
	if (Move.Points.Num() == 0)
	{
		TickIdleVariety();
		return;
	}
	FVector Loc, Dir;
	const bool bMoving = EvaluateMove(Now, Loc, Dir);
	if (!bMoving && !bWalking)
	{
		TickIdleVariety();   // standing: only the local graze/look clips
		return;
	}
	if (!Dir.IsNearlyZero())
	{
		TargetYaw = float(Dir.Rotation().Yaw);
	}
	const float Yaw = FMath::FixedTurn(float(GetActorRotation().Yaw), TargetYaw, DLAmbientAgentPrivate::WorldSpawnTurnRate_degs * DeltaSeconds);
	SetActorLocationAndRotation(Loc, FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	SetWalking(bMoving, Dir);
}

void ADLAmbientAgent::SetWalking(bool bInWalking, const FVector& Direction)
{
	// Anim Blueprints read GetOwningActor()->GetVelocity(), which is the root component's velocity for a plain actor.
	Root->ComponentVelocity = bInWalking ? Direction * Move.Speed : FVector::ZeroVector;
	if (bInWalking == bWalking)
	{
		return;
	}
	bWalking = bInWalking;
	bInIdleVariant = false;
	if (!bWalking)
	{
		// Do not graze the moment the walk ends.
		NextIdleVariantTime = GetWorld()->GetTimeSeconds() + IdleVariantEvery_s * FMath::FRandRange(0.4f, 1.0f);
	}
	PlayStateClip();
}

UAnimSequenceBase* ADLAmbientAgent::GetMoveClip() const
{
	if (bWater && SwimClip) { return SwimClip.Get(); }
	return WalkClip ? WalkClip.Get() : IdleClip.Get();
}

void ADLAmbientAgent::PlayStateClip()
{
	if (bUsesAnimClass || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const bool bFloat = !bWalking && bWater && SwimClip;   // still in water: slow paddle, never stand on the surface
	UAnimSequenceBase* Clip = (bWalking || bFloat) ? GetMoveClip() : IdleClip.Get();
	if (!Clip)
	{
		return;
	}
	Mesh->PlayAnimation(Clip, true);
	float Rate = bFloat ? 0.5f : 1.f;
	if (bWalking && Clip == WalkClip && WalkAnimSpeed_cms > 0.f && Move.Speed > 0.f)
	{
		Rate = FMath::Clamp(Move.Speed / WalkAnimSpeed_cms, 0.6f, 1.6f);   // feet match the slide speed
	}
	Mesh->SetPlayRate(Rate);
}

void ADLAmbientAgent::TickIdleVariety()
{
	if (bUsesAnimClass || bWalking || (bWater && SwimClip) || IdleVariantClips.Num() == 0 || !IdleClip || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (!Mesh->WasRecentlyRendered(0.5f))
	{
		return;   // nobody looks: keep the cheap loop
	}
	const double T = GetWorld()->GetTimeSeconds();
	if (bInIdleVariant)
	{
		if (T >= IdleVariantEndTime)
		{
			bInIdleVariant = false;
			NextIdleVariantTime = T + IdleVariantEvery_s * FMath::FRandRange(0.6f, 1.4f);
			Mesh->PlayAnimation(IdleClip, true);
			Mesh->SetPlayRate(1.f);
		}
		return;
	}
	if (T < NextIdleVariantTime)
	{
		return;
	}
	UAnimSequenceBase* Variant = IdleVariantClips[FMath::RandRange(0, IdleVariantClips.Num() - 1)];
	if (!Variant || Variant->GetPlayLength() <= KINDA_SMALL_NUMBER)
	{
		NextIdleVariantTime = T + IdleVariantEvery_s;
		return;
	}
	bInIdleVariant = true;
	IdleVariantEndTime = T + Variant->GetPlayLength();
	Mesh->PlayAnimation(Variant, false);
	Mesh->SetPlayRate(1.f);
}

void ADLAmbientAgent::OnRep_Move()
{
	CacheLegLengths();
}

void ADLAmbientAgent::OnRep_Townsfolk()
{
	if (HasActorBegunPlay())
	{
		StartBodyLoad();
	}
}

void ADLAmbientAgent::OnRep_Body()
{
	if (HasActorBegunPlay())
	{
		StartBodyLoad();
	}
}

void ADLAmbientAgent::StartBodyLoad()
{
	if (bBodyRequested || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (Townsfolk.IsValid())
	{
		// Creator look + random gear, driven by UDLTownsfolkAnimInstance from Root->ComponentVelocity (see SetWalking).
		UDLTownsfolkSubsystem* TF = UDLTownsfolkSubsystem::Get(this);
		if (TF && TF->Enqueue(this, Mesh, Townsfolk, /*bCrowd*/ true))
		{
			bBodyRequested = true;
			bUsesAnimClass = true;
			return;
		}
	}
	if (Body.IsNull())
	{
		return;
	}
	TArray<FSoftObjectPath> Paths;
	FDLWorldSpawnBodyLook::ForMesh(Body.ToSoftObjectPath()).GatherPaths(Paths);
	if (Paths.Num() == 0)
	{
		return;
	}
	bBodyRequested = true;
	BodyHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths, FStreamableDelegate::CreateUObject(this, &ADLAmbientAgent::OnBodyLoaded));
}

void ADLAmbientAgent::OnBodyLoaded()
{
	UAnimSequenceBase* Idle = nullptr;
	UAnimSequenceBase* Walk = nullptr;
	if (!FDLWorldSpawnBodyLook::ForMesh(Body.ToSoftObjectPath()).Apply(Mesh, Idle, Walk))
	{
		return;
	}
	const FDLWorldSpawnBodyLook Look = FDLWorldSpawnBodyLook::ForMesh(Body.ToSoftObjectPath());
	IdleClip = Idle;
	WalkClip = Walk;
	bUsesAnimClass = (Idle == nullptr && Walk == nullptr);
	if (bUsesAnimClass)
	{
		return;
	}
	TArray<UAnimSequenceBase*> Variants;
	UAnimSequenceBase* Swim = nullptr;
	Look.ResolveExtras(Mesh, Variants, Swim);
	IdleVariantClips.Reset(Variants.Num());
	for (UAnimSequenceBase* V : Variants) { IdleVariantClips.Add(V); }
	SwimClip = Swim;
	IdleVariantEvery_s = FMath::Max(2.f, Look.IdleVariantEvery_s);
	WalkAnimSpeed_cms = Look.WalkAnimSpeed_cms;
	// Spread the first graze so a herd does not dip its heads in lockstep.
	NextIdleVariantTime = GetWorld()->GetTimeSeconds() + IdleVariantEvery_s * FMath::FRandRange(0.2f, 1.2f);
	if (bWalking || (bWater && SwimClip))
	{
		PlayStateClip();   // Apply started the idle loop; a walking or floating agent needs its move clip
	}
	else if (IdleClip)
	{
		// Random start frame: a herd's idle loops (tail swish) are not in sync.
		Mesh->SetPosition(FMath::FRandRange(0.f, IdleClip->GetPlayLength()), false);
	}
}
