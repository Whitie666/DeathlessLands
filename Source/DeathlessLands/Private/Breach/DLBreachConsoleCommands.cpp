// DeathlessLands - admin / test commands for Breaches and raids. Run them on the server
// (Play Solo / listen server: the normal console; dedicated server: the server console window).
//   DL.Breach.List                         open Breaches, raids, towns, clock
//   DL.Breach.Gate [MinLevel]              level gate state (Whitie 7 Dec: Breaches only once a hero online is lvl 10);
//                                          a number changes the threshold until restart (0 = off), the ini keeps 10
//   DL.Breach.Open [Tier] [Region]         open one now near the first player (Tier I..V, S, SS)
//   DL.Breach.Expire <BreachId>            run the expiry rules now (collapse or overflow)
//   DL.Breach.Scripted <QuestTag> [Tier]   quest Breach at the first player (Q_Y04: Breach_Scripted_TierI)
//   DL.Raid.Start <S|SS> [TownId]          raid / SS march from a fake Breach 300 m from the first player
//   DL.Raid.Skip                           every raid jumps to its next phase
//   DL.Time.Advance <seconds>              push the active clock (Breach timers, respawns, world bosses)
//   DL.RareBoss.Spawn [Row]                spawn a rare boss now
//   DL.Town.Wipe <TownId> / DL.Town.Restore <TownId>
//   DL.World.Save                          write the world-events save now
#include "Breach/DLBreachPortal.h"
#include "Breach/DLBreachSettings.h"
#include "Breach/DLBreachSpawn.h"
#include "Breach/DLTown.h"
#include "Breach/DLTownRaid.h"
#include "Breach/DLWorldDirectorSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLBreachCmd, Log, All);

namespace
{
	UDLWorldDirectorSubsystem* Dir(UWorld* World)
	{
		UDLWorldDirectorSubsystem* D = World ? UDLWorldDirectorSubsystem::Get(World) : nullptr;
		if (!D || World->GetNetMode() == NM_Client) { UE_LOG(LogDLBreachCmd, Warning, TEXT("Run this on the server.")); return nullptr; }
		return D;
	}

	bool ParseTier(const FString& S, EDLBreachTier& Out)
	{
		static const TCHAR* Names[] = { TEXT("I"), TEXT("II"), TEXT("III"), TEXT("IV"), TEXT("V"), TEXT("S"), TEXT("SS") };
		for (int32 i = 0; i < 7; ++i) { if (S.Equals(Names[i], ESearchCase::IgnoreCase)) { Out = static_cast<EDLBreachTier>(i); return true; } }
		return false;
	}

