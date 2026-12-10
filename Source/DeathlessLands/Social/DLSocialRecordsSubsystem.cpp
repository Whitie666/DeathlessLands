#include "Social/DLSocialRecordsSubsystem.h"
#include "Social/DLSocialDataSubsystem.h"
#include "Social/DLSocialSettings.h"
#include "Social/DLTitleComponent.h"
#include "Social/DLLeaderboardComponent.h"

#include "Quests/DLExplorationComponent.h"
#include "CoreSystems/DLCoreTypes.h" // DLSave::WorldSlot

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/GameplayStatics.h"
#include "Algo/Reverse.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLSocialRecords, Log, All);

namespace DLSocialRecordsPrivate
{
	const FName RecStatPlayed(TEXT("PlayedSeconds"));
	const FName RecStatLevel(TEXT("Level"));
	const FName RecStatAccAchievements(TEXT("Acc_Achievements"));

	int64 RecGet(const TArray<FDLStatValue>& Stats, FName Stat, bool& bFound)
	{
		for (const FDLStatValue& V : Stats) { if (V.Stat == Stat) { bFound = true; return V.Value; } }
		bFound = false;
		return 0;
	}
}
using namespace DLSocialRecordsPrivate;

UDLSocialRecordsSubsystem* UDLSocialRecordsSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_Client) { return nullptr; }
	const UGameInstance* GI = World->GetGameInstance();
	UDLSocialRecordsSubsystem* S = GI ? GI->GetSubsystem<UDLSocialRecordsSubsystem>() : nullptr;
	if (S && !S->bLoaded) { S->Load(); }
	return S;
}

bool UDLSocialRecordsSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Created everywhere; it only loads/saves the first time server code asks for it (Get returns null on clients).
	return true;
}

void UDLSocialRecordsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UDLSocialDataSubsystem>();
	Super::Initialize(Collection);
}

void UDLSocialRecordsSubsystem::Deinitialize()
{
	if (bLoaded && bSaveDirty) { SaveNow(false); }
	Super::Deinitialize();
}

bool UDLSocialRecordsSubsystem::IsServer() const
{
	const UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	return W && W->GetNetMode() != NM_Client;
}

// ============================================================================ load / save

void UDLSocialRecordsSubsystem::Load()
{
	bLoaded = true;
	LastSaveTime = FPlatformTime::Seconds();
	const FString Slot = DLSave::WorldSlot(UDLSocialSettings::Get()->RecordsSaveSlot);
	if (!UGameplayStatics::DoesSaveGameExist(Slot, 0))
	{
		UE_LOG(LogDLSocialRecords, Log, TEXT("No social records yet (%s). Starting fresh."), *Slot);
		return;
	}
	const UDLSocialRecordsSave* Save = Cast<UDLSocialRecordsSave>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
	if (!Save)
	{
		UE_LOG(LogDLSocialRecords, Error, TEXT("Social records %s could not be read. Not overwriting it: rename the file to start fresh."), *Slot);
		bLoadFailed = true; // blocks every save (async, shutdown, DL.Social.Save) so a broken read never wipes the Hall of the Fallen
		return;
	}
	for (const FDLHeroRecord& H : Save->Heroes) { Heroes.Add(H.HeroId, H); }
	for (const FDLAccountRecord& A : Save->Accounts) { Accounts.Add(A.AccountId, A); }
	Fallen = Save->Fallen;
	for (int32 i = 0; i < Fallen.Num(); ++i) { FallenIndex.Add(Fallen[i].HeroId, i); }
	UE_LOG(LogDLSocialRecords, Log, TEXT("Social records: %d heroes, %d accounts, %d fallen"), Heroes.Num(), Accounts.Num(), Fallen.Num());
}

