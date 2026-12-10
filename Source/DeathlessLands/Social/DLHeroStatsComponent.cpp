#include "Social/DLHeroStatsComponent.h"
#include "Social/DLSocialDataSubsystem.h"
#include "Social/DLSocialRecordsSubsystem.h"
#include "Social/DLSocialSettings.h"
#include "Social/DLSocialHeroInterface.h"
#include "Social/DLTitleComponent.h"
#include "Social/DLDuelSubsystem.h"

#include "Abilities/DLAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/Death/DLGraveActor.h"
#include "Quests/DLExplorationComponent.h"
#include "Quests/DLQuestHeroInterface.h"
#include "Breach/DLWorldDirectorSubsystem.h"
#include "AI/DLEnemyBrainComponent.h"
#include "Characters/DLCharacterBase.h"
#include "Traversal/DLFallDamageComponent.h"
#include "CoreSystems/Environment/DLEnvironmentHazardComponent.h"
#include "Social/DLSocialEvents.h"

#include "Engine/World.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "GameFramework/Controller.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLSocialStats, Log, All);

namespace DLSocialStatsPrivate
{
	constexpr float TickSeconds = 5.f;
	constexpr double EpitaphWindowSeconds = 300.0;

	const FName StatLevel(TEXT("Level"));
	const FName PlayedSeconds(TEXT("PlayedSeconds"));
	const FName WorldUncovered(TEXT("WorldUncovered"));
	const FName GoldHeld(TEXT("GoldHeld"));
	const FName OneHPSurvivals(TEXT("OneHPSurvivals"));
	const FName FreeRevivesUsed(TEXT("FreeRevivesUsed"));
	const FName RevivesGiven(TEXT("RevivesGiven"));
	const FName SecondsToLevel10(TEXT("SecondsToLevel10"));
	const FName SecondsToLevel50(TEXT("SecondsToLevel50"));
	const FName AchievementsEarned(TEXT("AchievementsEarned"));
	const FName Kills(TEXT("Kills"));
	const FName BossKills(TEXT("BossKills"));
	const FName BreachesClosed(TEXT("BreachesClosed"));
	const FName DuelsWon(TEXT("DuelsWon"));
	const FName AccHighestLevel(TEXT("Acc_HighestLevel"));
	const FName AccPlayedSeconds(TEXT("Acc_PlayedSeconds"));
	const FName AccHeroesCreated(TEXT("Acc_HeroesCreated"));
	const FName AccHeroesFallen(TEXT("Acc_HeroesFallen"));
}
using namespace DLSocialStatsPrivate;

UDLHeroStatsComponent::UDLHeroStatsComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLHeroStatsComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLHeroStatsComponent, RepStats, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLHeroStatsComponent, bFallen, COND_OwnerOnly);
	DOREPLIFETIME(UDLHeroStatsComponent, HeroId); // nameplates / inspect use it to open the hero's board rows
	DOREPLIFETIME(UDLHeroStatsComponent, AccountDisplayName);
	DOREPLIFETIME(UDLHeroStatsComponent, AccountPlatform);
}

UDLHeroStatsComponent* UDLHeroStatsComponent::FindFor(const AActor* Actor)
{
	if (!Actor) { return nullptr; }
	if (UDLHeroStatsComponent* C = Actor->FindComponentByClass<UDLHeroStatsComponent>()) { return C; }
	const APlayerState* PS = Cast<APlayerState>(Actor);
	if (!PS)
	{
		if (const APawn* Pawn = Cast<APawn>(Actor)) { PS = Pawn->GetPlayerState(); }
		else if (const AController* C = Cast<AController>(Actor)) { PS = C->PlayerState; }
		else if (const APawn* OwnerPawn = Cast<APawn>(Actor->GetOwner())) { PS = OwnerPawn->GetPlayerState(); }
		else if (const AController* OwnerC = Cast<AController>(Actor->GetOwner())) { PS = OwnerC->PlayerState; }
	}
	return PS ? PS->FindComponentByClass<UDLHeroStatsComponent>() : nullptr;
}

UDLHeroStatsComponent* UDLHeroStatsComponent::GetLocal(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? FindFor(PC) : nullptr;
}

APlayerState* UDLHeroStatsComponent::GetPlayerState() const
{
	return Cast<APlayerState>(GetOwner());
}

UAbilitySystemComponent* UDLHeroStatsComponent::GetASC() const
{
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner())) { return ASC; }
	const APlayerState* PS = GetPlayerState();
	return PS && PS->GetPawn() ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS->GetPawn()) : nullptr;
}

