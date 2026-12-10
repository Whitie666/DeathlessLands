// Test console commands for automated multiplayer smoke tests (added with fix pack R2, 4 Dec 2026).
// Not compiled into Shipping. Two kinds:
//   Authority (Play Solo, listen host, dedicated server console):
//     DL.Test.Down <all|N>          put hero N (0-based, by PlayerId order) or every hero into the Downed state
//     DL.Test.KillNearest [Hero N]  the hero (default 0) kills the nearest living enemy with full kill credit (kill XP, loot)
//     DL.Test.UltCharge             fill every hero's ultimate meter (only heroes that learned an ultimate)
//     DL.Test.LearnUltimate [N|all] hero N (default all) learns its starting ultimate ("Ultimate: X" of the creation log)
//                                   in skill slot 12, so UltCharge and the paired ultimate can be tested before level 24
//   Any machine:
//     DL.Test.Heroes                log the world/net mode, then every hero: index, name, life state, free revives, level,
//                                   ult charge, roles, connection, controller
//   Local player (any machine, also a remote client; goes through the normal Server RPCs like a key press):
//     DL.Test.Revive                press "use free revive" while Downed (same call as the G key)
//     DL.Test.PairedInvite          press 9 (slot 12, was F) for the paired ultimate (invites the nearest eligible hero)
//     DL.Test.PairedAnswer <1|0>    accept (1) or decline (0) an incoming paired invite
//     DL.Test.NextTick <command...> run any console command on the next tick (outside a Python call, see below)
//
// Python drivers (smoke test 5 Dec): unreal.SystemLibrary.execute_console_command runs the whole command inside the
// Python plugin's FEditorScriptExecutionGuard, and while it is active AActor::GetFunctionCallspace answers Local for
// EVERY RPC: a Server RPC sent from a client then runs its _Implementation on that client and never reaches the server.
// The free revive defers itself (ADLPlayerController::RequestFreeRevive); the paired commands run one tick later; any
// other client command that sends a Server RPC can be wrapped in DL.Test.NextTick.

#include "CoreSystems/DLCoreTypes.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "Characters/DLHeroCharacter.h"
#include "Characters/DLEnemyCharacter.h"
#include "Abilities/DLSkillComponent.h"
#include "PairedUltimate/DLPairedUltimateComponent.h"

#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/NetConnection.h"
#include "Engine/Player.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

#if !UE_BUILD_SHIPPING

namespace DLTestCmd
{
	static bool NeedAuthority(UWorld* World, const TCHAR* Cmd)
	{
		if (!World || World->GetNetMode() == NM_Client)
		{
			UE_LOG(LogDLCore, Warning, TEXT("%s needs authority (Play Solo, host, or the dedicated server console)."), Cmd);
			return false;
		}
		return true;
	}

	static TArray<ADLHeroCharacter*> SortedHeroes(UWorld* World)
	{
		TArray<ADLHeroCharacter*> Out;
		for (TActorIterator<ADLHeroCharacter> It(World); It; ++It) Out.Add(*It);
		Out.Sort([](const ADLHeroCharacter& A, const ADLHeroCharacter& B)
		{
			const APlayerState* PA = A.GetPlayerState(); const APlayerState* PB = B.GetPlayerState();
			return (PA ? PA->GetPlayerId() : MAX_int32) < (PB ? PB->GetPlayerId() : MAX_int32);
		});
		return Out;
	}

	static APawn* LocalPawn(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		return PC ? PC->GetPawn() : nullptr;
	}

	static const TCHAR* LifeName(const UDLDeathComponent* D)
	{
		if (!D) return TEXT("NoDeathComp");
		if (D->IsDowned()) return TEXT("Downed");
		return D->IsAliveState() ? TEXT("Alive") : TEXT("Dead");
	}

	static const TCHAR* NetModeName(ENetMode Mode)
	{
		switch (Mode)
		{
		case NM_Standalone: return TEXT("Standalone");
		case NM_DedicatedServer: return TEXT("DedicatedServer");
		case NM_ListenServer: return TEXT("ListenServer");
		case NM_Client: return TEXT("Client");
		default: return TEXT("?");
		}
	}

