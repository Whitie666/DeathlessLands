// DeathlessLands - console checks for the crafting tables (no inventory needed). Compare with code/crafting/SIM_REPORT.md.
//   DL.Craft.SimForge F_Master 10000    rarity split of a recipe
//   DL.Craft.SimEnchant 3 2000          where an item settles with level-3 stones
//   DL.Craft.RollGems 1 20              20 random Greater gems with their text at level 1 and 20
#include "Crafting/DLCraftingSubsystem.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "Math/RandomStream.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLCraftCmd, Log, All);

static FAutoConsoleCommandWithWorldAndArgs GDLCraftSimForge(
	TEXT("DL.Craft.SimForge"), TEXT("DL.Craft.SimForge <RecipeId> [Count=10000]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLCraftingSubsystem* S = World ? World->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
		const FDLForgeRecipeRow* R = (S && Args.Num()) ? S->FindRecipe(FName(*Args[0])) : nullptr;
		if (!R) { UE_LOG(LogDLCraftCmd, Warning, TEXT("Unknown recipe.")); return; }
		const int32 N = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 10000;
		int32 Counts[6] = { 0 };
		int32 Inspired = 0;
		for (int32 i = 0; i < N; ++i)
		{
			bool bInsp = false;
			++Counts[static_cast<int32>(S->RollForgeRarity(*R, bInsp))];
			Inspired += bInsp ? 1 : 0;
		}
		UE_LOG(LogDLCraftCmd, Display, TEXT("%s x%d: Common %.1f%% Magic %.1f%% Rare %.1f%% Epic %.1f%% Heroic %.1f%% Legendary %.1f%% (Inspired %.1f%%)"),
			*Args[0], N, 100.f * Counts[0] / N, 100.f * Counts[1] / N, 100.f * Counts[2] / N, 100.f * Counts[3] / N, 100.f * Counts[4] / N, 100.f * Counts[5] / N, 100.f * Inspired / N);
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLCraftSimEnchant(
	TEXT("DL.Craft.SimEnchant"), TEXT("DL.Craft.SimEnchant <StoneLevel=1> [Stones=2000]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLCraftingSubsystem* S = World ? World->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
		if (!S) return;
		const int32 Stone = Args.Num() ? FMath::Max(1, FCString::Atoi(*Args[0])) : 1;
		const int32 N = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 2000;
		FRandomStream Rng(FPlatformTime::Cycles());
		int32 L = 0, Peak = 0;
		for (int32 i = 0; i < N; ++i)
		{
			L = Rng.FRand() < S->GetEnchantChance(L) ? L + Stone : FMath::Max(0, L - 1);
			Peak = FMath::Max(Peak, L);
		}
		UE_LOG(LogDLCraftCmd, Display, TEXT("Level-%d stones x%d: ends at +%d, peak +%d"), Stone, N, L, Peak);
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLCraftRollGems(
	TEXT("DL.Craft.RollGems"), TEXT("DL.Craft.RollGems <Grade 0|1|2> [Count=10]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLCraftingSubsystem* S = World ? World->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
		if (!S) return;
		const EDLGemGrade Grade = static_cast<EDLGemGrade>(FMath::Clamp(Args.Num() ? FCString::Atoi(*Args[0]) : 0, 0, 2));
		const int32 N = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 10;
		for (int32 i = 0; i < N; ++i)
		{
			FDLSocketedGem G = S->RollSupportGem(Grade);
			const FString L1 = S->GetGemDescription(G).ToString();
			G.Level = 20;
			UE_LOG(LogDLCraftCmd, Display, TEXT("%s | L1: %s | L20: %s"), *G.GemId.ToString(), *L1, *S->GetGemDescription(G).ToString());
		}
	}));
