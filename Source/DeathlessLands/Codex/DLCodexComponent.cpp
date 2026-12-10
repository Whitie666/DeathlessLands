#include "Codex/DLCodexComponent.h"

#include "DeathlessLands.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace DLCodexComponentPrivate
{
	// While set, UnlockPage only marks the codex dirty; the caller saves once at the end (an event can open many pages).
	static bool GDeferSave = false;
	static const UDataTable* CodexTable()
	{
		const UDataTable* T = UDLCodexSettings::Get()->CodexTable.LoadSynchronous();
		return (T && T->GetRowStruct() == FDLCodexRow::StaticStruct()) ? T : nullptr;
	}

	static FString ProgressKey(EDLCodexUnlock Type, const FString& Target)
	{
		return FString::Printf(TEXT("%d:%s"), int32(Type), *Target);
	}

	static TArray<UDLCodexComponent*> AllCodexes(const UWorld* World)
	{
		TArray<UDLCodexComponent*> Out;
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		if (GS)
		{
			for (APlayerState* PS : GS->PlayerArray)
			{
				if (UDLCodexComponent* C = PS ? PS->FindComponentByClass<UDLCodexComponent>() : nullptr)
				{
					Out.Add(C);
				}
			}
		}
		return Out;
	}

	// Server-wide pages (Scope=Server) live in their own slot so late joiners / reconnects / restarts get them.
	static const TCHAR* ServerSlot = TEXT("DLCodex__Server");
	static constexpr float SaveThrottleSeconds = 15.f;

	static TArray<FName> LoadServerPages()
	{
		TArray<FName> Out;
		if (UGameplayStatics::DoesSaveGameExist(ServerSlot, 0))
		{
			if (const UDLCodexSave* Save = Cast<UDLCodexSave>(UGameplayStatics::LoadGameFromSlot(ServerSlot, 0)))
			{
				Out = Save->Pages;
			}
		}
		return Out;
	}

	static void AddServerPage(FName Page)
	{
		if (!UDLCodexSettings::Get()->bSaveAccountPages || Page.IsNone())
		{
			return;
		}
		TArray<FName> Pages = LoadServerPages();
		if (Pages.Contains(Page))
		{
			return;
		}
		Pages.Add(Page);
		if (UDLCodexSave* Save = Cast<UDLCodexSave>(UGameplayStatics::CreateSaveGameObject(UDLCodexSave::StaticClass())))
		{
			Save->Pages = MoveTemp(Pages);
			UGameplayStatics::SaveGameToSlot(Save, ServerSlot, 0);
		}
	}
}

UDLCodexComponent::UDLCodexComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLCodexComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLCodexComponent, Unlocked, COND_OwnerOnly);
}

UDLCodexComponent* UDLCodexComponent::FindFor(const AActor* Actor)
{
	if (!Actor)
	{
		return nullptr;
	}
	const APlayerState* PS = Cast<APlayerState>(Actor);
	if (!PS)
	{
		if (const APawn* Pawn = Cast<APawn>(Actor)) { PS = Pawn->GetPlayerState(); }
		else if (const AController* C = Cast<AController>(Actor)) { PS = C->PlayerState; }
		else if (const APawn* OwnerPawn = Cast<APawn>(Actor->GetOwner())) { PS = OwnerPawn->GetPlayerState(); }
	}
	return PS ? PS->FindComponentByClass<UDLCodexComponent>() : nullptr;
}

void UDLCodexComponent::Report(const AActor* Actor, EDLCodexUnlock Type, const FString& Target, int32 Count)
{
	UDLCodexComponent* C = FindFor(Actor);
	if (C && C->GetOwner() && C->GetOwner()->HasAuthority())
	{
		C->NotifyEvent(Type, Target, Count);
	}
}

void UDLCodexComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner() && GetOwner()->HasAuthority() && GetWorld())
	{
		// The player id is set during login; wait a moment so the save slot name is the real one.
		GetWorld()->GetTimerManager().SetTimer(LoadTimer, FTimerDelegate::CreateUObject(this, &UDLCodexComponent::LoadAccount), 1.0f, false);
	}
}

void UDLCodexComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(SaveTimer);
		GetWorld()->GetTimerManager().ClearTimer(LoadTimer);
	}
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		FlushSave();
	}
	Super::EndPlay(EndPlayReason);
}

