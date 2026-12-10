// DeathlessLands - see header. R5 group 5.
#include "Quests/DLQuestRulesSubsystem.h"
#include "Quests/DLQuestRulesSettings.h"
#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestEvents.h"
#include "Quests/DLQuestWorldSubsystem.h"
#include "Crafting/DLDungeonLockoutComponent.h"
#include "Characters/DLHeroCharacter.h"
#include "World/DLWorldSubsystem.h"
#include "World/WorldTypes.h"
#include "WorldSpawn/DLAmbientAgent.h"

#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"

namespace DLQuestRulesPrivate
{
	const FName NAME_QR_ClearDungeon(TEXT("ClearDungeon"));
	const FName NAME_QR_ClearRaid(TEXT("ClearRaid"));
	const FName NAME_QR_Escort(TEXT("Escort"));
	const FName NAME_QR_Chase(TEXT("Chase"));
	const FName NAME_QR_Avoid(TEXT("Avoid"));
	const FName NAME_QR_Catch(TEXT("Catch"));
	const FName NAME_QR_Herd(TEXT("Herd"));
	const FName NAME_QR_Emote(TEXT("Emote"));
	const FName NAME_QR_Break(TEXT("Break"));

	constexpr uint8 QuestRulesRankElite = 2;
	constexpr uint8 QuestRulesRankNamed = 3;
	constexpr uint8 QuestRulesRankBoss = 4;

	/** "Ambient_EscapedPig" -> { "EscapedPig", "Pig" }: what an ambient agent's spawn row id must contain. */
	void QuestRulesAnimalKeywords(FName Target, TArray<FString>& Out)
	{
		FString T = Target.ToString();
		T.RemoveFromStart(TEXT("Ambient_"));
		T.RemoveFromStart(TEXT("AMB_"));
		T.RemoveFromStart(TEXT("WL_"));
		if (T.IsEmpty()) return;
		Out.Add(T);
		for (int32 i = T.Len() - 1; i > 0; --i)
		{
			if (FChar::IsUpper(T[i])) { Out.Add(T.RightChop(i)); break; }
		}
	}

	bool QuestRulesAgentMatches(const ADLAmbientAgent* Agent, const TArray<FString>& Keywords)
	{
		if (!Agent) return false;
		const FString Area = Agent->GetAreaId().ToString();
		for (const FString& K : Keywords)
		{
			if (Area.Contains(K, ESearchCase::IgnoreCase)) return true;
		}
		return false;
	}

	FAutoConsoleCommandWithWorldAndArgs QuestRulesClearCmd(TEXT("DL.Quest.ClearDungeon"),
		TEXT("DL.Quest.ClearDungeon <DungeonId>: reports the dungeon / raid as cleared by the first hero (and starts the lockout)."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			UDLQuestRulesSubsystem* Rules = UDLQuestRulesSubsystem::Get(World);
			const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
			if (!Rules || !GS || !GS->HasAuthority() || Args.Num() < 1 || GS->PlayerArray.Num() == 0) return;
			Rules->ClearDungeon(FName(*Args[0]), GS->PlayerArray[0]);
		}));
}


// ------------------------------------------------------------------------------------------------ listener

void UDLQuestRollListener::HandleLandingRoll(const FDLFallResult& Result)
{
	APlayerState* PS = Hero.Get();
	if (PS && PS->HasAuthority())
	{
		UDLQuestEvents::ReportEvent(PS, TEXT("LandingRoll"), TEXT("Any"));
	}
}

// ------------------------------------------------------------------------------------------------ lifetime

UDLQuestRulesSubsystem* UDLQuestRulesSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLQuestRulesSubsystem>() : nullptr;
}

void UDLQuestRulesSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_Client || !InWorld.IsGameWorld()) return;
	InWorld.GetTimerManager().SetTimer(TickHandle, FTimerDelegate::CreateUObject(this, &UDLQuestRulesSubsystem::ServerTick), 1.f, true, 2.f);
}

void UDLQuestRulesSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld()) World->GetTimerManager().ClearTimer(TickHandle);
	Heroes.Reset();
	RollListeners.Reset();
	Super::Deinitialize();
}