	/** Where a call of this RPC would go right now: Remote (sent), Local (runs here), Absorbed (dropped). */
	static FString CallspaceOf(UObject* Obj, const TCHAR* FunctionName)
	{
		UFunction* Func = Obj ? Obj->FindFunction(FName(FunctionName)) : nullptr;
		if (!Func) return TEXT("n/a");
		const int32 CS = Obj->GetFunctionCallspace(Func, nullptr);
		if (CS == FunctionCallspace::Absorbed) return TEXT("Absorbed");
		if (CS == (FunctionCallspace::Remote | FunctionCallspace::Local)) return TEXT("Remote+Local");
		return (CS & FunctionCallspace::Remote) ? TEXT("Remote") : TEXT("Local");
	}

	static FString WorldInfo(UWorld* World)
	{
		if (!World) return TEXT("world=null");
		const int32 Type = static_cast<int32>(World->WorldType);
		const TCHAR* TypeName = Type == static_cast<int32>(EWorldType::Game) ? TEXT("Game")
			: Type == static_cast<int32>(EWorldType::PIE) ? TEXT("PIE")
			: Type == static_cast<int32>(EWorldType::Editor) ? TEXT("Editor") : TEXT("Other");
		return FString::Printf(TEXT("world=%s type=%s(%d) netmode=%s GIsEditor=%d"), *World->GetName(), TypeName, Type,
			NetModeName(World->GetNetMode()), GIsEditor ? 1 : 0);
	}

	static FString PawnNetInfo(APawn* Pawn)
	{
		if (!Pawn) return TEXT("pawn=null");
		const AController* Ctrl = Pawn->GetController();
		return FString::Printf(TEXT("pawn=%s pawnNetMode=%s localRole=%s remoteRole=%s netConnection=%s owner=%s netOwningPlayer=%s controller=%s localController=%d locallyControlled=%d"),
			*Pawn->GetName(), NetModeName(Pawn->GetNetMode()), *UEnum::GetValueAsString(Pawn->GetLocalRole()), *UEnum::GetValueAsString(Pawn->GetRemoteRole()),
			*GetNameSafe(Pawn->GetNetConnection()), *GetNameSafe(Pawn->GetOwner()), *GetNameSafe(Pawn->GetNetOwningPlayer()),
			*GetNameSafe(Ctrl), Ctrl && Ctrl->IsLocalController() ? 1 : 0, Pawn->IsLocallyControlled() ? 1 : 0);
	}

