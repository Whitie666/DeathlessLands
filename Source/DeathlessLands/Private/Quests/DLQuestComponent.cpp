#include "Quests/DLQuestComponent.h"
#include "Quests/DLQuestDatabase.h"
#include "Quests/DLQuestSettings.h"
#include "Quests/DLQuestHeroInterface.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLQuestWorldSubsystem.h"
#include "Quests/DLQuestHooks.h"
#include "CoreSystems/Story/DLStoryStateComponent.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"
#include "Online/DLPartyComponent.h"
#include "Loot/DLLootSubsystem.h"
#include "Abilities/DLSkillComponent.h"
#include "Social/DLSocialEvents.h"
#include "Breach/DLWorldDirectorSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/DateTime.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Characters/DLHeroCharacter.h"   // playtest_8dec_b: starter quest notice

DEFINE_LOG_CATEGORY_STATIC(LogDLQuest, Log, All);

namespace DLQuestTags
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_ReturnSpell, "Ability.ReturnSpell", "The Return Spell");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Cooldown_ReturnSpell, "Cooldown.ReturnSpell", "Return Spell cooldown");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Data_Cooldown, "Data.Cooldown", "SetByCaller cooldown seconds");
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(State_Returning, "State.Returning", "Channeling the Return Spell or arriving in town");

	FGameplayTag Find(const TCHAR* Name)
	{
		return FGameplayTag::RequestGameplayTag(FName(Name), /*ErrorIfNotFound*/ false);
	}
}

namespace
{
	const FName NAME_Talk(TEXT("Talk"));
	const FName NAME_Kill(TEXT("Kill"));
	const FName NAME_KillTag(TEXT("KillTag"));
	const FName NAME_DefeatBoss(TEXT("DefeatBoss"));
	const FName NAME_Discover(TEXT("Discover"));
	const FName NAME_Attune(TEXT("Attune"));
	const FName NAME_ReachLevel(TEXT("ReachLevel"));
	const FName NAME_WaitForNight(TEXT("WaitForNight"));
	const FName NAME_WaitForWeather(TEXT("WaitForWeather"));
	const FName NAME_Collect(TEXT("Collect"));
	const FName NAME_Learn(TEXT("Learn"));
	const FName NAME_Choice(TEXT("Choice"));
	const FName NAME_Party(TEXT("Party"));
	const FName NAME_Any(TEXT("Any"));

	int64 NowUnix() { return FDateTime::UtcNow().ToUnixTimestamp(); }

	/** Client-trusted tutorial events (nothing of value hangs on them). Observe / Listen are server proximity checks
	 *  and Search is a server-checked prop use now; item Equip is raised by the server (only skill-slot Equip is trusted). */
	const TSet<FName>& ClientEventTypes()
	{
		static const TSet<FName> Types = { TEXT("OpenUI"), TEXT("TabTarget"), TEXT("Dodge"), TEXT("LandingRoll"), TEXT("UseSkill"),
			TEXT("ComboInstant"), TEXT("SwapSkill"), TEXT("Emote"), TEXT("Equip") };
		return Types;
	}

	/** Tutorial input events: the objective target names the place or trainer, the input itself has no target. */
	const TSet<FName>& QuestTutorialInputTypes()
	{
		static const TSet<FName> Types = { TEXT("TabTarget"), TEXT("Dodge"), TEXT("LandingRoll"), TEXT("ComboInstant") };
		return Types;
	}

	/** Objective targets that mean "any": Any, AnyItem, AnySkill, AnyPlayer, Breach_Any, Recipe_Any, Material_Any,
	 *  and Town_Targeted (Defend is only reported by the town raid, for the town under attack). */
	bool IsQuestWildcardTarget(FName Target)
	{
		if (Target == NAME_Any) return true;
		const FString T = Target.ToString();
		return T.StartsWith(TEXT("Any")) || T.EndsWith(TEXT("_Any")) || T == TEXT("Town_Targeted");
	}

	/** DT objectives say Weather_Thunderstorm, the weather rows are W_Thunderstorm. */
	bool QuestWeatherMatches(FName Current, FName Wanted)
	{
		if (Current.IsNone() || Wanted.IsNone()) return false;
		if (Current == Wanted) return true;
		FString W = Wanted.ToString();
		if (W.RemoveFromStart(TEXT("Weather_"))) return Current == FName(*(TEXT("W_") + W));
		return false;
	}

	int32 ParseLevelTarget(const FQuestObjective& O)
	{
		const int32 FromTarget = FCString::Atoi(*O.Target.ToString().Replace(TEXT("L"), TEXT("")));
		return FMath::Max(FromTarget, 1);
	}
}

// ---------------------------------------------------------------------------------------------
// Fast array callbacks
// ---------------------------------------------------------------------------------------------

void FDLQuestProgress::PreReplicatedRemove(const FDLQuestProgressArray& InArray) { if (InArray.Owner) InArray.Owner->HandleItemChanged(*this, true); }
void FDLQuestProgress::PostReplicatedAdd(const FDLQuestProgressArray& InArray) { if (InArray.Owner) InArray.Owner->HandleItemChanged(*this, false); }
void FDLQuestProgress::PostReplicatedChange(const FDLQuestProgressArray& InArray) { if (InArray.Owner) InArray.Owner->HandleItemChanged(*this, false); }
void FDLQuestProgressArray::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters) { if (Owner) Owner->HandleProgressReceived(); }

// ---------------------------------------------------------------------------------------------

UDLQuestComponent::UDLQuestComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	Progress.Owner = this;
}

void UDLQuestComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLQuestComponent, Progress, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLQuestComponent, Completed, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLQuestComponent, Repeatables, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLQuestComponent, Pools, COND_OwnerOnly);
}

void UDLQuestComponent::BeginPlay()
{
	Super::BeginPlay();
	Progress.Owner = this;
	CompletedSet = TSet<FName>(Completed);
}

void UDLQuestComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	PendingShares.Reset();
	Super::EndPlay(EndPlayReason);
}

UDLQuestComponent* UDLQuestComponent::FindFor(const AActor* Actor)
{
	if (!Actor) return nullptr;
	if (const APlayerState* PS = Cast<APlayerState>(Actor)) return PS->FindComponentByClass<UDLQuestComponent>();
	if (const APawn* Pawn = Cast<APawn>(Actor)) return Pawn->GetPlayerState() ? Pawn->GetPlayerState()->FindComponentByClass<UDLQuestComponent>() : nullptr;
	if (const AController* C = Cast<AController>(Actor)) return C->PlayerState ? C->PlayerState->FindComponentByClass<UDLQuestComponent>() : nullptr;
	return Actor->FindComponentByClass<UDLQuestComponent>();
}

UDLQuestComponent* UDLQuestComponent::GetLocal(const UObject* WorldContext)
{
	const APlayerController* PC = UGameplayStatics::GetPlayerController(WorldContext, 0);
	return PC ? FindFor(PC) : nullptr;
}

const UDLQuestDatabase* UDLQuestComponent::DB() const { return UDLQuestDatabase::Get(this); }

APlayerState* UDLQuestComponent::GetPlayerState() const { return Cast<APlayerState>(GetOwner()); }

int32 UDLQuestComponent::GetHeroLevel() const
{
	if (UObject* Hero = IDLQuestHeroInterface::FindImplementer(GetPlayerState()))
	{
		return FMath::Max(1, IDLQuestHeroInterface::Execute_GetHeroLevel(Hero));
	}
	return LastKnownLevel;
}

UObject* IDLQuestHeroInterface::FindImplementer(APlayerState* PS)
{
	if (!PS) return nullptr;
	if (PS->GetClass()->ImplementsInterface(UDLQuestHeroInterface::StaticClass())) return PS;
	if (APawn* Pawn = PS->GetPawn(); Pawn && Pawn->GetClass()->ImplementsInterface(UDLQuestHeroInterface::StaticClass())) return Pawn;
	if (AController* C = Cast<AController>(PS->GetOwner()); C && C->GetClass()->ImplementsInterface(UDLQuestHeroInterface::StaticClass())) return C;
	for (UActorComponent* Comp : PS->GetComponents())
	{
		if (Comp && Comp->GetClass()->ImplementsInterface(UDLQuestHeroInterface::StaticClass())) return Comp;
	}
	return nullptr;
}

