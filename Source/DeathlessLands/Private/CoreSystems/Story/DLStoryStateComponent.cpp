#include "CoreSystems/Story/DLStoryStateComponent.h"
#include "CoreSystems/DLCoreSystemsSettings.h"
#include "CoreSystems/DLServerWorldSaveSubsystem.h"
#include "CoreSystems/Environment/DLSeasonCalendar.h"

#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"

UDLStoryStateComponent::UDLStoryStateComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLStoryStateComponent* UDLStoryStateComponent::Get(const UObject* WorldContext)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
	return GS ? GS->FindComponentByClass<UDLStoryStateComponent>() : nullptr;
}

void UDLStoryStateComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLStoryStateComponent, Records);
}

void UDLStoryStateComponent::BeginPlay()
{
	Super::BeginPlay();
	LoadTable();

	if (GetOwner()->HasAuthority())
	{
		if (UDLServerWorldSaveSubsystem* Save = UDLServerWorldSaveSubsystem::Get(this))
		{
			if (const TArray<FDLStoryStateRecord>* Loaded = Save->GetLoadedStoryStates())
			{
				ImportSave(*Loaded);
			}
		}
	}
}

void UDLStoryStateComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Final save while this component still exists (the save subsystem's Deinitialize runs after the GameState is gone).
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		if (UDLServerWorldSaveSubsystem* Save = UDLServerWorldSaveSubsystem::Get(this))
		{
			Save->SaveNow(false);
		}
	}
	SetLookup.Empty();
	Super::EndPlay(EndPlayReason);
}

void UDLStoryStateComponent::LoadTable()
{
	StatesTable = UDLCoreSystemsSettings::Get()->ServerStoryStatesTable.LoadSynchronous();
	if (!StatesTable)
	{
		UE_LOG(LogDLCore, Error, TEXT("Story: ServerStoryStatesTable not set in DeathlessLands Core Systems settings."));
	}
}

bool UDLStoryStateComponent::IsKnownState(FName State) const
{
	return StatesTable && StatesTable->FindRow<FDLServerStoryStateRow>(State, TEXT("Known"), false) != nullptr;
}

int64 UDLStoryStateComponent::GetStateSetUnixTime(FName State) const
{
	const FDLStoryStateRecord* R = Records.FindByPredicate([State](const FDLStoryStateRecord& X) { return X.State == State; });
	return R ? R->SetUnixSeconds : 0;
}

bool UDLStoryStateComponent::GetDecidedChoice(FName QuestId, FString& OutOption, FName& OutState) const
{
	if (!StatesTable) return false;
	bool bFound = false;
	StatesTable->ForeachRow<FDLServerStoryStateRow>(TEXT("Decided"), [&](const FName& Key, const FDLServerStoryStateRow& Row)
	{
		if (!bFound && Row.TriggerType == EDLStoryTriggerType::Choice && Row.TriggerQuest == QuestId && IsStateSet(Key))
		{
			OutOption = Row.Option;
			OutState = Key;
			bFound = true;
		}
	});
	return bFound;
}

FString UDLStoryStateComponent::NameOf(const APlayerState* PS)
{
	return PS ? PS->GetPlayerName() : FString(TEXT("Unknown"));
}

// ---------------------------------------------------------------------------
// Server
// ---------------------------------------------------------------------------

void UDLStoryStateComponent::NotifyQuestCompleted(FName QuestId, APlayerState* CompletedBy)
{
	if (!GetOwner()->HasAuthority() || !StatesTable) return;

	TArray<FName> ToSet;
	StatesTable->ForeachRow<FDLServerStoryStateRow>(TEXT("QuestComplete"), [&](const FName& Key, const FDLServerStoryStateRow& Row)
	{
		if (Row.TriggerType == EDLStoryTriggerType::QuestComplete && Row.TriggerQuest == QuestId && !IsStateSet(Key))
		{
			ToSet.Add(Key);
		}
	});
	for (const FName& S : ToSet)
	{
		SetStateInternal(S, true, NameOf(CompletedBy), false);
	}
}