// ------------------------------------------------------------------------------------------------ places

bool UDLQuestRulesSubsystem::ResolvePlace(FName Id, FVector& OutAt, float& OutRadiusCm) const
{
	if (Id.IsNone()) return false;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (const FWorldLocationsRow* L = DB ? DB->FindLocation(Id) : nullptr)
	{
		OutAt = FVector(L->UE_X_cm, L->UE_Y_cm, L->UE_Z_cm);
		OutRadiusCm = L->DiscoverRadius_m * 100.f;
		return true;
	}
	if (const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this))
	{
		if (W->ResolveLocation(Id, OutAt, OutRadiusCm)) return true;
	}
	if (const FDLWaystoneRow* WS = DB ? DB->FindWaystone(Id) : nullptr)
	{
		OutAt = FVector(WS->UE_X_cm, WS->UE_Y_cm, WS->UE_Z_cm);
		OutRadiusCm = 3000.f;
		return true;
	}
	return false;
}

void UDLQuestRulesSubsystem::BuildDungeons()
{
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	if (!DB || DB->GetAllQuestIds().Num() == 0) return;   // tables not loaded yet: try again next tick
	bDungeonsBuilt = true;
	Dungeons.Reset();
	const UDLQuestRulesSettings* S = UDLQuestRulesSettings::Get();

	auto AddArea = [this, S](FName DungeonId, FName LocationId, bool bRaid)
	{
		if (DungeonId.IsNone() || DungeonId.ToString().Contains(TEXT("{"))) return;
		FVector At; float R = 0.f;
		if (!ResolvePlace(LocationId, At, R)) return;
		FDungeonArea* A = Dungeons.FindByPredicate([DungeonId](const FDungeonArea& X) { return X.Id == DungeonId; });
		if (!A) { A = &Dungeons.AddDefaulted_GetRef(); A->Id = DungeonId; }
		A->Center = At;
		A->RadiusCm = R > 0.f ? FMath::Max(R, 3000.f) : S->DefaultDungeonRadius_m * 100.f;
		A->bRaid = bRaid || IsRaidId(DungeonId);
		A->bNoLockout = S->bNoLockoutForRedDungeons && DungeonId.ToString().StartsWith(TEXT("D_Red"));
		if (!(DungeonId.ToString().StartsWith(TEXT("D_")) || IsRaidId(DungeonId))) A->bNoLockout = true;   // open-world "instances" (e.g. Instance_LoneBarrow): quest credit only, no lockout / push-out
	};

	for (const FName& QuestId : DB->GetAllQuestIds())
	{
		const FQuestRow* Q = DB->FindQuest(QuestId);
		if (!Q) continue;
		for (const FQuestObjective& O : Q->Objectives)
		{
			if ((O.Type == DLQuestRulesPrivate::NAME_QR_ClearDungeon || O.Type == DLQuestRulesPrivate::NAME_QR_ClearRaid) && !O.Location.IsNone())
			{
				AddArea(O.Target, O.Location, O.Type == DLQuestRulesPrivate::NAME_QR_ClearRaid);
			}
		}
	}
	for (const TPair<FName, FName>& It : S->ExtraDungeonLocations)
	{
		AddArea(It.Key, It.Value, false);
	}
	UE_LOG(LogTemp, Log, TEXT("DLQuestRules: %d dungeon / raid areas"), Dungeons.Num());
}