// ---------------------------------------------------------------------------------------------
// Queries
// ---------------------------------------------------------------------------------------------

const FDLQuestProgress* UDLQuestComponent::FindProgress(FName QuestId) const
{
	return Progress.Items.FindByPredicate([QuestId](const FDLQuestProgress& P) { return P.QuestId == QuestId; });
}

FDLQuestProgress* UDLQuestComponent::FindProgressMutable(FName QuestId)
{
	return Progress.Items.FindByPredicate([QuestId](const FDLQuestProgress& P) { return P.QuestId == QuestId; });
}

bool UDLQuestComponent::GetProgress(FName QuestId, FDLQuestProgress& Out) const
{
	if (const FDLQuestProgress* P = FindProgress(QuestId)) { Out = *P; return true; }
	return false;
}

bool UDLQuestComponent::IsQuestCompleted(FName QuestId) const
{
	return CompletedSet.Contains(QuestId) || Repeatables.ContainsByPredicate([QuestId](const FDLRepeatableRecord& R) { return R.QuestId == QuestId; });
}

EDLQuestState UDLQuestComponent::GetQuestState(FName QuestId) const
{
	if (const FDLQuestProgress* P = FindProgress(QuestId)) return P->State;
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(QuestId) : nullptr;
	if (!Q) return EDLQuestState::Unavailable;
	if (Q->Repeatable) { if (!IsRepeatableReady(QuestId)) return EDLQuestState::Completed; }
	else if (CompletedSet.Contains(QuestId)) return EDLQuestState::Completed;

	FText Reason;
	if (CheckRequirements(QuestId, Reason, true)) return EDLQuestState::Available;
	// Show level-locked campaign / red / black with a lock (UMG spec §7).
	const bool bLevelOnly = ArePrereqsDone(QuestId) && GetHeroLevel() < Q->UnlockLevel;
	return bLevelOnly ? EDLQuestState::LockedByLevel : EDLQuestState::Unavailable;
}

bool UDLQuestComponent::ArePrereqsDone(FName QuestId) const
{
	const UDLQuestDatabase* D = DB();
	if (!D) return false;
	for (const FName& Pre : D->GetPrereqs(QuestId))
	{
		const FName Pool = D->GetPoolOf(Pre);
		if (!Pool.IsNone())
		{
			// Pool prereq: the hero's own pick of that pool must be done.
			const FName Pick = GetPoolPick(Pool);
			if (Pick.IsNone() || !CompletedSet.Contains(Pick)) return false;
			continue;
		}
		if (!CompletedSet.Contains(Pre)) return false;
	}
	return true;
}

int64 UDLQuestComponent::GetLastDailyResetUnix() const
{
	const FDateTime Now = FDateTime::UtcNow();
	const int32 Hour = UDLQuestSettings::Get()->DailyResetHourUTC;
	FDateTime Reset(Now.GetYear(), Now.GetMonth(), Now.GetDay(), Hour);
	if (Reset > Now) Reset -= FTimespan::FromDays(1);
	return Reset.ToUnixTimestamp();
}

int64 UDLQuestComponent::GetSecondsUntilDailyReset() const
{
	return FMath::Max<int64>(0, GetLastDailyResetUnix() + 86400 - NowUnix());
}

bool UDLQuestComponent::IsRepeatableReady(FName QuestId) const
{
	const FDLRepeatableRecord* R = Repeatables.FindByPredicate([QuestId](const FDLRepeatableRecord& X) { return X.QuestId == QuestId; });
	return !R || R->LastCompletedUnix < GetLastDailyResetUnix();
}

bool UDLQuestComponent::CheckRequirements(FName QuestId, FText& OutReason, bool bForUI) const
{
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(QuestId) : nullptr;
	if (!Q) { OutReason = NSLOCTEXT("DLQuest", "Unknown", "Unknown quest."); return false; }
	if (FindProgress(QuestId)) { OutReason = NSLOCTEXT("DLQuest", "Active", "Already on this quest."); return false; }
	if (Q->Repeatable)
	{
		if (!IsRepeatableReady(QuestId)) { OutReason = NSLOCTEXT("DLQuest", "Daily", "Done for today. The board refreshes at the daily reset."); return false; }
	}
	else if (CompletedSet.Contains(QuestId)) { OutReason = NSLOCTEXT("DLQuest", "Done", "Already completed."); return false; }

	const FName Pool = D->GetPoolOf(QuestId);
	if (!Pool.IsNone() && GetPoolPick(Pool) != QuestId)
	{
		OutReason = NSLOCTEXT("DLQuest", "Pool", "Fate chose another trial for you.");
		return false;
	}
	if (!ArePrereqsDone(QuestId))
	{
		TArray<FName> Pre = D->GetPrereqs(QuestId);
		OutReason = FText::Format(NSLOCTEXT("DLQuest", "Prereq", "Finish {0} first."), Pre.Num() ? D->GetQuestName(Pre[0]) : FText::GetEmpty());
		return false;
	}
	if (GetHeroLevel() < Q->UnlockLevel)
	{
		OutReason = FText::Format(NSLOCTEXT("DLQuest", "Level", "Requires level {0}."), Q->UnlockLevel);
		return false;
	}
	if (!bForUI && Progress.Items.Num() >= UDLQuestSettings::Get()->MaxActiveQuests)
	{
		OutReason = NSLOCTEXT("DLQuest", "Full", "Your quest log is full.");
		return false;
	}
	return true;
}

bool UDLQuestComponent::CanAccept(FName QuestId, FText& OutReason) const
{
	return CheckRequirements(QuestId, OutReason, false);
}

void UDLQuestComponent::GetQuestsAtNPC(FName NPCId, TArray<FName>& OutAvailable, TArray<FName>& OutTurnIn, TArray<FName>& OutLocked) const
{
	const UDLQuestDatabase* D = DB();
	if (!D) return;
	for (const FName& QId : D->GetQuestsByGiver(NPCId))
	{
		switch (GetQuestState(QId))
		{
		case EDLQuestState::Available: OutAvailable.Add(QId); break;
		case EDLQuestState::ReadyToTurnIn: OutTurnIn.Add(QId); break;
		case EDLQuestState::LockedByLevel: OutLocked.Add(QId); break;
		default: break;
		}
	}
	// Campaign first, then red, black, side, board (UMG spec marker priority).
	auto Rank = [D](FName Id)
	{
		const FQuestRow* Q = D->FindQuest(Id);
		switch (Q ? Q->Marker : EQuestMarker::Green)
		{
		case EQuestMarker::Yellow: return 0;
		case EQuestMarker::Red: return 1;
		case EQuestMarker::Black: return 2;
		case EQuestMarker::Green: return 3;
		default: return 4;
		}
	};
	OutAvailable.Sort([&](const FName& A, const FName& B) { return Rank(A) < Rank(B); });
}

FName UDLQuestComponent::GetQuestWaitingForTalk(FName NPCId) const
{
	const UDLQuestDatabase* D = DB();
	if (!D) return NAME_None;
	for (const FDLQuestProgress& P : Progress.Items)
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = D->FindObjective(P.QuestId, P.Step);
		if (O && O->Type == NAME_Talk && O->Target == NPCId) return P.QuestId;
	}
	return NAME_None;
}

