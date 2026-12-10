#include "DLNav/DLNavigationSubsystem.h"

#include "AI/NavigationSystemBase.h"
#include "DLNav/DLNavAreas.h"
#include "DLNav/DLNavProbe.h"
#include "DLNav/DLNavSettings.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/Level.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NavAreas/NavArea_Null.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "Detour/DetourNavMesh.h"
#include "NavModifierComponent.h"
#include "NavigationInvokerComponent.h"
#include "NavigationSystem.h"
#include "UObject/UnrealType.h"
#include "WaterBodyActor.h"
#include "WaterBodyComponent.h"
#include "WaterBodyTypes.h"

// Radii the automatic invoker radius follows.
#include "AI/DLEnemyAISettings.h"
#include "Breach/DLBreachSettings.h"
#include "WorldSpawn/DLWorldSpawnSettings.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLNav, Log, All);

// ---------------------------------------------------------------------------------------------------------------------
// Settings

UDLNavSettings::UDLNavSettings()
{
	CategoryName = TEXT("Game");
	RiverArea = UDLNavArea_Water::StaticClass();
	LakeArea = UNavArea_Null::StaticClass();
	OceanArea = UNavArea_Null::StaticClass();
}

float UDLNavSettings::GetHeroGenerationRadiusCm() const
{
	if (HeroGenerationRadius_m > 0.f)
	{
		return HeroGenerationRadius_m * 100.f;
	}
	float R_m = 150.f;
	if (const UDLEnemyAISettings* AI = UDLEnemyAISettings::Get())
	{
		R_m = FMath::Max3(R_m, AI->WakeRadius_m, AI->SpawnerActivateRadius_m);
	}
	if (const UDLBreachSettings* B = UDLBreachSettings::Get())
	{
		R_m = FMath::Max(R_m, B->VirtualMarchBeyond_m);
	}
	if (const UDLWorldSpawnSettings* W = UDLWorldSpawnSettings::Get())
	{
		R_m = FMath::Max(R_m, W->AgentDespawnDistance_m);
	}
	return (R_m + AutoMargin_m) * 100.f;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace DLNavPrivate
{
	static const FName TagWater(TEXT("DLNav:Water"));
	static const FName TagHazard(TEXT("DLNav:Hazard"));
	static const FName TagSteep(TEXT("DLNav:Steep"));
	static const FName TagBlock(TEXT("DLNav:Block"));
	static const FName ModifierName(TEXT("DLNavModifier"));

	/** Planned values from DefaultEngine.ini (navmesh pack); a nav data actor saved in the map may differ. */
	static constexpr float PlannedTileSizeUU = 3200.f;

	static FAutoConsoleCommandWithWorld CmdReport(
		TEXT("DL.Nav.Report"), TEXT("Navmesh state: invokers, tiles, memory, pending builds, bounds (server)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UDLNavigationSubsystem* S = UDLNavigationSubsystem::Get(World))
			{
				UE_LOG(LogDLNav, Display, TEXT("%s"), *S->BuildReport());
			}
			else
			{
				UE_LOG(LogDLNav, Display, TEXT("DL.Nav.Report: no navigation subsystem in this world (client?)"));
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs CmdSelfTest(
		TEXT("DL.Nav.SelfTest"), TEXT("DL.Nav.SelfTest [Sites=24, 0 = all] [Quit=0]: checks spawn points against the navmesh (server)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const int32 Sites = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 24;
			const bool bQuit = Args.Num() > 1 && FCString::Atoi(*Args[1]) != 0;
			UDLNavigationSubsystem* S = UDLNavigationSubsystem::Get(World);
			if (!S || !S->StartSelfTest(Sites, bQuit))
			{
				UE_LOG(LogDLNav, Warning, TEXT("DLNAV SELFTEST could not start (see the lines above)."));
			}
		}));

	static FAutoConsoleCommandWithWorld CmdSelfTestStop(
		TEXT("DL.Nav.SelfTestStop"), TEXT("Stops a running nav self test (results so far are written)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (UDLNavigationSubsystem* S = UDLNavigationSubsystem::Get(World))
			{
				S->StopSelfTest(TEXT("console"));
			}
		}));

	static bool TagValue(const AActor* Actor, const TCHAR* Prefix, FName& Out)
	{
		const int32 Len = FCString::Strlen(Prefix);
		for (const FName& Tag : Actor->Tags)
		{
			const FString S = Tag.ToString();
			if (S.StartsWith(Prefix))
			{
				Out = FName(*S.Mid(Len));
				return true;
			}
		}
		return false;
	}

	static bool ReadBoolProp(const UObject* Obj, const TCHAR* Name, bool& Out)
	{
		const FBoolProperty* P = Obj ? FindFProperty<FBoolProperty>(Obj->GetClass(), Name) : nullptr;
		if (!P)
		{
			return false;
		}
		Out = P->GetPropertyValue_InContainer(Obj);
		return true;
	}

	static bool ReadFloatProp(const UObject* Obj, const TCHAR* Name, float& Out)
	{
		const FFloatProperty* P = Obj ? FindFProperty<FFloatProperty>(Obj->GetClass(), Name) : nullptr;
		if (!P)
		{
			return false;
		}
		Out = P->GetPropertyValue_InContainer(Obj);
		return true;
	}

	/**
	 * R8: tiles that hold navmesh and their bytes. GetNavMeshTilesCount() returns the tile POOL size with a fixed pool
	 * (always 8192 here) and LogMemUsed() prints a warning line on every call, so both were useless for the report.
	 */
	static int32 CountBuiltTiles(const ARecastNavMesh* Recast, int64* OutBytes = nullptr)
	{
		int32 Count = 0;
		int64 Bytes = 0;
		const dtNavMesh* Mesh = Recast ? Recast->GetRecastMesh() : nullptr;
		for (int32 i = 0; Mesh && i < Mesh->getMaxTiles(); ++i)
		{
			const dtMeshTile* Tile = Mesh->getTile(i);
			if (Tile && Tile->header)
			{
				++Count;
				Bytes += Tile->dataSize;
			}
		}
		if (OutBytes)
		{
			*OutBytes = Bytes;
		}
		return Count;
	}

	static FString AreaName(const ARecastNavMesh* Recast, NavNodeRef Ref)
	{
		if (!Recast || Ref == INVALID_NAVNODEREF)
		{
			return TEXT("-");
		}
		const int32 AreaId = static_cast<int32>(Recast->GetPolyAreaID(Ref));   // 5.8: returns the id, no out parameter
		const UClass* Area = Recast->GetAreaClass(AreaId);
		return Area ? Area->GetName() : FString::Printf(TEXT("Area%d"), AreaId);
	}
}

UDLNavigationSubsystem* UDLNavigationSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UDLNavigationSubsystem>() : nullptr;
}

bool UDLNavigationSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UDLNavigationSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UDLNavigationSubsystem, STATGROUP_Tickables);
}

