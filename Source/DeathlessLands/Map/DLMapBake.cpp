// DeathlessLands - map_journal pack. See header.
#include "Map/DLMapBake.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/WorldPartitionStreamingSourceComponent.h"
#include "WorldPartition/WorldPartitionStreamingSource.h"
#include "UObject/UnrealType.h"
#include "ContentStreaming.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderingThread.h"
#include "TextureResource.h"

namespace DLMapBakePrivate
{
#if !UE_BUILD_SHIPPING
	static FAutoConsoleCommandWithWorldAndArgs CmdBake(TEXT("dl.Map.Bake"),
		TEXT("Bake the world map tiles (map_journal pack). Args: test | stop | mpp=1 tile=2048 level=<max> z=150000 ev=<manual EV bias> settle=60 timeout=60"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLMapBakeSubsystem* S = World ? World->GetSubsystem<UDLMapBakeSubsystem>() : nullptr;
			if (!S) { UE_LOG(LogTemp, Warning, TEXT("dl.Map.Bake: no game world.")); return; }
			if (Args.Num() > 0 && Args[0].Equals(TEXT("stop"), ESearchCase::IgnoreCase)) { S->Stop(TEXT("stopped by command")); return; }
			S->Start(Args);
		}));
#endif
}

TStatId UDLMapBakeSubsystem::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLMapBakeSubsystem, STATGROUP_Tickables); }

void UDLMapBakeSubsystem::Deinitialize()
{
	Stop(TEXT("world ended"));
	Super::Deinitialize();
}

void UDLMapBakeSubsystem::Start(const TArray<FString>& Args)
{
	if (bRunning) { UE_LOG(LogTemp, Warning, TEXT("dl.Map.Bake: already running (%d/%d)."), JobIndex, Jobs.Num()); return; }
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld()) return;

	bool bTest = false;
	int32 LevelArg = -1;
	for (const FString& A : Args)
	{
		FString K, V;
		if (!A.Split(TEXT("="), &K, &V)) { if (A.Equals(TEXT("test"), ESearchCase::IgnoreCase)) bTest = true; continue; }
		if (K == TEXT("mpp")) MetersPerPx = FMath::Max(0.25f, FCString::Atof(*V));
		else if (K == TEXT("tile")) TileTexels = FMath::Clamp(FCString::Atoi(*V), 256, 4096);
		else if (K == TEXT("level")) LevelArg = FMath::Clamp(FCString::Atoi(*V), 0, 8);
		else if (K == TEXT("z")) CaptureZ = FCString::Atof(*V);
		else if (K == TEXT("ev")) { ExposureEV = FCString::Atof(*V); bManualExposure = true; }
		else if (K == TEXT("settle")) SettleFrames = FMath::Max(1, FCString::Atoi(*V));
		else if (K == TEXT("timeout")) StreamTimeout = FMath::Max(5.f, FCString::Atof(*V));
	}
	// Levels until the whole world fits one tile
	MaxLevel = 0;
	while (TileTexels * MetersPerPx * float(1 << MaxLevel) < WorldMeters && MaxLevel < 8) ++MaxLevel;
	if (LevelArg >= 0) MaxLevel = FMath::Min(MaxLevel, LevelArg);

	Jobs.Reset();
	if (bTest)
	{
		const APlayerController* PC = World->GetFirstPlayerController();
		const APawn* P = PC ? PC->GetPawn() : nullptr;
		const FVector At = P ? P->GetActorLocation() : FVector::ZeroVector;
		const float TileM = TileTexels * MetersPerPx;
		Jobs.Add({ 0, FMath::FloorToInt(float((At.X - OriginCm.X) / 100.0 / TileM)), FMath::FloorToInt(float((At.Y - OriginCm.Y) / 100.0 / TileM)) });
		MaxLevel = 0;
	}
	else
	{
		for (int32 L = 0; L <= MaxLevel; ++L)
		{
			const float TileM = TileTexels * MetersPerPx * float(1 << L);
			const int32 N = FMath::Max(1, FMath::CeilToInt(WorldMeters / TileM));
			for (int32 Y = 0; Y < N; ++Y) for (int32 X = 0; X < N; ++X) Jobs.Add({ L, X, Y });
		}
	}

	OutDir = FPaths::ProjectSavedDir() / TEXT("MapBake");
	IFileManager::Get().MakeDirectory(*OutDir, true);

	Target = NewObject<UTextureRenderTarget2D>(this);
	Target->RenderTargetFormat = RTF_RGBA8_SRGB;
	Target->ClearColor = FLinearColor(0.01f, 0.006f, 0.016f, 1.f);
	Target->InitAutoFormat(TileTexels, TileTexels);
	Target->UpdateResourceImmediate(true);

	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SP.ObjectFlags = RF_Transient;
	Capture = World->SpawnActor<ASceneCapture2D>(ASceneCapture2D::StaticClass(), FTransform::Identity, SP);
	if (!Capture) { UE_LOG(LogTemp, Error, TEXT("dl.Map.Bake: could not spawn the scene capture.")); return; }
	USceneCaptureComponent2D* C = Capture->GetCaptureComponent2D();
	C->ProjectionType = ECameraProjectionMode::Orthographic;
	C->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	C->bCaptureEveryFrame = false;
	C->bCaptureOnMovement = false;
	C->bAlwaysPersistRenderingState = true;
	C->TextureTarget = Target;
	// Map up = world -Y, map right = world +X: look straight down with yaw -90.
	Capture->SetActorRotation(FRotator(-90.f, -90.f, 0.f));
	C->ShowFlags.SetFog(false);
	C->ShowFlags.SetVolumetricFog(false);
	C->ShowFlags.SetCloud(false);
	C->ShowFlags.SetSkeletalMeshes(false);   // heroes, NPCs, animals
	C->ShowFlags.SetParticles(false);
	C->ShowFlags.SetMotionBlur(false);
	C->ShowFlags.SetBloom(false);
	C->ShowFlags.SetLensFlares(false);
	C->ShowFlags.SetEyeAdaptation(!bManualExposure);
	if (bManualExposure)
	{
		C->PostProcessSettings.bOverride_AutoExposureMethod = true;
		C->PostProcessSettings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
		C->PostProcessSettings.bOverride_AutoExposureBias = true;
		C->PostProcessSettings.AutoExposureBias = ExposureEV;
		C->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		C->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
	}
	C->PostProcessBlendWeight = 1.f;

	Streaming = NewObject<UWorldPartitionStreamingSourceComponent>(Capture, TEXT("DLMapBakeStreaming"));
	Streaming->RegisterComponent();

	bRunning = true;
	JobIndex = 0;
	BakeStart = FPlatformTime::Seconds();
	UE_LOG(LogTemp, Display, TEXT("dl.Map.Bake: %d tiles, %.2f m/px, %d px, levels 0..%d, out %s"), Jobs.Num(), MetersPerPx, TileTexels, MaxLevel, *OutDir);
	BeginJob();
}