void UDLQuestRulesSubsystem::BuildCamps()
{
	bCampsBuilt = true;
	Camps.Reset();
	const UDLQuestRulesSettings* S = UDLQuestRulesSettings::Get();
	const UDataTable* Table = Cast<UDataTable>(S->SettlementsTable.TryLoad());
	if (!Table || Table->GetRowStruct() != FEnemySettlementsRow::StaticStruct()) return;
	for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
	{
		const FEnemySettlementsRow* Row = reinterpret_cast<const FEnemySettlementsRow*>(Pair.Value);
		FCampState& C = Camps.AddDefaulted_GetRef();
		C.Id = Pair.Key;
		// Data is metres with Y north; Unreal is cm with Y south (same as ADLGameMode::SetupSettlementSpawns).
		C.Centre = FVector2D(Row->X_m * 100.f, -Row->Y_m * 100.f);
		C.RadiusCm = FMath::Max(Row->Radius_m, 30) * 100.f;
		C.Population = FMath::Max(1, Row->Population);
		C.Elites = Row->Elites;
		C.Chief = Row->Chief;
		int32 Paren = INDEX_NONE;
		if (C.Chief.FindChar(TEXT('('), Paren)) C.Chief = C.Chief.Left(Paren).TrimStartAndEnd();
		C.MemorySeconds = S->BreakMemorySeconds > 0.f ? S->BreakMemorySeconds : FMath::Max(Row->RespawnMinutes, 5) * 60.f;
	}
}

bool UDLQuestRulesSubsystem::IsRaidId(FName DungeonId) const
{
	return DungeonId.ToString().StartsWith(TEXT("RAID_")) || UDLQuestRulesSettings::Get()->RaidIds.Contains(DungeonId);
}

bool UDLQuestRulesSubsystem::IsInsideArea(const FDungeonArea& A, const FVector& Loc) const
{
	if (FVector::DistSquared2D(A.Center, Loc) > FMath::Square(A.RadiusCm)) return false;
	// Dungeons are sub-levels under the world: a hero walking on the surface above one is not inside it.
	return A.Center.Z == 0.f || FMath::Abs(Loc.Z - A.Center.Z) <= FMath::Max(2500.f, A.RadiusCm * 0.5f);
}

const UDLQuestRulesSubsystem::FDungeonArea* UDLQuestRulesSubsystem::FindArea(const FVector& Loc) const
{
	const FDungeonArea* Best = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (const FDungeonArea& A : Dungeons)
	{
		if (!IsInsideArea(A, Loc)) continue;
		const float D = FVector::DistSquared2D(A.Center, Loc);
		if (D < BestDistSq) { BestDistSq = D; Best = &A; }
	}
	return Best;
}

const UDLQuestRulesSubsystem::FDungeonArea* UDLQuestRulesSubsystem::FindAreaById(FName Id) const
{
	return Dungeons.FindByPredicate([Id](const FDungeonArea& A) { return A.Id == Id; });
}

FName UDLQuestRulesSubsystem::FindDungeonAt(FVector Location) const
{
	const FDungeonArea* A = FindArea(Location);
	return A ? A->Id : NAME_None;
}

void UDLQuestRulesSubsystem::TellHero(APlayerState* PS, const FString& Text, const FLinearColor& Colour)
{
	if (ADLHeroCharacter* Hero = PS ? Cast<ADLHeroCharacter>(PS->GetPawn()) : nullptr)
	{
		Hero->Client_Log(Text, Colour);
	}
}

// ------------------------------------------------------------------------------------------------ clears

void UDLQuestRulesSubsystem::ClearDungeon(FName DungeonId, APlayerState* Killer)
{
	if (DungeonId.IsNone() || !Killer || !Killer->HasAuthority()) return;
	if (!bDungeonsBuilt) BuildDungeons();
	const UDLQuestRulesSettings* S = UDLQuestRulesSettings::Get();
	const FDungeonArea* A = FindAreaById(DungeonId);
	const bool bRaid = A ? A->bRaid : IsRaidId(DungeonId);

	UDLQuestEvents::ReportGroupEvent(Killer, DLQuestRulesPrivate::NAME_QR_ClearDungeon, DungeonId);   // Q_Y48_O1 is ClearDungeon on raid D_HeartOfTheScar
	if (bRaid)
	{
		UDLQuestEvents::ReportGroupEvent(Killer, DLQuestRulesPrivate::NAME_QR_ClearRaid, DungeonId);
	}
	if (DungeonId.ToString().StartsWith(TEXT("D_Red")))
	{
		UDLQuestEvents::ReportGroupEvent(Killer, DLQuestRulesPrivate::NAME_QR_ClearDungeon, TEXT("D_Red_Random"));   // Q_R_Endless: any red dungeon
	}
	UE_LOG(LogTemp, Log, TEXT("DLQuestRules: %s cleared by %s"), *DungeonId.ToString(), *Killer->GetPlayerName());

	if (!S->bLockoutOnClear || (A && A->bNoLockout)) return;
	TArray<APlayerState*> Locked;
	Locked.Add(Killer);
	if (S->bLockoutWholeAreaOnClear && A)
	{
		if (const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr)
		{
			for (APlayerState* PS : GS->PlayerArray)
			{
				const APawn* P = PS ? PS->GetPawn() : nullptr;
				if (P && PS != Killer && IsInsideArea(*A, P->GetActorLocation())) Locked.Add(PS);
			}
		}
	}
	for (APlayerState* PS : Locked)
	{
		if (UDLDungeonLockoutComponent* L = PS->FindComponentByClass<UDLDungeonLockoutComponent>())
		{
			L->StartLockout(DungeonId, bRaid);
			TellHero(PS, FString::Printf(TEXT("%s cleared. Locked out until the %s reset (a Dungeon Reset Scroll lifts it)."),
				*DungeonId.ToString(), bRaid ? TEXT("weekly") : TEXT("daily")), FLinearColor(0.95f, 0.78f, 0.35f));
		}
	}
}

