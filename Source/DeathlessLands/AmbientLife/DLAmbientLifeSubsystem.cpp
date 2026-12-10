#include "AmbientLife/DLAmbientLifeSubsystem.h"
#include "AmbientLife/DLAmbientLifeSettings.h"
#include "AmbientLife/DLAmbientBird.h"
#include "AmbientLife/DLBirdFlock.h"

#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "World/DLWorldSubsystem.h"
#include "WorldSpawn/DLWorldSpawnSettings.h"
#include "WorldSpawn/DLWorldSpawnTypes.h"

#include "Animation/AnimSequenceBase.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DecalComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/OverlapResult.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "Scalability.h"
#include "WaterBodyActor.h"

namespace DLAmbientLifePrivate
{
	static TAutoConsoleVariable<int32> CVarEnabled(TEXT("dl.Ambient.Enabled"), 1,
		TEXT("Ambient life (birds, critters, puddles): 1 on, 0 off (clears everything)."), ECVF_Default);
	static TAutoConsoleVariable<float> CVarScale(TEXT("dl.Ambient.Scale"), 1.f,
		TEXT("Extra multiplier on every ambient life row's count (testing)."), ECVF_Default);

	static FAutoConsoleCommandWithWorld CmdStats(TEXT("dl.Ambient.Stats"), TEXT("Prints ambient life counts for this machine."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (const UDLAmbientLifeSubsystem* S = World ? World->GetSubsystem<UDLAmbientLifeSubsystem>() : nullptr)
			{
				UE_LOG(LogDLAmbientLife, Display, TEXT("%s"), *S->GetStatsLine());
			}
		}));

	const TCHAR* SeasonNames[] = { TEXT("spring"), TEXT("summer"), TEXT("fall"), TEXT("winter") };

	bool ListHas(const FString& List, const FString& Value)
	{
		TArray<FString> Parts;
		List.ParseIntoArray(Parts, TEXT(";"), true);
		for (FString& P : Parts)
		{
			P.TrimStartAndEndInline();
			if (P == TEXT("*") || P.Equals(Value, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	bool SeasonOk(const FString& List, int32 Season)
	{
		const FString Trimmed = List.TrimStartAndEnd();
		if (Trimmed.IsEmpty() || Trimmed == TEXT("*"))
		{
			return true;
		}
		const FString Name = SeasonNames[FMath::Clamp(Season, 0, 3)];
		return ListHas(Trimmed, Name) || (Season == 2 && ListHas(Trimmed, TEXT("autumn")));
	}
}

UDLAmbientLifeSubsystem* UDLAmbientLifeSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLAmbientLifeSubsystem>() : nullptr;
}

bool UDLAmbientLifeSubsystem::TakesWorldSpawnRow(const FDLWorldSpawnRow& Row)
{
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	if (!S->bEnabled || !S->bTakeOverSpawnRows)
	{
		return false;
	}
	const FDLAmbientSpawnKeyword* K = S->MatchSpawnText(Row.Label.ToLower());
	return K && !K->Species.IsNone();
}

bool UDLAmbientLifeSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World || !World->IsGameWorld() || IsRunningDedicatedServer() || !UDLAmbientLifeSettings::Get()->bEnabled)
	{
		return false;
	}
	return Super::ShouldCreateSubsystem(Outer);
}

void UDLAmbientLifeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Rng.Initialize(static_cast<int32>(FPlatformTime::Cycles()));
}

void UDLAmbientLifeSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Holder = InWorld.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P);
	if (Holder)
	{
		USceneComponent* Root = NewObject<USceneComponent>(Holder, TEXT("Root"), RF_Transient);
		Holder->SetRootComponent(Root);
		Root->RegisterComponent();
#if WITH_EDITOR
		Holder->SetActorLabel(TEXT("DL_AmbientLife"));
#endif
	}
	StartLoading();
	bReady = true;
}

void UDLAmbientLifeSubsystem::Deinitialize()
{
	bReady = false;
	for (TObjectPtr<ADLBirdFlock>& F : Flocks)
	{
		if (F) { F->Destroy(); }
	}
	for (TObjectPtr<ADLAmbientBird>& B : BirdPool)
	{
		if (B) { B->Destroy(); }
	}
	for (FSwarm& S : SwarmList)
	{
		if (UFXSystemComponent* C = S.Comp.Get()) { C->DestroyComponent(); }
	}
	for (FPuddle& P : Puddles)
	{
		if (UDecalComponent* D = P.Decal.Get()) { D->DestroyComponent(); }
	}
	if (Holder) { Holder->Destroy(); }
	Flocks.Empty();
	BirdPool.Empty();
	SwarmList.Empty();
	Puddles.Empty();
	Perched.Empty();
	Anchors.Empty();
	if (CoreHandle.IsValid()) { CoreHandle->ReleaseHandle(); CoreHandle.Reset(); }
	for (TSharedPtr<FStreamableHandle>& H : SwarmHandles)
	{
		if (H.IsValid()) { H->ReleaseHandle(); }
	}
	SwarmHandles.Empty();
	SwarmAssets.Empty();
	SpeciesMeshes.Empty();
	SpeciesMaterials.Empty();
	PuddleMaterials.Empty();
	Clips = FDLBirdClips();
	DefaultBirdMesh = nullptr;
	Table = nullptr;
	Holder = nullptr;
	Super::Deinitialize();
}

TStatId UDLAmbientLifeSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLAmbientLifeSubsystem, STATGROUP_Tickables);
}

double UDLAmbientLifeSubsystem::Now() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetTimeSeconds() : 0.0;
}