FString UDLStoryStateComponent::ResolveChoice(FName QuestId, const FString& WantedOption, APlayerState* ChosenBy, bool& bOutWasAlreadyDecided)
{
	bOutWasAlreadyDecided = false;
	if (!GetOwner()->HasAuthority() || !StatesTable) return WantedOption;

	FString Existing; FName ExistingState;
	if (GetDecidedChoice(QuestId, Existing, ExistingState))
	{
		bOutWasAlreadyDecided = true;
		return Existing; // first group decided for the whole server
	}

	FName Match;
	StatesTable->ForeachRow<FDLServerStoryStateRow>(TEXT("Choice"), [&](const FName& Key, const FDLServerStoryStateRow& Row)
	{
		if (Match.IsNone() && Row.TriggerType == EDLStoryTriggerType::Choice && Row.TriggerQuest == QuestId
			&& Row.Option.Equals(WantedOption, ESearchCase::IgnoreCase))
		{
			Match = Key;
		}
	});

	if (Match.IsNone())
	{
		UE_LOG(LogDLCore, Warning, TEXT("Story: quest %s has no choice row for option '%s'."), *QuestId.ToString(), *WantedOption);
		return WantedOption;
	}

	SetStateInternal(Match, true, NameOf(ChosenBy), false);
	return WantedOption;
}

void UDLStoryStateComponent::AdminSetState(FName State, bool bSet)
{
	if (!GetOwner()->HasAuthority()) return;
	if (!IsKnownState(State))
	{
		UE_LOG(LogDLCore, Warning, TEXT("Story: unknown state %s (not in DT_ServerStoryStates)."), *State.ToString());
		return;
	}
	SetStateInternal(State, bSet, TEXT("Admin"), false);
}

void UDLStoryStateComponent::SetStateInternal(FName State, bool bSet, const FString& By, bool bInitial)
{
	const bool bIsSet = IsStateSet(State);
	if (bIsSet == bSet) return;

	if (bSet)
	{
		FDLStoryStateRecord R;
		R.State = State;
		R.SetUnixSeconds = FDLSeasonCalendar::NowUnix();
		R.SetBy = By;
		Records.Add(R);
		UE_LOG(LogDLCore, Log, TEXT("Story: %s set by %s. The world has changed."), *State.ToString(), *By);
	}
	else
	{
		Records.RemoveAll([State](const FDLStoryStateRecord& X) { return X.State == State; });
	}
	RebuildLookup();
	OnStoryStateChanged.Broadcast(State, bSet, bInitial);

	// Irreversible: write it to disk right away.
	if (!bInitial)
	{
		if (UDLServerWorldSaveSubsystem* Save = UDLServerWorldSaveSubsystem::Get(this))
		{
			Save->RequestSave();
		}
	}
}

void UDLStoryStateComponent::ImportSave(const TArray<FDLStoryStateRecord>& In)
{
	Records.Reset();
	if (!StatesTable && In.Num() > 0)
	{
		// Keep every saved state when the table is missing, so the next save does not erase the server's story.
		UE_LOG(LogDLCore, Error, TEXT("Story: ServerStoryStatesTable not loaded; keeping %d saved story states unchecked."), In.Num());
	}
	for (const FDLStoryStateRecord& R : In)
	{
		if (StatesTable && !IsKnownState(R.State))
		{
			UE_LOG(LogDLCore, Warning, TEXT("Story: saved state %s no longer exists in the table, dropped."), *R.State.ToString());
			continue;
		}
		Records.Add(R);
	}
	RebuildLookup();
	for (const FDLStoryStateRecord& R : Records)
	{
		OnStoryStateChanged.Broadcast(R.State, true, true);
	}
}

void UDLStoryStateComponent::RebuildLookup()
{
	SetLookup.Reset();
	for (const FDLStoryStateRecord& R : Records) SetLookup.Add(R.State);
}

// ---------------------------------------------------------------------------
// Client
// ---------------------------------------------------------------------------

void UDLStoryStateComponent::OnRep_Records(const TArray<FDLStoryStateRecord>& OldRecords)
{
	const bool bInitial = !bReceivedInitialRep;
	bReceivedInitialRep = true;

	TSet<FName> Old;
	for (const FDLStoryStateRecord& R : OldRecords) Old.Add(R.State);
	RebuildLookup();

	for (const FName& S : SetLookup)
	{
		if (!Old.Contains(S)) OnStoryStateChanged.Broadcast(S, true, bInitial);
	}
	for (const FName& S : Old)
	{
		if (!SetLookup.Contains(S)) OnStoryStateChanged.Broadcast(S, false, bInitial);
	}
}