void UDLSocialRecordsSubsystem::SaveNow(bool bAsync)
{
	if (!bLoaded || bLoadFailed || (bSaving && bAsync))
	{
		if (bLoadFailed && !bAsync)
		{
			UE_LOG(LogDLSocialRecords, Warning, TEXT("Social records were not saved: the save file could not be read at load. Rename it to start fresh."));
		}
		return;
	}
	UDLSocialRecordsSave* Save = Cast<UDLSocialRecordsSave>(UGameplayStatics::CreateSaveGameObject(UDLSocialRecordsSave::StaticClass()));
	Heroes.GenerateValueArray(Save->Heroes);
	Accounts.GenerateValueArray(Save->Accounts);
	Save->Fallen = Fallen;
	const FString Slot = DLSave::WorldSlot(UDLSocialSettings::Get()->RecordsSaveSlot);
	bSaveDirty = false;
	LastSaveTime = FPlatformTime::Seconds();
	if (bAsync)
	{
		bSaving = true;
		TWeakObjectPtr<UDLSocialRecordsSubsystem> WeakThis(this);
		UGameplayStatics::AsyncSaveGameToSlot(Save, Slot, 0, FAsyncSaveGameToSlotDelegate::CreateLambda(
			[WeakThis](const FString&, const int32, bool bOk)
			{
				if (UDLSocialRecordsSubsystem* Self = WeakThis.Get())
				{
					Self->bSaving = false;
					if (!bOk) { Self->bSaveDirty = true; UE_LOG(LogDLSocialRecords, Warning, TEXT("Social records save failed, retrying later")); }
				}
			}));
	}
	else
	{
		UGameplayStatics::SaveGameToSlot(Save, Slot, 0);
	}
}

void UDLSocialRecordsSubsystem::Tick(float DeltaTime)
{
	if (bSaveDirty && !bSaving && !bLoadFailed && FPlatformTime::Seconds() - LastSaveTime >= UDLSocialSettings::Get()->RecordsAutosaveSeconds)
	{
		SaveNow(true);
	}
}

void UDLSocialRecordsSubsystem::MarkDirty()
{
	bSaveDirty = true;
	for (TPair<FName, FBoardCache>& It : Boards) { It.Value.bDirty = true; }
}

// ============================================================================ heroes

void UDLSocialRecordsSubsystem::UpdateHero(const FDLHeroRecord& Record, const FString& AccountDisplayName)
{
	if (!Record.HeroId.IsValid()) { return; }
	FDLHeroRecord Old;
	if (const FDLHeroRecord* Existing = Heroes.Find(Record.HeroId))
	{
		if (Existing->bFallen && !Record.bFallen) { return; } // a fallen hero never comes back
		Old = *Existing;
	}
	Heroes.Add(Record.HeroId, Record);
	FDLAccountRecord& Acc = FindOrAddAccount(Record.AccountId, AccountDisplayName);
	if (!Record.bFallen) { Acc.CurrentHeroId = Record.HeroId; }
	MarkDirty();

	if (UDLSocialSettings::Get()->bMirrorToEOS)
	{
		PushEOSStats(FindOnlinePlayer(Record.AccountId), Old, Record, &Acc);
	}
}

void UDLSocialRecordsSubsystem::RecordFallen(const FDLFallenRecord& Record)
{
	if (!Record.HeroId.IsValid() || FallenIndex.Contains(Record.HeroId)) { return; }
	if (FDLHeroRecord* H = Heroes.Find(Record.HeroId)) { H->bFallen = true; }
	FallenIndex.Add(Record.HeroId, Fallen.Add(Record));

	const int32 Max = UDLSocialSettings::Get()->MaxFallenRecords;
	if (Max > 0 && Fallen.Num() > Max)
	{
		Fallen.RemoveAt(0, Fallen.Num() - Max);
		FallenIndex.Reset();
		for (int32 i = 0; i < Fallen.Num(); ++i) { FallenIndex.Add(Fallen[i].HeroId, i); }
	}
	MarkDirty();
	SaveNow(true); // deaths matter: don't wait for the autosave
}