bool UDLNavigationSubsystem::HasAuthorityWorld() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client;
}

UNavigationSystemV1* UDLNavigationSubsystem::GetNavSys() const
{
	return FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
}

ARecastNavMesh* UDLNavigationSubsystem::GetRecast() const
{
	UNavigationSystemV1* Nav = GetNavSys();
	return Nav ? Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)) : nullptr;
}

void UDLNavigationSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client)
	{
		return;	// AI and navigation run on the server only
	}
	bStarted = true;
	const UDLNavSettings* S = UDLNavSettings::Get();
	GenRadius_cm = S->GetHeroGenerationRadiusCm();
	RemovalRadius_cm = GenRadius_cm + S->RemovalExtra_m * 100.f;

	if (S->bConfigureWaterBodies)
	{
		ConfigureWaterBodies();
	}
	if (S->bTaggedModifiers)
	{
		for (TActorIterator<AActor> It(&InWorld); It; ++It)
		{
			ApplyTaggedModifiers(*It);
		}
		ActorSpawnedHandle = InWorld.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &UDLNavigationSubsystem::HandleActorSpawned));
		LevelAddedHandle = FWorldDelegates::LevelAddedToWorld.AddUObject(this, &UDLNavigationSubsystem::HandleLevelAdded);
	}
	ScanPawns();

	// -DLNavSelfTest[=Sites] [-DLNavSelfTestQuit]: start after the map had a few seconds to settle.
	int32 Sites = 0;
	if (FParse::Value(FCommandLine::Get(), TEXT("DLNavSelfTest="), Sites) || FParse::Param(FCommandLine::Get(), TEXT("DLNavSelfTest")))
	{
		bAutoSelfTestPending = true;
		AutoSelfTestSites = Sites > 0 ? Sites : 24;
		bAutoSelfTestQuit = FParse::Param(FCommandLine::Get(), TEXT("DLNavSelfTestQuit"));
		AutoSelfTestAt = InWorld.GetRealTimeSeconds() + 8.0;
	}

	UE_LOG(LogDLNav, Log, TEXT("DL nav: hero invoker radius %.0f m (removal %.0f m), %d/%d water bodies set, %d tagged modifiers."),
		GenRadius_cm / 100.f, RemovalRadius_cm / 100.f, NumWaterBodiesSet, NumWaterBodies, NumTaggedModifiers);
}

void UDLNavigationSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		if (ActorSpawnedHandle.IsValid())
		{
			World->RemoveOnActorSpawnedHandler(ActorSpawnedHandle);
		}
	}
	if (LevelAddedHandle.IsValid())
	{
		FWorldDelegates::LevelAddedToWorld.Remove(LevelAddedHandle);
	}
	if (Test.bRunning)
	{
		Test.Probe.Reset();	// the world is going away: do not destroy actors now
		StopSelfTest(TEXT("world ends"));
	}
	Super::Deinitialize();
}

void UDLNavigationSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!bStarted)
	{
		return;
	}
	UWorld* World = GetWorld();
	PawnScanTimer += DeltaTime;
	if (PawnScanTimer >= UDLNavSettings::Get()->PawnScanInterval_s)
	{
		PawnScanTimer = 0.f;
		ScanPawns();
	}

	// The map check waits until the navigation system has made (or loaded) its nav data.
	static constexpr double MapCheckDelay_s = 5.0;
	if (!bMapChecked && World && World->GetRealTimeSeconds() > MapCheckDelay_s)
	{
		bMapChecked = true;
		CheckMapSetup();
	}

	if (bAutoSelfTestPending && World && World->GetRealTimeSeconds() >= AutoSelfTestAt)
	{
		bAutoSelfTestPending = false;
		if (!StartSelfTest(AutoSelfTestSites, bAutoSelfTestQuit) && bAutoSelfTestQuit)
		{
			UE_LOG(LogDLNav, Error, TEXT("DLNAV SELFTEST RESULT: FAILED (could not start)"));
			FPlatformMisc::RequestExit(false, TEXT("DLNavSelfTest"));
		}
	}
	if (Test.bRunning)
	{
		TickSelfTest();
	}
}

// ---- Invokers ---------------------------------------------------------------------------------------------------------

void UDLNavigationSubsystem::ScanPawns()
{
	if (!UDLNavSettings::Get()->bHeroInvokers)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		if (const APlayerController* PC = It->Get())
		{
			EnsureInvoker(PC->GetPawn());
		}
	}
	for (auto It = PawnsWithInvoker.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}
}

void UDLNavigationSubsystem::EnsureInvoker(APawn* Pawn)
{
	if (!Pawn || PawnsWithInvoker.Contains(Pawn))
	{
		return;
	}
	UNavigationInvokerComponent* Invoker = Pawn->FindComponentByClass<UNavigationInvokerComponent>();
	if (!Invoker)
	{
		Invoker = NewObject<UNavigationInvokerComponent>(Pawn, TEXT("DLNavInvoker"), RF_Transient);
		Invoker->bAutoActivate = false;	// activate below, after the radii are set
		Invoker->RegisterComponent();
		++NumInvokersAdded;
	}
	// The navigation system copies the radii when the invoker registers (on activation), so re-register with ours.
	Invoker->Deactivate();
	Invoker->SetGenerationRadii(GenRadius_cm, RemovalRadius_cm);
	Invoker->Activate(true);
	PawnsWithInvoker.Add(Pawn);
}

// ---- Areas ------------------------------------------------------------------------------------------------------------

void UDLNavigationSubsystem::ConfigureWaterBodies()
{
	const UDLNavSettings* S = UDLNavSettings::Get();
	UClass* River = S->RiverArea.LoadSynchronous();
	UClass* Lake = S->LakeArea.LoadSynchronous();
	UClass* Ocean = S->OceanArea.LoadSynchronous();

	// The Water plugin keeps these protected; set them by name so this keeps working when the plugin adds accessors.
	FClassProperty* AreaProp = FindFProperty<FClassProperty>(UWaterBodyComponent::StaticClass(), TEXT("WaterNavAreaClass"));
	FBoolProperty* FillProp = FindFProperty<FBoolProperty>(UWaterBodyComponent::StaticClass(), TEXT("bFillCollisionUnderneathForNavmesh"));
	if (!AreaProp)
	{
		UE_LOG(LogDLNav, Warning, TEXT("DL nav: UWaterBodyComponent has no WaterNavAreaClass in this engine; water keeps its own nav settings."));
	}

	for (TActorIterator<AWaterBody> It(GetWorld()); It; ++It)
	{
		UWaterBodyComponent* Comp = It->GetWaterBodyComponent();
		if (!Comp)
		{
			continue;
		}
		++NumWaterBodies;
		UClass* Area = nullptr;
		switch (Comp->GetWaterBodyType())
		{
		case EWaterBodyType::River: Area = River; break;
		case EWaterBodyType::Lake: Area = Lake; break;
		case EWaterBodyType::Ocean: Area = Ocean; break;
		default: break;
		}
		if (!Area || !AreaProp)
		{
			continue;
		}
		AreaProp->SetObjectPropertyValue_InContainer(Comp, Area);
		if (FillProp)
		{
			// false: the navmesh stays on the ground under the water (river bed), marked with the area; true would put a
			// walkable floor on the water surface.
			FillProp->SetPropertyValue_InContainer(Comp, false);
		}
		Comp->SetCanEverAffectNavigation(true);
		FNavigationSystem::UpdateComponentData(*Comp);
		++NumWaterBodiesSet;
	}
}