FDLNPCMarkerState UDLQuestComponent::GetMarkerForNPC(FName NPCId) const
{
	FDLNPCMarkerState M;
	const UDLQuestDatabase* D = DB();
	if (!D) return M;

	TArray<FName> Avail, TurnIn, Locked;
	GetQuestsAtNPC(NPCId, Avail, TurnIn, Locked);
	auto TypeOf = [D](FName Id) { const FQuestRow* Q = D->FindQuest(Id); return Q ? Q->Marker : EQuestMarker::Green; };

	if (TurnIn.Num()) { M.Glyph = EDLMarkerGlyph::TurnIn; M.QuestId = TurnIn[0]; M.Type = TypeOf(TurnIn[0]); return M; }
	// A Talk objective pointing at this NPC also shows the turn-in "?".
	const FName TalkQuest = GetQuestWaitingForTalk(NPCId);
	if (!TalkQuest.IsNone()) { M.Glyph = EDLMarkerGlyph::TurnIn; M.QuestId = TalkQuest; M.Type = TypeOf(TalkQuest); return M; }
	if (Avail.Num()) { M.Glyph = EDLMarkerGlyph::Available; M.QuestId = Avail[0]; M.Type = TypeOf(Avail[0]); return M; }
	for (const FDLQuestProgress& P : Progress.Items)
	{
		const FQuestRow* Q = D->FindQuest(P.QuestId);
		if (Q && Q->Giver == NPCId) { M.Glyph = EDLMarkerGlyph::InProgress; M.QuestId = P.QuestId; M.Type = Q->Marker; return M; }
	}
	if (Locked.Num())
	{
		const FQuestRow* Q = D->FindQuest(Locked[0]);
		M.Glyph = EDLMarkerGlyph::Locked; M.QuestId = Locked[0]; M.Type = TypeOf(Locked[0]); M.LockedLevel = Q ? Q->UnlockLevel : 0;
	}
	return M;
}

FName UDLQuestComponent::GetPoolPick(FName Pool) const
{
	const FDLQuestPoolPick* P = Pools.FindByPredicate([Pool](const FDLQuestPoolPick& X) { return X.Pool == Pool; });
	return P ? P->QuestId : NAME_None;
}

void UDLQuestComponent::GetActiveKillTargets(TArray<FName>& OutTargets, TArray<FName>& OutQuestIds) const
{
	const UDLQuestDatabase* D = DB();
	if (!D) return;
	for (const FDLQuestProgress& P : Progress.Items)
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = D->FindObjective(P.QuestId, P.Step);
		if (O && (O->Type == NAME_Kill || O->Type == NAME_KillTag || O->Type == NAME_DefeatBoss))
		{
			OutTargets.Add(O->Target);
			OutQuestIds.Add(P.QuestId);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Accept / abandon / share
// ---------------------------------------------------------------------------------------------

bool UDLQuestComponent::AcceptQuest(FName QuestId, bool bIgnoreRequirements)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(QuestId) : nullptr;
	if (!Q) return false;

	FText Reason;
	if (!bIgnoreRequirements && !CheckRequirements(QuestId, Reason, false))
	{
		UE_LOG(LogDLQuest, Verbose, TEXT("%s cannot accept %s: %s"), *GetNameSafe(GetOwner()), *QuestId.ToString(), *Reason.ToString());
		return false;
	}
	if (FindProgress(QuestId)) return false;

	FDLQuestProgress& P = Progress.Items.AddDefaulted_GetRef();
	P.QuestId = QuestId;
	P.State = EDLQuestState::Active;
	P.Step = 0;
	P.Count = 0;
	P.QuestLevel = Q->LevelMode == EQuestLevelMode::Synced ? GetHeroLevel() : FMath::Max(1, Q->RecLevel);
	P.AcceptedUnix = NowUnix();
	P.bTracked = Progress.Items.Num() <= 6 || Q->Marker == EQuestMarker::Yellow;

	if (Q->Objectives.Num() == 0)
	{
		OnAllObjectivesDone(P);
	}
	else
	{
		// The first objective is often "Talk to the giver": accepting at the giver counts.
		const FQuestObjective& First = Q->Objectives[0];
		// quest_markers_autostart: a quest given on spawn keeps that step: the hero walks to the giver ("?" marker,
		// tracker) and hears the giver's offer lines there (UDLDialogueComponent::BuildView).
		if (First.Type == NAME_Talk && First.Target == Q->Giver && !bAutoStartingQuest)
		{
			AdvanceStep(P);
		}
		else if (TryAutoComplete(P))
		{
			// Already satisfied on accept (ReachLevel, an attuned Waystone, a discovered place, Learn, Optional...):
			// nothing will report it again, so move on now. AdvanceStep may complete and remove the entry.
			AdvanceStep(P);
		}
		else
		{
			PromptStoryChoiceIfNeeded(P);
			EnsureScriptedBreaches();
		}
	}
	if (FDLQuestProgress* Still = FindProgressMutable(QuestId)) MarkDirty(*Still);
	BroadcastLocalChange(QuestId);
	SendStartedBanner(QuestId, bAutoStartingQuest);   // quest_markers_autostart: "New campaign quest" / "Quest accepted"
	UE_LOG(LogDLQuest, Log, TEXT("%s accepted %s%s"), *GetNameSafe(GetOwner()), *QuestId.ToString(), bAutoStartingQuest ? TEXT(" (given on spawn)") : TEXT(""));
	return true;
}

// ---------------------------------------------------------------------------------------------
// quest_markers_autostart (Whitie 7 Dec): first campaign quest on spawn + "quest started" banner
// ---------------------------------------------------------------------------------------------

namespace DLStarterQuestB
{
	// playtest_8dec_b: the packaged (Shipping) build writes no log, so a starter quest that could not be given is told
	// to the player in the chat log; otherwise "no quest on spawn" has no visible reason.
	static void TellOwner(UDLQuestComponent* Q, const FString& Text)
	{
		const APlayerState* PS = Q ? Cast<APlayerState>(Q->GetOwner()) : nullptr;
		if (ADLHeroCharacter* Hero = PS ? Cast<ADLHeroCharacter>(PS->GetPawn()) : nullptr)
		{
			Hero->Client_Log(Text, FLinearColor(1.f, 0.55f, 0.3f));
		}
	}
	static constexpr int32 MaxTries = 10;
	static constexpr float RetrySec = 1.5f;
}

int32 UDLQuestComponent::GrantStarterQuests(bool bLoadedHero)
{
	return GrantStarterQuestsTry(bLoadedHero, 0);
}

int32 UDLQuestComponent::GrantStarterQuestsTry(bool bLoadedHero, int32 Attempt)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return 0;
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	if (!S || !S->bAutoStartStarterQuests) return 0;
	const UDLQuestDatabase* D = DB();
	// playtest_8dec_b (Whitie 8 Dec "no quest on spawn"): the quest tables or the hero may not be ready in the first
	// frame after possession (a packaged build loads the tables on demand), so try again a few times before giving up.
	const APlayerState* PS = GetPlayerState();
	const bool bReady = D && D->GetAllQuestIds().Num() > 0 && PS && PS->GetPawn();
	if (!bReady)
	{
		UWorld* World = GetWorld();
		if (World && Attempt + 1 < DLStarterQuestB::MaxTries)
		{
			FTimerHandle Handle;
			const TWeakObjectPtr<UDLQuestComponent> WeakThis(this);
			World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakThis, bLoadedHero, Attempt]()
			{
				if (UDLQuestComponent* Self = WeakThis.Get()) Self->GrantStarterQuestsTry(bLoadedHero, Attempt + 1);
			}), DLStarterQuestB::RetrySec, false);
			return 0;
		}
		UE_LOG(LogDLQuest, Warning, TEXT("%s: starter quests not given, quest tables %s."), *GetNameSafe(GetOwner()),
			D ? TEXT("are empty (not cooked? see cook_list)") : TEXT("did not load"));
		DLStarterQuestB::TellOwner(this, D ? TEXT("[Quests] The quest tables are empty in this build, so no first quest was given (cook list).")
			: TEXT("[Quests] The quest tables did not load, so no first quest was given."));
		return 0;
	}
	// playtest_8dec_b: the old rule skipped every loaded hero with any quest history, so a hero saved before the
	// starter quest existed (or one that only had a side quest) never got it. Now the starter quests are given to any
	// hero that has not finished them and is not on them; finished ones are never given twice.
	int32 Given = 0;
	for (const FName& QuestId : S->StarterQuests)
	{
		if (QuestId.IsNone() || CompletedSet.Contains(QuestId) || FindProgress(QuestId)) continue;
		if (!D->FindQuest(QuestId))
		{
			UE_LOG(LogDLQuest, Warning, TEXT("Starter quest %s is not in the quest table (UDLQuestSettings::StarterQuests)."), *QuestId.ToString());
			DLStarterQuestB::TellOwner(this, FString::Printf(TEXT("[Quests] First quest %s is missing from the quest table."), *QuestId.ToString()));
			continue;
		}
		FText Reason;
		if (!CheckRequirements(QuestId, Reason, false))
		{
			UE_LOG(LogDLQuest, Log, TEXT("%s: starter quest %s not given: %s"), *GetNameSafe(GetOwner()), *QuestId.ToString(), *Reason.ToString());
			DLStarterQuestB::TellOwner(this, FString::Printf(TEXT("[Quests] First quest not given: %s"), *Reason.ToString()));
			continue;
		}
		TGuardValue<bool> AutoGuard(bAutoStartingQuest, true);
		if (AcceptQuest(QuestId)) ++Given;
	}
	UE_LOG(LogDLQuest, Log, TEXT("%s: %d starter quest(s) given (loaded hero %d, try %d)."), *GetNameSafe(GetOwner()), Given, bLoadedHero ? 1 : 0, Attempt + 1);
	return Given;
}

