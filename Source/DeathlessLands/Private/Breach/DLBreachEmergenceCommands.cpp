// DeathlessLands - test commands for the Breach emergence (run on the server: Play Solo console is fine).
//   DL.Breach.Emerge [Tier=III] [Distance_m=35]   open a test Breach in front of the first player (no anchor needed)
//   DL.Breach.EmergeReplay                         sink every Breach within 500 m and play the sequence again
//   DL.Breach.Expire <BreachId>                    (Breach pack) collapse it: plays the sink
//   DL.Breach.EmergeCapture [Tier] [Dist] [t1,t2..] open one and take HighResShots during the sequence
//   dl.Breach.ShakeScale 0..2                      camera shake multiplier (client cvar)
#include "Breach/DLBreachEmergence.h"
#include "Breach/DLBreachPortal.h"
#include "Breach/DLWorldDirectorSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLBreachEmergeCmd, Log, All);

namespace DLEmergeCmd
{
	APawn* FirstPawn(UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_Client) { UE_LOG(LogDLBreachEmergeCmd, Warning, TEXT("Run this on the server.")); return nullptr; }
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			if (APlayerController* PC = It->Get()) { if (APawn* P = PC->GetPawn()) { return P; } }
		}
		UE_LOG(LogDLBreachEmergeCmd, Warning, TEXT("No player pawn."));
		return nullptr;
	}

	bool ParseTierName(const FString& S, EDLBreachTier& Out)
	{
		static const TCHAR* Names[] = { TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV"), TEXT("V"), TEXT("S"), TEXT("SS") };
		for (int32 i = 0; i < 7; ++i) { if (S.Equals(Names[i], ESearchCase::IgnoreCase)) { Out = static_cast<EDLBreachTier>(i); return true; } }
		return false;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GDLBreachEmerge(
	TEXT("DL.Breach.Emerge"), TEXT("DL.Breach.Emerge [Tier=III] [Distance_m=35]: test Breach in front of the first player."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APawn* P = DLEmergeCmd::FirstPawn(World);
		UDLWorldDirectorSubsystem* D = World ? UDLWorldDirectorSubsystem::Get(World) : nullptr;
		if (!P || !D) { return; }
		EDLBreachTier Tier = EDLBreachTier::III;
		if (Args.Num() > 0 && !DLEmergeCmd::ParseTierName(Args[0], Tier)) { UE_LOG(LogDLBreachEmergeCmd, Warning, TEXT("Tier must be I..V, S or SS")); return; }
		const float Dist = Args.Num() > 1 ? FCString::Atof(*Args[1]) * 100.f : 3500.f;
		FVector Fwd = P->GetActorForwardVector().GetSafeNormal2D();
		if (Fwd.IsNearlyZero()) { Fwd = FVector::ForwardVector; }
		const FVector Approx = P->GetActorLocation() + Fwd * Dist;
		FHitResult Hit;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(DLBreachEmergeCmd), false, P);
		const FVector Loc = World->LineTraceSingleByChannel(Hit, Approx + FVector(0, 0, 5000), Approx - FVector(0, 0, 20000), ECC_WorldStatic, Q) ? Hit.ImpactPoint : Approx;
		static int32 Counter = 0;
		const FName Tag(*FString::Printf(TEXT("Breach_EmergeTest_%d"), ++Counter));
		if (ADLBreachPortal* Portal = D->OpenScriptedBreach(Tag, Loc, Tier, 0, 20.f))
		{
			UE_LOG(LogDLBreachEmergeCmd, Display, TEXT("Test Breach %d (Tier %s) at %s"), Portal->GetBreachId(), *DLBreach::TierRowName(Tier).ToString(), *Loc.ToCompactString());
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLBreachEmergeReplay(
	TEXT("DL.Breach.EmergeReplay"), TEXT("Play the emergence again on every Breach within 500 m of the first player."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		APawn* P = DLEmergeCmd::FirstPawn(World);
		if (!P) { return; }
		int32 N = 0;
		for (TActorIterator<ADLBreachPortal> It(World); It; ++It)
		{
			if (FVector::Dist(It->GetActorLocation(), P->GetActorLocation()) > 50000.f) { continue; }
			if (UDLBreachEmergenceComponent* E = It->FindComponentByClass<UDLBreachEmergenceComponent>()) { E->ServerReplay(); ++N; }
		}
		UE_LOG(LogDLBreachEmergeCmd, Display, TEXT("Replayed %d Breach emergence(s)."), N);
	}));

// Screenshots for visual checks: opens a test Breach and takes HighResShots through the sequence
// (Saved/Screenshots/...). Times are seconds after the open; default covers tremor, rise, ignite and open.
static FAutoConsoleCommandWithWorldAndArgs GDLBreachEmergeCapture(
	TEXT("DL.Breach.EmergeCapture"), TEXT("DL.Breach.EmergeCapture [Tier=III] [Distance_m=35] [Times=2,5,8,11,14,20]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_DedicatedServer) { return; }
		TArray<FString> OpenArgs;
		if (Args.Num() > 0) { OpenArgs.Add(Args[0]); }
		if (Args.Num() > 1) { OpenArgs.Add(Args[1]); }
		FString Cmd = TEXT("DL.Breach.Emerge");
		for (const FString& A : OpenArgs) { Cmd += TEXT(" ") + A; }
		GEngine->Exec(World, *Cmd);
		TArray<FString> TimeStrs;
		(Args.Num() > 2 ? Args[2] : FString(TEXT("2,5,8,11,14,20"))).ParseIntoArray(TimeStrs, TEXT(","));
		TWeakObjectPtr<UWorld> WeakWorld(World);
		for (const FString& T : TimeStrs)
		{
			const float Sec = FMath::Max(0.1f, FCString::Atof(*T));
			FTimerHandle H;
			World->GetTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([WeakWorld, Sec]()
			{
				if (UWorld* W = WeakWorld.Get())
				{
					UE_LOG(LogDLBreachEmergeCmd, Display, TEXT("Breach capture at %.1f s"), Sec);
					GEngine->Exec(W, TEXT("HighResShot 1920x1080"));
				}
			}), Sec, false);
		}
	}));