FString UDLNavigationSubsystem::WaterAt(const FVector& Location) const
{
	// Rivers and lakes first: the ocean's bounds may hold the whole map (that alone is worth seeing in the CSV).
	bool bOcean = false;
	for (TActorIterator<AWaterBody> It(GetWorld()); It; ++It)
	{
		const UWaterBodyComponent* Comp = It->GetWaterBodyComponent();
		if (Comp && Comp->Bounds.GetBox().ExpandBy(100.f).IsInside(Location))
		{
			switch (Comp->GetWaterBodyType())
			{
			case EWaterBodyType::River: return TEXT("River");
			case EWaterBodyType::Lake: return TEXT("Lake");
			case EWaterBodyType::Ocean: bOcean = true; break;
			default: return TEXT("Water");
			}
		}
	}
	return bOcean ? TEXT("OceanBounds") : TEXT("-");
}

void UDLNavigationSubsystem::ApplyTaggedModifiers(AActor* Actor)
{
	using namespace DLNavPrivate;
	if (!Actor || Actor->Tags.Num() == 0 || Actor->FindComponentByClass<UNavModifierComponent>())
	{
		return;
	}
	TSubclassOf<UNavArea> Area;
	if (Actor->ActorHasTag(TagBlock)) { Area = UNavArea_Null::StaticClass(); }
	else if (Actor->ActorHasTag(TagHazard)) { Area = UDLNavArea_Hazard::StaticClass(); }
	else if (Actor->ActorHasTag(TagWater)) { Area = UDLNavArea_Water::StaticClass(); }
	else if (Actor->ActorHasTag(TagSteep)) { Area = UDLNavArea_Steep::StaticClass(); }
	if (!Area)
	{
		return;
	}
	// The modifier covers the actor's collision (a volume or mesh); without collision it uses a 1 m failsafe box.
	UNavModifierComponent* Mod = NewObject<UNavModifierComponent>(Actor, ModifierName, RF_Transient);
	Mod->SetAreaClass(Area);
	Mod->RegisterComponent();
	++NumTaggedModifiers;
}

void UDLNavigationSubsystem::HandleActorSpawned(AActor* Actor)
{
	ApplyTaggedModifiers(Actor);
}

void UDLNavigationSubsystem::HandleLevelAdded(ULevel* Level, UWorld* InWorld)
{
	if (!Level || InWorld != GetWorld())
	{
		return;
	}
	for (AActor* Actor : Level->Actors)
	{
		ApplyTaggedModifiers(Actor);
	}
}

void UDLNavigationSubsystem::CheckMapSetup()
{
	using namespace DLNavPrivate;
	UNavigationSystemV1* Nav = GetNavSys();
	if (!Nav)
	{
		UE_LOG(LogDLNav, Error, TEXT("DL nav: no navigation system in this world. Enemies, raids and townsfolk cannot path."));
		return;
	}
	int32 Bounds = 0;
	for (TActorIterator<ANavMeshBoundsVolume> It(GetWorld()); It; ++It)
	{
		++Bounds;
	}
	if (Bounds == 0)
	{
		UE_LOG(LogDLNav, Error, TEXT("DL nav: the map has no NavMeshBoundsVolume, so no navmesh is built anywhere. Run Tools/navmesh/setup_navmesh.py -DLNavApply on the map."));
	}
	if (!Nav->IsActiveTilesGenerationEnabled())
	{
		UE_LOG(LogDLNav, Warning, TEXT("DL nav: invokers-only generation is off (DefaultEngine.ini [/Script/NavigationSystem.NavigationSystemV1] bGenerateNavigationOnlyAroundNavigationInvokers). The whole map would be built."));
	}
	if (ARecastNavMesh* Recast = GetRecast())
	{
		bool bPartitioned = false;
		float Tile = 0.f;
		ReadBoolProp(Recast, TEXT("bIsWorldPartitioned"), bPartitioned);
		ReadFloatProp(Recast, TEXT("TileSizeUU"), Tile);
		if (Recast->GetRuntimeGenerationMode() != ERuntimeGenerationType::Dynamic || bPartitioned || !FMath::IsNearlyEqual(Tile, PlannedTileSizeUU, 1.f))
		{
			UE_LOG(LogDLNav, Warning, TEXT("DL nav: %s differs from DefaultEngine.ini (mode %d, partitioned %d, tile %.0f). A nav data actor saved in the map overrides the ini: run Tools/navmesh/setup_navmesh.py -DLNavApply."),
				*Recast->GetName(), static_cast<int32>(Recast->GetRuntimeGenerationMode()), bPartitioned ? 1 : 0, Tile);
		}
	}
	UE_LOG(LogDLNav, Log, TEXT("%s"), *BuildReport());
}

