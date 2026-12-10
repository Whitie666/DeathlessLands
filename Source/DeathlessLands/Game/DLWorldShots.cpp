#include "Game/DLWorldShots.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "DeathlessLands.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ShaderCompiler.h"
#include "UnrealClient.h"
#include "World/DLWorldSubsystem.h"
#include "World/WorldTypes.h"

ADLWorldShots::ADLWorldShots()
{
	PrimaryActorTick.bCanEverTick = true;
}

void ADLWorldShots::BeginPlay()
{
	Super::BeginPlay();

	Views.Add({ TEXT("00_Hearthmere_ground"), FVector2D(-3000.f, 0.f), 250.f, FRotator(-4.f, 0.f, 0.f) });
	Views.Add({ TEXT("01_Hearthmere_high"), FVector2D(-20000.f, -20000.f), 12000.f, FRotator(-22.f, 45.f, 0.f) });
	// Close looks at the dressing: forest floor, swamp, a river and a lake.
	Views.Add({ TEXT("01b_Hearthmere_street"), FVector2D(0.f, 12000.f), 180.f, FRotator(-2.f, -90.f, 0.f) });
	Views.Add({ TEXT("01c_Hearthmere_south_gate"), FVector2D(0.f, 34000.f), 2500.f, FRotator(-12.f, -90.f, 0.f) });
	Views.Add({ TEXT("01d_Hearthmere_south_bridge"), FVector2D(7000.f, 31000.f), 5000.f, FRotator(-10.f, 168.f, 0.f) });
	Views.Add({ TEXT("02_Forest_Greenvale"), FVector2D(59449.f, 229134.f), 300.f, FRotator(-3.f, 30.f, 0.f) });
	Views.Add({ TEXT("03_Forest_Mirewood"), FVector2D(-233071.f, -22441.f), 300.f, FRotator(-3.f, 200.f, 0.f) });
	Views.Add({ TEXT("04_River_GreyrunWestFork"), FVector2D(-24000.f, 3000.f), 3500.f, FRotator(-45.f, 160.f, 0.f) });
	Views.Add({ TEXT("05_Lake_Witchlight"), FVector2D(-94000.f, 32000.f), 1800.f, FRotator(-10.f, 180.f, 0.f) });
	// Straight down on water: river west of town, Witchlight Pool.
	Views.Add({ TEXT("05a_Mountains"), FVector2D(-179900.f, -194700.f), 30000.f, FRotator(-4.f, -135.f, 0.f) });
	Views.Add({ TEXT("05b_Top_WestFork"), FVector2D(-27000.f, 0.f), 25000.f, FRotator(-89.f, 0.f, 0.f) });
	Views.Add({ TEXT("05c_Top_Witchlight"), FVector2D(-110000.f, 32000.f), 30000.f, FRotator(-89.f, 0.f, 0.f) });
	if (const UDataTable* Regions = LoadObject<UDataTable>(nullptr, TEXT("/Game/Data/World/DT_WorldRegions.DT_WorldRegions")))
	{
		int32 Index = 6;   // region views keep their numbers
		for (const TPair<FName, uint8*>& Pair : Regions->GetRowMap())
		{
			const FWorldRegionsRow* Row = reinterpret_cast<const FWorldRegionsRow*>(Pair.Value);
			// Data is in metres with Y north; Unreal is cm with Y south.
			Views.Add({ FString::Printf(TEXT("%02d_%s"), Index++, *Row->RegionName.Replace(TEXT(" "), TEXT(""))),
				FVector2D(Row->CentreX * 100.f, -Row->CentreY * 100.f), 2500.f, FRotator(-10.f, 30.f, 0.f) });
		}
	}
	// -DLWorldShotsFile=<text file>: replaces the views. One per line: name x_m y_m height_m pitch yaw
	// (data metres, X east and Y north; yaw in Unreal degrees: 0 looks east, 90 south, -90 north). Lines starting with # are skipped.
	FString ViewFile;
	if (FParse::Value(FCommandLine::Get(), TEXT("DLWorldShotsFile="), ViewFile))
	{
		TArray<FString> Lines;
		if (FFileHelper::LoadFileToStringArray(Lines, *ViewFile))
		{
			Views.Reset();
			for (const FString& Line : Lines)
			{
				TArray<FString> Parts;
				Line.TrimStartAndEnd().ParseIntoArrayWS(Parts);
				if (Parts.Num() >= 6 && !Parts[0].StartsWith(TEXT("#")))
				{
					Views.Add({ Parts[0], FVector2D(FCString::Atof(*Parts[1]) * 100.f, -FCString::Atof(*Parts[2]) * 100.f),
						FCString::Atof(*Parts[3]) * 100.f, FRotator(FCString::Atof(*Parts[4]), FCString::Atof(*Parts[5]), 0.f) });
				}
			}
		}
		else
		{
			UE_LOG(LogDeathless, Warning, TEXT("WorldShots: could not read %s"), *ViewFile);
		}
	}
	int32 Max = Views.Num();
	if (FParse::Value(FCommandLine::Get(), TEXT("DLWorldShotsMax="), Max))
	{
		Views.SetNum(FMath::Clamp(Max, 1, Views.Num()));
	}

	Camera = GetWorld()->SpawnActor<ACameraActor>(FVector(0.f, 0.f, 20000.f), FRotator::ZeroRotator);
	if (Camera)
	{
		Camera->GetCameraComponent()->bConstrainAspectRatio = false;
	}
	UE_LOG(LogDeathless, Log, TEXT("WorldShots: %d views"), Views.Num());
}