int32 UDLAmbientLifeSubsystem::Quality() const
{
	return FMath::Clamp(Scalability::GetQualityLevels().EffectsQuality, 0, 3);
}

// ---------------------------------------------------------------------------------------------------------------
// Assets
// ---------------------------------------------------------------------------------------------------------------

void UDLAmbientLifeSubsystem::StartLoading()
{
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	TArray<FSoftObjectPath> Paths;
	auto Add = [&Paths](const FSoftObjectPath& P) { if (P.IsValid()) { Paths.AddUnique(P); } };
	Add(S->AmbientLifeTable.ToSoftObjectPath());
	Add(S->BirdMesh.ToSoftObjectPath());
	Add(S->FlyClip.ToSoftObjectPath());
	Add(S->GlideClip.ToSoftObjectPath());
	Add(S->TakeOffClip.ToSoftObjectPath());
	Add(S->LandingClip.ToSoftObjectPath());
	Add(S->HopClip.ToSoftObjectPath());
	for (const TSoftObjectPtr<UAnimSequenceBase>& C : S->IdleClips) { Add(C.ToSoftObjectPath()); }
	for (const FDLBirdSpecies& Sp : S->Species)
	{
		Add(Sp.Mesh.ToSoftObjectPath());
		Add(Sp.Material.ToSoftObjectPath());
	}
	for (const TSoftObjectPtr<UMaterialInterface>& M : S->PuddleMaterials) { Add(M.ToSoftObjectPath()); }
	Add(UDLWorldSpawnSettings::Get()->WorldSpawnsTable.ToSoftObjectPath());

	CoreHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths,
		FStreamableDelegate::CreateUObject(this, &UDLAmbientLifeSubsystem::OnCoreAssetsLoaded), FStreamableManager::AsyncLoadHighPriority - 10);
	if (!CoreHandle.IsValid())
	{
		OnCoreAssetsLoaded();
	}
}

void UDLAmbientLifeSubsystem::OnCoreAssetsLoaded()
{
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	Table = S->AmbientLifeTable.Get();
	DefaultBirdMesh = S->BirdMesh.Get();
	Clips.Fly = S->FlyClip.Get();
	Clips.Glide = S->GlideClip.Get();
	Clips.TakeOff = S->TakeOffClip.Get();
	Clips.Landing = S->LandingClip.Get();
	Clips.Hop = S->HopClip.Get();
	Clips.Idles.Reset();
	for (const TSoftObjectPtr<UAnimSequenceBase>& C : S->IdleClips)
	{
		if (UAnimSequenceBase* A = C.Get()) { Clips.Idles.Add(A); }
	}
	for (const FDLBirdSpecies& Sp : S->Species)
	{
		if (USkeletalMesh* M = Sp.Mesh.Get()) { SpeciesMeshes.Add(Sp.Name, M); }
		if (UMaterialInterface* Mat = Sp.Material.Get()) { SpeciesMaterials.Add(Sp.Name, Mat); }
	}
	for (const TSoftObjectPtr<UMaterialInterface>& M : S->PuddleMaterials)
	{
		if (UMaterialInterface* Mat = M.Get()) { PuddleMaterials.Add(Mat); }
	}
	bAssetsReady = true;
	UE_LOG(LogDLAmbientLife, Log, TEXT("Ambient life ready: table %s (%d rows), bird mesh %s, clips %s, %d tinted species, %d puddle looks."),
		Table ? *Table->GetName() : TEXT("MISSING"), Table ? Table->GetRowMap().Num() : 0,
		DefaultBirdMesh ? *DefaultBirdMesh->GetName() : TEXT("MISSING"), Clips.IsUsable() ? TEXT("ok") : TEXT("MISSING"),
		SpeciesMaterials.Num(), PuddleMaterials.Num());
	GatherSpawnAnchors();
}

UFXSystemAsset* UDLAmbientLifeSubsystem::EffectFor(FName SwarmName)
{
	if (const TObjectPtr<UFXSystemAsset>* Found = SwarmAssets.Find(SwarmName))
	{
		return Found->Get();
	}
	const FDLAmbientSwarm* Def = UDLAmbientLifeSettings::Get()->FindSwarm(SwarmName);
	if (!Def || Def->Effect.IsNull() || SwarmLoading.Contains(SwarmName))
	{
		return nullptr;
	}
	if (UFXSystemAsset* Loaded = Def->Effect.Get())
	{
		SwarmAssets.Add(SwarmName, Loaded);
		return Loaded;
	}
	SwarmLoading.Add(SwarmName);
	TWeakObjectPtr<UDLAmbientLifeSubsystem> Self(this);
	const TSoftObjectPtr<UFXSystemAsset> Soft = Def->Effect;
	SwarmHandles.Add(UAssetManager::GetStreamableManager().RequestAsyncLoad(Soft.ToSoftObjectPath(),
		FStreamableDelegate::CreateLambda([Self, SwarmName, Soft]()
		{
			if (UDLAmbientLifeSubsystem* Sub = Self.Get())
			{
				Sub->SwarmLoading.Remove(SwarmName);
				if (UFXSystemAsset* A = Soft.Get())
				{
					Sub->SwarmAssets.Add(SwarmName, A);
				}
				else
				{
					UE_LOG(LogDLAmbientLife, Warning, TEXT("Ambient life: swarm %s effect %s is missing."), *SwarmName.ToString(), *Soft.ToString());
					Sub->SwarmAssets.Add(SwarmName, nullptr);   // do not retry every pass
				}
			}
		})));
	return nullptr;
}