void UDLQuestRulesSubsystem::NotifyDungeonKill(APlayerState* Killer, const FDLQuestKillInfo& Kill)
{
	if (!Killer || !Killer->HasAuthority()) return;
	const UDLQuestRulesSettings* S = UDLQuestRulesSettings::Get();

	// ---- Dungeon / raid clear
	// campaign_place (6 Dec): called by UDLQuestEvents::ReportKill BEFORE the kill fan-out, so one kill of the final
	// boss clears the dungeon and then also credits the "DefeatBoss <same boss>" step that follows ClearDungeon.
	if (S->bDungeonRules)
	{
		if (!bDungeonsBuilt) BuildDungeons();
		FName Cleared = NAME_None;
		if (const FName* ById = S->DungeonFinalBosses.Find(Kill.EnemyId)) Cleared = *ById;
		else if (const FName* ByNamed = Kill.NamedId.IsNone() ? nullptr : S->DungeonFinalBosses.Find(Kill.NamedId)) Cleared = *ByNamed;
		else if (Kill.RankValue >= DLQuestRulesPrivate::QuestRulesRankBoss)
		{
			if (const FDungeonArea* A = FindArea(Kill.Location))
			{
				// A dungeon with a configured final boss is only cleared by that boss.
				bool bHasConfiguredBoss = false;
				for (const TPair<FName, FName>& It : S->DungeonFinalBosses) { if (It.Value == A->Id) { bHasConfiguredBoss = true; break; } }
				if (!bHasConfiguredBoss) Cleared = A->Id;
			}
		}
		if (!Cleared.IsNone()) ClearDungeon(Cleared, Killer);
	}
}