void UDLQuestComponent::SendStartedBanner(FName QuestId, bool bAuto)
{
	const UDLQuestSettings* S = UDLQuestSettings::Get();
	UWorld* World = GetWorld();
	if (!S || !S->bQuestStartedBanner || !World) return;
	const float Delay = bAuto ? S->StarterQuestToastDelay : 0.f;
	if (Delay <= 0.f)
	{
		Client_QuestStarted(QuestId, bAuto);
		return;
	}
	// Spawn: the client's HUD, the loading fade and the PlayerState channel come first.
	FTimerHandle Handle;
	const TWeakObjectPtr<UDLQuestComponent> WeakThis(this);
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakThis, QuestId, bAuto]()
	{
		UDLQuestComponent* Self = WeakThis.Get();
		if (Self && (Self->FindProgress(QuestId) || Self->IsQuestCompleted(QuestId))) Self->Client_QuestStarted(QuestId, bAuto);
	}), Delay, false);
}

void UDLQuestComponent::Client_QuestStarted_Implementation(FName QuestId, bool bAuto)
{
	PendingStartedBanners.Add({ QuestId, bAuto });
	if (PendingStartedBanners.Num() > 8) PendingStartedBanners.RemoveAt(0);   // nobody draws them (no HUD): keep it small
	OnQuestStarted.Broadcast(QuestId, bAuto);
}

void UDLQuestComponent::Server_Abandon_Implementation(FName QuestId)
{
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(QuestId) : nullptr;
	if (!Q || Q->Marker == EQuestMarker::Yellow) return;  // campaign can't be abandoned
	const int32 Idx = Progress.Items.IndexOfByPredicate([QuestId](const FDLQuestProgress& P) { return P.QuestId == QuestId; });
	if (Idx == INDEX_NONE) return;
	Progress.Items.RemoveAt(Idx);
	Progress.MarkArrayDirty();
	BroadcastLocalChange(QuestId);
}

void UDLQuestComponent::Server_SetTracked_Implementation(FName QuestId, bool bTracked)
{
	if (FDLQuestProgress* P = FindProgressMutable(QuestId))
	{
		P->bTracked = bTracked;
		MarkDirty(*P);
	}
}

void UDLQuestComponent::Server_Share_Implementation(FName QuestId)
{
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(QuestId) : nullptr;
	if (!Q || Q->SoloOnly || !FindProgress(QuestId)) return;
	APlayerState* Me = GetPlayerState();
	UDLPartyComponent* Parties = UDLPartyComponent::Get(this);
	if (!Me || !Parties) return;

	for (APlayerState* Member : Parties->GetGroupMembers(Me, /*bWholeAlliance*/ Q->PartySize > 4))
	{
		if (!Member || Member == Me) continue;
		UDLQuestComponent* Other = FindFor(Member);
		FText Reason;
		if (!Other || !Other->CanAccept(QuestId, Reason)) continue;
		Other->PendingShares.RemoveAll([QuestId](const FPendingShare& S) { return S.QuestId == QuestId; });
		Other->PendingShares.Add({ QuestId, GetWorld()->GetTimeSeconds() + 30.0 });
		Other->Client_ShareOffered(QuestId, Me->GetPlayerName());
	}
}

void UDLQuestComponent::Server_RespondShare_Implementation(FName QuestId, bool bAccept)
{
	const double Now = GetWorld()->GetTimeSeconds();
	const int32 Idx = PendingShares.IndexOfByPredicate([&](const FPendingShare& S) { return S.QuestId == QuestId && S.ExpireTime >= Now; });
	PendingShares.RemoveAll([&](const FPendingShare& S) { return S.QuestId == QuestId || S.ExpireTime < Now; });
	if (Idx != INDEX_NONE && bAccept)
	{
		AcceptQuest(QuestId);
	}
}

void UDLQuestComponent::Client_ShareOffered_Implementation(FName QuestId, const FString& FromHeroName)
{
	OnQuestShareOffered.Broadcast(QuestId, FromHeroName);
}

// ---------------------------------------------------------------------------------------------
// Progress
// ---------------------------------------------------------------------------------------------

bool UDLQuestComponent::ApplyEvent(const FDLQuestEvent& Event, EDLCreditRelation Relation)
{
	const UDLQuestDatabase* D = DB();
	if (!D || !GetOwner() || !GetOwner()->HasAuthority()) return false;

	bool bAny = false;
	// Copy ids: AdvanceStep may complete and remove entries.
	TArray<FName> Ids;
	for (const FDLQuestProgress& P : Progress.Items) if (P.State == EDLQuestState::Active) Ids.Add(P.QuestId);

	for (const FName& QId : Ids)
	{
		FDLQuestProgress* P = FindProgressMutable(QId);
		const FQuestRow* Q = D->FindQuest(QId);
		const FQuestObjective* O = D->FindObjective(QId, P ? P->Step : -1);
		if (!P || !Q || !O) continue;

		if (Relation != EDLCreditRelation::Self)
		{
			if (Q->SoloOnly || !D->IsGroupObjective(O->Type)) continue;
			if (Relation == EDLCreditRelation::Alliance && Q->PartySize <= 4) continue;
		}
		if (!Event.Types.Contains(O->Type)) continue;
		if (!Event.bAnyTarget && !IsQuestWildcardTarget(O->Target) && !Event.Targets.Contains(O->Target)) continue;
		if (!O->Location.IsNone() && !Event.Location.IsNone() && O->Location != Event.Location) continue;

		P->Count = FMath::Min(P->Count + FMath::Max(1, Event.Count), O->Count);
		if (P->Count >= O->Count) AdvanceStep(*P);
		if (FDLQuestProgress* Still = FindProgressMutable(QId)) MarkDirty(*Still);
		BroadcastLocalChange(QId);
		bAny = true;
	}
	return bAny;
}