USkeletalMesh* UDLAmbientLifeSubsystem::MeshFor(const FDLBirdSpecies& Species) const
{
	if (const TObjectPtr<USkeletalMesh>* M = SpeciesMeshes.Find(Species.Name))
	{
		return M->Get();
	}
	return DefaultBirdMesh;
}

UMaterialInterface* UDLAmbientLifeSubsystem::MaterialFor(const FDLBirdSpecies& Species) const
{
	const TObjectPtr<UMaterialInterface>* M = SpeciesMaterials.Find(Species.Name);
	return M ? M->Get() : nullptr;
}

// ---------------------------------------------------------------------------------------------------------------
// World spawn rows handed over by the spawner
// ---------------------------------------------------------------------------------------------------------------

void UDLAmbientLifeSubsystem::GatherSpawnAnchors()
{
	UWorld* World = GetWorld();
	const UDLWorldSpawnSettings* WS = UDLWorldSpawnSettings::Get();
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	const UDataTable* SpawnTable = WS->WorldSpawnsTable.Get();
	if (!World || !SpawnTable || !S->bTakeOverSpawnRows)
	{
		return;
	}
	TSet<FName> Known;
	for (const FSpawnAnchor& A : Anchors) { Known.Add(A.Key); }

	int32 Added = 0;
	for (TActorIterator<ATargetPoint> It(World); It; ++It)
	{
		EDLWorldSpawnKind Kind = EDLWorldSpawnKind::Unknown;
		FName Id, Region;
		if (!It->ActorHasTag(WS->SpawnPointTag) || !FDLWorldSpawnParse::ParsePointTags(It->Tags, WS->SpawnPointTag, Kind, Id, Region))
		{
			continue;
		}
		if (Kind != EDLWorldSpawnKind::Wildlife && Kind != EDLWorldSpawnKind::Crowd && Kind != EDLWorldSpawnKind::Unknown)
		{
			continue;
		}
		// Same lookup as the spawner: plain name first, then "<Name>__<Region>".
		const FDLWorldSpawnRow* Row = SpawnTable->FindRow<FDLWorldSpawnRow>(FDLWorldSpawnParse::MakeRowKey(Id.ToString(), FString(), false), TEXT("AmbientLife"), false);
		if (!Row || (!Region.IsNone() && !Row->Region.IsNone() && Row->Region != Region))
		{
			if (const FDLWorldSpawnRow* Keyed = SpawnTable->FindRow<FDLWorldSpawnRow>(FDLWorldSpawnParse::MakeRowKey(Id.ToString(), Region.ToString(), true), TEXT("AmbientLife"), false))
			{
				Row = Keyed;
			}
		}
		if (!Row)
		{
			continue;
		}
		const EDLWorldSpawnKind RowKind = FDLWorldSpawnParse::ParseKind(Row->Kind.ToString());
		if (RowKind != EDLWorldSpawnKind::Wildlife && RowKind != EDLWorldSpawnKind::Crowd)
		{
			continue;
		}
		const FDLAmbientSpawnKeyword* K = S->MatchSpawnText(Row->Label.ToLower());
		if (!K || K->Species.IsNone())
		{
			continue;
		}
		const FName Key(*FString::Printf(TEXT("SP:%s@%s"), *Id.ToString(), *Region.ToString()));
		if (Known.Contains(Key))
		{
			continue;
		}
		FSpawnAnchor A;
		A.Key = Key;
		A.Location = It->GetActorLocation();
		A.Radius_cm = FMath::Clamp(Row->Radius_m > 0.f ? Row->Radius_m : 20.f, 5.f, 150.f) * 100.f;
		A.Kind = K->Kind;
		A.Species = K->Species;
		A.Time = K->Time;
		A.bInWater = Row->On == FName(TEXT("water"));
		Anchors.Add(A);
		Known.Add(Key);
		++Added;
	}
	if (Added > 0)
	{
		UE_LOG(LogDLAmbientLife, Log, TEXT("Ambient life: %d world spawn rows taken over (%d total)."), Added, Anchors.Num());
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Environment and rules
// ---------------------------------------------------------------------------------------------------------------

UDLAmbientLifeSubsystem::FEnvNow UDLAmbientLifeSubsystem::SampleEnv(const FVector& View) const
{
	FEnvNow E;
	if (const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this))
	{
		E.Region = Env->GetRegionAt(View);
		E.Weather = Env->GetWeatherInRegion(E.Region);
		E.Season = static_cast<int32>(Env->GetSeason());
		E.Hour = Env->GetTimeOfDayHours();
		E.bNight = Env->IsNight();
	}
	// Dusk: the light around sunrise and sunset.
	E.bDusk = (E.Hour >= 5.f && E.Hour < 7.5f) || (E.Hour >= 18.f && E.Hour < 21.f);
	return E;
}

bool UDLAmbientLifeSubsystem::IsTimeOk(EDLAmbientTime Time, const FEnvNow& E) const
{
	switch (Time)
	{
	case EDLAmbientTime::Day:          return !E.bNight && !E.bDusk;
	case EDLAmbientTime::Night:        return E.bNight && !E.bDusk;
	case EDLAmbientTime::Dusk:         return E.bDusk;
	case EDLAmbientTime::DayAndDusk:   return !E.bNight || E.bDusk;
	case EDLAmbientTime::NightAndDusk: return E.bNight || E.bDusk;
	default:                           return true;
	}
}

bool UDLAmbientLifeSubsystem::IsRowActive(const FDLAmbientLifeRow& Row, const FEnvNow& E) const
{
	using namespace DLAmbientLifePrivate;
	const FString Regions = Row.Regions.TrimStartAndEnd();
	if (!Regions.IsEmpty() && Regions != TEXT("*") && !ListHas(Regions, E.Region.ToString()))
	{
		return false;
	}
	if (!IsTimeOk(Row.Time, E) || !SeasonOk(Row.Seasons, E.Season))
	{
		return false;
	}
	const FString W = E.Weather.ToString();
	if (!Row.OnlyWeathers.TrimStartAndEnd().IsEmpty() && !ListHas(Row.OnlyWeathers, W))
	{
		return false;
	}
	if (!Row.NotWeathers.TrimStartAndEnd().IsEmpty() && !E.Weather.IsNone() && ListHas(Row.NotWeathers, W))
	{
		return false;
	}
	return true;
}

void UDLAmbientLifeSubsystem::BuildRules(const FVector& View, const FEnvNow& E, TArray<FActiveRule>& Out) const
{
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	const float Scale = UDLAmbientLifeSettings::ForQuality(S->QualityScale, Quality(), 1.f) * FMath::Max(0.f, DLAmbientLifePrivate::CVarScale.GetValueOnGameThread());
	if (Table)
	{
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			const FDLAmbientLifeRow& Row = *reinterpret_cast<const FDLAmbientLifeRow*>(Pair.Value);
			if (Row.Active <= 0 || !IsRowActive(Row, E))
			{
				continue;
			}
			FActiveRule R;
			R.Key = Pair.Key;
			R.Kind = Row.Kind;
			R.Species = Row.Species;
			R.Habitat = Row.Habitat;
			R.Target = FMath::RoundToInt(Row.Active * Scale);
			if (R.Target <= 0)
			{
				continue;
			}
			R.GroupMin = FMath::Max(1, Row.GroupMin);
			R.GroupMax = FMath::Max(R.GroupMin, Row.GroupMax);
			R.HeightMin_cm = Row.HeightMin_m * 100.f;
			R.HeightMax_cm = FMath::Max(Row.HeightMin_m, Row.HeightMax_m) * 100.f;
			R.RingMin_cm = Row.RingMin_m * 100.f;
			R.RingMax_cm = FMath::Max(Row.RingMin_m + 5.f, Row.RingMax_m) * 100.f;
			Out.Add(R);
		}
	}
	const float WakeSq = FMath::Square(S->SpawnRowWake_m * 100.f);
	const double T = Now();
	for (const FSpawnAnchor& A : Anchors)
	{
		if (A.CooldownUntil > T || FVector::DistSquared2D(A.Location, View) > WakeSq || !IsTimeOk(A.Time, E))
		{
			continue;
		}
		FActiveRule R;
		R.Key = A.Key;
		R.Kind = A.Kind;
		R.Species = A.Species;
		R.Habitat = A.bInWater ? EDLAmbientHabitat::Water : EDLAmbientHabitat::Any;
		R.Target = (A.Kind == EDLAmbientKind::Swarm && A.Radius_cm > 1500.f) ? 2 : 1;
		R.GroupMin = A.Kind == EDLAmbientKind::Flock ? 4 : 3;
		R.GroupMax = A.Kind == EDLAmbientKind::Flock ? 12 : 7;
		R.HeightMin_cm = 2000.f;
		R.HeightMax_cm = 5000.f;
		R.bAnchored = true;
		R.Anchor = A.Location;
		R.AnchorRadius_cm = A.Radius_cm;
		Out.Add(R);
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Placement
// ---------------------------------------------------------------------------------------------------------------

bool UDLAmbientLifeSubsystem::TraceDown(const FVector& At, FVector& OutHit, bool& bOutWater, FVector* OutNormal, bool* bOutLandscape) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(DLAmbientLifeTrace), false);
	if (Holder) { Params.AddIgnoredActor(Holder); }
	FHitResult Hit;
	const FVector Start(At.X, At.Y, At.Z + 30000.f);
	const FVector End(At.X, At.Y, At.Z - 60000.f);
	if (!World->LineTraceSingleByObjectType(Hit, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return false;   // terrain not streamed in
	}
	bOutWater = Hit.GetActor() && Hit.GetActor()->IsA<AWaterBody>();
	OutHit = Hit.ImpactPoint;
	if (OutNormal) { *OutNormal = Hit.ImpactNormal; }
	if (bOutLandscape)
	{
		const UPrimitiveComponent* C = Hit.GetComponent();
		*bOutLandscape = C && C->GetClass()->GetName().Contains(TEXT("Landscape"));
	}
	return true;
}

bool UDLAmbientLifeSubsystem::HabitatOk(EDLAmbientHabitat Habitat, const FVector& Ground, bool bWater, int32& InOutTraces) const
{
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	switch (Habitat)
	{
	case EDLAmbientHabitat::Water:
		return bWater;
	case EDLAmbientHabitat::Shore:
	{
		if (bWater)
		{
			return false;
		}
		const float D = S->ShoreDistance_m * 100.f;
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector Probe = Ground + FRotator(0.f, 90.f * i + 45.f, 0.f).Vector() * D;
			FVector Hit;
			bool bProbeWater = false;
			++InOutTraces;
			if (TraceDown(Probe, Hit, bProbeWater) && bProbeWater)
			{
				return true;
			}
		}
		return false;
	}
	case EDLAmbientHabitat::Forest:
	case EDLAmbientHabitat::Open:
	{
		if (bWater)
		{
			return false;
		}
		// Collidable scatter (trees, rocks, logs) are instanced meshes: one nearby = forest.
		bool bTree = false;
		if (UWorld* World = GetWorld())
		{
			TArray<FOverlapResult> Overlaps;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(DLAmbientLifeForest), false);
			World->OverlapMultiByObjectType(Overlaps, Ground + FVector(0.f, 0.f, 300.f), FQuat::Identity,
				FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(900.f), Params);
			for (const FOverlapResult& O : Overlaps)
			{
				if (O.GetComponent() && O.GetComponent()->IsA<UInstancedStaticMeshComponent>())
				{
					bTree = true;
					break;
				}
			}
		}
		return Habitat == EDLAmbientHabitat::Forest ? bTree : !bTree;
	}
	case EDLAmbientHabitat::Town:
	case EDLAmbientHabitat::Wild:
	{
		const UDLWorldSubsystem* WR = UDLWorldSubsystem::Get(this);
		const bool bTown = WR && WR->FindSafeTownAt(Ground, S->TownMargin_m * 100.f) != nullptr;
		return Habitat == EDLAmbientHabitat::Town ? (bTown && !bWater) : !bTown;
	}
	default:
		return true;
	}
}