const FDLFallenRecord* UDLSocialRecordsSubsystem::FindFallen(const FGuid& HeroId) const
{
	const int32* I = FallenIndex.Find(HeroId);
	return I && Fallen.IsValidIndex(*I) ? &Fallen[*I] : nullptr;
}

void UDLSocialRecordsSubsystem::SetEpitaph(const FGuid& HeroId, const FString& AccountId, const FString& Text)
{
	const int32* I = FallenIndex.Find(HeroId);
	if (!I || !Fallen.IsValidIndex(*I) || Fallen[*I].AccountId != AccountId) { return; }
	FString Clean = Text.Left(60);
	Clean.ReplaceInline(TEXT("\n"), TEXT(" "));
	Clean.TrimStartAndEndInline();
	// Hook a profanity filter here if the server ever goes public; today only friends play.
	Fallen[*I].Epitaph = Clean;
	MarkDirty();
}

void UDLSocialRecordsSubsystem::SetGraveLooted(const FGuid& HeroId, const FString& LooterName)
{
	const int32* I = FallenIndex.Find(HeroId);
	if (!I || !Fallen.IsValidIndex(*I)) { return; }
	if (LooterName.IsEmpty()) { Fallen[*I].bGraveCrumbled = true; }
	else if (Fallen[*I].GraveLootedBy.IsEmpty()) { Fallen[*I].GraveLootedBy = LooterName; }
	MarkDirty();
}

// ============================================================================ accounts

void UDLSocialRecordsSubsystem::SetAccountName(const FString& AccountId, const FString& DisplayName, FName Platform)
{
	if (AccountId.IsEmpty() || DisplayName.IsEmpty()) { return; }
	FDLAccountRecord& A = FindOrAddAccount(AccountId, DisplayName);
	if (!Platform.IsNone()) { A.Platform = Platform; }
	MarkDirty(); // boards rebuild with the new name
}

FDLAccountRecord& UDLSocialRecordsSubsystem::FindOrAddAccount(const FString& AccountId, const FString& DisplayName)
{
	FDLAccountRecord& A = Accounts.FindOrAdd(AccountId);
	if (A.AccountId.IsEmpty()) { A.AccountId = AccountId; }
	if (!DisplayName.IsEmpty()) { A.DisplayName = DisplayName; }
	return A;
}

int64 UDLSocialRecordsSubsystem::GetAccountStat(const FString& AccountId, FName Stat) const
{
	const FDLAccountRecord* A = Accounts.Find(AccountId);
	bool bFound = false;
	return A ? RecGet(A->Stats, Stat, bFound) : 0;
}

void UDLSocialRecordsSubsystem::ApplyStatToArray(TArray<FDLStatValue>& Stats, FName Stat, int64 Value, int64& OutNew, bool& bChanged) const
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr);
	const EDLStatKind Kind = D ? D->GetStatKind(Stat) : EDLStatKind::Counter;
	FDLStatValue* Slot = Stats.FindByPredicate([Stat](const FDLStatValue& V) { return V.Stat == Stat; });
	const bool bHad = Slot != nullptr;
	if (!Slot) { Slot = &Stats.Emplace_GetRef(Stat, 0); }
	const int64 Before = Slot->Value;
	switch (Kind)
	{
	case EDLStatKind::Max: Slot->Value = bHad ? FMath::Max(Before, Value) : Value; break;
	case EDLStatKind::Min: Slot->Value = bHad ? FMath::Min(Before, Value) : Value; break;
	default: Slot->Value = Before + Value; break;
	}
	OutNew = Slot->Value;
	bChanged = !bHad || Slot->Value != Before;
}

