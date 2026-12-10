#include "Traversal/DLTraversalWorld.h"

#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLTraversalTypes.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "Components/BillboardComponent.h"
#include "Components/BrushComponent.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Engine/DataTable.h"
#include "NiagaraComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

// ============================================================================ Updraft

ADLUpdraftActor::ADLUpdraftActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;           // 20 actors, one bool: cheap, and gliders see them from far away
	SetNetUpdateFrequency(1.f);
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	ColumnFX = CreateDefaultSubobject<UNiagaraComponent>(TEXT("ColumnFX"));
	ColumnFX->SetupAttachment(Root);
	ColumnFX->bAutoActivate = true;
}

void ADLUpdraftActor::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ADLUpdraftActor, bActive);
}

void ADLUpdraftActor::BeginPlay()
{
	Super::BeginPlay();
	if (UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this)) Sub->Register(this);
	OnRep_Active();
}

void ADLUpdraftActor::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this)) Sub->Unregister(this);
	Super::EndPlay(Reason);
}

void ADLUpdraftActor::SetActive(bool bNewActive)
{
	if (bActive == bNewActive) return;
	bActive = bNewActive;
	OnRep_Active();
}

void ADLUpdraftActor::OnRep_Active()
{
	if (ColumnFX && GetNetMode() != NM_DedicatedServer)
	{
		if (bActive) ColumnFX->Activate(); else ColumnFX->Deactivate();
	}
	OnActiveChanged(bActive);
}

// ============================================================================ Launch spot

ADLGliderLaunchSpot::ADLGliderLaunchSpot()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
#if WITH_EDITORONLY_DATA
	Sprite = CreateEditorOnlyDefaultSubobject<UBillboardComponent>(TEXT("Sprite"));
	if (Sprite) Sprite->SetupAttachment(RootComponent);
#endif
}

void ADLGliderLaunchSpot::BeginPlay()
{
	Super::BeginPlay();
	if (UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this)) Sub->Register(this);
}

void ADLGliderLaunchSpot::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this)) Sub->Unregister(this);
	Super::EndPlay(Reason);
}

// ============================================================================ Rules volume

ADLTraversalRulesVolume::ADLTraversalRulesVolume()
{
	bReplicates = false;
	if (UBrushComponent* B = GetBrushComponent())
	{
		B->SetCollisionEnabled(ECollisionEnabled::NoCollision); // queried by point, never collides
		// EncompassesPoint asks the brush body: without a physics state there is none and every point is "outside"
		// (same setup as APostProcessVolume).
		B->bAlwaysCreatePhysicsState = true;
	}
}

void ADLTraversalRulesVolume::BeginPlay()
{
	Super::BeginPlay();
	if (UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this)) Sub->Register(this);
}

void ADLTraversalRulesVolume::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UDLTraversalSubsystem* Sub = UDLTraversalSubsystem::Get(this)) Sub->Unregister(this);
	Super::EndPlay(Reason);
}

// ============================================================================ Subsystem

UDLTraversalSubsystem* UDLTraversalSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLTraversalSubsystem>() : nullptr;
}

void UDLTraversalSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// R5: dungeon / raid maps (no game mode of their own yet): map-wide no glide / no mount from the map name keywords
	// in Project Settings > DeathlessLands Traversal > Map Rules, or the AWorldSettings actor tags DL.NoGlide / DL.NoMount.
	// Runs on every machine so client-side checks agree with the server.
	{
		const UDLTraversalSettings* MapRulesSettings = UDLTraversalSettings::Get();
		const FString MapRulesName = UWorld::RemovePIEPrefix(InWorld.GetMapName());
		auto MapRulesMatch = [&MapRulesName](const TArray<FString>& Keywords)
		{
			for (const FString& K : Keywords)
			{
				if (!K.IsEmpty() && MapRulesName.Contains(K, ESearchCase::IgnoreCase)) return true;
			}
			return false;
		};
		const AWorldSettings* MapRulesWS = InWorld.GetWorldSettings();
		const bool bMapNoGlide = MapRulesMatch(MapRulesSettings->NoGlideMapKeywords) || (MapRulesWS && MapRulesWS->ActorHasTag(TEXT("DL.NoGlide")));
		const bool bMapNoMount = MapRulesMatch(MapRulesSettings->NoMountMapKeywords) || (MapRulesWS && MapRulesWS->ActorHasTag(TEXT("DL.NoMount")));
		if (bMapNoGlide || bMapNoMount)
		{
			SetMapRules(!bMapNoGlide, !bMapNoMount);
			UE_LOG(LogDLTraversal, Log, TEXT("Map %s: glide %s, mount %s (map rules)."), *MapRulesName, bMapNoGlide ? TEXT("off") : TEXT("on"), bMapNoMount ? TEXT("off") : TEXT("on"));
		}
	}
	if (InWorld.GetNetMode() != NM_Client)
	{
		const float Period = FMath::Max(1.f, UDLTraversalSettings::Get()->UpdraftScheduleRefreshSeconds);
		InWorld.GetTimerManager().SetTimer(ScheduleTimer, FTimerDelegate::CreateUObject(this, &UDLTraversalSubsystem::RefreshSchedules), Period, true, 0.5f);
	}
}

void UDLTraversalSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ScheduleTimer);
	}
	Updrafts.Reset();
	LaunchSpots.Reset();
	RuleVolumes.Reset();
	Super::Deinitialize();
}

void UDLTraversalSubsystem::SetMapRules(bool bAllowGlide, bool bAllowMount)
{
	bMapAllowsGlide = bAllowGlide;
	bMapAllowsMount = bAllowMount;
}

FDLTraversalRulesAt UDLTraversalSubsystem::GetRulesAt(const FVector& Location) const
{
	FDLTraversalRulesAt R;
	R.bNoGlide = !bMapAllowsGlide;
	R.bNoMount = !bMapAllowsMount;
	for (const TWeakObjectPtr<ADLTraversalRulesVolume>& W : RuleVolumes)
	{
		const ADLTraversalRulesVolume* V = W.Get();
		if (!V || !(V->bNoGlide || V->bNoMount || V->bSoftLanding || V->bStowPets)) continue;
		if (!V->GetComponentsBoundingBox(true).ExpandBy(10.f).IsInside(Location)) continue; // cheap reject first
		if (V->EncompassesPoint(Location))
		{
			R.bNoGlide |= V->bNoGlide;
			R.bNoMount |= V->bNoMount;
			R.bStowPets |= V->bStowPets;
			R.bSoftLanding |= V->bSoftLanding;
		}
	}
	return R;
}

float UDLTraversalSubsystem::GetUpdraftLift(const FVector& Location, float& OutTopZ) const
{
	const UDataTable* T = UDLTraversalSettings::Get()->GliderFlightTable.Get();
	const FDLGliderFlightRow* F = T ? T->FindRow<FDLGliderFlightRow>(UDLTraversalSettings::Get()->GliderFlightRow, TEXT("Updraft"), false) : nullptr;
	const float BaseLift = (F ? F->UpdraftLift_mps : 5.f) * 100.f;

	float Best = 0.f;
	for (const TWeakObjectPtr<ADLUpdraftActor>& W : Updrafts)
	{
		const ADLUpdraftActor* U = W.Get();
		if (!U || !U->IsActive()) continue;
		const FVector C = U->GetActorLocation();
		const float R = U->Radius_m * 100.f;
		if (FVector::DistSquared2D(C, Location) > R * R) continue;
		const float Top = U->GetTopZ();
		if (Location.Z >= Top || Location.Z < C.Z - 2000.f) continue;
		// Full lift until the last 10 m below the top, then fades to 0 (you hover near the top).
		const float Fade = FMath::Clamp((Top - Location.Z) / 1000.f, 0.f, 1.f);
		const float Lift = BaseLift * U->LiftMult * Fade;
		if (Lift > Best)
		{
			Best = Lift;
			OutTopZ = Top;
		}
	}
	return Best;
}

FName UDLTraversalSubsystem::FindLaunchSpot(const FVector& Location) const
{
	for (const TWeakObjectPtr<ADLGliderLaunchSpot>& W : LaunchSpots)
	{
		const ADLGliderLaunchSpot* S = W.Get();
		if (!S) continue;
		const float R = S->Radius_m * 100.f;
		// Launch spots sit on tops: count it when you open within the radius and no more than 15 m below the top.
		if (FVector::DistSquared2D(S->GetActorLocation(), Location) <= R * R && Location.Z > S->GetActorLocation().Z - 1500.f)
		{
			return S->LaunchSpotId;
		}
	}
	return NAME_None;
}

bool UDLTraversalSubsystem::EvaluateSchedule(const ADLUpdraftActor& A) const
{
	const FString Sched = A.Schedule.ToString();
	if (Sched.IsEmpty() || Sched.Equals(TEXT("Always"), ESearchCase::IgnoreCase)) return true;

	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
	if (!Env) return true;

	if (Sched.Equals(TEXT("Day"), ESearchCase::IgnoreCase)) return !Env->IsNight();
	if (Sched.Equals(TEXT("Night"), ESearchCase::IgnoreCase)) return Env->IsNight();

	const FName Region = A.Region.IsNone() ? Env->GetRegionAt(A.GetActorLocation()) : A.Region;
	if (Sched.Equals(TEXT("Storm"), ESearchCase::IgnoreCase))
	{
		const UDataTable* T = UDLTraversalSettings::Get()->GliderFlightTable.LoadSynchronous();
		const FDLGliderFlightRow* F = T ? T->FindRow<FDLGliderFlightRow>(UDLTraversalSettings::Get()->GliderFlightRow, TEXT("Sched"), false) : nullptr;
		return FDLTraversalUtil::ListContains(F ? F->StormWeathers : FString(TEXT("W_Thunderstorm|W_SeaStorm")), Env->GetWeatherInRegion(Region));
	}
	if (Sched.StartsWith(TEXT("Wind>")))
	{
		const float Threshold = FCString::Atof(*Sched.RightChop(5));
		return Env->GetRegionVisual(Region).Wind > Threshold;
	}
	return true;
}

void UDLTraversalSubsystem::RefreshSchedules()
{
	for (const TWeakObjectPtr<ADLUpdraftActor>& W : Updrafts)
	{
		if (ADLUpdraftActor* U = W.Get())
		{
			U->SetActive(EvaluateSchedule(*U));
		}
	}
}