bool UDLAmbientLifeSubsystem::FindSpot(const FActiveRule& Rule, const FVector& View, FVector& OutLocation, bool& bOutWater, int32& InOutTraces) const
{
	const int32 MaxTraces = UDLAmbientLifeSettings::Get()->MaxTracesPerThink;
	for (int32 Try = 0; Try < 3 && InOutTraces < MaxTraces; ++Try)
	{
		FVector P;
		if (Rule.bAnchored)
		{
			const float A = Rng.FRandRange(0.f, UE_TWO_PI);
			const float D = FMath::Sqrt(Rng.FRand()) * Rule.AnchorRadius_cm;
			P = Rule.Anchor + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, 0.f);
		}
		else
		{
			const float A = Rng.FRandRange(0.f, UE_TWO_PI);
			const float D = Rng.FRandRange(Rule.RingMin_cm, Rule.RingMax_cm);
			P = View + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, 0.f);
		}
		FVector Ground;
		bool bWater = false;
		++InOutTraces;
		if (!TraceDown(P, Ground, bWater))
		{
			continue;
		}
		if (Rule.bAnchored)
		{
			// The spawn row decided the place; only keep land birds off the water and fish in it.
			const bool bNeedsWater = Rule.Habitat == EDLAmbientHabitat::Water;
			if (Rule.Kind == EDLAmbientKind::Swarm && bNeedsWater != bWater && bNeedsWater)
			{
				continue;
			}
		}
		else if (!HabitatOk(Rule.Habitat, Ground, bWater, InOutTraces))
		{
			continue;
		}
		OutLocation = Ground;
		bOutWater = bWater;
		return true;
	}
	return false;
}