void UDLSocialRecordsSubsystem::ApplyAccountStat(APlayerState* PS, FName Stat, int64 Value)
{
	if (!PS || Stat.IsNone()) { return; }
	FDLAccountRecord& Acc = FindOrAddAccount(DLSocial::AccountIdOf(PS), DLSocial::AccountNameOf(PS));
	int64 NewValue = 0;
	bool bChanged = false;
	ApplyStatToArray(Acc.Stats, Stat, Value, NewValue, bChanged);
	if (!bChanged) { return; }
	// PlayedSeconds ticks every 5 s per player; don't invalidate every board for it.
	if (Stat == TEXT("Acc_PlayedSeconds")) { bSaveDirty = true; } else { MarkDirty(); }
	CheckAccountCriteria(PS, Acc, Stat, NewValue);
}

void UDLSocialRecordsSubsystem::CheckAccountCriteria(APlayerState* PS, FDLAccountRecord& Acc, FName Stat, int64 NewValue)
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(PS);
	const TArray<TPair<FName, const FDLAchievementCriteriaRow*>>* List = D ? D->GetCriteriaForStat(Stat) : nullptr;
	if (!List) { return; }
	for (const TPair<FName, const FDLAchievementCriteriaRow*>& It : *List)
	{
		const FDLAchievementCriteriaRow& C = *It.Value;
		if (C.Scope != EDLCriteriaScope::Account) { continue; }
		const bool bMet = C.Compare == EDLCriteriaCompare::AtLeast ? NewValue >= C.Threshold : NewValue <= C.Threshold;
		const bool bHas = Acc.Achievements.ContainsByPredicate([&It](const FDLAccountAchievement& A) { return A.AchievementId == It.Key; });
		if (!bMet || bHas) { continue; }
		// Through the hero's exploration component: same toast and reward path, and it calls RecordAccountAchievement.
		UDLExplorationComponent* Explore = PS->FindComponentByClass<UDLExplorationComponent>();
		if (Explore && !Explore->HasAchievement(It.Key)) { Explore->GrantAchievement(It.Key); }
		else { RecordAccountAchievement(PS, It.Key); }
		// Legacy titles go to the hero who is online right now too.
		if (UDLTitleComponent* T = UDLTitleComponent::FindFor(PS)) { T->GrantTitlesForAchievement(It.Key); }
	}
}

void UDLSocialRecordsSubsystem::RecordAccountAchievement(APlayerState* PS, FName AchievementId)
{
	if (!PS || AchievementId.IsNone()) { return; }
	FDLAccountRecord& Acc = FindOrAddAccount(DLSocial::AccountIdOf(PS), DLSocial::AccountNameOf(PS));
	FDLAccountAchievement* A = Acc.Achievements.FindByPredicate([AchievementId](const FDLAccountAchievement& X) { return X.AchievementId == AchievementId; });
	if (A) { ++A->TimesEarned; MarkDirty(); return; }

	FDLAccountAchievement& N = Acc.Achievements.AddDefaulted_GetRef();
	N.AchievementId = AchievementId;
	N.FirstUtcTicks = DLSocial::NowUtcTicks();
	N.FirstHeroName = PS->GetPlayerName();
	N.TimesEarned = 1;

	// Acc_Achievements is a Unique stat: the number of distinct ids.
	FDLStatValue* Slot = Acc.Stats.FindByPredicate([](const FDLStatValue& V) { return V.Stat == RecStatAccAchievements; });
	if (!Slot) { Slot = &Acc.Stats.Emplace_GetRef(RecStatAccAchievements, 0); }
	Slot->Value = Acc.Achievements.Num();
	MarkDirty();
	CheckAccountCriteria(PS, Acc, RecStatAccAchievements, Slot->Value);
}

TArray<FName> UDLSocialRecordsSubsystem::GetLegacyTitles(const FString& AccountId) const
{
	TArray<FName> Out;
	const FDLAccountRecord* Acc = Accounts.Find(AccountId);
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr);
	if (!Acc || !D) { return Out; }
	for (const FDLAccountAchievement& A : Acc->Achievements)
	{
		if (const TArray<FName>* Titles = D->GetTitlesForAchievement(A.AchievementId))
		{
			for (const FName& T : *Titles)
			{
				const FDLTitleRow* R = D->GetTitle(T);
				if (R && R->bLegacy) { Out.AddUnique(T); }
			}
		}
	}
	return Out;
}

