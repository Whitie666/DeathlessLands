// Admin / test console commands (authority only: Play Solo, host, or the dedicated server console).
//
//   DL.Glider.Grant [Skin]            give every hero in the world the glider
//   DL.Glider.Upgrade <GU_Id>         add a glider upgrade to every hero
//   DL.Mount.Give <Mount_Id> [Rarity] [Trait,Trait]   equip a mount on every hero (e.g. DL.Mount.Give Mount_DireWolf Legendary PT_Fighter,PT_Medic)
//   DL.Mount.Roll [Count]             roll Count mounts with the real tables and log the spread (default 10000)
//   DL.Fall.Table                     log damage % for 0..40 m with the current DT_FallBands
//   DL.Fall.Log 0|1                   log every landing

#include "Traversal/DLTraversalTypes.h"
#include "Traversal/DLTraversalSettings.h"
#include "Traversal/DLGliderComponent.h"
#include "Traversal/DLMountComponent.h"
#include "Traversal/DLMountLibrary.h"
#include "Traversal/DLFallDamageComponent.h"

#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "HAL/IConsoleManager.h"

namespace DLTraversalConsole
{
	static bool HasAuthority(UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogDLTraversal, Warning, TEXT("DL commands need authority (Play Solo, host, or the dedicated server console)."));
			return false;
		}
		return true;
	}

	static bool ParseRarity(const FString& S, EDLRarity& Out)
	{
		const UEnum* E = StaticEnum<EDLRarity>();
		const int64 V = E ? E->GetValueByNameString(S) : INDEX_NONE;
		if (V == INDEX_NONE) return false;
		Out = static_cast<EDLRarity>(V);
		return true;
	}

	static FAutoConsoleCommandWithWorldAndArgs GliderGrant(TEXT("DL.Glider.Grant"), TEXT("DL.Glider.Grant [Skin]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!HasAuthority(World)) return;
			for (TActorIterator<ACharacter> It(World); It; ++It)
			{
				if (UDLGliderComponent* G = UDLGliderComponent::FindFor(*It)) G->ServerGrantGlider(Args.Num() > 0 ? FName(*Args[0]) : NAME_None);
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs GliderUpgrade(TEXT("DL.Glider.Upgrade"), TEXT("DL.Glider.Upgrade <GU_Id>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!HasAuthority(World) || Args.Num() < 1) return;
			for (TActorIterator<ACharacter> It(World); It; ++It)
			{
				if (UDLGliderComponent* G = UDLGliderComponent::FindFor(*It)) G->ServerAddUpgrade(FName(*Args[0]));
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs MountGive(TEXT("DL.Mount.Give"), TEXT("DL.Mount.Give <Mount_Id> [Rarity] [Trait,Trait]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!HasAuthority(World) || Args.Num() < 1) return;
			EDLRarity Rarity = EDLRarity::Rare;
			if (Args.Num() > 1) ParseRarity(Args[1], Rarity);
			TArray<FName> Traits;
			if (Args.Num() > 2)
			{
				TArray<FString> Parts;
				Args[2].ParseIntoArray(Parts, TEXT(","), true);
				for (const FString& P : Parts) Traits.Add(FName(*P));
			}
			for (TActorIterator<ACharacter> It(World); It; ++It)
			{
				if (UDLMountComponent* M = UDLMountComponent::FindFor(*It))
				{
					M->ServerEquipMount(UDLMountLibrary::MakeMount(FName(*Args[0]), Rarity, Traits, FMath::Rand()));
				}
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs MountRoll(TEXT("DL.Mount.Roll"), TEXT("DL.Mount.Roll [Count]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const int32 N = Args.Num() > 0 ? FMath::Max(1, FCString::Atoi(*Args[0])) : 10000;
			FRandomStream Rng(12345);
			TMap<FName, int32> ByType, ByRarity, ByTraitCount;
			for (int32 i = 0; i < N; ++i)
			{
				const FDLMountInstance M = UDLMountLibrary::RollMount(Rng);
				ByType.FindOrAdd(M.MountId)++;
				ByRarity.FindOrAdd(UDLMountLibrary::RarityRowName(M.Rarity))++;
				ByTraitCount.FindOrAdd(FName(*FString::FromInt(M.Traits.Num())))++;
			}
			auto Dump = [N](const TCHAR* Title, const TMap<FName, int32>& Map)
			{
				for (const TPair<FName, int32>& P : Map)
				{
					UE_LOG(LogDLTraversal, Display, TEXT("%s %-20s %6d  %.2f%%"), Title, *P.Key.ToString(), P.Value, 100.0 * P.Value / N);
				}
			};
			Dump(TEXT("type  "), ByType);
			Dump(TEXT("rarity"), ByRarity);
			Dump(TEXT("traits"), ByTraitCount);
		}));

	static FAutoConsoleCommand FallTable(TEXT("DL.Fall.Table"), TEXT("Log fall damage % for 0..40 m"),
		FConsoleCommandDelegate::CreateLambda([]()
		{
			for (int32 H = 0; H <= 40; H += 2)
			{
				const float Pct = UDLFallDamageComponent::ComputeDamagePct(static_cast<float>(H));
				UE_LOG(LogDLTraversal, Display, TEXT("fall %2d m -> %s"), H, Pct >= 9.99f ? TEXT("LETHAL") : *FString::Printf(TEXT("%.1f%% max HP"), Pct * 100.f));
			}
		}));

	static FAutoConsoleCommand FallLog(TEXT("DL.Fall.Log"), TEXT("DL.Fall.Log 0|1"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			GetMutableDefault<UDLTraversalSettings>()->bLogFalls = Args.Num() > 0 && Args[0] == TEXT("1");
		}));
}