ADLAmbientBird* UDLAmbientLifeSubsystem::TakePooledBird()
{
	for (TObjectPtr<ADLAmbientBird>& B : BirdPool)
	{
		if (B && !B->IsAwake())
		{
			return B;
		}
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADLAmbientBird* Bird = World->SpawnActor<ADLAmbientBird>(ADLAmbientBird::StaticClass(), FTransform::Identity, P);
	if (Bird)
	{
		BirdPool.Add(Bird);
	}
	return Bird;
}

void UDLAmbientLifeSubsystem::SpawnFlock(const FActiveRule& Rule, const FVector& View, const FEnvNow& Env, int32& InOutTraces)
{
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	const FDLBirdSpecies* Species = S->FindSpecies(Rule.Species);
	USkeletalMesh* Mesh = Species ? MeshFor(*Species) : nullptr;
	if (!Species || !Mesh || !Clips.IsUsable())
	{
		return;
	}
	FVector Ground;
	bool bWater = false;
	if (!FindSpot(Rule, View, Ground, bWater, InOutTraces))
	{
		return;
	}
	int32 BirdsNow = 0;
	for (const TObjectPtr<ADLBirdFlock>& F : Flocks) { if (F) { BirdsNow += F->GetBirdCount(); } }
	const int32 BirdCap = UDLAmbientLifeSettings::ForQuality(S->MaxFlockBirds, Quality(), 60);
	const int32 Count = FMath::Min(Rng.RandRange(Rule.GroupMin, Rule.GroupMax), BirdCap - BirdsNow);
	if (Count <= 0)
	{
		return;
	}
	const float Height = Rng.FRandRange(Rule.HeightMin_cm, Rule.HeightMax_cm);
	// Crossing flocks fly across the view, not at the camera.
	FVector ToView = View - Ground;
	ToView.Z = 0.f;
	const FVector Cross = ToView.GetSafeNormal().RotateAngleAxis(Rng.FRandRange(55.f, 125.f) * (Rng.FRand() < 0.5f ? -1.f : 1.f), FVector::UpVector);

	FActorSpawnParameters P;
	P.ObjectFlags |= RF_Transient;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector Center = Ground + FVector(0.f, 0.f, Height);
	ADLBirdFlock* Flock = GetWorld()->SpawnActor<ADLBirdFlock>(ADLBirdFlock::StaticClass(), FTransform(Center), P);
	if (!Flock)
	{
		return;
	}
	Flock->RowKey = Rule.Key;
	Flock->Start(*Species, Mesh, MaterialFor(*Species), Clips, S->BirdMeshYaw, Count, Center, Height, Cross, Rng.RandRange(1, MAX_int32 - 1));
	Flocks.Add(Flock);
}

void UDLAmbientLifeSubsystem::SpawnPerched(const FActiveRule& Rule, const FVector& View, int32& InOutTraces)
{
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	const FDLBirdSpecies* Species = S->FindSpecies(Rule.Species);
	USkeletalMesh* Mesh = Species ? MeshFor(*Species) : nullptr;
	if (!Species || !Mesh || !Clips.IsUsable())
	{
		return;
	}
	FVector Ground;
	bool bWater = false;
	if (!FindSpot(Rule, View, Ground, bWater, InOutTraces))
	{
		return;
	}
	if (bWater && !Species->bFloats)
	{
		return;   // crows do not stand on lakes
	}
	// Never right next to a hero: they would leave at once.
	for (const FVector& H : HeroLocations())
	{
		if (FVector::DistSquared2D(H, Ground) < FMath::Square(Species->FleeDistance_m * 180.f))
		{
			return;
		}
	}
	int32 Awake = 0;
	for (const TObjectPtr<ADLAmbientBird>& B : BirdPool) { if (B && B->IsAwake()) { ++Awake; } }
	const int32 Cap = UDLAmbientLifeSettings::ForQuality(S->MaxPerchedBirds, Quality(), 12);
	const int32 Count = FMath::Min(Rng.RandRange(Rule.GroupMin, Rule.GroupMax), Cap - Awake);
	if (Count <= 0)
	{
		return;
	}
	const bool bShadows = Quality() >= S->PerchedShadowsFromQuality;
	FPerchedGroup G;
	G.Key = Rule.Key;
	G.Center = Ground;
	for (int32 i = 0; i < Count; ++i)
	{
		FVector At = Ground;
		if (i > 0)
		{
			// Spread the group a few metres; re-trace so each stands on the ground (or floats on the water).
			const FVector Probe = Ground + FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f).Vector() * Rng.FRandRange(60.f, 400.f);
			FVector Hit;
			bool bW = false;
			++InOutTraces;
			if (!TraceDown(Probe, Hit, bW) || bW != bWater || FMath::Abs(Hit.Z - Ground.Z) > 150.f)
			{
				continue;
			}
			At = Hit;
		}
		ADLAmbientBird* Bird = TakePooledBird();
		if (!Bird)
		{
			break;
		}
		Bird->Wake(*Species, Mesh, MaterialFor(*Species), Clips, S->BirdMeshYaw, At + FVector(0.f, 0.f, bWater ? 2.f : 0.f),
			Rng.FRandRange(0.f, 360.f), bWater, bShadows, Rng.RandRange(1, MAX_int32 - 1));
		G.Birds.Add(Bird);
	}
	if (G.Birds.Num() > 0)
	{
		Perched.Add(MoveTemp(G));
	}
}