void UDLQuestRulesSubsystem::NotifyKill(APlayerState* Killer, const FDLQuestKillInfo& Kill, bool bDungeonAlreadyNotified)
{
	if (!Killer || !Killer->HasAuthority()) return;
	const UDLQuestRulesSettings* S = UDLQuestRulesSettings::Get();
	UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	if (!bDungeonAlreadyNotified) NotifyDungeonKill(Killer, Kill);

	// ---- Camp Break: chief dead + 80% of the camp killed
	if (!bCampsBuilt) BuildCamps();
	for (FCampState& C : Camps)
	{
		if (FVector2D::DistSquared(C.Centre, FVector2D(Kill.Location)) > FMath::Square(C.RadiusCm)) continue;
		if (Now < C.BrokenUntil) break;   // already broken, restocking
		if (Now - C.LastKill > C.MemorySeconds) { C.Kills = 0; C.bChiefDead = false; }
		C.LastKill = Now;
		++C.Kills;
		const bool bNameMatch = !C.Chief.IsEmpty() && !Kill.DisplayName.IsEmpty()
			&& (Kill.DisplayName.Contains(C.Chief, ESearchCase::IgnoreCase) || C.Chief.Contains(Kill.DisplayName, ESearchCase::IgnoreCase));
		if (bNameMatch || Kill.RankValue >= DLQuestRulesPrivate::QuestRulesRankNamed || (Kill.RankValue == DLQuestRulesPrivate::QuestRulesRankElite && (C.Elites <= 1 || C.Chief.IsEmpty())))
		{
			C.bChiefDead = true;
		}
		const int32 Need = FMath::Max(1, FMath::CeilToInt(C.Population * S->BreakKillFraction));
		if (C.bChiefDead && C.Kills >= Need)
		{
			UDLQuestEvents::ReportGroupEvent(Killer, DLQuestRulesPrivate::NAME_QR_Break, C.Id);
			TellHero(Killer, FString::Printf(TEXT("Camp broken: %s"), *C.Id.ToString()), FLinearColor(0.95f, 0.78f, 0.35f));
			C.Kills = 0;
			C.bChiefDead = false;
			C.BrokenUntil = Now + C.MemorySeconds;
		}
		break;
	}

	// ---- Chase (kill the quarry) and Avoid (harming the target fails the bonus)
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const UDLQuestComponent* Q = UDLQuestComponent::FindFor(Killer);
	if (!DB || !Q) return;
	TArray<FName> Targets;
	UDLQuestEvents::GetKillTargets(Kill, Targets);
	FHeroTrack& Track = Heroes.FindOrAdd(Killer);
	for (const FDLQuestProgress& P : Q->GetActiveQuests())
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step);
		if (!O || !Targets.Contains(O->Target)) continue;
		if (O->Type == DLQuestRulesPrivate::NAME_QR_Chase) UDLQuestEvents::ReportGroupEvent(Killer, DLQuestRulesPrivate::NAME_QR_Chase, O->Target);
		else if (O->Type == DLQuestRulesPrivate::NAME_QR_Avoid)
		{
			StepFor(Track, P).Seconds = 0.f;   // harming the target restarts the count (no permanent fail state)
			TellHero(Killer, TEXT("You harmed what you had to avoid. The count starts again."), FLinearColor(0.9f, 0.3f, 0.2f));
		}
	}
}

// ------------------------------------------------------------------------------------------------ emote

bool UDLQuestRulesSubsystem::HandleEmote(APlayerState* Hero)
{
	const APawn* Pawn = Hero ? Hero->GetPawn() : nullptr;
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const UDLQuestComponent* Q = UDLQuestComponent::FindFor(Hero);
	UWorld* World = GetWorld();
	if (!Pawn || !DB || !Q || !World || !Hero->HasAuthority()) return false;
	FHeroTrack& Track = Heroes.FindOrAdd(Hero);
	const double Now = World->GetTimeSeconds();
	if (Now - Track.LastEmote < 1.0) return false;
	Track.LastEmote = Now;

	const float Range = UDLQuestRulesSettings::Get()->EmoteRange_m * 100.f;
	bool bAny = false;
	for (const FDLQuestProgress& P : Q->GetActiveQuests())
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step);
		if (!O || O->Type != DLQuestRulesPrivate::NAME_QR_Emote) continue;
		FVector At; float R = 0.f;
		// The place: the step's Location, else the target itself (an NPC to bow to). Unknown places are anywhere.
		const bool bPlace = ResolvePlace(O->Location, At, R) || ResolvePlace(O->Target, At, R);
		if (bPlace && FVector::DistSquared2D(At, Pawn->GetActorLocation()) > FMath::Square(FMath::Max(R, Range))) continue;
		UDLQuestEvents::ReportEvent(Hero, DLQuestRulesPrivate::NAME_QR_Emote, O->Target);
		bAny = true;
	}
	return bAny;
}

// ------------------------------------------------------------------------------------------------ tick

UDLQuestRulesSubsystem::FStepTrack& UDLQuestRulesSubsystem::StepFor(FHeroTrack& Track, const FDLQuestProgress& P)
{
	const FName Key(*FString::Printf(TEXT("%s#%d"), *P.QuestId.ToString(), P.Step));
	FStepTrack& T = Track.Steps.FindOrAdd(P.QuestId);
	if (T.StepKey != Key)
	{
		T = FStepTrack();
		T.StepKey = Key;
	}
	return T;
}