// ============================================================================ lifecycle

void UDLHeroStatsComponent::BeginPlay()
{
	Super::BeginPlay();

	// The owning client reports its Epic Games / Steam name (a listen server's own player does too).
	const APlayerState* OwnPS = GetPlayerState();
	const APlayerController* OwnPC = OwnPS ? Cast<APlayerController>(OwnPS->GetOwner()) : nullptr;
	if (OwnPC && OwnPC->IsLocalController())
	{
		TryReportAccountName();
	}

	if (!GetOwner()->HasAuthority()) { return; }

	if (APlayerState* PS = GetPlayerState())
	{
		PS->OnPawnSet.AddDynamic(this, &UDLHeroStatsComponent::HandlePawnSet);
		if (PS->GetPawn()) { BindToPawn(PS->GetPawn()); }
	}
	BindToASC();
	BindToExploration();
	LastTickTime = GetWorld()->GetRealTimeSeconds();
	LastSnapshotTime = LastTickTime;
	GetWorld()->GetTimerManager().SetTimer(TickTimer, this, &UDLHeroStatsComponent::ServerTick, TickSeconds, true);
}

void UDLHeroStatsComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(AccountReportTimer); }
	if (GetOwner()->HasAuthority())
	{
		// Logging out: count the last seconds and push the final snapshot (the hero keeps its place on the boards).
		ServerTick();
		if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this))
		{
			if (HeroId.IsValid() && !bFallen) { R->UpdateHero(BuildRecord(), DLSocial::AccountNameOf(GetPlayerState())); }
		}
		if (UAbilitySystemComponent* ASC = BoundASC.Get())
		{
			if (HealthHandle.IsValid()) { ASC->GetGameplayAttributeValueChangeDelegate(UDLAttributeSet::GetHealthAttribute()).Remove(HealthHandle); }
			if (LevelHandle.IsValid()) { ASC->GetGameplayAttributeValueChangeDelegate(UDLAttributeSet::GetLevelAttribute()).Remove(LevelHandle); }
		}
		HealthHandle.Reset();
		LevelHandle.Reset();
		BoundASC.Reset();
		if (UDLExplorationComponent* E = GetOwner()->FindComponentByClass<UDLExplorationComponent>())
		{
			E->OnAchievementUnlockedServer.Remove(AchievementHandle);
		}
		GetWorld()->GetTimerManager().ClearTimer(TickTimer);
		GetWorld()->GetTimerManager().ClearTimer(OneHPTimer);
	}
	Super::EndPlay(EndPlayReason);
}

void UDLHeroStatsComponent::InitNewHero()
{
	ResetAll();
	HeroId = FGuid::NewGuid();
	CreatedUtcTicks = DLSocial::NowUtcTicks();
	bFallen = false;
	FallenHeroId.Invalidate();
	FallenAt = -1.0;
	LastKnownLevel = 0;
	SetRaw(StatLevel, 1);
	FlushReplication();

	APlayerState* PS = GetPlayerState();
	if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this))
	{
		R->ApplyAccountStat(PS, AccHeroesCreated, 1);
		R->UpdateHero(BuildRecord(), DLSocial::AccountNameOf(PS));
		if (UDLTitleComponent* T = UDLTitleComponent::FindFor(PS))
		{
			T->GrantLegacyTitles(R->GetLegacyTitles(DLSocial::AccountIdOf(PS)));
		}
	}
	UE_LOG(LogDLSocialStats, Log, TEXT("New hero %s for %s"), *HeroId.ToString(), *DLSocial::AccountIdOf(PS));
}

void UDLHeroStatsComponent::ResetAll()
{
	Stats.Reset();
	Uniques.Reset();
	RepStats.Reset();
	bRepDirty = true;
	LowLifeSince = -1.0;
	LastHitBy.Reset();
	LastHitTime = LastEnvHitTime = -1.0;
	if (UDLTitleComponent* T = UDLTitleComponent::FindFor(GetOwner())) { T->ResetAll(); }
}

// ============================================================================ stat writes

bool UDLHeroStatsComponent::GetRaw(FName Stat, int64& Out) const
{
	if (const int64* V = Stats.Find(Stat)) { Out = *V; return true; }
	return false;
}

void UDLHeroStatsComponent::SetRaw(FName Stat, int64 Value)
{
	Stats.Add(Stat, Value);
	bRepDirty = true;
}