APlayerState* UDLSocialRecordsSubsystem::FindOnlinePlayer(const FString& AccountId) const
{
	const UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
	if (!GS) { return nullptr; }
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (PS && DLSocial::AccountIdOf(PS) == AccountId) { return PS; }
	}
	return nullptr;
}

// ============================================================================ boards

void UDLSocialRecordsSubsystem::BuildBoard(FName BoardId, const FDLLeaderboardRow& Row, FBoardCache& Out) const
{
	Out.Entries.Reset();
	Out.AccountIds.Reset();
	const bool bAsc = Row.Order == EDLBoardOrder::Asc;

	struct FRow { FDLLeaderboardEntry E; FString Acc; int64 Tie = 0; };
	TArray<FRow> Rows;

	if (Row.Scope == EDLBoardScope::Hero)
	{
		for (const TPair<FGuid, FDLHeroRecord>& It : Heroes)
		{
			const FDLHeroRecord& H = It.Value;
			if (Row.Pool == EDLBoardPool::LivingOnly && H.bFallen) { continue; }
			if (Row.Pool == EDLBoardPool::FallenOnly && !H.bFallen) { continue; }
			bool bFound = false;
			const int64 V = H.Get(Row.Stat, bFound);
			if (!bFound || (!bAsc && V <= 0)) { continue; } // Asc boards (fastest) need a real time; Desc boards hide zeros
			FRow& R = Rows.AddDefaulted_GetRef();
			R.E.Value = V;
			R.E.Name = H.HeroName;
			R.E.Level = H.Level;
			R.E.Weapon = H.Weapon;
			R.E.TitleId = H.TitleId;
			R.E.bFallen = H.bFallen;
			R.E.HeroId = H.HeroId;
			const FDLAccountRecord* A = Accounts.Find(H.AccountId);
			R.E.AccountName = A ? A->DisplayName : FString();
			R.E.AccountPlatform = A ? A->Platform : NAME_None;
			R.Acc = H.AccountId;
			bool bT = false;
			R.Tie = H.Get(RecStatPlayed, bT); // longer life first on ties
		}
	}
	else if (Row.Scope == EDLBoardScope::Account)
	{
		for (const TPair<FString, FDLAccountRecord>& It : Accounts)
		{
			bool bFound = false;
			const int64 V = RecGet(It.Value.Stats, Row.Stat, bFound);
			if (!bFound || (!bAsc && V <= 0)) { continue; }
			FRow& R = Rows.AddDefaulted_GetRef();
			R.E.Value = V;
			R.E.Name = It.Value.DisplayName;
			R.E.AccountName = It.Value.DisplayName;
			R.E.AccountPlatform = It.Value.Platform;
			if (const FDLHeroRecord* Cur = Heroes.Find(It.Value.CurrentHeroId))
			{
				R.E.Level = Cur->Level; R.E.Weapon = Cur->Weapon; R.E.TitleId = Cur->TitleId; R.E.HeroId = Cur->HeroId; R.E.bFallen = Cur->bFallen;
			}
			R.Acc = It.Key;
		}
	}
	else // Killer: the Reaper's Ledger
	{
		TMap<FName, FRow> ByKiller;
		for (const FDLFallenRecord& F : Fallen)
		{
			FRow& R = ByKiller.FindOrAdd(F.KillerId.IsNone() ? FName(TEXT("Unknown")) : F.KillerId);
			R.E.Value += 1;
			R.E.Name = F.KillerName;
			R.E.Level = FMath::Max(R.E.Level, F.KillerLevel);
			R.Tie = FMath::Max(R.Tie, int64(F.Level)); // ties: the one that killed the strongest hero first
		}
		ByKiller.GenerateValueArray(Rows);
	}

	Rows.Sort([bAsc](const FRow& A, const FRow& B)
	{
		if (A.E.Value != B.E.Value) { return bAsc ? A.E.Value < B.E.Value : A.E.Value > B.E.Value; }
		if (A.Tie != B.Tie) { return A.Tie > B.Tie; }
		return A.E.Name < B.E.Name;
	});

	Out.Entries.Reserve(Rows.Num());
	Out.AccountIds.Reserve(Rows.Num());
	int32 Rank = 0;
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		// Equal values share a rank (1, 2, 2, 4).
		if (i == 0 || Rows[i].E.Value != Rows[i - 1].E.Value) { Rank = i + 1; }
		Rows[i].E.Rank = Rank;
		Out.Entries.Add(Rows[i].E);
		Out.AccountIds.Add(Rows[i].Acc);
	}
	Out.bDirty = false;
	const UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	Out.BuiltAt = W ? W->GetRealTimeSeconds() : 0.0;
}