void ADLWorldShots::PlaceCamera(const FVector& Location, const FRotator& Rotation)
{
	if (!Camera)
	{
		return;
	}
	Camera->SetActorLocationAndRotation(Location, Rotation);
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->GetViewTarget() != Camera)
		{
			PC->SetViewTarget(Camera);
		}
	}
}

void ADLWorldShots::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Views.IsValidIndex(ViewIndex))
	{
		if (StateTime == 0.f)
		{
			UE_LOG(LogDeathless, Log, TEXT("WorldShots: done"));
		}
		StateTime += DeltaSeconds;
		if (StateTime > 2.f)
		{
			FPlatformMisc::RequestExit(false);
		}
		return;
	}

	const FView& View = Views[ViewIndex];
	StateTime += DeltaSeconds;
	const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(this);

	if (!bOnGround)
	{
		// Hover high above the spot so the world streams in around it, until the terrain can be found.
		PlaceCamera(FVector(View.XY.X, View.XY.Y, 120000.f), FRotator(-89.f, 0.f, 0.f));
		float GroundZ = 0.f;
		const bool bFound = WorldRules && StateTime > 1.f && WorldRules->FindGround(View.XY, GroundZ);
		if (bFound || StateTime > 40.f)
		{
			if (!bFound)
			{
				UE_LOG(LogDeathless, Warning, TEXT("WorldShots: no ground at %s"), *View.Name);
				GroundZ = 0.f;
			}
			// Never put the camera under the sea surface.
			PlaceCamera(FVector(View.XY.X, View.XY.Y, FMath::Max(GroundZ, 0.f) + View.HeightAboveGround), View.Rotation);
			UE_LOG(LogDeathless, Log, TEXT("WorldShots: %s ground %.0f cm after %.1f s"), *View.Name, GroundZ, StateTime);
			bOnGround = true;
			StateTime = 0.f;
		}
		return;
	}

	const bool bCompiling = GShaderCompilingManager && GShaderCompilingManager->IsCompiling();
	if (!bShotTaken && ((StateTime > 8.f && !bCompiling) || StateTime > 240.f))
	{
		const FString File = FPaths::ProjectSavedDir() / TEXT("Screenshots") / FString::Printf(TEXT("World_%s.png"), *View.Name);
		FScreenshotRequest::RequestScreenshot(File, false, false);
		UE_LOG(LogDeathless, Log, TEXT("WorldShots: shot %s after %.1f s (compiling=%d)"), *View.Name, StateTime, bCompiling ? 1 : 0);
		bShotTaken = true;
		StateTime = 0.f;
	}
	else if (bShotTaken && StateTime > 1.f)
	{
		++ViewIndex;
		bOnGround = false;
		bShotTaken = false;
		StateTime = 0.f;
	}
}