int64 UDLHeroStatsComponent::GetStat(FName Stat) const
{
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		int64 V = 0;
		return GetRaw(Stat, V) ? V : 0;
	}
	for (const FDLStatValue& V : RepStats) { if (V.Stat == Stat) { return V.Value; } }
	return 0;
}

bool UDLHeroStatsComponent::HasStat(FName Stat) const
{
	if (GetOwner() && GetOwner()->HasAuthority()) { return Stats.Contains(Stat); }
	return RepStats.ContainsByPredicate([Stat](const FDLStatValue& V) { return V.Stat == Stat; });
}

int64 UDLHeroStatsComponent::GetPlayedSecondsLive() const
{
	int64 Base = GetStat(PlayedSeconds);
	if (!bFallen && GetWorld() && ClientStatsArrivedAt > 0.0 && !(GetOwner() && GetOwner()->HasAuthority()))
	{
		Base += int64(FMath::Clamp(GetWorld()->GetRealTimeSeconds() - ClientStatsArrivedAt, 0.0, 10.0));
	}
	return Base;
}

void UDLHeroStatsComponent::AddStat(FName Stat, int64 Delta)
{
	if (!GetOwner()->HasAuthority() || Stat.IsNone() || Delta == 0 || bFallen) { return; }
	int64 V = 0;
	GetRaw(Stat, V);
	V += Delta;
	SetRaw(Stat, V);
	OnStatChanged(Stat, V);
}

void UDLHeroStatsComponent::MaxStat(FName Stat, int64 Value)
{
	if (!GetOwner()->HasAuthority() || Stat.IsNone() || bFallen) { return; }
	int64 V = 0;
	if (GetRaw(Stat, V) && V >= Value) { return; }
	SetRaw(Stat, Value);
	OnStatChanged(Stat, Value);
}

void UDLHeroStatsComponent::MinStat(FName Stat, int64 Value)
{
	if (!GetOwner()->HasAuthority() || Stat.IsNone() || bFallen) { return; }
	int64 V = 0;
	if (GetRaw(Stat, V) && V <= Value) { return; }
	SetRaw(Stat, Value);
	OnStatChanged(Stat, Value);
}

void UDLHeroStatsComponent::AddUnique(FName Stat, FName Key)
{
	if (!GetOwner()->HasAuthority() || Stat.IsNone() || Key.IsNone() || bFallen) { return; }
	TSet<FName>& Set = Uniques.FindOrAdd(Stat);
	bool bExisted = false;
	Set.Add(Key, &bExisted);
	if (bExisted) { return; }
	SetRaw(Stat, Set.Num());
	OnStatChanged(Stat, Set.Num());
}

void UDLHeroStatsComponent::ApplyByKind(FName Stat, int64 Value)
{
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	switch (D ? D->GetStatKind(Stat) : EDLStatKind::Counter)
	{
	case EDLStatKind::Max: MaxStat(Stat, Value); break;
	case EDLStatKind::Min: MinStat(Stat, Value); break;
	default: AddStat(Stat, Value); break;
	}
}

void UDLHeroStatsComponent::OnStatChanged(FName Stat, int64 NewValue)
{
	// Life-scope achievements watching this stat.
	const UDLSocialDataSubsystem* D = UDLSocialDataSubsystem::Get(this);
	if (const TArray<TPair<FName, const FDLAchievementCriteriaRow*>>* List = D ? D->GetCriteriaForStat(Stat) : nullptr)
	{
		UDLExplorationComponent* Explore = GetOwner()->FindComponentByClass<UDLExplorationComponent>();
		for (const TPair<FName, const FDLAchievementCriteriaRow*>& It : *List)
		{
			const FDLAchievementCriteriaRow& C = *It.Value;
			if (C.Scope != EDLCriteriaScope::Life) { continue; }
			const bool bMet = C.Compare == EDLCriteriaCompare::AtLeast ? NewValue >= C.Threshold : NewValue <= C.Threshold;
			if (bMet && Explore && !Explore->HasAchievement(It.Key))
			{
				Explore->GrantAchievement(It.Key); // dedupes, grants rewards, toasts, and calls HandleAchievementServer
			}
		}
	}
}

// ============================================================================ server tick