void UDLMapBakeSubsystem::BeginJob()
{
	const FJob& J = Jobs[JobIndex];
	const float TileM = TileTexels * MetersPerPx * float(1 << J.Level);
	const FVector Centre(OriginCm.X + (J.X + 0.5) * TileM * 100.0, OriginCm.Y + (J.Y + 0.5) * TileM * 100.0, CaptureZ);
	Capture->SetActorLocation(Centre);
	USceneCaptureComponent2D* C = Capture->GetCaptureComponent2D();
	C->OrthoWidth = TileM * 100.f;
	if (Streaming)
	{
		// Load what the tile shows. The source sits at the tile centre (World Partition grids are 2D).
		Streaming->DisableStreamingSource();
		FStreamingSourceShape Shape;
		Shape.bUseGridLoadingRange = false;   // our own radius: the whole tile, whatever the grid's loading range is
		Shape.LoadingRangeScale = 1.f;
		Shape.Radius = TileM * 100.f * 0.75f;
		// Shapes is an editor property (not public in every engine version): set it through reflection.
		if (FArrayProperty* Prop = FindFProperty<FArrayProperty>(UWorldPartitionStreamingSourceComponent::StaticClass(), TEXT("Shapes")))
		{
			TArray<FStreamingSourceShape>* Arr = Prop->ContainerPtrToValuePtr<TArray<FStreamingSourceShape>>(Streaming.Get());
			Arr->Reset();
			Arr->Add(Shape);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("dl.Map.Bake: no Shapes property: the grid's own loading range is used (bake with a smaller tile= if edges come out empty)."));
		}
		Streaming->EnableStreamingSource();
	}
	Frames = 0;
	SettledFrames = 0;
	bStreamedIn = false;
	JobStart = FPlatformTime::Seconds();
}