FDLLeaderboardPage UDLSocialRecordsSubsystem::QueryBoard(FName BoardId, int32 Offset, int32 Count, const FString& AskingAccountId, const FGuid& AskingHeroId)
{
	FDLLeaderboardPage Page;
	Page.BoardId = BoardId;
	Page.BuiltUtcTicks = DLSocial::NowUtcTicks();
	const UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(W);
	const FDLLeaderboardRow* Row = D ? D->GetBoard(BoardId) : nullptr;
	if (!Row) { return Page; }

	FBoardCache& Cache = Boards.FindOrAdd(BoardId);
	const double Now = W ? W->GetRealTimeSeconds() : 0.0;
	if (Cache.BuiltAt < 0.0 || (Cache.bDirty && Now - Cache.BuiltAt >= UDLSocialSettings::Get()->BoardRebuildSeconds))
	{
		BuildBoard(BoardId, *Row, Cache);
	}

	Count = FMath::Clamp(Count, 1, UDLSocialSettings::Get()->MaxPageSize);
	Offset = FMath::Clamp(Offset, 0, FMath::Max(0, Cache.Entries.Num() - 1));
	Page.Offset = Offset;
	Page.Total = Cache.Entries.Num();
	for (int32 i = Offset; i < Cache.Entries.Num() && Page.Entries.Num() < Count; ++i)
	{
		FDLLeaderboardEntry E = Cache.Entries[i];
		E.bIsMe = !AskingAccountId.IsEmpty() && Cache.AccountIds[i] == AskingAccountId;
		Page.Entries.Add(MoveTemp(E));
	}
	// "Your best": this hero's row on hero boards, else the account's best row.
	if (Row->Scope != EDLBoardScope::Killer && !AskingAccountId.IsEmpty())
	{
		int32 Best = INDEX_NONE;
		for (int32 i = 0; i < Cache.Entries.Num(); ++i)
		{
			if (Cache.AccountIds[i] != AskingAccountId) { continue; }
			if (Row->Scope == EDLBoardScope::Hero && AskingHeroId.IsValid() && Cache.Entries[i].HeroId == AskingHeroId) { Best = i; break; }
			if (Best == INDEX_NONE) { Best = i; }
		}
		if (Best != INDEX_NONE) { Page.Mine = Cache.Entries[Best]; Page.Mine.bIsMe = true; }
	}
	return Page;
}