void UDLHeroStatsComponent::ServerTick()
{
	UWorld* World = GetWorld();
	if (!World || !GetOwner()->HasAuthority()) { return; }
	const double Now = World->GetRealTimeSeconds();
	const double Elapsed = FMath::Clamp(Now - LastTickTime, 0.0, 60.0);
	LastTickTime = Now;

	APlayerState* PS = GetPlayerState();
	APawn* Pawn = PS ? PS->GetPawn() : nullptr;
	if (!HeroId.IsValid() || bFallen || !Pawn) { FlushReplication(); return; }

	// Time alive: only while logged in with a pawn (the server pauses everything while offline).
	const int64 Secs = int64(Elapsed + 0.5);
	if (Secs > 0)
	{
		AddStat(PlayedSeconds, Secs);
		if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this)) { R->ApplyAccountStat(PS, AccPlayedSeconds, Secs); }
	}

	// Level (fallback when the attribute delegate isn't bound yet).
	int32 L = 0;
	if (UObject* Hero = IDLSocialHeroInterface::FindImplementer(PS)) { L = IDLSocialHeroInterface::Execute_GetSocialLevel(Hero); }
	if (L <= 0) { if (UObject* QH = IDLQuestHeroInterface::FindImplementer(PS)) { L = IDLQuestHeroInterface::Execute_GetHeroLevel(QH); } }
	if (L > 0) { OnLevelChanged(L); }

	if (UDLExplorationComponent* E = GetOwner()->FindComponentByClass<UDLExplorationComponent>())
	{
		MaxStat(WorldUncovered, int64(E->GetWorldUncovered() * 10000.f));
	}
	if (UObject* Hero = IDLSocialHeroInterface::FindImplementer(PS))
	{
		// GoldHeld follows the purse up AND down (Richest board), so write it directly.
		const int64 Gold = IDLSocialHeroInterface::Execute_GetSocialGold(Hero);
		int64 Old = -1;
		if (!GetRaw(GoldHeld, Old) || Old != Gold) { SetRaw(GoldHeld, Gold); }
	}

	if (Now - LastSnapshotTime >= UDLSocialSettings::Get()->HeroSnapshotSeconds)
	{
		LastSnapshotTime = Now;
		if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this)) { R->UpdateHero(BuildRecord(), DLSocial::AccountNameOf(PS)); }
	}
	FlushReplication();
}

void UDLHeroStatsComponent::FlushReplication()
{
	if (!bRepDirty) { return; }
	bRepDirty = false;
	RepStats.Reset(Stats.Num());
	for (const TPair<FName, int64>& It : Stats) { RepStats.Emplace(It.Key, It.Value); }
	RepStats.Sort([](const FDLStatValue& A, const FDLStatValue& B) { return A.Stat.LexicalLess(B.Stat); });
	// Listen-server host sees its own copy immediately.
	OnStatsReplicated.Broadcast();
}

void UDLHeroStatsComponent::OnRep_Stats()
{
	ClientStatsArrivedAt = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.0;
	OnStatsReplicated.Broadcast();
}

void UDLHeroStatsComponent::OnLevelChanged(int32 NewLevel)
{
	if (NewLevel <= LastKnownLevel) { return; }
	const int32 Old = LastKnownLevel;
	LastKnownLevel = NewLevel;
	MaxStat(StatLevel, NewLevel);
	const int64 Alive = GetStat(PlayedSeconds);
	if (Old < 10 && NewLevel >= 10 && !HasStat(SecondsToLevel10)) { MinStat(SecondsToLevel10, Alive); }
	if (Old < 50 && NewLevel >= 50 && !HasStat(SecondsToLevel50)) { MinStat(SecondsToLevel50, Alive); }
	if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this)) { R->ApplyAccountStat(GetPlayerState(), AccHighestLevel, NewLevel); }
}

// ============================================================================ bindings

void UDLHeroStatsComponent::HandlePawnSet(APlayerState* Player, APawn* NewPawn, APawn* OldPawn)
{
	BindToPawn(NewPawn);
	BindToASC();
}