void UDLCodexComponent::ScheduleSave()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		SaveAccount();
		return;
	}
	if (!World->GetTimerManager().IsTimerActive(SaveTimer))
	{
		World->GetTimerManager().SetTimer(SaveTimer, FTimerDelegate::CreateUObject(this, &UDLCodexComponent::FlushSave), DLCodexComponentPrivate::SaveThrottleSeconds, false);
	}
}

FString UDLCodexComponent::SlotName() const
{
	const APlayerState* PS = Cast<APlayerState>(GetOwner());
	FString Id = PS ? (PS->GetUniqueId().IsValid() ? PS->GetUniqueId().ToString() : PS->GetPlayerName()) : FString();
	if (Id.IsEmpty())
	{
		Id = TEXT("Local");
	}
	FString Clean;
	for (const TCHAR Ch : Id)
	{
		Clean.AppendChar(FChar::IsAlnum(Ch) ? Ch : TEXT('_'));
	}
	return TEXT("DLCodex_") + Clean.Left(60);
}

void UDLCodexComponent::LoadAccount()
{
	bLoaded = true;
	if (UDLCodexSettings::Get()->bSaveAccountPages)
	{
		const FString Slot = SlotName();
		if (UGameplayStatics::DoesSaveGameExist(Slot, 0))
		{
			if (const UDLCodexSave* Save = Cast<UDLCodexSave>(UGameplayStatics::LoadGameFromSlot(Slot, 0)))
			{
				for (const FName& P : Save->Pages)
				{
					Unlocked.AddUnique(P);
				}
				for (const TPair<FString, int32>& It : Save->Progress)
				{
					int32& Cur = Progress.FindOrAdd(It.Key);
					Cur = FMath::Max(Cur, It.Value);
				}
			}
		}
		// Server-wide pages unlocked before this player joined (or before a restart).
		for (const FName& P : DLCodexComponentPrivate::LoadServerPages())
		{
			Unlocked.AddUnique(P);
		}
	}
	NotifyEvent(EDLCodexUnlock::Always, FString());
	if (GetNetMode() != NM_DedicatedServer)
	{
		OnRep_Unlocked();   // listen host / standalone: no OnRep on the server
	}
}

void UDLCodexComponent::SaveAccount()
{
	if (!bLoaded || !UDLCodexSettings::Get()->bSaveAccountPages)
	{
		return;
	}
	bSaveDirty = false;
	UDLCodexSave* Save = Cast<UDLCodexSave>(UGameplayStatics::CreateSaveGameObject(UDLCodexSave::StaticClass()));
	if (!Save)
	{
		return;
	}
	if (const UDataTable* T = DLCodexComponentPrivate::CodexTable())
	{
		for (const FName& P : Unlocked)
		{
			const FDLCodexRow* Row = T->FindRow<FDLCodexRow>(P, TEXT("DLCodex"), false);
			if (!Row || Row->Scope == EDLCodexScope::Account)
			{
				Save->Pages.Add(P);
			}
		}
	}
	Save->Progress = Progress;
	UGameplayStatics::AsyncSaveGameToSlot(Save, SlotName(), 0);
}

bool UDLCodexComponent::TargetMatches(const FString& Pattern, const FString& Target)
{
	const FString P = Pattern.TrimStartAndEnd();
	if (P.IsEmpty())
	{
		return true;
	}
	if (P.EndsWith(TEXT("*")))
	{
		return Target.StartsWith(P.LeftChop(1), ESearchCase::IgnoreCase);
	}
	return P.Equals(Target, ESearchCase::IgnoreCase);
}