void UDLAmbientLifeSubsystem::SpawnSwarm(const FActiveRule& Rule, const FVector& View, int32& InOutTraces)
{
	const FDLAmbientSwarm* Def = UDLAmbientLifeSettings::Get()->FindSwarm(Rule.Species);
	UFXSystemAsset* Asset = Def ? EffectFor(Rule.Species) : nullptr;
	if (!Asset)
	{
		return;   // still loading (or missing): next pass
	}
	FVector Ground;
	bool bWater = false;
	if (!FindSpot(Rule, View, Ground, bWater, InOutTraces))
	{
		return;
	}
	const FVector At = Ground + FVector(0.f, 0.f, Def->Lift_m * 100.f);
	const FRotator Rot(0.f, Rng.FRandRange(0.f, 360.f), 0.f);
	const FVector Scale(Def->Scale);
	UFXSystemComponent* Comp = nullptr;
	if (UNiagaraSystem* NS = Cast<UNiagaraSystem>(Asset))
	{
		Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), NS, At, Rot, Scale, false, true, ENCPoolMethod::None, true);
	}
	else if (UParticleSystem* PS = Cast<UParticleSystem>(Asset))
	{
		Comp = UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), PS, FTransform(Rot, At, Scale), false, EPSCPoolMethod::None, true);
	}
	if (!Comp)
	{
		return;
	}
	FSwarm Sw;
	Sw.Key = Rule.Key;
	Sw.Comp = Comp;
	Sw.Expires = Now() + Def->Lifetime_s * Rng.FRandRange(0.8f, 1.25f);
	SwarmList.Add(Sw);
}

void UDLAmbientLifeSubsystem::SpawnPuddle(const FActiveRule& Rule, const FVector& View, int32& InOutTraces)
{
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	if (PuddleMaterials.Num() == 0 || !Holder)
	{
		return;
	}
	const float A = Rng.FRandRange(0.f, UE_TWO_PI);
	const float D = Rng.FRandRange(Rule.RingMin_cm, Rule.RingMax_cm);
	FVector Ground, Normal;
	bool bWater = false, bLandscape = false;
	++InOutTraces;
	if (!TraceDown(View + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, 0.f), Ground, bWater, &Normal, &bLandscape))
	{
		return;
	}
	// Flat open terrain only (not roofs, not slopes, not water).
	if (bWater || !bLandscape || Normal.Z < 0.97f)
	{
		return;
	}
	UDecalComponent* Decal = NewObject<UDecalComponent>(Holder, NAME_None, RF_Transient);
	Decal->SetDecalMaterial(PuddleMaterials[Rng.RandRange(0, PuddleMaterials.Num() - 1)]);
	const float Size = Rng.FRandRange(S->PuddleSizeMin_m, S->PuddleSizeMax_m) * 50.f;   // half extents
	Decal->DecalSize = FVector(60.f, Size, Size * Rng.FRandRange(0.6f, 1.f));
	Decal->SetFadeScreenSize(0.004f);
	Decal->RegisterComponent();
	Decal->SetWorldLocationAndRotation(Ground, FRotator(-90.f, Rng.FRandRange(0.f, 360.f), 0.f));
	Decal->SetFadeIn(0.f, S->PuddleFade_s);
	FPuddle P;
	P.Key = Rule.Key;
	P.Decal = Decal;
	Puddles.Add(P);
}