void UDLHeroStatsComponent::BindToPawn(APawn* Pawn)
{
	if (!Pawn || BoundPawn.Get() == Pawn) { return; }
	BoundPawn = Pawn;
	if (UDLDeathComponent* Death = UDLDeathComponent::FindFor(Pawn))
	{
		Death->OnPermadeath.AddUniqueDynamic(this, &UDLHeroStatsComponent::HandlePermadeath);
		Death->OnRevived.AddUniqueDynamic(this, &UDLHeroStatsComponent::HandleRevived);
	}
	// Falls: biggest fall survived, Featherfoot, and "a 41 m fall" as the killer in the Hall of the Fallen.
	if (UDLFallDamageComponent* Fall = Pawn->FindComponentByClass<UDLFallDamageComponent>())
	{
		Fall->OnFallLanded.AddUniqueDynamic(this, &UDLHeroStatsComponent::HandleFallLanded);
	}
	// Extreme weather events survived outdoors (Torchbearer, Shirtless in the Sun).
	if (UDLEnvironmentHazardComponent* Hazard = Pawn->FindComponentByClass<UDLEnvironmentHazardComponent>())
	{
		Hazard->OnExtremeEventSurvived.AddUniqueDynamic(this, &UDLHeroStatsComponent::HandleExtremeEventSurvived);
	}
}

void UDLHeroStatsComponent::HandleExtremeEventSurvived(FName Event, FName Achievement)
{
	if (!GetOwner()->HasAuthority() || Achievement.IsNone()) { return; }
	if (UDLExplorationComponent* E = GetOwner()->FindComponentByClass<UDLExplorationComponent>())
	{
		E->GrantAchievement(Achievement);
	}
}

void UDLHeroStatsComponent::HandleFallLanded(const FDLFallResult& Result)
{
	if (!GetOwner()->HasAuthority() || Result.bWater) { return; }
	UDLSocialEvents::ReportFall(GetOwner(), Result.RawHeight_m, !Result.bLethal);
}

void UDLHeroStatsComponent::BindToASC()
{
	UAbilitySystemComponent* ASC = GetASC();
	if (ASC == BoundASC.Get() && HealthHandle.IsValid()) { return; }
	// Permadeath respawn: the new hero pawn has its own ASC. Drop the old hero's handles first.
	if (UAbilitySystemComponent* Old = BoundASC.Get())
	{
		if (HealthHandle.IsValid()) { Old->GetGameplayAttributeValueChangeDelegate(UDLAttributeSet::GetHealthAttribute()).Remove(HealthHandle); }
		if (LevelHandle.IsValid()) { Old->GetGameplayAttributeValueChangeDelegate(UDLAttributeSet::GetLevelAttribute()).Remove(LevelHandle); }
	}
	if (HealthHandle.IsValid())
	{
		// A pending 1 HP check belongs to the old hero (its ASC may already be gone with the body).
		if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(OneHPTimer); }
		LowLifeSince = -1.0;
	}
	HealthHandle.Reset();
	LevelHandle.Reset();
	BoundASC = ASC;
	if (!ASC) { return; }
	HealthHandle = ASC->GetGameplayAttributeValueChangeDelegate(UDLAttributeSet::GetHealthAttribute()).AddUObject(this, &UDLHeroStatsComponent::HandleHealthChanged);
	LevelHandle = ASC->GetGameplayAttributeValueChangeDelegate(UDLAttributeSet::GetLevelAttribute()).AddUObject(this, &UDLHeroStatsComponent::HandleLevelAttrChanged);
}

void UDLHeroStatsComponent::BindToExploration()
{
	if (bBoundExploration) { return; }
	if (UDLExplorationComponent* E = GetOwner()->FindComponentByClass<UDLExplorationComponent>())
	{
		AchievementHandle = E->OnAchievementUnlockedServer.AddUObject(this, &UDLHeroStatsComponent::HandleAchievementServer);
		bBoundExploration = true;
	}
}

void UDLHeroStatsComponent::HandleLevelAttrChanged(const FOnAttributeChangeData& Data)
{
	OnLevelChanged(FMath::RoundToInt(Data.NewValue));
}

void UDLHeroStatsComponent::HandleAchievementServer(APlayerState* PS, FName AchievementId)
{
	AddStat(AchievementsEarned, 1);
	if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this)) { R->RecordAccountAchievement(PS, AchievementId); }
	if (UDLTitleComponent* T = UDLTitleComponent::FindFor(PS)) { T->GrantTitlesForAchievement(AchievementId); }
}

// ---------------------------------------------------------------------------- Still Breathing (1 HP)