void UDLQuestComponent::NotifyTalkedTo(FName NPCId, const AActor* NPCActor)
{
	// HF1: 'Talk NPC_Cultist x5' needs five different cultists, not one cultist five times.
	bool bOnlyRepeats = false;
	if (NPCActor && DB())
	{
		bool bAnyMulti = false, bAnyNew = false;
		for (const FDLQuestProgress& P : Progress.Items)
		{
			if (P.State != EDLQuestState::Active) continue;
			const FQuestObjective* O = DB()->FindObjective(P.QuestId, P.Step);
			if (!O || O->Type != NAME_Talk || O->Target != NPCId || O->Count <= 1) continue;
			bAnyMulti = true;
			TSet<TWeakObjectPtr<const AActor>>& Seen = TalkedActors.FindOrAdd(FString::Printf(TEXT("%s#%d"), *P.QuestId.ToString(), P.Step));
			const TWeakObjectPtr<const AActor> Who(NPCActor);
			if (!Seen.Contains(Who))
			{
				Seen.Add(Who);
				bAnyNew = true;
			}
		}
		bOnlyRepeats = bAnyMulti && !bAnyNew;
	}
	if (!bOnlyRepeats)
	{
		FDLQuestEvent E;
		E.Types = { NAME_Talk };
		E.Targets = { NPCId };
		ApplyEvent(E, EDLCreditRelation::Self);
	}
	// HF1: quest items an NPC hands over (Nan's copper stakes, DT_QuestItemSources 'Give').
	FDLQuestItemHooks::OnTalk(this, NPCId);
}

void UDLQuestComponent::Server_ClientEvent_Implementation(FName Type, FName Target)
{
	if (!ClientEventTypes().Contains(Type)) return;
	// Item Equip steps give XP and loot: only the skill-slot tutorial is client-trusted, items are reported by the server.
	if (Type == TEXT("Equip") && !Target.ToString().StartsWith(TEXT("Skill_Slot"))) return;
	FDLQuestEvent E;
	E.Types = { Type };
	E.Targets = { Target };
	E.bAnyTarget = QuestTutorialInputTypes().Contains(Type);
	ApplyEvent(E, EDLCreditRelation::Self);
}

void UDLQuestComponent::ReportTutorialInput(FName Type)
{
	// Client: only send while a current objective waits for this input (Dodge / Tab are pressed all the time).
	const UDLQuestDatabase* D = DB();
	if (!D) return;
	for (const FDLQuestProgress& P : Progress.Items)
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = D->FindObjective(P.QuestId, P.Step);
		if (O && O->Type == Type)
		{
			ReportClientEvent(Type, NAME_Any);
			return;
		}
	}
}

void UDLQuestComponent::AdvanceStep(FDLQuestProgress& P)
{
	const UDLQuestDatabase* D = DB();
	const int32 Num = D ? D->NumObjectives(P.QuestId) : 0;
	// Loop: auto-complete chains (Attune already done, Learn, optional steps) without recursion.
	for (int32 Guard = 0; Guard < 32; ++Guard)
	{
		P.Step++;
		P.Count = 0;
		if (P.Step >= Num)
		{
			OnAllObjectivesDone(P);
			return;
		}
		if (!TryAutoComplete(P))
		{
			PromptStoryChoiceIfNeeded(P);
			EnsureScriptedBreaches();
			return;
		}
	}
}

bool UDLQuestComponent::TryAutoComplete(FDLQuestProgress& P)
{
	const UDLQuestDatabase* D = DB();
	const FQuestObjective* O = D ? D->FindObjective(P.QuestId, P.Step) : nullptr;
	if (!O) return false;

	UDLExplorationComponent* Explore = UDLExplorationComponent::FindFor(GetOwner());
	UObject* Hero = IDLQuestHeroInterface::FindImplementer(GetPlayerState());
	bool bDone = false;

	if (O->Note.Contains(TEXT("Optional")))
	{
		bDone = true;   // optional steps never block (bonus handled by the system that reports them)
	}
	else if (O->Type == NAME_Discover)
	{
		bDone = Explore && Explore->IsDiscovered(O->Target);
	}
	else if (O->Type == NAME_Attune)
	{
		bDone = Explore && Explore->IsWaystoneAttuned(O->Target);
	}
	else if (O->Type == NAME_ReachLevel)
	{
		bDone = GetHeroLevel() >= ParseLevelTarget(*O);
	}
	else if (O->Type == NAME_WaitForNight)
	{
		const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
		bDone = Env && Env->IsNight();
	}
	else if (O->Type == NAME_WaitForWeather)
	{
		const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);
		const APawn* Pawn = GetPlayerState() ? GetPlayerState()->GetPawn() : nullptr;
		bDone = Env && Pawn && QuestWeatherMatches(Env->GetWeatherAt(Pawn->GetActorLocation()), O->Target);
	}
	else if (O->Type == NAME_Collect && Hero)
	{
		P.Count = FMath::Min(IDLQuestHeroInterface::Execute_CountItem(Hero, O->Target), O->Count);
		bDone = P.Count >= O->Count;
	}
	else if (O->Type == NAME_Learn && Hero)
	{
		// The quest teaches it (Learn Ability_ReturnSpell in "The Flame That Remembers").
		IDLQuestHeroInterface::Execute_GrantUnlock(Hero, O->Target, P.QuestId);
		bDone = true;
	}
	else if (O->Type == NAME_Choice)
	{
		// Story choice already taken earlier in this quest (rare: re-login during the prompt).
		bDone = !P.ChoiceLetter.IsEmpty() && D->GetStoryChoices(P.QuestId).Num() > 0;
	}

	if (bDone)
	{
		P.Count = O->Count;
		return true;
	}
	return false;
}

void UDLQuestComponent::RecheckObjectives()
{
	TArray<FName> Ids;
	for (const FDLQuestProgress& P : Progress.Items) if (P.State == EDLQuestState::Active) Ids.Add(P.QuestId);
	for (const FName& Id : Ids)
	{
		FDLQuestProgress* P = FindProgressMutable(Id);
		if (P && TryAutoComplete(*P))
		{
			AdvanceStep(*P);
			if (FDLQuestProgress* Still = FindProgressMutable(Id)) MarkDirty(*Still);
			BroadcastLocalChange(Id);
		}
	}
}

void UDLQuestComponent::EnsureScriptedBreaches()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	const UDLQuestDatabase* D = DB();
	UDLWorldDirectorSubsystem* Director = UDLWorldDirectorSubsystem::Get(this);
	const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this);
	if (!D || !Director || !W) return;
	static const FName QuestCloseBreachType(TEXT("CloseBreach"));
	for (const FDLQuestProgress& P : Progress.Items)
	{
		if (P.State != EDLQuestState::Active) continue;
		const FQuestObjective* O = D->FindObjective(P.QuestId, P.Step);
		if (!O || O->Type != QuestCloseBreachType || O->Target.IsNone() || IsQuestWildcardTarget(O->Target)) continue;
		// Open it where the step says (Thornfen Farm), never at the hero: the step before ends in a town.
		FVector At;
		float Radius = 0.f;
		if (!W->ResolveLocation(O->Location, At, Radius)) continue;
		Director->OpenScriptedBreach(O->Target, At);   // no-op while one with this quest tag is open
	}
}

void UDLQuestComponent::PromptStoryChoiceIfNeeded(const FDLQuestProgress& P)
{
	const UDLQuestDatabase* D = DB();
	const FQuestObjective* O = D ? D->FindObjective(P.QuestId, P.Step) : nullptr;
	if (!O || O->Type != NAME_Choice) return;
	TArray<FDLStoryChoiceOption> Options;
	for (const FDLQuestChoiceRow* C : D->GetStoryChoices(P.QuestId))
	{
		FDLStoryChoiceOption& Opt = Options.AddDefaulted_GetRef();
		Opt.Letter = C->Letter;
		Opt.Label = C->Label;
		Opt.Effect = C->Effect;
	}
	// No story rows = a system choice (red ultimate draft): that system reports Choice + target when the pick is made.
	if (Options.Num()) { Client_StoryChoicePrompt(P.QuestId, Options); return; }
	// Red quests: 'Choice UltimateDraft_<Theme>' / 'Choice UpgradeDraft_<Theme>' open the skill system's draft here;
	// the pick reports Choice + the same target back (UDLSkillComponent::ReportQuestChoice).
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	UDLSkillComponent* Skills = UDLSkillComponent::FindFor(GetPlayerState());
	if (!Skills) return;
	const FString T = O->Target.ToString();
	if (T.StartsWith(TEXT("UltimateDraft_"))) Skills->OpenUltimateDraft(FName(*T.RightChop(14)));
	else if (T.StartsWith(TEXT("UpgradeDraft_"))) Skills->OpenUltimateUpgradeDraft(FName(*T.RightChop(13)));
}