FString UDLNavigationSubsystem::BuildReport() const
{
	const UNavigationSystemV1* Nav = GetNavSys();
	const ARecastNavMesh* Recast = GetRecast();
	int32 Bounds = 0;
	for (TActorIterator<ANavMeshBoundsVolume> It(GetWorld()); It; ++It)
	{
		++Bounds;
	}
	int64 Mem = 0;
	const int32 Tiles = DLNavPrivate::CountBuiltTiles(Recast, &Mem);
	return FString::Printf(TEXT("DLNAV REPORT: navsys=%s navdata=%s invokersOnly=%d bounds=%d heroInvokers=%d (added %d) radius=%.0fm tiles=%d navData=%.1fMB buildRemaining=%d running=%d water=%d/%d tagged=%d"),
		Nav ? TEXT("yes") : TEXT("no"), Recast ? *Recast->GetName() : TEXT("none"),
		Nav && Nav->IsActiveTilesGenerationEnabled() ? 1 : 0, Bounds, PawnsWithInvoker.Num(), NumInvokersAdded, GenRadius_cm / 100.f,
		Tiles, Mem / (1024.0 * 1024.0), Nav ? Nav->GetNumRemainingBuildTasks() : 0, Nav ? Nav->GetNumRunningBuildTasks() : 0,
		NumWaterBodiesSet, NumWaterBodies, NumTaggedModifiers);
}

// ---- Self test --------------------------------------------------------------------------------------------------------