void UDLAmbientLifeSubsystem::RetireSwarm(FSwarm& S, double T)
{
	if (S.DestroyAt > 0.0)
	{
		return;
	}
	if (UFXSystemComponent* C = S.Comp.Get())
	{
		C->Deactivate();   // let the particles in the air finish
	}
	S.DestroyAt = T + 6.0;
}

void UDLAmbientLifeSubsystem::RetirePuddle(FPuddle& P, double T)
{
	if (P.DestroyAt > 0.0)
	{
		return;
	}
	const float Fade = UDLAmbientLifeSettings::Get()->PuddleFade_s;
	if (UDecalComponent* D = P.Decal.Get())
	{
		D->SetFadeOut(0.f, Fade, false);
	}
	P.DestroyAt = T + Fade + 0.5;
}

TArray<FVector> UDLAmbientLifeSubsystem::HeroLocations() const
{
	TArray<FVector> Out;
	const UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	if (GS)
	{
		for (const APlayerState* PS : GS->PlayerArray)
		{
			if (const APawn* P = PS ? PS->GetPawn() : nullptr)
			{
				Out.Add(P->GetActorLocation());
			}
		}
	}
	if (Out.Num() == 0 && World)
	{
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (const APawn* P = PC->GetPawn()) { Out.Add(P->GetActorLocation()); }
		}
	}
	return Out;
}