void UDLQuestComponent::Client_StoryChoicePrompt_Implementation(FName QuestId, const TArray<FDLStoryChoiceOption>& Options)
{
	OnStoryChoicePrompt.Broadcast(QuestId, Options);
}

void UDLQuestComponent::Server_StoryChoice_Implementation(FName QuestId, const FString& Letter)
{
	FDLQuestProgress* P = FindProgressMutable(QuestId);
	const UDLQuestDatabase* D = DB();
	const FQuestObjective* O = (P && D) ? D->FindObjective(QuestId, P->Step) : nullptr;
	if (!P || !O || O->Type != NAME_Choice || P->State != EDLQuestState::Active) return;

	const TArray<const FDLQuestChoiceRow*> Rows = D->GetStoryChoices(QuestId);
	const FDLQuestChoiceRow* const* Picked = Rows.FindByPredicate([&](const FDLQuestChoiceRow* R) { return R->Letter == Letter; });
	if (!Picked) return;

	FString Applied = (*Picked)->StoryOption;
	bool bAlready = false;
	if (UDLStoryStateComponent* Story = UDLStoryStateComponent::Get(this))
	{
		// One server, one history: the first group to choose decides for everyone, forever.
		Applied = Story->ResolveChoice(QuestId, (*Picked)->StoryOption, GetPlayerState(), bAlready);
	}
	const FDLQuestChoiceRow* const* AppliedRow = Rows.FindByPredicate([&](const FDLQuestChoiceRow* R) { return R->StoryOption == Applied; });
	P->ChoiceLetter = AppliedRow ? (*AppliedRow)->Letter : Letter;
	P->bChoiceWasDecided = bAlready;
	Client_StoryChoiceResult(QuestId, P->ChoiceLetter, bAlready);

	P->Count = O->Count;
	AdvanceStep(*P);
	if (FDLQuestProgress* Still = FindProgressMutable(QuestId)) MarkDirty(*Still);
	BroadcastLocalChange(QuestId);
}

void UDLQuestComponent::Client_StoryChoiceResult_Implementation(FName QuestId, const FString& Letter, bool bWorldHadAlreadyChosen)
{
	OnStoryChoiceResult.Broadcast(QuestId, Letter, bWorldHadAlreadyChosen);
}

void UDLQuestComponent::SetBranchLetter(FName QuestId, const FString& Letter)
{
	if (FDLQuestProgress* P = FindProgressMutable(QuestId))
	{
		if (P->ChoiceLetter.IsEmpty() || !P->bChoiceWasDecided)
		{
			// Story choices win over dialogue branches; only fill when no story choice was made.
			if (DB() && DB()->GetStoryChoices(QuestId).Num() == 0) P->ChoiceLetter = Letter.Left(1);
			MarkDirty(*P);
		}
	}
}

bool UDLQuestComponent::IsGiverInWorld(FName QuestId) const
{
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(QuestId) : nullptr;
	const UDLQuestWorldSubsystem* W = UDLQuestWorldSubsystem::Get(this);
	return Q && W && !Q->Giver.IsNone() && W->FindNPC(Q->Giver) != nullptr;
}

bool UDLQuestComponent::FindGiverDataLocation(FName QuestId, FVector& OutLocation) const
{
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(QuestId) : nullptr;
	const FDLQuestNPCRow* N = (Q && !Q->Giver.IsNone()) ? D->FindNPC(Q->Giver) : nullptr;
	if (!N || !N->bHasLocation) return false;
	OutLocation = N->GetLocation();
	return true;
}

void UDLQuestComponent::TurnInWhereGiverMissing(const FVector& HeroLocation)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !GetWorld()) return;
	if (!UDLQuestSettings::Get()->bAutoTurnInWhenGiverMissing)
	{
		GiverMissingSince.Reset();
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	constexpr float GiverMissingRadius_cm = 3000.f;   // the giver's cell is loaded long before this
	constexpr double GiverMissingDelay_s = 5.0;       // streaming in after a Return Spell / teleport
	TSet<FName> StillWaiting;
	TArray<FName> ToComplete;
	for (const FDLQuestProgress& P : Progress.Items)
	{
		if (P.State != EDLQuestState::ReadyToTurnIn || IsGiverInWorld(P.QuestId)) continue;
		FVector At;
		if (FindGiverDataLocation(P.QuestId, At)
			&& FVector::DistSquared2D(At, HeroLocation) > FMath::Square(GiverMissingRadius_cm))
		{
			continue;   // giver only unloaded far away: hand it in there
		}
		StillWaiting.Add(P.QuestId);
		const double& Since = GiverMissingSince.FindOrAdd(P.QuestId, Now);
		if (Now - Since >= GiverMissingDelay_s) ToComplete.Add(P.QuestId);
	}
	for (auto It = GiverMissingSince.CreateIterator(); It; ++It)
	{
		if (!StillWaiting.Contains(It.Key()) || ToComplete.Contains(It.Key())) It.RemoveCurrent();
	}
	for (const FName& Id : ToComplete) CompleteQuest(Id);
}

void UDLQuestComponent::OnAllObjectivesDone(FDLQuestProgress& P)
{
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(P.QuestId) : nullptr;
	const FQuestObjective* Last = (Q && Q->Objectives.Num()) ? &Q->Objectives.Last() : nullptr;

	// Ending on a Talk means that talk was the hand-in.
	const bool bEndedOnTalk = Last && Last->Type == NAME_Talk;
	// A giver with a place in the data is only unloaded (World Partition): wait for the hand-in there.
	// TurnInWhereGiverMissing completes it if the hero gets there and the giver is not placed at all.
	FVector GiverAt;
	const bool bNoGiver = UDLQuestSettings::Get()->bAutoTurnInWhenGiverMissing && !IsGiverInWorld(P.QuestId)
		&& !FindGiverDataLocation(P.QuestId, GiverAt);
	if (bEndedOnTalk || bNoGiver)
	{
		const FName Id = P.QuestId;
		// Defer: CompleteQuest removes the item we hold a reference to.
		GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this, Id]() { CompleteQuest(Id); }));
		P.State = EDLQuestState::ReadyToTurnIn;
		return;
	}
	P.State = EDLQuestState::ReadyToTurnIn;
}

bool UDLQuestComponent::TurnInQuest(FName QuestId)
{
	const FDLQuestProgress* P = FindProgress(QuestId);
	if (!P || P->State != EDLQuestState::ReadyToTurnIn) return false;
	CompleteQuest(QuestId);
	return true;
}

void UDLQuestComponent::CompleteQuest(FName QuestId)
{
	const int32 Idx = Progress.Items.IndexOfByPredicate([QuestId](const FDLQuestProgress& P) { return P.QuestId == QuestId; });
	if (Idx == INDEX_NONE) return;
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(QuestId) : nullptr;
	if (!Q) return;

	const int32 QuestLevel = Progress.Items[Idx].QuestLevel;
	const FString ChoiceLetter = Progress.Items[Idx].ChoiceLetter;   // HF1: choice rewards
	Progress.Items.RemoveAt(Idx);
	Progress.MarkArrayDirty();

	if (Q->Repeatable)
	{
		FDLRepeatableRecord* R = Repeatables.FindByPredicate([QuestId](const FDLRepeatableRecord& X) { return X.QuestId == QuestId; });
		if (!R) { R = &Repeatables.AddDefaulted_GetRef(); R->QuestId = QuestId; }
		R->LastCompletedUnix = NowUnix();
		R->TimesCompleted++;
	}
	else
	{
		Completed.AddUnique(QuestId);
		CompletedSet.Add(QuestId);
	}

	int64 XP = 0, Gold = 0;
	GrantRewards(QuestId, QuestLevel, XP, Gold, ChoiceLetter);
	UDLSocialEvents::ReportStat(GetPlayerState(), TEXT("QuestsCompleted"), 1);   // social stats / achievements

	if (UDLStoryStateComponent* Story = UDLStoryStateComponent::Get(this))
	{
		Story->NotifyQuestCompleted(QuestId, GetPlayerState());
	}

	Client_QuestCompleted(QuestId, XP, Gold, Q->Repeatable);
	OnQuestCompleted.Broadcast(QuestId, XP, Gold, Q->Repeatable);
	BroadcastLocalChange(QuestId);
	UE_LOG(LogDLQuest, Log, TEXT("%s completed %s (+%lld XP, +%lld gold)"), *GetNameSafe(GetOwner()), *QuestId.ToString(), XP, Gold);

	// New quests may have opened (prereqs) and other quests may wait for this one's unlocks.
	RecheckObjectives();
}