FDLFallenPage UDLSocialRecordsSubsystem::QueryFallen(EDLFallenSort Sort, int32 Offset, int32 Count, const FString& Search) const
{
	FDLFallenPage Page;
	Page.Sort = Sort;
	Page.BuiltUtcTicks = DLSocial::NowUtcTicks();

	TArray<int32> Idx;
	Idx.Reserve(Fallen.Num());
	for (int32 i = 0; i < Fallen.Num(); ++i)
	{
		const FDLFallenRecord& F = Fallen[i];
		if (!Search.IsEmpty() && !F.HeroName.Contains(Search) && !F.AccountName.Contains(Search) && !F.KillerName.Contains(Search)) { continue; }
		Idx.Add(i);
	}
	switch (Sort)
	{
	case EDLFallenSort::HighestLevel:
		Idx.Sort([this](int32 A, int32 B) { return Fallen[A].Level != Fallen[B].Level ? Fallen[A].Level > Fallen[B].Level : Fallen[A].DiedUtcTicks > Fallen[B].DiedUtcTicks; });
		break;
	case EDLFallenSort::LongestLife:
		Idx.Sort([this](int32 A, int32 B) { return Fallen[A].PlayedSeconds > Fallen[B].PlayedSeconds; });
		break;
	default:
		Algo::Reverse(Idx); // newest first
		break;
	}
	Count = FMath::Clamp(Count, 1, UDLSocialSettings::Get()->MaxPageSize);
	Offset = FMath::Clamp(Offset, 0, FMath::Max(0, Idx.Num() - 1));
	Page.Offset = Offset;
	Page.Total = Idx.Num();
	for (int32 i = Offset; i < Idx.Num() && Page.Records.Num() < Count; ++i) { Page.Records.Add(Fallen[Idx[i]]); }
	return Page;
}

void UDLSocialRecordsSubsystem::DumpBoard(FName BoardId, int32 Count)
{
	const FDLLeaderboardPage P = QueryBoard(BoardId, 0, Count, FString(), FGuid());
	UE_LOG(LogDLSocialRecords, Display, TEXT("Board %s: %d rows"), *BoardId.ToString(), P.Total);
	for (const FDLLeaderboardEntry& E : P.Entries)
	{
		UE_LOG(LogDLSocialRecords, Display, TEXT("  #%d %s (%s) lvl %d = %lld%s"), E.Rank, *E.Name, *E.AccountName, E.Level, E.Value, E.bFallen ? TEXT(" [fallen]") : TEXT(""));
	}
}

// ============================================================================ EOS mirror

void UDLSocialRecordsSubsystem::PushEOSStats(APlayerState* PS, const FDLHeroRecord& Old, const FDLHeroRecord& New, const FDLAccountRecord* Acc) const
{
	if (!PS) { return; }
	APlayerController* PC = Cast<APlayerController>(PS->GetOwner());
	UDLLeaderboardComponent* LB = PC ? PC->FindComponentByClass<UDLLeaderboardComponent>() : nullptr;
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(PS);
	if (!LB || !D) { return; }

	TArray<FDLEOSStatPost> Posts;
	for (const FName& Id : D->GetAllBoardIds())
	{
		const FDLLeaderboardRow* Row = D->GetBoard(Id);
		if (!Row || Row->EOSStatName.IsEmpty()) { continue; }
		bool bF1 = false, bF2 = false;
		int64 V = 0, Before = 0;
		if (Row->Scope == EDLBoardScope::Account && Acc)
		{
			V = RecGet(Acc->Stats, Row->Stat, bF1);
			bF2 = false; // account stats: post on every hero snapshot; EOS keeps MAX
		}
		else if (Row->Scope == EDLBoardScope::Hero)
		{
			V = New.Get(Row->Stat, bF1);
			Before = Old.Get(Row->Stat, bF2);
			if (bF2 && Before == V) { continue; }
		}
		if (!bF1) { continue; }
		// EOS stats are int32. Ingest the life's value; the portal aggregation is MAX, so the board keeps the best life.
		Posts.Add(FDLEOSStatPost{ Row->EOSStatName, int32(FMath::Clamp<int64>(V, 0, MAX_int32)) });
	}
	if (Posts.Num() > 0) { LB->Client_PostEOSStats(Posts); }
}