void UDLCodexComponent::NotifyEvent(EDLCodexUnlock Type, const FString& Target, int32 Count)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	const UDataTable* T = DLCodexComponentPrivate::CodexTable();
	if (!T)
	{
		return;
	}
	if (Type != EDLCodexUnlock::Always && Type != EDLCodexUnlock::HeroLevel)
	{
		const FString TrimmedTarget = Target.TrimStartAndEnd();
		if (TrimmedTarget.IsEmpty() || TrimmedTarget.Equals(TEXT("None"), ESearchCase::IgnoreCase))
		{
			return;   // prototype mobs report "None": nothing to count
		}
	}
	// Only events that some DT_Codex row listens for are counted and saved (also rows already unlocked, so counts stay right).
	bool bRelevant = Type == EDLCodexUnlock::Always;
	if (!bRelevant)
	{
		T->ForeachRow<FDLCodexRow>(TEXT("DLCodex"), [&](const FName& Key, const FDLCodexRow& Row)
		{
			if (!bRelevant && Row.UnlockType == Type && (Type == EDLCodexUnlock::HeroLevel || TargetMatches(Row.UnlockTarget, Target)))
			{
				bRelevant = true;
			}
		});
		if (!bRelevant)
		{
			return;
		}
	}
	// Stat and HeroLevel report the current value; everything else counts occurrences.
	const bool bAbsolute = Type == EDLCodexUnlock::Stat || Type == EDLCodexUnlock::HeroLevel;
	int32 Have = Count;
	bool bProgressChanged = false;
	if (!bAbsolute && Type != EDLCodexUnlock::Always)
	{
		int32& Cur = Progress.FindOrAdd(DLCodexComponentPrivate::ProgressKey(Type, Target));
		Cur += FMath::Max(1, Count);
		Have = Cur;
		bProgressChanged = true;
	}
	TArray<FName> ToUnlock;
	T->ForeachRow<FDLCodexRow>(TEXT("DLCodex"), [&](const FName& Key, const FDLCodexRow& Row)
	{
		if (Row.UnlockType != Type || Unlocked.Contains(Key))
		{
			return;
		}
		bool bOk = false;
		switch (Type)
		{
		case EDLCodexUnlock::Always:    bOk = true; break;
		case EDLCodexUnlock::HeroLevel: bOk = Have >= FCString::Atoi(*Row.UnlockTarget); break;
		case EDLCodexUnlock::Stat:      bOk = TargetMatches(Row.UnlockTarget, Target) && Have >= Row.UnlockCount; break;
		default:                        bOk = TargetMatches(Row.UnlockTarget, Target) && Have >= FMath::Max(1, Row.UnlockCount); break;
		}
		if (bOk)
		{
			ToUnlock.Add(Key);
		}
	});
	DLCodexComponentPrivate::GDeferSave = true;
	for (const FName& Key : ToUnlock)
	{
		UnlockPage(Key);
	}
	DLCodexComponentPrivate::GDeferSave = false;
	for (UDLCodexComponent* C : DLCodexComponentPrivate::AllCodexes(GetWorld()))
	{
		if (C->bSaveDirty) { C->SaveAccount(); }
	}
	if (bSaveDirty) { SaveAccount(); }
	else if (bProgressChanged)
	{
		bSaveDirty = true;   // counter only: write it at most every SaveThrottleSeconds (and in EndPlay)
		ScheduleSave();
	}
}

bool UDLCodexComponent::UnlockPage(FName PageRow)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || PageRow.IsNone())
	{
		return false;
	}
	const UDataTable* T = DLCodexComponentPrivate::CodexTable();
	const FDLCodexRow* Row = T ? T->FindRow<FDLCodexRow>(PageRow, TEXT("DLCodex"), false) : nullptr;
	TArray<UDLCodexComponent*> Targets;
	if (Row && Row->Scope == EDLCodexScope::Server)
	{
		Targets = DLCodexComponentPrivate::AllCodexes(GetWorld());
	}
	Targets.AddUnique(this);

	if (Row && Row->Scope == EDLCodexScope::Server)
	{
		DLCodexComponentPrivate::AddServerPage(PageRow);
	}

	bool bNewHere = false;
	for (UDLCodexComponent* C : Targets)
	{
		if (C->Unlocked.Contains(PageRow))
		{
			continue;
		}
		C->Unlocked.Add(PageRow);
		bNewHere |= (C == this);
		if (C->GetNetMode() != NM_DedicatedServer)
		{
			C->OnRep_Unlocked();
		}
		C->bSaveDirty = true;
		if (!DLCodexComponentPrivate::GDeferSave)
		{
			C->SaveAccount();
		}
	}
	if (bNewHere)
	{
		UE_LOG(LogDeathless, Log, TEXT("[DLCodex] %s unlocked %s"), *GetNameSafe(GetOwner()), *PageRow.ToString());
	}
	return bNewHere;
}