	/** Runs Fn on the next tick, outside a Python call's script execution guard (see the header comment). */
	static void NextTick(UWorld* World, TFunction<void()> Fn)
	{
		if (!World) return;
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(World, [Fn = MoveTemp(Fn)]() { Fn(); }));
	}

	/** DLGameData id of a prototype skill name: "Wrath of Storms" -> "WrathofStorms" (spaces and ' removed). */
	static FName PrototypeSkillId(FName Name)
	{
		return FName(*Name.ToString().Replace(TEXT(" "), TEXT("")).Replace(TEXT("'"), TEXT("")));
	}

	/**
	 * Prototype ultimates (DLGameData.cpp, Ultimate category) whose id is taken in DT_SkillTuning by a NON-ultimate row
	 * (Cataclysm = GreatHammer weapon skill, Avalanche = FrostWarden named skill, BloodMoon = Sickle weapon skill) -> the
	 * pack ultimate that plays the same part. WrathofStorms has its own Ultimate row (R4 pass 2: storm GroundAoE, added
	 * to DT_SkillTuning.csv). BloodMoon (shadow, life leech) has no pack counterpart yet and falls back to any ultimate.
	 */
	static FName PackUltimateForPrototype(FName PrototypeId)
	{
		static const TMap<FName, FName> Map = {
			{ FName(TEXT("Cataclysm")), FName(TEXT("ULT_Ember_Supernova")) },	// fire self AoE, 9 m -> fire nova
			{ FName(TEXT("Avalanche")), FName(TEXT("ULT_Tide_Tsunami")) },		// cold area crash -> the water wave (no frost ultimate in the pack)
		};
		const FName* Found = Map.Find(PrototypeId);
		return Found ? *Found : NAME_None;
	}

	/** The starting ultimate's skill name in the pack's tuning table (Ultimate rows only), its mapped pack ultimate, or any pack ultimate. */
	static TArray<FName> UltimateCandidates(UWorld* World, FName Wanted)
	{
		TArray<FName> Out;
		const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(World);
		// Only Ultimate rows: LearnUltimateNow takes any tuning row, and three prototype ids name weapon / named skills.
		auto IsUltimateRow = [Data](FName N) { const FDLSkillTuningRow* T = Data ? Data->GetTuning(N) : nullptr; return T && T->Source == EDLSkillSource::Ultimate; };
		if (!Wanted.IsNone())
		{
			const FName WantedId = PrototypeSkillId(Wanted); // "Blood Moon" -> "BloodMoon"
			for (const FName N : { Wanted, WantedId, PackUltimateForPrototype(WantedId) })
			{
				if (!N.IsNone() && IsUltimateRow(N)) { Out.AddUnique(N); }
			}
		}
		if (Data)
		{
			for (const FName& N : Data->GetAllSkillNames())
			{
				if (IsUltimateRow(N)) { Out.AddUnique(N); }
			}
		}
		return Out;
	}

	static FAutoConsoleCommandWithWorldAndArgs Down(TEXT("DL.Test.Down"), TEXT("DL.Test.Down <all|N>: put hero N (PlayerId order) or all heroes into Downed."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!NeedAuthority(World, TEXT("DL.Test.Down"))) return;
			const TArray<ADLHeroCharacter*> Heroes = SortedHeroes(World);
			const bool bAll = Args.Num() == 0 || Args[0].Equals(TEXT("all"), ESearchCase::IgnoreCase);
			const int32 Index = bAll ? INDEX_NONE : FCString::Atoi(*Args[0]);
			for (int32 i = 0; i < Heroes.Num(); ++i)
			{
				if (!bAll && i != Index) continue;
				if (UDLDeathComponent* D = UDLDeathComponent::FindFor(Heroes[i]))
				{
					D->HandleLethalDamage(nullptr);
					UE_LOG(LogDLCore, Log, TEXT("DL.Test.Down: hero %d %s -> %s"), i, *Heroes[i]->GetName(), LifeName(D));
				}
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs KillNearest(TEXT("DL.Test.KillNearest"), TEXT("DL.Test.KillNearest [HeroIndex]: that hero kills the nearest living enemy (full kill credit)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!NeedAuthority(World, TEXT("DL.Test.KillNearest"))) return;
			const TArray<ADLHeroCharacter*> Heroes = SortedHeroes(World);
			const int32 Index = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			if (!Heroes.IsValidIndex(Index)) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.KillNearest: no hero %d"), Index); return; }
			ADLHeroCharacter* Hero = Heroes[Index];
			ADLEnemyCharacter* Best = nullptr; double BestD2 = TNumericLimits<double>::Max();
			for (TActorIterator<ADLEnemyCharacter> It(World); It; ++It)
			{
				if (It->IsDead()) continue;
				const double D2 = FVector::DistSquared(It->GetActorLocation(), Hero->GetActorLocation());
				if (D2 < BestD2) { BestD2 = D2; Best = *It; }
			}
			if (!Best) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.KillNearest: no living enemy in the world")); return; }
			const int32 HeroLevelBefore = Hero->GetCharacterLevel();
			Hero->DealDamageTo(Best, Best->GetMaxHealth() * 10.f + 1000000.f, false);
			UE_LOG(LogDLCore, Log, TEXT("DL.Test.KillNearest: hero %d %s hit %s at %.0f m -> dead=%d (hero level %d -> %d)"),
				Index, *Hero->GetName(), *Best->GetName(), FMath::Sqrt(BestD2) / 100.0, Best->IsDead() ? 1 : 0, HeroLevelBefore, Hero->GetCharacterLevel());
		}));

	static FAutoConsoleCommandWithWorld UltCharge(TEXT("DL.Test.UltCharge"), TEXT("Fill every hero's ultimate meter (heroes with a learned ultimate)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (!NeedAuthority(World, TEXT("DL.Test.UltCharge"))) return;
			for (ADLHeroCharacter* H : SortedHeroes(World))
			{
				if (UDLSkillComponent* S = UDLSkillComponent::FindFor(H))
				{
					S->AddUltimateCharge(100.f);
					UE_LOG(LogDLCore, Log, TEXT("DL.Test.UltCharge: %s -> %.2f"), *H->GetName(), S->GetUltimateCharge());
				}
			}
		}));

	static FAutoConsoleCommandWithWorldAndArgs LearnUltimate(TEXT("DL.Test.LearnUltimate"), TEXT("DL.Test.LearnUltimate [HeroIndex|all]: the hero learns its starting ultimate (creation log 'Ultimate: X') in skill slot 12."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!NeedAuthority(World, TEXT("DL.Test.LearnUltimate"))) return;
			const TArray<ADLHeroCharacter*> Heroes = SortedHeroes(World);
			const bool bAll = Args.Num() == 0 || Args[0].Equals(TEXT("all"), ESearchCase::IgnoreCase);
			const int32 Index = bAll ? INDEX_NONE : FCString::Atoi(*Args[0]);
			if (!bAll && !Heroes.IsValidIndex(Index)) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.LearnUltimate: no hero %d"), Index); return; }
			for (int32 i = 0; i < Heroes.Num(); ++i)
			{
				if (!bAll && i != Index) continue;
				ADLHeroCharacter* Hero = Heroes[i];
				UDLSkillComponent* S = UDLSkillComponent::FindFor(Hero);
				if (!S) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.LearnUltimate: hero %d %s has no skill component"), i, *Hero->GetName()); continue; }
				const FName Wanted = Hero->GetStartingUltimate();
				FName Got = NAME_None;
				for (const FName& Candidate : UltimateCandidates(World, Wanted))
				{
					if (S->LearnUltimateNow(Candidate)) { Got = Candidate; break; }
				}
				if (Got.IsNone())
				{
					UE_LOG(LogDLCore, Warning, TEXT("DL.Test.LearnUltimate: hero %d %s: no tuning row for '%s' and no pack ultimate to fall back on"), i, *Hero->GetName(), *Wanted.ToString());
					continue;
				}
				const FName WantedId = PrototypeSkillId(Wanted);
				const TCHAR* How = (Got == Wanted || Got == WantedId) ? TEXT("")
					: (Got == PackUltimateForPrototype(WantedId) ? TEXT(", mapped: that id is not an Ultimate row") : TEXT(", fallback: no Ultimate tuning row under that name"));
				UE_LOG(LogDLCore, Log, TEXT("DL.Test.LearnUltimate: hero %d %s learned %s in slot %d (starting ultimate '%s'%s), ult=%.2f"),
					i, *Hero->GetName(), *Got.ToString(), UDLSkillComponent::UltimateInput, *Wanted.ToString(), How, S->GetUltimateCharge());
			}
		}));

	static FAutoConsoleCommandWithWorld HeroesCmd(TEXT("DL.Test.Heroes"), TEXT("Log the world and net mode, then every hero: index, name, life state, free revives, level, ultimate charge, roles, connection."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (!World) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.Heroes: no world")); return; }
			APlayerController* PC = World->GetFirstPlayerController();
			UE_LOG(LogDLCore, Log, TEXT("DL.Test.Heroes: %s firstPC=%s localController=%d rpcCallspace=%s"), *WorldInfo(World),
				*GetNameSafe(PC), PC && PC->IsLocalController() ? 1 : 0, *CallspaceOf(PC, TEXT("Server_RequestFreeRevive")));
			const TArray<ADLHeroCharacter*> Heroes = SortedHeroes(World);
			for (int32 i = 0; i < Heroes.Num(); ++i)
			{
				const UDLDeathComponent* D = UDLDeathComponent::FindFor(Heroes[i]);
				const UDLSkillComponent* S = UDLSkillComponent::FindFor(Heroes[i]);
				UE_LOG(LogDLCore, Log, TEXT("DL.Test.Heroes: %d %s life=%s revives=%d level=%d ult=%.2f ultSkill=%s local=%d %s"), i, *Heroes[i]->GetName(),
					LifeName(D), D ? D->GetFreeRevives() : -1, Heroes[i]->GetCharacterLevel(), S ? S->GetUltimateCharge() : -1.f,
					S ? *S->GetSkillInSlot(UDLSkillComponent::UltimateInput).ToString() : TEXT("-"),
					Heroes[i]->IsLocallyControlled() ? 1 : 0, *PawnNetInfo(Heroes[i]));
			}
		}));

	static FAutoConsoleCommandWithWorld Revive(TEXT("DL.Test.Revive"), TEXT("Local player: use the free revive while Downed (same as the key)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			APawn* Pawn = LocalPawn(World);
			// rpcCallspace / deathRpcCallspace "Local" on a client = the request would run here instead of on the server.
			UE_LOG(LogDLCore, Log, TEXT("DL.Test.Revive: %s pc=%s localController=%d rpcCallspace=%s deathRpcCallspace=%s %s"), *WorldInfo(World),
				*GetNameSafe(PC), PC && PC->IsLocalController() ? 1 : 0, *CallspaceOf(PC, TEXT("Server_RequestFreeRevive")),
				*CallspaceOf(UDLDeathComponent::FindFor(Pawn), TEXT("ServerUseFreeRevive")), *PawnNetInfo(Pawn));
			if (!Pawn) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.Revive: no local pawn")); return; }
			UDLDeathComponent* D = UDLDeathComponent::FindFor(Pawn);
			if (!D) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.Revive: no local hero with a death component")); return; }
			UE_LOG(LogDLCore, Log, TEXT("DL.Test.Revive: %s requests free revive (state %s, revives %d)"), *Pawn->GetName(), LifeName(D), D->GetFreeRevives());
			D->RequestUseFreeRevive();
			UE_LOG(LogDLCore, Log, TEXT("DL.Test.Revive: right after the request %s is %s with %d revives (a client must still show the old state)"),
				*Pawn->GetName(), LifeName(D), D->GetFreeRevives());
			// The server's answer arrives by replication; log what this machine sees a little later.
			FTimerHandle After;
			World->GetTimerManager().SetTimer(After, FTimerDelegate::CreateWeakLambda(D, [D]()
			{
				UE_LOG(LogDLCore, Log, TEXT("DL.Test.Revive: 1 s later %s is %s with %d revives"), *GetNameSafe(D->GetOwner()), LifeName(D), D->GetFreeRevives());
			}), 1.f, false);
		}));

	static FAutoConsoleCommandWithWorld PairedInvite(TEXT("DL.Test.PairedInvite"), TEXT("Local player: press the paired ultimate key (invites the nearest eligible hero)."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			UE_LOG(LogDLCore, Log, TEXT("DL.Test.PairedInvite: %s (runs next tick)"), *WorldInfo(World));
			NextTick(World, [World]()
			{
				APawn* Pawn = LocalPawn(World);
				UDLPairedUltimateComponent* P = Pawn ? UDLPairedUltimateComponent::FindFor(Pawn) : nullptr;
				if (!P) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.PairedInvite: no local paired-ultimate component")); return; }
				const bool bSent = P->TryPairedUltimateInput();
				UE_LOG(LogDLCore, Log, TEXT("DL.Test.PairedInvite: %s sent=%d candidate=%s"), *Pawn->GetName(), bSent ? 1 : 0,
					P->GetCandidate() ? *P->GetCandidate()->GetName() : TEXT("none"));
			});
		}));

	static FAutoConsoleCommandWithWorldAndArgs NextTickCmd(TEXT("DL.Test.NextTick"), TEXT("DL.Test.NextTick <command...>: run a console command on the next tick, outside a Python call (its Server RPCs are then really sent)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const FString Cmd = FString::Join(Args, TEXT(" "));
			if (!World || Cmd.IsEmpty()) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.NextTick: no world or no command")); return; }
			NextTick(World, [World, Cmd]()
			{
				UE_LOG(LogDLCore, Log, TEXT("DL.Test.NextTick: %s"), *Cmd);
				if (APlayerController* PC = World->GetFirstPlayerController()) { PC->ConsoleCommand(Cmd, true); }
				else if (GEngine) { GEngine->Exec(World, *Cmd); }
			});
		}));

	static FAutoConsoleCommandWithWorldAndArgs PairedAnswer(TEXT("DL.Test.PairedAnswer"), TEXT("DL.Test.PairedAnswer <1|0>: local player accepts or declines the incoming paired invite."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const bool bAccept = Args.Num() == 0 || FCString::Atoi(*Args[0]) != 0;
			UE_LOG(LogDLCore, Log, TEXT("DL.Test.PairedAnswer: %s (runs next tick)"), *WorldInfo(World));
			NextTick(World, [World, bAccept]()
			{
				APawn* Pawn = LocalPawn(World);
				UDLPairedUltimateComponent* P = Pawn ? UDLPairedUltimateComponent::FindFor(Pawn) : nullptr;
				if (!P || !P->HasIncomingInvite()) { UE_LOG(LogDLCore, Warning, TEXT("DL.Test.PairedAnswer: no incoming invite")); return; }
				P->AnswerInvite(bAccept);
				UE_LOG(LogDLCore, Log, TEXT("DL.Test.PairedAnswer: %s answered %d"), *Pawn->GetName(), bAccept ? 1 : 0);
			});
		}));
}

#endif // !UE_BUILD_SHIPPING