void UDLHeroStatsComponent::HandleHealthChanged(const FOnAttributeChangeData& Data)
{
	const UAbilitySystemComponent* ASC = GetASC();
	const UDLAttributeSet* Set = ASC ? ASC->GetSet<UDLAttributeSet>() : nullptr;
	if (!Set || Set->GetLife() <= 0.f) { return; }
	const float Frac = Data.NewValue / Set->GetLife();
	const UDLSocialSettings* S = UDLSocialSettings::Get();
	if (Data.NewValue > 0.f && Frac <= S->OneHPFraction)
	{
		// The duel 1 HP clamp doesn't count, and neither does going Downed (handled by the death component).
		if (LowLifeSince < 0.0 && !UDLDuelSubsystem::IsDueling(GetOwner()))
		{
			LowLifeSince = GetWorld()->GetTimeSeconds();
			GetWorld()->GetTimerManager().SetTimer(OneHPTimer, this, &UDLHeroStatsComponent::CheckOneHP, S->OneHPSurviveSeconds, false);
		}
	}
}

void UDLHeroStatsComponent::CheckOneHP()
{
	const double Since = LowLifeSince;
	LowLifeSince = -1.0;
	if (Since < 0.0 || bFallen) { return; }
	const APlayerState* PS = GetPlayerState();
	const UDLDeathComponent* Death = PS ? UDLDeathComponent::FindFor(PS->GetPawn()) : nullptr;
	if (!Death || !Death->IsAliveState()) { return; }
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastOneHPCredit < 30.0) { return; } // one per close call, not one per DoT tick
	LastOneHPCredit = Now;
	AddStat(OneHPSurvivals, 1);
}

// ---------------------------------------------------------------------------- revives

void UDLHeroStatsComponent::HandleRevived(EDLReviveSource Source, AActor* Reviver)
{
	if (Source == EDLReviveSource::FreeRevive) { AddStat(FreeRevivesUsed, 1); }
	else if (Source == EDLReviveSource::ReviveSkill)
	{
		if (UDLHeroStatsComponent* Other = FindFor(Reviver)) { if (Other != this) { Other->AddStat(RevivesGiven, 1); } }
	}
}

// ============================================================================ killer memory

void UDLHeroStatsComponent::NoteDamageFrom(AActor* Instigator)
{
	if (!Instigator || !GetWorld()) { return; }
	LastHitBy = Instigator;
	LastHitTime = GetWorld()->GetTimeSeconds();
}

void UDLHeroStatsComponent::NoteEnvironmentHit(FName KillerId, const FString& KillerName)
{
	if (!GetWorld()) { return; }
	LastEnvKillerId = KillerId;
	LastEnvKillerName = KillerName;
	LastEnvHitTime = GetWorld()->GetTimeSeconds();
}

// ============================================================================ permadeath -> Hall of the Fallen