	APawn* FirstPlayer(const UDLWorldDirectorSubsystem* D)
	{
		for (const TWeakObjectPtr<APawn>& W : D->GetPlayerPawns()) { if (W.IsValid()) { return W.Get(); } }
		return nullptr;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GDLBreachList(
	TEXT("DL.Breach.List"), TEXT("List open Breaches, raids and the world clock."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDLWorldDirectorSubsystem* D = Dir(World)) { UE_LOG(LogDLBreachCmd, Display, TEXT("%s"), *D->DebugDump()); }
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLBreachGate(
	TEXT("DL.Breach.Gate"), TEXT("DL.Breach.Gate [MinLevel]  show the level gate; a number sets the threshold until restart (0 = off)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLWorldDirectorSubsystem* D = Dir(World);
		if (!D) { return; }
		if (Args.Num() > 0 && Args[0].IsNumeric())
		{
			GetMutableDefault<UDLBreachSettings>()->MinHeroLevelForBreaches = FMath::Max(0, FCString::Atoi(*Args[0]));
		}
		const int32 Need = UDLBreachSettings::Get()->MinHeroLevelForBreaches;
		FString Heroes;
		for (const TWeakObjectPtr<APawn>& W : D->GetPlayerPawns())
		{
			if (const APawn* P = W.Get()) { Heroes += FString::Printf(TEXT(" %s=%d"), *P->GetName(), D->GetHeroLevel(P)); }
		}
		UE_LOG(LogDLBreachCmd, Display, TEXT("Breach level gate %s: highest hero online %d, needs %d%s (scripted quest Breaches %s). Heroes:%s"),
			D->IsBreachGateOpen() ? TEXT("OPEN") : TEXT("CLOSED"), D->GetHighestHeroLevel(), Need,
			Need <= 1 ? TEXT(" (gate off)") : TEXT(""),
			UDLBreachSettings::Get()->bGateScriptedBreaches ? TEXT("gated") : TEXT("always allowed"),
			Heroes.IsEmpty() ? TEXT(" none on the map") : *Heroes);
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLBreachOpen(
	TEXT("DL.Breach.Open"), TEXT("DL.Breach.Open [Tier=roll] [Region=near the first player]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLWorldDirectorSubsystem* D = Dir(World);
		if (!D) { return; }
		EDLBreachTier Tier = EDLBreachTier::I;
		const bool bTier = Args.Num() > 0 && ParseTier(Args[0], Tier);
		const APawn* P = FirstPlayer(D);
		const FName Owner = P ? D->GetRegionAt(P->GetActorLocation()) : NAME_None;
		const FName Region = Args.Num() > 1 ? FName(*Args[1]) : NAME_None;
		ADLBreachPortal* Portal = D->OpenBreach(Owner, Region, bTier, Tier);
		UE_LOG(LogDLBreachCmd, Display, TEXT("%s"), Portal ? *FString::Printf(TEXT("Opened Breach %d at %s"), Portal->GetBreachId(), *Portal->GetActorLocation().ToString())
			: TEXT("No Breach opened (no free anchor? place them with code/breaches/ue_python/place_breach_world.py)"));
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLBreachExpire(
	TEXT("DL.Breach.Expire"), TEXT("DL.Breach.Expire <BreachId>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDLWorldDirectorSubsystem* D = Dir(World); D && Args.Num() > 0) { D->ForceExpire(FCString::Atoi(*Args[0])); }
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLBreachScripted(
	TEXT("DL.Breach.Scripted"), TEXT("DL.Breach.Scripted <QuestTag> [Tier=I]  (opens 15 m in front of the first player)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLWorldDirectorSubsystem* D = Dir(World);
		const APawn* P = D ? FirstPlayer(D) : nullptr;
		if (!P || Args.Num() < 1) { return; }
		EDLBreachTier Tier = EDLBreachTier::I;
		if (Args.Num() > 1) { ParseTier(Args[1], Tier); }
		D->OpenScriptedBreach(FName(*Args[0]), P->GetActorLocation() + P->GetActorForwardVector() * 1500.f, Tier);
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLRaidStart(
	TEXT("DL.Raid.Start"), TEXT("DL.Raid.Start <S|SS> [TownId]  (fake Breach 300 m from the first player)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLWorldDirectorSubsystem* D = Dir(World);
		const APawn* P = D ? FirstPlayer(D) : nullptr;
		if (!P) { return; }
		EDLBreachTier Tier = EDLBreachTier::S;
		if (Args.Num() > 0) { ParseTier(Args[0], Tier); }
		const FName Town = Args.Num() > 1 ? FName(*Args[1]) : NAME_None;
		const ADLTownRaid* R = D->AdminStartRaid(Tier, Town, P->GetActorLocation() + P->GetActorForwardVector() * 30000.f);
		UE_LOG(LogDLBreachCmd, Display, TEXT("%s"), R ? TEXT("Raid started.") : TEXT("No raid: place an ADLTown (and lanes) first."));
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLRaidSkip(
	TEXT("DL.Raid.Skip"), TEXT("Every running raid jumps to its next phase."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDLWorldDirectorSubsystem* D = Dir(World))
		{
			for (const TWeakObjectPtr<ADLTownRaid>& W : D->GetRaids()) { if (W.IsValid()) { W->AdminSkipPhase(); } }
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLTimeAdvance(
	TEXT("DL.Time.Advance"), TEXT("DL.Time.Advance <seconds>  (active clock: Breach timers, NPC respawns, world bosses)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDLWorldDirectorSubsystem* D = Dir(World); D && Args.Num() > 0) { D->AdminAdvance(FCString::Atod(*Args[0])); }
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLRareBoss(
	TEXT("DL.RareBoss.Spawn"), TEXT("DL.RareBoss.Spawn [DT_RareBosses row]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDLWorldDirectorSubsystem* D = Dir(World)) { D->SpawnRareBoss(Args.Num() > 0 ? FName(*Args[0]) : NAME_None); }
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLTownWipe(
	TEXT("DL.Town.Wipe"), TEXT("DL.Town.Wipe <TownId>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLWorldDirectorSubsystem* D = Dir(World);
		if (ADLTown* T = (D && Args.Num() > 0) ? D->FindTown(FName(*Args[0])) : nullptr) { T->WipeTown(); }
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLTownRestore(
	TEXT("DL.Town.Restore"), TEXT("DL.Town.Restore <TownId>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UDLWorldDirectorSubsystem* D = Dir(World);
		if (ADLTown* T = (D && Args.Num() > 0) ? D->FindTown(FName(*Args[0])) : nullptr) { T->RestoreTown(); }
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLWorldSave(
	TEXT("DL.World.Save"), TEXT("Write the world-events save now."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (UDLWorldDirectorSubsystem* D = Dir(World)) { D->SaveNow(); }
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLBossNames(
	TEXT("DL.Boss.Names"), TEXT("DL.Boss.Names <Tier I..SS> [Count=10] [Theme TH_*] [Context=BreachWarden] [EnemyId]  (prints rolled boss names, spawns nothing)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FName Tier = Args.Num() > 0 ? FName(*Args[0]) : FName(TEXT("III"));
		const int32 Count = Args.Num() > 1 ? FMath::Clamp(FCString::Atoi(*Args[1]), 1, 100) : 10;
		const FName Theme = Args.Num() > 2 ? FName(*Args[2]) : NAME_None;
		const FName Context = Args.Num() > 3 ? FName(*Args[3]) : FName(TEXT("BreachWarden"));
		for (int32 i = 0; i < Count; ++i)
		{
			FDLBreachSpawnRequest Req;
			Req.EnemyId = Args.Num() > 4 ? FName(*Args[4]) : FName(TEXT("Elite_BreachWarlordLesser"));
			const FDLBossAffixRoll R = DLBreachSpawn::RollBoss(World, Req, Context, Tier, Theme, FMath::Rand());
			UE_LOG(LogTemp, Display, TEXT("[%s %s] %s  (%s / %s)  HP x%.2f  DMG x%.2f  loot +%.0f%%"), *Context.ToString(), *Tier.ToString(),
				*R.DisplayName.ToString(), *R.PrefixId.ToString(), *R.SuffixId.ToString(), R.HPMult, R.DamageMult, R.LootRarityBonus * 100.f);
		}
	}));