void UDLQuestRulesSubsystem::ServerTick()
{
	UWorld* World = GetWorld();
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	if (!GS || !GS->HasAuthority()) return;
	if (!bDungeonsBuilt && UDLQuestRulesSettings::Get()->bDungeonRules) BuildDungeons();
	const double Now = World->GetTimeSeconds();

	for (auto It = Heroes.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid()) It.RemoveCurrent();
	}
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (PS && !PS->IsInactive() && PS->GetPawn()) TickHero(PS, Heroes.FindOrAdd(PS), Now);
	}
}

void UDLQuestRulesSubsystem::TickHero(APlayerState* PS, FHeroTrack& Track, double Now)
{
	APawn* Pawn = PS->GetPawn();
	const FVector Loc = Pawn->GetActorLocation();
	const UDLQuestRulesSettings* S = UDLQuestRulesSettings::Get();

	// ---- LandingRoll: listen to this pawn's fall component (re-bound when the hero respawns).
	if (Track.RollPawn.Get() != Pawn)
	{
		Track.RollPawn = Pawn;
		if (UDLFallDamageComponent* Fall = Pawn->FindComponentByClass<UDLFallDamageComponent>())
		{
			UDLQuestRollListener* L = NewObject<UDLQuestRollListener>(this);
			L->Hero = PS;
			Fall->OnLandingRoll.AddDynamic(L, &UDLQuestRollListener::HandleLandingRoll);
			RollListeners.RemoveAll([](const TObjectPtr<UDLQuestRollListener>& X) { return !X || !X->Hero.IsValid(); });
			RollListeners.Add(L);
		}
	}

	// ---- Dungeon lockout gate
	if (S->bDungeonRules && Dungeons.Num() > 0)
	{
		const FDungeonArea* A = FindArea(Loc);
		const UDLWorldSubsystem* WorldRules = UDLWorldSubsystem::Get(this);
		const bool bInTown = WorldRules && WorldRules->FindSafeTownAt(Loc) != nullptr;
		UDLDungeonLockoutComponent* Lockouts = PS->FindComponentByClass<UDLDungeonLockoutComponent>();
		if (A && !A->bNoLockout && !bInTown && Lockouts)
		{
			if (Track.InsideDungeon != A->Id && Lockouts->IsLockedOut(A->Id))   // gate on entry only: heroes already inside (clear / entry lockout) stay to loot
			{
				if (Track.bHasOutside)
				{
					Pawn->TeleportTo(Track.LastOutside, Pawn->GetActorRotation());
				}
				else
				{
					Track.InsideDungeon = A->Id;   // spawned / logged in inside: nowhere to push to, do not repeat every tick
				}
				if (Now >= Track.NextGateMessage)
				{
					const FTimespan Left = Lockouts->GetRemaining(A->Id);
					TellHero(PS, FString::Printf(TEXT("You are locked out of %s for %dh %02dm. Use a Dungeon Reset Scroll to enter again."),
						*A->Id.ToString(), int32(Left.GetTotalHours()), Left.GetMinutes()), FLinearColor(0.9f, 0.3f, 0.2f));
					Track.NextGateMessage = Now + 10.0;
				}
				return;   // nothing else this tick: the hero was moved
			}
			if (S->bLockoutOnEntry && Track.InsideDungeon != A->Id)
			{
				Lockouts->StartLockout(A->Id, A->bRaid);
			}
		}
		Track.InsideDungeon = A ? A->Id : NAME_None;
		if (!A)
		{
			Track.LastOutside = Loc;
			Track.bHasOutside = true;
		}
	}

	// ---- Escort / Chase / Avoid / Catch / Herd
	const UDLQuestDatabase* DB = UDLQuestDatabase::Get(this);
	const UDLQuestComponent* Q = UDLQuestComponent::FindFor(PS);
	if (!DB || !Q) return;
	const float DefaultR = S->DefaultPlaceRadius_m * 100.f;
	for (const FDLQuestProgress& P : Q->GetActiveQuests())
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = DB->FindObjective(P.QuestId, P.Step);
		if (!O) continue;
		const bool bEscort = O->Type == DLQuestRulesPrivate::NAME_QR_Escort, bChase = O->Type == DLQuestRulesPrivate::NAME_QR_Chase, bAvoid = O->Type == DLQuestRulesPrivate::NAME_QR_Avoid;
		const bool bCatch = O->Type == DLQuestRulesPrivate::NAME_QR_Catch, bHerd = O->Type == DLQuestRulesPrivate::NAME_QR_Herd;
		if (!bEscort && !bChase && !bAvoid && !bCatch && !bHerd) continue;

		FStepTrack& T = StepFor(Track, P);
		FVector At; float R = 0.f;
		const bool bHasPlace = ResolvePlace(O->Location, At, R);
		const bool bInPlace = bHasPlace && FVector::DistSquared2D(At, Loc) <= FMath::Square(FMath::Max(R, DefaultR));

		if (bEscort)
		{
			// With a destination: bring the hero (and the escort) there. Without: stay with the escorted NPC for EscortSeconds.
			if (bHasPlace)
			{
				if (bInPlace) UDLQuestEvents::ReportGroupEvent(PS, DLQuestRulesPrivate::NAME_QR_Escort, O->Target);
				continue;
			}
			FVector NpcAt; float NpcR = 0.f;
			const bool bNear = !ResolvePlace(O->Target, NpcAt, NpcR) || FVector::DistSquared2D(NpcAt, Loc) <= FMath::Square(2000.f);
			if (bNear) T.Seconds += 1.f;
			if (T.Seconds >= S->EscortSeconds) UDLQuestEvents::ReportGroupEvent(PS, DLQuestRulesPrivate::NAME_QR_Escort, O->Target);
		}
		else if (bChase)
		{
			// Killing the quarry completes it (NotifyKill). Fallback when it never spawns: keep up inside the chase area.
			if (bInPlace || !bHasPlace) T.Seconds += 1.f;
			if (T.Seconds >= S->ChaseFallbackSeconds) UDLQuestEvents::ReportGroupEvent(PS, DLQuestRulesPrivate::NAME_QR_Chase, O->Target);
		}
		else if (bAvoid)
		{
			if (bInPlace || !bHasPlace) T.Seconds += 1.f;
			if (T.Seconds >= S->AvoidSeconds) UDLQuestEvents::ReportEvent(PS, DLQuestRulesPrivate::NAME_QR_Avoid, O->Target);
		}
		else
		{
			// Catch: touch distinct matching animals. Herd: push distinct matching animals while inside the place.
			if (bHerd && bHasPlace && !bInPlace) continue;
			TArray<FString> Keywords;
			DLQuestRulesPrivate::QuestRulesAnimalKeywords(O->Target, Keywords);
			const float Reach = (bCatch ? S->CatchTouch_m : S->HerdPush_m) * 100.f;
			bool bAnyAnimal = false;
			for (TActorIterator<ADLAmbientAgent> AgentIt(GetWorld()); AgentIt; ++AgentIt)
			{
				ADLAmbientAgent* Agent = *AgentIt;
				const float DistSq = FVector::DistSquared(Agent->GetActorLocation(), Loc);
				if (DistSq > FMath::Square(6000.f) || !DLQuestRulesPrivate::QuestRulesAgentMatches(Agent, Keywords)) continue;
				bAnyAnimal = true;
				if (DistSq <= FMath::Square(Reach) && !T.Touched.Contains(Agent))
				{
					T.Touched.Add(Agent);
					UDLQuestEvents::ReportEvent(PS, O->Type, O->Target);
				}
			}
			// No such animal in this world yet: count time in the place instead, so the step never stalls.
			if (!bAnyAnimal && (bInPlace || !bHasPlace))
			{
				T.FallbackSeconds += 1.f;
				if (T.FallbackSeconds >= S->AnimalFallbackSeconds)
				{
					T.FallbackSeconds = 0.f;
					UDLQuestEvents::ReportEvent(PS, O->Type, O->Target);
				}
			}
		}
	}
}