void UDLQuestComponent::Client_QuestCompleted_Implementation(FName QuestId, int64 XP, int64 Gold, bool bRepeatable)
{
	if (GetOwner() && !GetOwner()->HasAuthority()) OnQuestCompleted.Broadcast(QuestId, XP, Gold, bRepeatable);
}

void UDLQuestComponent::GrantRewards(FName QuestId, int32 QuestLevel, int64& OutXP, int64& OutGold, const FString& ChoiceLetter)
{
	const UDLQuestDatabase* D = DB();
	const FQuestRow* Q = D ? D->FindQuest(QuestId) : nullptr;
	UObject* Hero = IDLQuestHeroInterface::FindImplementer(GetPlayerState());
	if (!Q) return;
	if (!Hero)
	{
		UE_LOG(LogDLQuest, Warning, TEXT("No IDLQuestHeroInterface on %s: quest rewards for %s were not given."), *GetNameSafe(GetOwner()), *QuestId.ToString());
	}

	OutXP = D->GetQuestXP(QuestId, QuestLevel, GetHeroLevel());
	OutGold = FMath::RandRange(Q->Rewards.GoldMin, FMath::Max(Q->Rewards.GoldMin, Q->Rewards.GoldMax));

	// Hand in quest items first (Collect objectives).
	if (Hero)
	{
		for (const FQuestObjective& O : Q->Objectives)
		{
			if (O.Type == NAME_Collect) IDLQuestHeroInterface::Execute_RemoveQuestItem(Hero, O.Target, O.Count);
		}
		if (OutXP > 0) IDLQuestHeroInterface::Execute_GrantXP(Hero, OutXP, QuestId);
		if (OutGold > 0) IDLQuestHeroInterface::Execute_GrantGold(Hero, OutGold, QuestId);
	}

	if (!Q->Rewards.LootTable.IsNone() && Hero) RollQuestLoot(Q->Rewards.LootTable, QuestLevel, Hero);

	// HF1: the picked choice row (personal choices: Decline skips the ExtraItems buff, Kill gives fox fur ...).
	const FDLQuestChoiceRow* PickedChoice = nullptr;
	if (!ChoiceLetter.IsEmpty())
	{
		for (const FDLQuestChoiceRow* C : D->GetStoryChoices(QuestId))
		{
			if (C && C->Letter == ChoiceLetter) { PickedChoice = C; break; }
		}
	}
	TArray<FString> Extra;
	if (!PickedChoice || !PickedChoice->bSkipRewardItems) Q->Rewards.ExtraItems.ParseIntoArray(Extra, TEXT(";"), true);
	if (PickedChoice && !PickedChoice->Grants.IsEmpty())
	{
		TArray<FString> Grants;
		PickedChoice->Grants.ParseIntoArray(Grants, TEXT(";"), true);
		for (FString& G : Grants)
		{
			G.TrimStartAndEndInline();
			const FString GoldAmount = G.StartsWith(TEXT("Gold_")) ? G.Mid(5) : FString();
			if (!GoldAmount.IsEmpty() && GoldAmount.IsNumeric())
			{
				const int64 Amount = FCString::Atoi64(*GoldAmount);
				if (Hero && Amount > 0) IDLQuestHeroInterface::Execute_GrantGold(Hero, Amount, QuestId);
				OutGold += FMath::Max<int64>(0, Amount);
				continue;
			}
			if (!G.IsEmpty()) Extra.Add(G);   // item ids go through the ExtraItems parser below (_xN, _Npct)
		}
	}
	for (FString& It : Extra)
	{
		It.TrimStartAndEndInline();
		if (It.IsEmpty() || !Hero) continue;
		// Data encodes quantity and odds in the id: ITEM_HealthPotion_x5, MOUNT_FrogPrince_10pct.
		int32 ExtraCount = 1;
		int32 Sep = INDEX_NONE;
		if (It.EndsWith(TEXT("pct")) && It.FindLastChar(TEXT('_'), Sep))
		{
			const FString Pct = It.Mid(Sep + 1, It.Len() - Sep - 4);
			if (!Pct.IsEmpty() && Pct.IsNumeric())
			{
				It.LeftInline(Sep);
				if (FMath::FRand() * 100.f >= FCString::Atof(*Pct)) continue;   // roll failed
			}
		}
		if (It.FindLastChar(TEXT('_'), Sep) && Sep + 2 < It.Len() && It[Sep + 1] == TEXT('x'))
		{
			const FString Num = It.Mid(Sep + 2);
			if (Num.IsNumeric())
			{
				ExtraCount = FMath::Max(1, FCString::Atoi(*Num));
				It.LeftInline(Sep);
			}
		}
		IDLQuestHeroInterface::Execute_GrantItemById(Hero, FName(*It), ExtraCount, QuestId);
	}

	UDLExplorationComponent* Explore = UDLExplorationComponent::FindFor(GetOwner());
	UDLSkillComponent* Skills = UDLSkillComponent::FindFor(GetPlayerState());
	// R5 core-systems: the level 50 black quests (Q_K50_*, Unlocks ReviveCharge_Plus1) give +1 free revive. Also by quest
	// id, in case the imported DT_AllQuests row has no Unlocks entry. Server only (rewards run on the server).
	{
		static const FName ReviveChargeUnlockId(TEXT("ReviveCharge_Plus1"));
		const bool bReviveQuest = D->GetUnlocks(QuestId).Contains(ReviveChargeUnlockId) || QuestId.ToString().StartsWith(TEXT("Q_K50_"));
		if (bReviveQuest && GetOwner() && GetOwner()->HasAuthority())
		{
			if (UDLDeathComponent* ReviveDeath = UDLDeathComponent::FindFor(GetPlayerState()))
			{
				ReviveDeath->AddFreeRevives(1);
				UE_LOG(LogDLQuest, Log, TEXT("%s: +1 free revive from %s"), *GetNameSafe(GetOwner()), *QuestId.ToString());
			}
		}
	}
	for (const FName& Unlock : D->GetUnlocks(QuestId))
	{
		if (Unlock == TEXT("ReviveCharge_Plus1")) continue; // R5: granted above
		// Skill-system unlocks (Feature_CardDraft free draft; the red ultimate unlocks were already picked at the
		// quest's Choice step). Handled ones are not passed to GrantUnlock, so they can't be granted twice.
		if (Skills && Skills->HandleQuestUnlock(Unlock, QuestId)) continue;
		if (Unlock.ToString().StartsWith(TEXT("Waystone_")) && Explore)
		{
			Explore->AttuneWaystone(Unlock);
		}
		else if (Unlock.ToString().StartsWith(TEXT("ACH_")) && Explore)
		{
			Explore->GrantAchievement(Unlock);
		}
		else if (Hero)
		{
			IDLQuestHeroInterface::Execute_GrantUnlock(Hero, Unlock, QuestId);
		}
	}
}