void UDLCodexComponent::OnRep_Unlocked()
{
	// Only the owning client (or a listen host / standalone player) announces pages.
	const APlayerState* PS = Cast<APlayerState>(GetOwner());
	const APlayerController* PC = PS ? Cast<APlayerController>(PS->GetOwner()) : nullptr;
	const bool bLocal = PC && PC->IsLocalController();
	const bool bFirst = SeenOnClient.Num() == 0;
	for (const FName& P : Unlocked)
	{
		bool bAlready = false;
		SeenOnClient.Add(P, &bAlready);
		if (!bAlready && !bFirst && bLocal)
		{
			OnPageUnlocked.Broadcast(P);
		}
	}
}

// ------------------------------------------------------------------ console (server / standalone)

static void DLCodexComponent_ForEach(UWorld* World, TFunctionRef<void(UDLCodexComponent&)> Fn)
{
	for (UDLCodexComponent* C : DLCodexComponentPrivate::AllCodexes(World))
	{
		Fn(*C);
	}
}

static FAutoConsoleCommandWithWorldAndArgs GDLCodexUnlockCmd(
	TEXT("DL.Codex.Unlock"),
	TEXT("Server: unlock a DT_Codex page row, every page of an EntryId, or * for all pages, for every player."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const UDataTable* T = DLCodexComponentPrivate::CodexTable();
		if (!T || Args.Num() < 1)
		{
			UE_LOG(LogDeathless, Warning, TEXT("[DLCodex] usage DL.Codex.Unlock <PageRow|EntryId|*> (CodexTable set: %d)"), T ? 1 : 0);
			return;
		}
		TArray<FName> Pages;
		T->ForeachRow<FDLCodexRow>(TEXT("DLCodex"), [&](const FName& Key, const FDLCodexRow& Row)
		{
			if (Args[0] == TEXT("*") || Key.ToString().Equals(Args[0], ESearchCase::IgnoreCase) || Row.EntryId.ToString().Equals(Args[0], ESearchCase::IgnoreCase))
			{
				Pages.Add(Key);
			}
		});
		DLCodexComponentPrivate::GDeferSave = true;
		DLCodexComponent_ForEach(World, [&](UDLCodexComponent& C) { for (const FName& P : Pages) { C.UnlockPage(P); } });
		DLCodexComponentPrivate::GDeferSave = false;
		DLCodexComponent_ForEach(World, [&](UDLCodexComponent& C) { C.FlushSave(); });
		UE_LOG(LogDeathless, Log, TEXT("[DLCodex] unlock %s: %d pages"), *Args[0], Pages.Num());
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLCodexEventCmd(
	TEXT("DL.Codex.Event"),
	TEXT("Server: DL.Codex.Event <Always|Discover|EnterRegion|See|Kill|QuestAccept|QuestDone|Talk|State|Stat|BreachClosed|HeroLevel|OwnEcho> <Target> [Count]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const UEnum* E = StaticEnum<EDLCodexUnlock>();
		const int64 V = (E && Args.Num() >= 1) ? E->GetValueByNameString(Args[0]) : INDEX_NONE;
		if (V == INDEX_NONE)
		{
			UE_LOG(LogDeathless, Warning, TEXT("[DLCodex] unknown unlock type"));
			return;
		}
		const FString Target = Args.Num() >= 2 ? Args[1] : FString();
		const int32 Count = Args.Num() >= 3 ? FCString::Atoi(*Args[2]) : 1;
		DLCodexComponent_ForEach(World, [&](UDLCodexComponent& C) { C.NotifyEvent(EDLCodexUnlock(V), Target, Count); });
	}));

static FAutoConsoleCommandWithWorldAndArgs GDLCodexListCmd(
	TEXT("DL.Codex.List"),
	TEXT("Log each player's unlocked codex page count and the last 10 pages."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		DLCodexComponent_ForEach(World, [&](UDLCodexComponent& C)
		{
			const TArray<FName>& P = C.GetUnlockedPages();
			FString Last;
			for (int32 i = FMath::Max(0, P.Num() - 10); i < P.Num(); ++i) { Last += P[i].ToString() + TEXT(" "); }
			UE_LOG(LogDeathless, Log, TEXT("[DLCodex] %s: %d pages. Last: %s"), *GetNameSafe(C.GetOwner()), P.Num(), *Last);
		});
	}));