void UDLMapBakeSubsystem::Tick(float DeltaTime)
{
	if (!bRunning || !Capture) return;
	++Frames;
	const double Waited = FPlatformTime::Seconds() - JobStart;
	if (!bStreamedIn)
	{
		const bool bDone = Frames > 5 && (!Streaming || Streaming->IsStreamingCompleted());
		if (bDone || Waited > StreamTimeout)
		{
			if (!bDone) UE_LOG(LogTemp, Warning, TEXT("dl.Map.Bake: tile %d streaming timed out after %.0f s, capturing anyway."), JobIndex, Waited);
			bStreamedIn = true;
			IStreamingManager::Get().StreamAllResources(2.f);   // textures / meshes at full detail for the shot
		}
		return;
	}
	if (++SettledFrames < SettleFrames) return;   // LODs, virtual textures, Nanite, Lumen settle
	CaptureJob();
	if (++JobIndex >= Jobs.Num()) { Finish(); return; }
	BeginJob();
}

void UDLMapBakeSubsystem::CaptureJob()
{
	const FJob& J = Jobs[JobIndex];
	USceneCaptureComponent2D* C = Capture->GetCaptureComponent2D();
	C->CaptureScene();
	FlushRenderingCommands();
	FTextureRenderTargetResource* Res = Target->GameThread_GetRenderTargetResource();
	TArray<FColor> Pixels;
	if (!Res || !Res->ReadPixels(Pixels) || Pixels.Num() != TileTexels * TileTexels)
	{
		UE_LOG(LogTemp, Error, TEXT("dl.Map.Bake: read back failed for L%d X%d Y%d."), J.Level, J.X, J.Y);
		return;
	}
	for (FColor& P : Pixels) P.A = 255;
	TArray64<uint8> Png;
	FImageUtils::PNGCompressImageArray(TileTexels, TileTexels, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
	const FString Dir = OutDir / FString::Printf(TEXT("L%d"), J.Level);
	IFileManager::Get().MakeDirectory(*Dir, true);
	const FString File = Dir / FString::Printf(TEXT("T_Map_L%d_X%d_Y%d.png"), J.Level, J.X, J.Y);
	FFileHelper::SaveArrayToFile(Png, *File);
	const double Elapsed = FPlatformTime::Seconds() - BakeStart;
	const double Left = Elapsed / double(JobIndex + 1) * double(Jobs.Num() - JobIndex - 1);
	UE_LOG(LogTemp, Display, TEXT("dl.Map.Bake: %d/%d %s  (about %.0f min left)"), JobIndex + 1, Jobs.Num(), *FPaths::GetCleanFilename(File), Left / 60.0);
}

void UDLMapBakeSubsystem::Finish()
{
	const FString Json = FString::Printf(
		TEXT("{\n  \"world_origin_cm\": [%.1f, %.1f],\n  \"world_size_meters\": %.1f,\n  \"tile_texels\": %d,\n  \"meters_per_texel_l0\": %.4f,\n  \"max_level\": %d,\n  \"tiles\": %d\n}\n"),
		OriginCm.X, OriginCm.Y, WorldMeters, TileTexels, MetersPerPx, MaxLevel, Jobs.Num());
	FFileHelper::SaveStringToFile(Json, *(OutDir / TEXT("bake.json")));
	UE_LOG(LogTemp, Display, TEXT("dl.Map.Bake: done, %d tiles in %.1f min. Next: Tools\\map\\Run_MapImport.bat"), Jobs.Num(), (FPlatformTime::Seconds() - BakeStart) / 60.0);
	Stop(TEXT("finished"));
}

void UDLMapBakeSubsystem::Stop(const TCHAR* Why)
{
	if (!bRunning && !Capture) return;
	bRunning = false;
	if (Streaming) { Streaming->DisableStreamingSource(); Streaming = nullptr; }
	if (Capture) { Capture->Destroy(); Capture = nullptr; }
	Target = nullptr;
	Jobs.Reset();
	UE_LOG(LogTemp, Display, TEXT("dl.Map.Bake: %s."), Why);
}