bool UDLNavigationSubsystem::StartSelfTest(int32 MaxSites, bool bQuitWhenDone)
{
	using namespace DLNavPrivate;
	UWorld* World = GetWorld();
	if (!World || !HasAuthorityWorld() || !GetNavSys())
	{
		UE_LOG(LogDLNav, Warning, TEXT("DLNAV SELFTEST needs a server or single-player world with a navigation system."));
		return false;
	}
	if (Test.bRunning)
	{
		UE_LOG(LogDLNav, Warning, TEXT("DLNAV SELFTEST is already running."));
		return false;
	}
	Test = FSelfTest();
	Test.bQuit = bQuitWhenDone;

	const FName SpawnTag = UDLWorldSpawnSettings::Get()->SpawnPointTag;
	for (TActorIterator<ATargetPoint> It(World); It; ++It)
	{
		if (!It->ActorHasTag(SpawnTag))
		{
			continue;
		}
		FTestPoint P;
		P.Location = It->GetActorLocation();
		TagValue(*It, TEXT("Id:"), P.Id);
		TagValue(*It, TEXT("Kind:"), P.Kind);
		TagValue(*It, TEXT("Region:"), P.Region);
		Test.AllPoints.Add(P);
	}
	if (Test.AllPoints.Num() == 0)
	{
		UE_LOG(LogDLNav, Warning, TEXT("DLNAV SELFTEST: no %s points in the map (are they spatially loaded?)."), *SpawnTag.ToString());
		return false;
	}

	// Clusters: a site per region wherever no site of that region is within the site radius; points join the nearest.
	const float SiteR = UDLNavSettings::Get()->SelfTestSiteRadius_m * 100.f;
	TArray<FTestSite> All;
	TArray<int32> Order;
	for (int32 i = 0; i < Test.AllPoints.Num(); ++i) { Order.Add(i); }
	Order.Sort([this](int32 A, int32 B)
	{
		const FTestPoint& PA = Test.AllPoints[A];
		const FTestPoint& PB = Test.AllPoints[B];
		return PA.Region != PB.Region ? PA.Region.LexicalLess(PB.Region) : PA.Location.X < PB.Location.X;
	});
	for (int32 Index : Order)
	{
		const FTestPoint& P = Test.AllPoints[Index];
		int32 Best = INDEX_NONE;
		double BestD = SiteR;
		for (int32 s = 0; s < All.Num(); ++s)
		{
			const double D = FVector::Dist2D(All[s].Center, P.Location);
			if (All[s].Region == P.Region && D <= BestD) { Best = s; BestD = D; }
		}
		if (Best == INDEX_NONE)
		{
			FTestSite Site;
			Site.Center = P.Location;
			Site.Region = P.Region;
			Best = All.Add(Site);
		}
		All[Best].Points.Add(Index);
	}

	// Spread the visited sites over the regions (round robin), biggest clusters first in each region.
	TMap<FName, TArray<int32>> ByRegion;
	for (int32 s = 0; s < All.Num(); ++s) { ByRegion.FindOrAdd(All[s].Region).Add(s); }
	for (TPair<FName, TArray<int32>>& R : ByRegion)
	{
		R.Value.Sort([&All](int32 A, int32 B) { return All[A].Points.Num() > All[B].Points.Num(); });
	}
	const int32 Want = MaxSites > 0 ? FMath::Min(MaxSites, All.Num()) : All.Num();
	for (int32 Round = 0; Test.Sites.Num() < Want; ++Round)
	{
		bool bAny = false;
		for (TPair<FName, TArray<int32>>& R : ByRegion)
		{
			if (R.Value.IsValidIndex(Round) && Test.Sites.Num() < Want)
			{
				Test.Sites.Add(All[R.Value[Round]]);
				bAny = true;
			}
		}
		if (!bAny) { break; }
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	ADLNavProbe* Probe = World->SpawnActor<ADLNavProbe>(ADLNavProbe::StaticClass(), Test.Sites[0].Center + FVector(0, 0, 200.f), FRotator::ZeroRotator, Params);
	if (!Probe)
	{
		UE_LOG(LogDLNav, Warning, TEXT("DLNAV SELFTEST: could not spawn the probe."));
		return false;
	}
	Probe->SetRadius(GenRadius_cm, RemovalRadius_cm);
	Test.Probe = Probe;
	Test.Rows.Add(TEXT("Site,Region,Kind,Id,X_m,Y_m,Z_m,OnNav,NavDZ_cm,Path,PathLen_m,Area,SiteBuild_s,SiteState,TilesHere,NearNav_m,InWater,SiteDist_m,SiteTiles,Anchor"));
	Test.bRunning = true;
	UE_LOG(LogDLNav, Display, TEXT("DLNAV SELFTEST: %d spawn points, %d clusters, visiting %d sites (radius %.0f m)."),
		Test.AllPoints.Num(), All.Num(), Test.Sites.Num(), SiteR / 100.f);
	BeginSite(0);
	return true;
}

void UDLNavigationSubsystem::BeginSite(int32 Index)
{
	Test.SiteIndex = Index;
	Test.SiteStart = GetWorld()->GetRealTimeSeconds();
	Test.QuietSince = -1.0;
	Test.LastTiles = -1;
	Test.MaxTilesThisSite = 0;
	if (ADLNavProbe* Probe = Test.Probe.Get())
	{
		Probe->SetActorLocation(Test.Sites[Index].Center + FVector(0, 0, 200.f));
	}
}

void UDLNavigationSubsystem::TickSelfTest()
{
	UNavigationSystemV1* Nav = GetNavSys();
	ADLNavProbe* Probe = Test.Probe.Get();
	if (!Nav || !Probe)
	{
		StopSelfTest(TEXT("probe or navigation system gone"));
		return;
	}
	const double Now = GetWorld()->GetRealTimeSeconds();
	const double Elapsed = Now - Test.SiteStart;
	// Invoker tiles are scheduled on the nav system's active-tiles pass (ActiveTilesUpdateInterval), so give it a few
	// seconds before "nothing to build" can mean "done".
	// R7: also wait until the tile count stops changing (the first run measured at the 3 s minimum, every site).
	const ARecastNavMesh* Recast = GetRecast();
	const int32 Tiles = DLNavPrivate::CountBuiltTiles(Recast);
	if (Tiles != Test.LastTiles)
	{
		Test.LastTiles = Tiles;
		Test.QuietSince = -1.0;
	}
	const bool bIdle = Probe->IsStreamingDone() && Nav->GetNumRemainingBuildTasks() == 0 && Nav->GetNumRunningBuildTasks() == 0;
	if (bIdle && Elapsed > 5.0)
	{
		if (Test.QuietSince < 0.0)
		{
			Test.QuietSince = Now;
		}
		else if (Now - Test.QuietSince > 2.5)
		{
			MeasureSite();
			return;
		}
	}
	else
	{
		Test.QuietSince = -1.0;
	}
	if (Elapsed > UDLNavSettings::Get()->SelfTestSiteTimeout_s)
	{
		++Test.Timeouts;
		MeasureSite();
	}
}

void UDLNavigationSubsystem::MeasureSite()
{
	using namespace DLNavPrivate;
	UNavigationSystemV1* Nav = GetNavSys();
	ARecastNavMesh* Recast = GetRecast();
	const UDLNavSettings* S = UDLNavSettings::Get();
	const FTestSite& Site = Test.Sites[Test.SiteIndex];
	const double Now = GetWorld()->GetRealTimeSeconds();
	const bool bTimedOut = Test.QuietSince < 0.0;
	const double BuildS = (bTimedOut ? Now : Test.QuietSince) - Test.SiteStart;
	if (!bTimedOut)
	{
		Test.BuildSecondsSum += BuildS;
		Test.BuildSecondsMax = FMath::Max(Test.BuildSecondsMax, BuildS);
	}
	if (Recast)
	{
		int64 Bytes = 0;
		Test.MaxTilesThisSite = CountBuiltTiles(Recast, &Bytes);
		Test.MaxTiles = FMath::Max(Test.MaxTiles, Test.MaxTilesThisSite);
		Test.MaxNavMemBytes = FMath::Max(Test.MaxNavMemBytes, static_cast<uint32>(Bytes));
	}

	// Project every point first.
	const FVector Extent(150.f, 150.f, S->SelfTestMaxHeightError_cm);
	TArray<FNavLocation> OnLocs;
	TArray<bool> OnFlags;
	OnLocs.SetNum(Site.Points.Num());
	OnFlags.Init(false, Site.Points.Num());
	TArray<int32> OnList;	// indexes into Site.Points of the points on the navmesh
	for (int32 i = 0; i < Site.Points.Num(); ++i)
	{
		OnFlags[i] = Recast && Nav->ProjectPointToNavigation(Test.AllPoints[Site.Points[i]].Location, OnLocs[i], Extent, Recast);
		if (OnFlags[i])
		{
			OnList.Add(i);
		}
	}

	// R8 path start: the first run projected the site centre with a wide box, which often landed on a roof, a fountain
	// rim or a platform (an island), so every path from it was partial after ~5 m. Now: a few candidates (the centre,
	// the on-nav point nearest the centre, points spread through the list) and the one that reaches the most points
	// with full paths wins. Its kind goes into the Anchor column.
	auto FullPath = [this, Nav, Recast](const FVector& From, const FVector& To, FPathFindingResult& Out) -> bool
	{
		FPathFindingQuery Query(this, *Recast, From, To);
		Out = Nav->FindPathSync(Query);
		return Out.IsSuccessful() && !Out.IsPartial();
	};
	struct FCandidate { FVector Location; FString Kind; };
	TArray<FCandidate> Candidates;
	FNavLocation CenterNav;
	if (Recast && Nav->ProjectPointToNavigation(Site.Center, CenterNav, FVector(500.f, 500.f, 5000.f), Recast))
	{
		Candidates.Add({ CenterNav.Location, TEXT("Centre") });
	}
	if (OnList.Num() > 0)
	{
		int32 Nearest = OnList[0];
		for (int32 i : OnList)
		{
			if (FVector::DistSquared(OnLocs[i].Location, Site.Center) < FVector::DistSquared(OnLocs[Nearest].Location, Site.Center))
			{
				Nearest = i;
			}
		}
		Candidates.Add({ OnLocs[Nearest].Location, TEXT("NearestPoint") });
		for (int32 k = 0; k < 4 && k < OnList.Num(); ++k)
		{
			Candidates.Add({ OnLocs[OnList[(k * OnList.Num()) / 4]].Location, FString::Printf(TEXT("Point%d"), k) });
		}
	}
	int32 Best = 0;
	int32 BestScore = -1;
	for (int32 c = 0; c < Candidates.Num() && Recast; ++c)
	{
		int32 Score = 0;
		for (int32 i : OnList)
		{
			FPathFindingResult R;
			Score += FullPath(Candidates[c].Location, OnLocs[i].Location, R) ? 1 : 0;
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = c;
		}
		if (Score == OnList.Num())
		{
			break;	// cannot do better
		}
	}
	const bool bAnchor = Candidates.IsValidIndex(Best);
	const FVector AnchorLoc = bAnchor ? Candidates[Best].Location : FVector::ZeroVector;
	const FString AnchorKind = bAnchor ? Candidates[Best].Kind : TEXT("-");

	for (int32 PointIdx = 0; PointIdx < Site.Points.Num(); ++PointIdx)
	{
		const FTestPoint& P = Test.AllPoints[Site.Points[PointIdx]];
		const FNavLocation& On = OnLocs[PointIdx];
		const bool bOn = OnFlags[PointIdx];
		FString PathState = TEXT("NA");
		float PathLen_m = 0.f;
		if (bOn && bAnchor)
		{
			++Test.OnNav;
			FPathFindingResult Result;
			if (FullPath(AnchorLoc, On.Location, Result))
			{
				PathState = TEXT("OK");
				++Test.PathOK;
			}
			else if (Result.IsSuccessful())
			{
				PathState = TEXT("PARTIAL");
				++Test.PathPartial;
			}
			else
			{
				PathState = TEXT("FAIL");
				++Test.PathFail;
			}
			if (Result.Path.IsValid())
			{
				PathLen_m = Result.Path->GetLength() / 100.f;
			}
		}
		else if (bOn)
		{
			++Test.OnNav;
		}
		// R7 diagnostics: is there any tile at this point (generation/coverage) and how far is the nearest navmesh
		// (point placement vs geometry); is the point inside a water body's bounds (water areas).
		int32 TilesHere = 0;
		int32 TileX = 0, TileY = 0;
		if (Recast && Recast->GetNavMeshTileXY(P.Location, TileX, TileY))
		{
			TArray<int32> TileIdx;
			Recast->GetNavMeshTilesAt(TileX, TileY, TileIdx);
			TilesHere = TileIdx.Num();
		}
		float NearNav_m = bOn ? FVector::Dist(On.Location, P.Location) / 100.f : -1.f;
		if (!bOn && Recast)
		{
			FNavLocation Wide;
			if (Nav->ProjectPointToNavigation(P.Location, Wide, FVector(2000.f, 2000.f, 2000.f), Recast))
			{
				NearNav_m = FVector::Dist(Wide.Location, P.Location) / 100.f;
			}
		}
		const FString InWater = WaterAt(P.Location);
		++Test.Points;
		Test.Rows.Add(FString::Printf(TEXT("%d,%s,%s,%s,%.1f,%.1f,%.1f,%d,%.0f,%s,%.1f,%s,%.2f,%s,%d,%.1f,%s,%.0f,%d,%s"),
			Test.SiteIndex, *P.Region.ToString(), *P.Kind.ToString(), *P.Id.ToString(),
			P.Location.X / 100.f, -P.Location.Y / 100.f, P.Location.Z / 100.f,	// data metres: Y north = -UE Y
			bOn ? 1 : 0, bOn ? On.Location.Z - P.Location.Z : 0.f, *PathState, PathLen_m,
			bOn ? *AreaName(Recast, On.NodeRef) : TEXT("-"), BuildS, bTimedOut ? TEXT("TIMEOUT") : TEXT("OK"),
			TilesHere, NearNav_m, *InWater, FVector::Dist2D(P.Location, Site.Center) / 100.f, Test.MaxTilesThisSite, *AnchorKind));
	}
	UE_LOG(LogDLNav, Display, TEXT("DLNAV SELFTEST site %d/%d %s: %d points, built in %.1f s%s, tiles %d"),
		Test.SiteIndex + 1, Test.Sites.Num(), *Site.Region.ToString(), Site.Points.Num(), BuildS,
		bTimedOut ? TEXT(" (TIMEOUT)") : TEXT(""), Test.MaxTilesThisSite);

	if (Test.SiteIndex + 1 < Test.Sites.Num())
	{
		BeginSite(Test.SiteIndex + 1);
	}
	else
	{
		FinishSelfTest();
	}
}

void UDLNavigationSubsystem::StopSelfTest(const TCHAR* Why)
{
	if (!Test.bRunning)
	{
		return;
	}
	UE_LOG(LogDLNav, Warning, TEXT("DLNAV SELFTEST stopped: %s"), Why);
	FinishSelfTest();
}

void UDLNavigationSubsystem::FinishSelfTest()
{
	const UDLNavSettings* S = UDLNavSettings::Get();
	Test.bRunning = false;
	if (ADLNavProbe* Probe = Test.Probe.Get())
	{
		Probe->Destroy();
	}
	const int32 Paths = Test.PathOK + Test.PathPartial + Test.PathFail;
	const float OnShare = Test.Points > 0 ? static_cast<float>(Test.OnNav) / Test.Points : 0.f;
	const float PathShare = Paths > 0 ? static_cast<float>(Test.PathOK) / Paths : 0.f;
	const int32 Built = FMath::Max(1, Test.SiteIndex + 1 - Test.Timeouts);
	const bool bOK = Test.Points > 0 && Test.Timeouts == 0 && OnShare >= S->SelfTestMinOnNav && PathShare >= S->SelfTestMinPathOK;

	const FString Dir = FPaths::ProjectSavedDir() / TEXT("DLNav");
	const FString File = Dir / FString::Printf(TEXT("SelfTest_%s.csv"), *FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
	IFileManager::Get().MakeDirectory(*Dir, true);
	const bool bSaved = FFileHelper::SaveStringArrayToFile(Test.Rows, *File);

	UE_LOG(LogDLNav, Display, TEXT("DLNAV SELFTEST sites=%d timeouts=%d points=%d onNav=%.1f%% pathOK=%.1f%% partial=%d fail=%d build avg=%.1fs max=%.1fs maxTiles=%d maxNavMem=%.1fMB csv=%s"),
		Test.SiteIndex + 1, Test.Timeouts, Test.Points, OnShare * 100.f, PathShare * 100.f, Test.PathPartial, Test.PathFail,
		Test.BuildSecondsSum / Built, Test.BuildSecondsMax, Test.MaxTiles, Test.MaxNavMemBytes / (1024.0 * 1024.0),
		bSaved ? *File : TEXT("(not written)"));
	UE_LOG(LogDLNav, Display, TEXT("DLNAV SELFTEST RESULT: %s"), bOK ? TEXT("OK") : TEXT("PROBLEM"));

	if (Test.bQuit)
	{
		FPlatformMisc::RequestExit(false, TEXT("DLNavSelfTest"));
	}
}