void UDLQuestComponent::RollQuestLoot(FName LootTableId, int32 ItemLevel, UObject* Hero)
{
	const UDLQuestDatabase* D = DB();
	const FDLQuestLootTableRow* LT = D ? D->FindQuestLootTable(LootTableId) : nullptr;
	UDLLootSubsystem* Loot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;
	if (!LT || !Loot) return;

	// Rarity weights above MinRarity (guess, tune in DT_QuestLootTables via RarityBonusPct).
	static const float BaseWeights[] = { 50.f, 30.f, 13.f, 5.f, 1.6f, 0.4f };   // Common, Magic, Rare, Epic, Heroic, Legendary
	const UEnum* RarityEnum = StaticEnum<EDLRarity>();
	const int64 MinValue = RarityEnum ? RarityEnum->GetValueByNameString(LT->MinRarity.ToString()) : 0;
	const int32 MinR = FMath::Clamp<int32>(MinValue == INDEX_NONE ? 0 : (int32)MinValue, 0, 5);
	// LT_Tutorial: Common/Magic only (table note).
	const int32 MaxR = LootTableId == TEXT("LT_Tutorial") ? 1 : 5;
	const float MagicFind = IDLQuestHeroInterface::Execute_GetMagicFind(Hero);

	TArray<FDLItemInstance> Items;
	for (int32 Roll = 0; Roll < FMath::Max(1, LT->Rolls); ++Roll)
	{
		float Weights[6] = {};
		float Total = 0.f;
		for (int32 R = MinR; R <= MaxR; ++R)
		{
			const float Bonus = R > MinR ? (1.f + LT->RarityBonusPct / 100.f) * (1.f + MagicFind) : 1.f;
			Weights[R] = BaseWeights[R] * Bonus;
			Total += Weights[R];
		}
		float Pick = FMath::FRandRange(0.f, Total);
		int32 Rarity = MinR;
		for (int32 R = MinR; R <= MaxR; ++R) { Pick -= Weights[R]; if (Pick <= 0.f) { Rarity = R; break; } }
		Items.Add(Loot->RollItem((EDLRarity)Rarity, FMath::Max(1, ItemLevel)));
	}
	if (Items.Num()) IDLQuestHeroInterface::Execute_GrantItems(Hero, Items, LootTableId);
	if (!LT->GuaranteedExtra.IsNone()) IDLQuestHeroInterface::Execute_GrantItemById(Hero, LT->GuaranteedExtra, 1, LootTableId);
}

// ---------------------------------------------------------------------------------------------
// Level-ups: red / black pools
// ---------------------------------------------------------------------------------------------

void UDLQuestComponent::NotifyLevelChanged(int32 NewLevel)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	LastKnownLevel = FMath::Max(1, NewLevel);
	const UDLQuestDatabase* D = DB();
	if (!D) return;

	bool bChanged = false;
	for (const TPair<FName, int32>& Pool : D->GetPoolUnlockLevels())
	{
		if (NewLevel < Pool.Value || !GetPoolPick(Pool.Key).IsNone()) continue;
		const TArray<FName>& Options = D->GetPoolQuests(Pool.Key);
		if (Options.Num() == 0) continue;
		// One random quest per pool (25% each for 4), fixed for this life, no reroll.
		FDLQuestPoolPick& Pick = Pools.AddDefaulted_GetRef();
		Pick.Pool = Pool.Key;
		Pick.QuestId = Options[FMath::RandHelper(Options.Num())];
		bChanged = true;
		UE_LOG(LogDLQuest, Log, TEXT("%s: pool %s picked %s"), *GetNameSafe(GetOwner()), *Pool.Key.ToString(), *Pick.QuestId.ToString());
	}
	if (bChanged) OnRep_Pools();
	RecheckObjectives();   // ReachLevel steps
	OnQuestLogChanged.Broadcast();
}

// ---------------------------------------------------------------------------------------------
// Replication helpers
// ---------------------------------------------------------------------------------------------

void UDLQuestComponent::MarkDirty(FDLQuestProgress& P)
{
	Progress.MarkItemDirty(P);
}

void UDLQuestComponent::BroadcastLocalChange(FName QuestId)
{
	// Listen server / standalone: fire the UI events here; remote clients get them from the fast array callbacks.
	const APlayerState* PS = GetPlayerState();
	const APlayerController* PC = PS ? Cast<APlayerController>(PS->GetOwner()) : nullptr;
	if (PC && PC->IsLocalController())
	{
		OnQuestUpdated.Broadcast(QuestId);
		OnQuestLogChanged.Broadcast();
	}
}

void UDLQuestComponent::HandleItemChanged(const FDLQuestProgress& Item, bool bRemoved)
{
	OnQuestUpdated.Broadcast(Item.QuestId);
	// A removal arrives before the quest leaves Progress.Items: the log refresh waits for HandleProgressReceived.
	bRepLogDirty = true;
}

void UDLQuestComponent::HandleProgressReceived()
{
	if (!bRepLogDirty) return;
	bRepLogDirty = false;
	OnQuestLogChanged.Broadcast();
}

void UDLQuestComponent::OnRep_Completed()
{
	CompletedSet = TSet<FName>(Completed);
	OnQuestLogChanged.Broadcast();
}

void UDLQuestComponent::OnRep_Pools()
{
	OnQuestLogChanged.Broadcast();
}

// ---------------------------------------------------------------------------------------------
// Admin, reset, save
// ---------------------------------------------------------------------------------------------

void UDLQuestComponent::AdminCompleteQuest(FName QuestId)
{
	if (!FindProgress(QuestId)) AcceptQuest(QuestId, true);
	if (FindProgress(QuestId)) CompleteQuest(QuestId);
}

void UDLQuestComponent::AdminAdvanceStep(FName QuestId)
{
	if (FDLQuestProgress* P = FindProgressMutable(QuestId))
	{
		AdvanceStep(*P);
		if (FDLQuestProgress* Still = FindProgressMutable(QuestId)) MarkDirty(*Still);
		BroadcastLocalChange(QuestId);
	}
}

void UDLQuestComponent::AdminResetQuest(FName QuestId)
{
	Progress.Items.RemoveAll([QuestId](const FDLQuestProgress& P) { return P.QuestId == QuestId; });
	Progress.MarkArrayDirty();
	Completed.Remove(QuestId);
	CompletedSet.Remove(QuestId);
	Repeatables.RemoveAll([QuestId](const FDLRepeatableRecord& R) { return R.QuestId == QuestId; });
	BroadcastLocalChange(QuestId);
}

void UDLQuestComponent::ResetAll()
{
	Progress.Items.Reset();
	Progress.MarkArrayDirty();
	Completed.Reset();
	CompletedSet.Reset();
	Repeatables.Reset();
	Pools.Reset();
	PendingShares.Reset();
	PendingStartedBanners.Reset();
	GiverMissingSince.Reset();
	LastKnownLevel = 1;
	OnQuestLogChanged.Broadcast();
}

FDLQuestSaveData UDLQuestComponent::ExportSave() const
{
	FDLQuestSaveData S;
	S.Active = Progress.Items;
	S.Completed = Completed;
	S.Repeatables = Repeatables;
	S.Pools = Pools;
	return S;
}

void UDLQuestComponent::ImportSave(const FDLQuestSaveData& Data)
{
	const UDLQuestDatabase* D = DB();
	Progress.Items.Reset();
	for (const FDLQuestProgress& P : Data.Active)
	{
		// Drop quests removed from the tables since the save; clamp steps if objectives changed.
		const int32 Num = D ? D->NumObjectives(P.QuestId) : 0;
		if (D && !D->FindQuest(P.QuestId)) continue;
		FDLQuestProgress& Copy = Progress.Items.Add_GetRef(P);
		Copy.Step = FMath::Clamp(Copy.Step, 0, FMath::Max(0, Num));
	}
	Progress.MarkArrayDirty();
	Completed = Data.Completed;
	CompletedSet = TSet<FName>(Completed);
	Repeatables = Data.Repeatables;
	Pools = Data.Pools;
	NotifyLevelChanged(GetHeroLevel());
}