void UDLHeroStatsComponent::HandlePermadeath(AActor* DeadHero, ADLGraveActor* Grave)
{
	if (bFallen || !HeroId.IsValid()) { return; }
	ServerTick(); // count the last seconds alive

	APlayerState* PS = GetPlayerState();
	const UDLSocialSettings* S = UDLSocialSettings::Get();
	const double Now = GetWorld()->GetTimeSeconds();

	FDLFallenRecord F;
	F.HeroId = HeroId;
	F.AccountId = DLSocial::AccountIdOf(PS);
	F.AccountName = DLSocial::AccountNameOf(PS);
	F.AccountPlatform = DLSocial::AccountPlatformOf(PS);
	F.CreatedUtcTicks = CreatedUtcTicks;
	F.DiedUtcTicks = DLSocial::NowUtcTicks();
	F.Level = int32(GetStat(StatLevel));
	F.PlayedSeconds = GetStat(PlayedSeconds);
	F.Kills = GetStat(Kills);
	F.BossKills = GetStat(BossKills);
	F.BreachesClosed = GetStat(BreachesClosed);
	F.DuelsWon = GetStat(DuelsWon);
	F.Achievements = int32(GetStat(AchievementsEarned));
	if (const UDLTitleComponent* T = UDLTitleComponent::FindFor(PS)) { F.TitleId = T->GetEquippedTitle(); }

	if (UObject* Hero = IDLSocialHeroInterface::FindImplementer(PS))
	{
		F.HeroName = IDLSocialHeroInterface::Execute_GetSocialHeroName(Hero);
		F.Weapon = IDLSocialHeroInterface::Execute_GetSocialWeapon(Hero);
		IDLSocialHeroInterface::Execute_GetBestItem(Hero, F.BestItem, F.BestItemRarity);
		IDLSocialHeroInterface::Execute_GetWhereabouts(Hero, F.RegionId, F.PlaceName);
	}
	if (F.HeroName.IsEmpty() && PS) { F.HeroName = PS->GetPlayerName(); }
	if (F.RegionId.IsNone() && DeadHero)
	{
		if (const UDLWorldDirectorSubsystem* Dir = UDLWorldDirectorSubsystem::Get(this)) { F.RegionId = Dir->GetRegionAt(DeadHero->GetActorLocation()); }
	}

	// Killer: the most recent of (last enemy hit, last environment hit) within KillerMemorySeconds.
	const bool bEnemyRecent = LastHitBy.IsValid() && LastHitTime >= 0.0 && Now - LastHitTime <= S->KillerMemorySeconds;
	const bool bEnvRecent = LastEnvHitTime >= 0.0 && Now - LastEnvHitTime <= S->KillerMemorySeconds;
	if (bEnvRecent && (!bEnemyRecent || LastEnvHitTime >= LastHitTime))
	{
		F.KillerId = LastEnvKillerId;
		F.KillerName = LastEnvKillerName;
	}
	else if (bEnemyRecent)
	{
		AActor* K = LastHitBy.Get();
		const UDLEnemyBrainComponent* Brain = K->FindComponentByClass<UDLEnemyBrainComponent>();
		if (!Brain && K->GetOwner()) { Brain = K->GetOwner()->FindComponentByClass<UDLEnemyBrainComponent>(); } // projectiles
		if (Brain)
		{
			F.KillerName = Brain->GetDisplayName();
			F.KillerLevel = Brain->GetLevel();
			F.KillerId = !Brain->GetSpawnInit().EnemyId.IsNone() ? Brain->GetSpawnInit().EnemyId
				: (!Brain->PlacedEnemyId.IsNone() ? Brain->PlacedEnemyId : FName(*Brain->GetDisplayName()));
		}
		else if (const UDLHeroStatsComponent* KStats = UDLHeroStatsComponent::FindFor(K))
		{
			const APlayerState* KPS = KStats->GetPlayerState();
			// Co-op has no friendly fire, so this is rare (thorns, a curse ...). Still worth remembering.
			F.KillerName = KPS ? KPS->GetPlayerName() : FString(TEXT("Another hero"));
			F.KillerId = TEXT("Player");
		}
		else if (const ADLCharacterBase* KChar = Cast<ADLCharacterBase>(K) ? Cast<ADLCharacterBase>(K) : Cast<ADLCharacterBase>(K->GetOwner()))
		{
			// Prototype enemies have no brain component: their own name and level (projectiles via the owner).
			F.KillerName = KChar->GetDisplayName();
			F.KillerLevel = KChar->GetCharacterLevel();
			F.KillerId = FName(*KChar->GetDisplayName());
		}
		else
		{
			F.KillerName = K->GetName();
			F.KillerId = K->GetClass()->GetFName();
		}
	}
	if (F.KillerName.IsEmpty()) { F.KillerName = TEXT("Unknown causes"); F.KillerId = TEXT("Unknown"); }

	if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this))
	{
		R->UpdateHero(BuildRecord(), F.AccountName);
		R->RecordFallen(F);
		R->ApplyAccountStat(PS, AccHeroesFallen, 1);
	}
	if (Grave) { Grave->OnClaimed.AddUniqueDynamic(this, &UDLHeroStatsComponent::HandleGraveClaimed); }

	FallenHeroId = HeroId;
	FallenAt = Now;
	bFallen = true;
	bRepDirty = true;
	FlushReplication();
	UE_LOG(LogDLSocialStats, Log, TEXT("%s (lvl %d) fell to %s after %llds"), *F.HeroName, F.Level, *F.KillerName, F.PlayedSeconds);
}

void UDLHeroStatsComponent::HandleGraveClaimed(APlayerState* ClaimedBy)
{
	if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this))
	{
		R->SetGraveLooted(FallenHeroId, ClaimedBy ? ClaimedBy->GetPlayerName() : FString());
	}
}

void UDLHeroStatsComponent::TryReportAccountName()
{
	// Whichever platform the player signed in with: EOS (Epic Games) now, Steam later. Same identity interface.
	IOnlineSubsystem* OSS = Online::GetSubsystem(GetWorld());
	IOnlineIdentityPtr Identity = OSS ? OSS->GetIdentityInterface() : nullptr;
	if (Identity && Identity->GetLoginStatus(0) == ELoginStatus::LoggedIn)
	{
		const FString Nick = DLSocial::CleanAccountName(Identity->GetPlayerNickname(0));
		if (!Nick.IsEmpty())
		{
			Server_SetAccountName(Nick, OSS->GetSubsystemName());
			return;
		}
	}
	// Login still running (or no online subsystem in PIE): try again a few times, then keep the player name.
	if (++AccountReportTries < 15)
	{
		GetWorld()->GetTimerManager().SetTimer(AccountReportTimer, this, &UDLHeroStatsComponent::TryReportAccountName, 2.f, false);
	}
}