void UDLAmbientLifeSubsystem::ScareBirds(const FVector& Location, float Radius_cm)
{
	const float R2 = FMath::Square(Radius_cm);
	for (TObjectPtr<ADLAmbientBird>& B : BirdPool)
	{
		if (B && B->IsAwake() && FVector::DistSquared(B->GetActorLocation(), Location) < R2)
		{
			B->Scare(Location);
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------
// Tick
// ---------------------------------------------------------------------------------------------------------------

void UDLAmbientLifeSubsystem::Tick(float DeltaTime)
{
	if (!bAssetsReady)
	{
		return;
	}
	const double T = Now();

	// Heroes scare perched birds (cheap: <= 24 birds x <= 16 heroes, every frame is fine).
	const TArray<FVector> Heroes = HeroLocations();
	for (TObjectPtr<ADLAmbientBird>& B : BirdPool)
	{
		if (!B || !B->IsAwake() || B->HasFlownOff())
		{
			continue;
		}
		const FVector L = B->GetActorLocation();
		const float Flee2 = FMath::Square(B->GetFleeDistance_cm());
		for (const FVector& H : Heroes)
		{
			if (FVector::DistSquared(L, H) < Flee2)
			{
				ScareBirds(L, 600.f);   // the whole little group goes
				break;
			}
		}
	}

	// Late-streaming spawn points: gather again a few times early on.
	if (T >= NextAnchorGather && AnchorGathers < 4)
	{
		++AnchorGathers;
		NextAnchorGather = T + 15.0 * AnchorGathers;
		GatherSpawnAnchors();
	}

	if (T < NextThink)
	{
		return;
	}
	NextThink = T + FMath::Max(0.1f, UDLAmbientLifeSettings::Get()->ThinkInterval_s);
	Think();
}

void UDLAmbientLifeSubsystem::Think()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const UDLAmbientLifeSettings* S = UDLAmbientLifeSettings::Get();
	const double T = Now();
	const bool bOn = DLAmbientLifePrivate::CVarEnabled.GetValueOnGameThread() != 0;

	FVector View = FVector::ZeroVector;
	if (const APlayerController* PC = World->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			View = PC->PlayerCameraManager->GetCameraLocation();
		}
		else if (const APawn* P = PC->GetPawn())
		{
			View = P->GetActorLocation();
		}
		else
		{
			return;
		}
	}
	else
	{
		return;
	}

	const FEnvNow Env = SampleEnv(View);
	TArray<FActiveRule> Rules;
	if (bOn)
	{
		BuildRules(View, Env, Rules);
	}
	TMap<FName, const FActiveRule*> RuleByKey;
	for (const FActiveRule& R : Rules) { RuleByKey.Add(R.Key, &R); }

	const int32 Q = Quality();
	const float FlockFar2 = FMath::Square(S->FlockDespawn_m * 100.f);
	const float PerchFar2 = FMath::Square(S->PerchedDespawn_m * 100.f);
	const float SwarmFar2 = FMath::Square(S->SwarmDespawn_m * 100.f);
	const float PuddleFar2 = FMath::Square(S->PuddleDespawn_m * 100.f);

	// ---- Clean up and count what is alive per rule ----
	TMap<FName, int32> Alive;
	for (int32 i = Flocks.Num() - 1; i >= 0; --i)
	{
		ADLBirdFlock* F = Flocks[i];
		if (!F || FVector::DistSquared2D(F->GetActorLocation(), View) > FlockFar2)
		{
			if (F) { F->Destroy(); }
			Flocks.RemoveAtSwap(i);
			continue;
		}
		if (!RuleByKey.Contains(F->RowKey))
		{
			F->Leave(View);
		}
		if (!F->IsLeaving() || F->RowKey.ToString().StartsWith(TEXT("SP:")))
		{
			Alive.FindOrAdd(F->RowKey)++;
		}
	}
	for (int32 i = Perched.Num() - 1; i >= 0; --i)
	{
		FPerchedGroup& G = Perched[i];
		bool bAnyAwake = false, bAnyFled = false;
		for (const TWeakObjectPtr<ADLAmbientBird>& W : G.Birds)
		{
			if (ADLAmbientBird* B = W.Get())
			{
				bAnyAwake |= B->IsAwake();
				bAnyFled |= B->HasFlownOff();
			}
		}
		const bool bFar = FVector::DistSquared2D(G.Center, View) > PerchFar2;
		if (!bAnyAwake || bFar)
		{
			for (const TWeakObjectPtr<ADLAmbientBird>& W : G.Birds) { if (ADLAmbientBird* B = W.Get()) { B->Sleep(); } }
			if (bAnyFled || !bAnyAwake)
			{
				// A group that was scared off comes back later, somewhere else (anchored: at its spawn point).
				for (FSpawnAnchor& A : Anchors)
				{
					if (A.Key == G.Key) { A.CooldownUntil = T + S->PerchedReturn_s; }
				}
			}
			Perched.RemoveAtSwap(i);
			continue;
		}
		if (!RuleByKey.Contains(G.Key) && !bAnyFled)
		{
			// Owl at dawn, pigeons at night: they fly off instead of popping out.
			for (const TWeakObjectPtr<ADLAmbientBird>& W : G.Birds) { if (ADLAmbientBird* B = W.Get()) { B->Scare(View); } }
		}
		Alive.FindOrAdd(G.Key)++;
	}
	for (int32 i = SwarmList.Num() - 1; i >= 0; --i)
	{
		FSwarm& Sw = SwarmList[i];
		UFXSystemComponent* C = Sw.Comp.Get();
		if (!C || (Sw.DestroyAt > 0.0 && T >= Sw.DestroyAt))
		{
			if (C) { C->DestroyComponent(); }
			SwarmList.RemoveAtSwap(i);
			continue;
		}
		if (Sw.DestroyAt <= 0.0 && (T >= Sw.Expires || !RuleByKey.Contains(Sw.Key) || FVector::DistSquared2D(C->GetComponentLocation(), View) > SwarmFar2))
		{
			RetireSwarm(Sw, T);
		}
		if (Sw.DestroyAt <= 0.0)
		{
			Alive.FindOrAdd(Sw.Key)++;
		}
	}
	for (int32 i = Puddles.Num() - 1; i >= 0; --i)
	{
		FPuddle& P = Puddles[i];
		UDecalComponent* D = P.Decal.Get();
		const bool bFar = D && FVector::DistSquared2D(D->GetComponentLocation(), View) > PuddleFar2;
		if (!D || bFar || (P.DestroyAt > 0.0 && T >= P.DestroyAt))
		{
			if (D) { D->DestroyComponent(); }
			Puddles.RemoveAtSwap(i);
			continue;
		}
		if (!RuleByKey.Contains(P.Key))
		{
			RetirePuddle(P, T);   // the rain stopped: dry up slowly
		}
		if (P.DestroyAt <= 0.0)
		{
			Alive.FindOrAdd(P.Key)++;
		}
	}
	if (!bOn)
	{
		return;
	}

	// ---- Fill up, within the quality budget and the trace budget ----
	const int32 MaxFlocks = UDLAmbientLifeSettings::ForQuality(S->MaxFlocks, Q, 6);
	const int32 MaxSwarms = UDLAmbientLifeSettings::ForQuality(S->MaxSwarms, Q, 24);
	const int32 MaxPuddles = UDLAmbientLifeSettings::ForQuality(S->MaxPuddles, Q, 16);
	int32 Traces = 0;
	// Start at a random rule each pass so no row starves the others.
	const int32 Start = Rules.Num() > 0 ? Rng.RandRange(0, Rules.Num() - 1) : 0;
	for (int32 n = 0; n < Rules.Num() && Traces < S->MaxTracesPerThink; ++n)
	{
		const FActiveRule& R = Rules[(Start + n) % Rules.Num()];
		const int32 Have = Alive.FindRef(R.Key);
		if (Have >= R.Target)
		{
			continue;
		}
		switch (R.Kind)
		{
		case EDLAmbientKind::Flock:
		{
			int32 Live = 0;
			for (const TObjectPtr<ADLBirdFlock>& F : Flocks) { if (F && !F->IsLeaving()) { ++Live; } }
			if (Live < MaxFlocks) { SpawnFlock(R, View, Env, Traces); }
			break;
		}
		case EDLAmbientKind::Perched:
			SpawnPerched(R, View, Traces);
			break;
		case EDLAmbientKind::Swarm:
			if (SwarmList.Num() < MaxSwarms) { SpawnSwarm(R, View, Traces); }
			break;
		case EDLAmbientKind::Puddles:
			if (Puddles.Num() < MaxPuddles) { SpawnPuddle(R, View, Traces); }
			break;
		}
	}
}

FString UDLAmbientLifeSubsystem::GetStatsLine() const
{
	int32 FlockBirds = 0;
	for (const TObjectPtr<ADLBirdFlock>& F : Flocks) { if (F) { FlockBirds += F->GetBirdCount(); } }
	int32 Awake = 0;
	for (const TObjectPtr<ADLAmbientBird>& B : BirdPool) { if (B && B->IsAwake()) { ++Awake; } }
	return FString::Printf(TEXT("AmbientLife q%d: flocks %d (%d birds), perched groups %d (%d awake / %d pooled), swarms %d, puddles %d, spawn rows %d"),
		Quality(), Flocks.Num(), FlockBirds, Perched.Num(), Awake, BirdPool.Num(), SwarmList.Num(), Puddles.Num(), Anchors.Num());
}