void UDLHeroStatsComponent::Server_SetAccountName_Implementation(const FString& DisplayName, FName Platform)
{
	// Once per connection is enough; the name only changes between logins. Trusted server, but still cleaned.
	if (bAccountNameReceived) { return; }
	const FString Clean = DLSocial::CleanAccountName(DisplayName);
	if (Clean.IsEmpty()) { return; }
	bAccountNameReceived = true;
	AccountDisplayName = Clean;
	AccountPlatform = Platform;
	if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this))
	{
		APlayerState* PS = GetPlayerState();
		R->SetAccountName(DLSocial::AccountIdOf(PS), Clean, Platform);
	}
}

void UDLHeroStatsComponent::Server_SetEpitaph_Implementation(const FString& Text)
{
	if (!bFallen || !FallenHeroId.IsValid() || FallenAt < 0.0) { return; }
	if (GetWorld()->GetTimeSeconds() - FallenAt > EpitaphWindowSeconds) { return; }
	if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this))
	{
		R->SetEpitaph(FallenHeroId, DLSocial::AccountIdOf(GetPlayerState()), Text.Left(60));
	}
}

// ============================================================================ records + save

FDLHeroRecord UDLHeroStatsComponent::BuildRecord() const
{
	const APlayerState* PS = GetPlayerState();
	FDLHeroRecord R;
	R.HeroId = HeroId;
	R.AccountId = DLSocial::AccountIdOf(PS);
	R.Level = int32(FMath::Max<int64>(1, GetStat(StatLevel)));
	R.bFallen = bFallen;
	R.CreatedUtcTicks = CreatedUtcTicks;
	for (const TPair<FName, int64>& It : Stats) { R.Stats.Emplace(It.Key, It.Value); }
	if (UObject* Hero = IDLSocialHeroInterface::FindImplementer(PS))
	{
		R.HeroName = IDLSocialHeroInterface::Execute_GetSocialHeroName(Hero);
		R.Weapon = IDLSocialHeroInterface::Execute_GetSocialWeapon(Hero);
	}
	if (R.HeroName.IsEmpty() && PS) { R.HeroName = PS->GetPlayerName(); }
	if (const UDLTitleComponent* T = UDLTitleComponent::FindFor(PS)) { R.TitleId = T->GetEquippedTitle(); }
	return R;
}

FDLHeroStatsSaveData UDLHeroStatsComponent::ExportSave() const
{
	FDLHeroStatsSaveData D;
	D.HeroId = HeroId;
	D.CreatedUtcTicks = CreatedUtcTicks;
	for (const TPair<FName, int64>& It : Stats) { D.Stats.Emplace(It.Key, It.Value); }
	for (const TPair<FName, TSet<FName>>& It : Uniques)
	{
		FDLStatUniqueKeys& K = D.Uniques.AddDefaulted_GetRef();
		K.Stat = It.Key;
		K.Keys = It.Value.Array();
	}
	return D;
}

void UDLHeroStatsComponent::ImportSave(const FDLHeroStatsSaveData& Data)
{
	Stats.Reset();
	Uniques.Reset();
	HeroId = Data.HeroId.IsValid() ? Data.HeroId : FGuid::NewGuid(); // heroes saved before this pack get an id now
	CreatedUtcTicks = Data.CreatedUtcTicks > 0 ? Data.CreatedUtcTicks : DLSocial::NowUtcTicks();
	for (const FDLStatValue& V : Data.Stats) { Stats.Add(V.Stat, V.Value); }
	for (const FDLStatUniqueKeys& K : Data.Uniques) { Uniques.Add(K.Stat, TSet<FName>(K.Keys)); }
	int64 L = 0;
	LastKnownLevel = GetRaw(StatLevel, L) ? int32(L) : 0;
	bFallen = false;
	bRepDirty = true;
	FlushReplication();
	if (UDLSocialRecordsSubsystem* R = UDLSocialRecordsSubsystem::Get(this))
	{
		R->UpdateHero(BuildRecord(), DLSocial::AccountNameOf(GetPlayerState()));
	}
}
