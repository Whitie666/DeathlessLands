#include "Social/DLDuelSubsystem.h"
#include "Social/DLDuelArena.h"
#include "Social/DLDuelComponent.h"
#include "Social/DLHeroStatsComponent.h"
#include "Social/DLSocialRecordsSubsystem.h"
#include "Social/DLSocialSettings.h"
#include "Social/DLSocialTags.h"
#include "AbilitySystemBlueprintLibrary.h"

#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "Quests/DLQuestEvents.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLSocialDuel, Log, All);

namespace DLSocialDuelPrivate
{
	constexpr float DuelTickSeconds = 0.25f;
	const FName DuelStatWon(TEXT("DuelsWon"));
	const FName DuelStatLost(TEXT("DuelsLost"));
	const FName DuelStatStreak(TEXT("DuelStreak"));
	const FName DuelStatBestStreak(TEXT("BestDuelStreak"));
	const FName DuelStatAccWon(TEXT("Acc_DuelsWon"));

	UDLDuelComponent* DuelCompOf(const APlayerState* PS)
	{
		return PS ? UDLDuelComponent::FindFor(PS->GetOwner()) : nullptr; // PlayerState owner = PlayerController
	}
}
using namespace DLSocialDuelPrivate;

// ============================================================================ static helpers

UDLDuelSubsystem* UDLDuelSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UDLDuelSubsystem>() : nullptr;
}

bool UDLDuelSubsystem::ShouldCreateSubsystem(UObject* Outer) const { return true; }

FGameplayTag UDLDuelSubsystem::GetDuelingTag()
{
	const FGameplayTag& T = UDLSocialSettings::Get()->DuelingTag;
	return T.IsValid() ? T : FGameplayTag(DLSocialTags::State_Dueling);
}

FGameplayTag UDLDuelSubsystem::GetCountdownTag()
{
	const FGameplayTag& T = UDLSocialSettings::Get()->CountdownTag;
	return T.IsValid() ? T : FGameplayTag(DLSocialTags::State_DuelCountdown);
}

APlayerState* UDLDuelSubsystem::HeroPS(const AActor* Actor)
{
	for (int32 Depth = 0; Actor && Depth < 4; ++Depth)
	{
		if (const APlayerState* PS = Cast<APlayerState>(Actor)) { return const_cast<APlayerState*>(PS); }
		if (const APawn* P = Cast<APawn>(Actor)) { if (P->GetPlayerState()) { return P->GetPlayerState(); } }
		if (const AController* C = Cast<AController>(Actor)) { return C->PlayerState; }
		// Projectiles, areas, summons: follow the instigator first, then the owner.
		const AActor* Next = Actor->GetInstigator() ? static_cast<const AActor*>(Actor->GetInstigator()) : Actor->GetOwner();
		if (Next == Actor) { break; }
		Actor = Next;
	}
	return nullptr;
}

UAbilitySystemComponent* UDLDuelSubsystem::ASCOf(const APlayerState* PS)
{
	if (!PS) { return nullptr; }
	if (UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS)) { return ASC; }
	return PS->GetPawn() ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS->GetPawn()) : nullptr;
}

bool UDLDuelSubsystem::IsDueling(const AActor* Actor)
{
	const UAbilitySystemComponent* ASC = ASCOf(HeroPS(Actor));
	const FGameplayTag Tag = GetDuelingTag();
	return ASC && Tag.IsValid() && ASC->HasMatchingGameplayTag(Tag);
}

bool UDLDuelSubsystem::AreDuelOpponents(const AActor* A, const AActor* B)
{
	const APlayerState* PA = HeroPS(A);
	const APlayerState* PB = HeroPS(B);
	if (!PA || !PB || PA == PB) { return false; }
	const UWorld* World = PA->GetWorld();
	if (!World) { return false; }

	if (World->GetNetMode() != NM_Client)
	{
		const UDLDuelSubsystem* S = Get(PA);
		const FDuel* D = S ? S->FindDuel(PA) : nullptr;
		return D && D->Phase == EDLDuelPhase::Fighting && (D->Side[0].Get() == PB || D->Side[1].Get() == PB);
	}
	// Clients (targeting / prediction): the replicated arena knows both sides.
	for (TActorIterator<ADLDuelArena> It(const_cast<UWorld*>(World)); It; ++It)
	{
		if (It->GetPhase() == EDLDuelPhase::Fighting && It->Involves(PA) && It->Involves(PB)) { return true; }
	}
	return false;
}

bool UDLDuelSubsystem::HandleDuelDamage(AActor* Victim, AActor* Instigator, float NewHealth)
{
	APlayerState* VPS = HeroPS(Victim);
	UDLDuelSubsystem* S = VPS ? Get(VPS) : nullptr;
	if (!S || !S->IsServer()) { return false; }
	FDuel* D = S->FindDuel(VPS);
	if (!D) { return false; }

	const int32 VSide = D->Side[0].Get() == VPS ? 0 : 1;
	const APlayerState* Opp = D->Side[1 - VSide].Get();
	const APlayerState* IPS = HeroPS(Instigator);

	if (IPS && IPS == Opp)
	{
		if (D->Phase == EDLDuelPhase::Fighting && NewHealth <= 1.f)
		{
			S->EndDuel(D->Id, 1 - VSide, EDLDuelEndReason::Yield);
			return true; // caller: Health = 1, skip the death component
		}
		return false;
	}
	if (IPS == VPS) { return false; } // own costs (blood magic) are fine

	// An enemy, a fall, the weather: the duel is off and this hit counts for real.
	S->EndDuel(D->Id, INDEX_NONE, EDLDuelEndReason::Interrupted);
	return false;
}

bool UDLDuelSubsystem::ShouldBlockHelp(const AActor* Source, const AActor* Target)
{
	if (!UDLSocialSettings::Get()->bBlockOutsideHelp) { return false; }
	const APlayerState* TPS = HeroPS(Target);
	if (!TPS || !IsDueling(TPS)) { return false; }
	return HeroPS(Source) != TPS;
}

// ============================================================================ lifecycle

bool UDLDuelSubsystem::IsServer() const
{
	const UWorld* W = GetWorld();
	return W && W->GetNetMode() != NM_Client;
}

double UDLDuelSubsystem::Now() const
{
	return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
}

void UDLDuelSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!IsServer()) { return; }
	InWorld.GetTimerManager().SetTimer(TickTimer, FTimerDelegate::CreateUObject(this, &UDLDuelSubsystem::ServerTick), DuelTickSeconds, true);
	LogoutHandle = FGameModeEvents::GameModeLogoutEvent.AddUObject(this, &UDLDuelSubsystem::HandleLogout);
}

void UDLDuelSubsystem::Deinitialize()
{
	FGameModeEvents::GameModeLogoutEvent.Remove(LogoutHandle);
	if (UWorld* W = GetWorld()) { W->GetTimerManager().ClearTimer(TickTimer); }
	Super::Deinitialize();
}

UDLDuelSubsystem::FDuel* UDLDuelSubsystem::FindDuel(const APlayerState* PS)
{
	const int32* Id = PS ? DuelByPlayer.Find(TWeakObjectPtr<APlayerState>(const_cast<APlayerState*>(PS))) : nullptr;
	return Id ? Duels.FindByPredicate([Id](const FDuel& D) { return D.Id == *Id; }) : nullptr;
}

const UDLDuelSubsystem::FDuel* UDLDuelSubsystem::FindDuel(const APlayerState* PS) const
{
	return const_cast<UDLDuelSubsystem*>(this)->FindDuel(PS);
}

// ============================================================================ requests

EDLDuelRequestResult UDLDuelSubsystem::CheckCanDuel(const APlayerState* From, const APlayerState* To, bool bCheckRange) const
{
	if (!From || !To || From == To || !From->GetPawn() || !To->GetPawn()) { return EDLDuelRequestResult::Invalid; }
	for (const APlayerState* PS : { From, To })
	{
		const UDLDeathComponent* Death = UDLDeathComponent::FindFor(PS->GetPawn());
		if (Death && !Death->IsAliveState()) { return EDLDuelRequestResult::NotAlive; }
	}
	if (FindDuel(From)) { return EDLDuelRequestResult::AlreadyDueling; }
	if (FindDuel(To)) { return EDLDuelRequestResult::TargetBusy; }

	const UDLSocialSettings* S = UDLSocialSettings::Get();
	for (const APlayerState* PS : { From, To })
	{
		const UAbilitySystemComponent* ASC = ASCOf(PS);
		if (!ASC) { return EDLDuelRequestResult::Invalid; }
		if (ASC->HasMatchingGameplayTag(DLAbilityTags::State_InCombat)) { return EDLDuelRequestResult::InCombat; }
		if (!S->DuelBlockedTags.IsEmpty() && ASC->HasAnyMatchingGameplayTags(S->DuelBlockedTags)) { return EDLDuelRequestResult::BlockedHere; }
	}
	if (bCheckRange)
	{
		const float D = FVector::Dist(From->GetPawn()->GetActorLocation(), To->GetPawn()->GetActorLocation());
		if (D > S->RequestRange_m * 100.f) { return EDLDuelRequestResult::TooFar; }
	}
	return EDLDuelRequestResult::Sent;
}

EDLDuelRequestResult UDLDuelSubsystem::RequestDuel(APlayerState* From, APlayerState* To)
{
	if (!IsServer()) { return EDLDuelRequestResult::Invalid; }
	ExpirePending();
	const EDLDuelRequestResult Check = CheckCanDuel(From, To, true);
	if (Check != EDLDuelRequestResult::Sent) { return Check; }

	UDLDuelComponent* ToComp = DuelCompOf(To);
	if (!ToComp) { return EDLDuelRequestResult::Invalid; }
	if (ToComp->IsAutoDecline()) { return EDLDuelRequestResult::AutoDeclined; }

	const double T = Now();
	for (const FCooldownKey& C : Cooldowns)
	{
		if (C.From.Get() == From && C.To.Get() == To && C.Until > T) { return EDLDuelRequestResult::Cooldown; }
	}
	// They already asked us: that's a yes from both sides.
	if (Pending.ContainsByPredicate([From, To](const FPending& P) { return P.From.Get() == To && P.To.Get() == From; }))
	{
		Respond(From, To, true);
		return EDLDuelRequestResult::Accepted;
	}
	if (Pending.ContainsByPredicate([From, To](const FPending& P) { return P.From.Get() == From && P.To.Get() == To; }))
	{
		return EDLDuelRequestResult::TargetBusy; // one pending request of each kind per sender (UMG_spec 7b)
	}

	const float Timeout = UDLSocialSettings::Get()->RequestTimeoutSeconds;
	Pending.Add({ From, To, T + Timeout });
	ToComp->Client_DuelRequested(From, Timeout);
	return EDLDuelRequestResult::Sent;
}

void UDLDuelSubsystem::Respond(APlayerState* To, APlayerState* From, bool bAccept)
{
	const int32 Index = Pending.IndexOfByPredicate([From, To](const FPending& P) { return P.From.Get() == From && P.To.Get() == To; });
	if (Index == INDEX_NONE) { return; }
	Pending.RemoveAtSwap(Index);

	UDLDuelComponent* FromComp = DuelCompOf(From);
	if (!bAccept)
	{
		Cooldowns.RemoveAll([this](const FCooldownKey& C) { return C.Until <= Now() || !C.From.IsValid(); });
		Cooldowns.Add({ From, To, Now() + UDLSocialSettings::Get()->DeclineCooldownSeconds });
		if (FromComp) { FromComp->Client_RequestResult(To, EDLDuelRequestResult::Declined); }
		return;
	}
	const EDLDuelRequestResult Check = CheckCanDuel(From, To, true);
	if (Check != EDLDuelRequestResult::Sent)
	{
		if (FromComp) { FromComp->Client_RequestResult(To, Check); }
		if (UDLDuelComponent* ToComp = DuelCompOf(To)) { ToComp->Client_RequestResult(From, Check); }
		return;
	}
	if (FromComp) { FromComp->Client_RequestResult(To, EDLDuelRequestResult::Accepted); }
	StartDuel(From, To);
}

void UDLDuelSubsystem::ExpirePending()
{
	const double T = Now();
	for (int32 i = Pending.Num() - 1; i >= 0; --i)
	{
		const FPending& P = Pending[i];
		if (P.ExpiresAt > T && P.From.IsValid() && P.To.IsValid()) { continue; }
		if (UDLDuelComponent* FromComp = DuelCompOf(P.From.Get())) { FromComp->Client_RequestResult(P.To.Get(), EDLDuelRequestResult::Expired); }
		Pending.RemoveAtSwap(i);
	}
}

void UDLDuelSubsystem::ForceStart(APlayerState* A, APlayerState* B)
{
	// A player who has not spawned yet, or is between death and respawn, has no pawn to duel with.
	if (IsServer() && A && B && A != B && A->GetPawn() && B->GetPawn() && !FindDuel(A) && !FindDuel(B)) { StartDuel(A, B); }
}

// ============================================================================ the duel

void UDLDuelSubsystem::SetDuelTags(APlayerState* PS, bool bDueling, bool bCountdown)
{
	UAbilitySystemComponent* ASC = ASCOf(PS);
	if (!ASC) { return; }
	// Replicated loose tags: the HUD, the glider, the paired ultimate and the context menu all read them on clients.
	auto SetTag = [ASC](const FGameplayTag& Tag, bool bOn)
	{
		if (!Tag.IsValid()) { return; }
		const bool bHas = ASC->HasMatchingGameplayTag(Tag);
		if (bOn && !bHas) { ASC->AddLooseGameplayTag(Tag, 1, EGameplayTagReplicationState::TagAndCountToAll); }
		else if (!bOn && bHas) { ASC->RemoveLooseGameplayTag(Tag, 1, EGameplayTagReplicationState::TagAndCountToAll); }
	};
	SetTag(GetDuelingTag(), bDueling);
	SetTag(GetCountdownTag(), bCountdown);
}

void UDLDuelSubsystem::StartDuel(APlayerState* A, APlayerState* B)
{
	if (!A || !B || !A->GetPawn() || !B->GetPawn()) { return; }   // the ring is placed between the two pawns
	const UDLSocialSettings* S = UDLSocialSettings::Get();
	Pending.RemoveAll([A, B](const FPending& P) { return P.From.Get() == A || P.From.Get() == B || P.To.Get() == A || P.To.Get() == B; });

	FDuel& D = Duels.AddDefaulted_GetRef();
	D.Id = NextDuelId++;
	D.Side[0] = A;
	D.Side[1] = B;
	D.Center = (A->GetPawn()->GetActorLocation() + B->GetPawn()->GetActorLocation()) * 0.5f;
	D.Phase = EDLDuelPhase::Countdown;
	D.CountdownEndsAt = Now() + S->CountdownSeconds;
	for (int32 i = 0; i < 2; ++i)
	{
		if (const UAbilitySystemComponent* ASC = ASCOf(D.Side[i].Get()))
		{
			if (const UDLAttributeSet* Set = ASC->GetSet<UDLAttributeSet>()) { D.Health[i] = Set->GetHealth(); D.Mana[i] = Set->GetManaCurrent(); }
		}
		DuelByPlayer.Add(D.Side[i], D.Id);
		SetDuelTags(D.Side[i].Get(), true, true);
	}

	// Ground the ring under the midpoint.
	FVector Ground = D.Center;
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, D.Center + FVector(0, 0, 300), D.Center - FVector(0, 0, 3000), ECC_WorldStatic)) { Ground = Hit.ImpactPoint; }

	TSubclassOf<ADLDuelArena> Cls = S->ArenaClass.LoadSynchronous();
	if (!Cls) { Cls = ADLDuelArena::StaticClass(); }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (ADLDuelArena* Arena = GetWorld()->SpawnActor<ADLDuelArena>(Cls, Ground, FRotator::ZeroRotator, P))
	{
		const AGameStateBase* GS = GetWorld()->GetGameState();
		const float ServerNow = GS ? float(GS->GetServerWorldTimeSeconds()) : GetWorld()->GetTimeSeconds();
		Arena->InitArena(D.Id, A, B, S->ArenaRadius_m * 100.f, ServerNow + S->CountdownSeconds, ServerNow + S->CountdownSeconds + S->MaxDuelSeconds);
		D.Arena = Arena;
	}
	for (int32 i = 0; i < 2; ++i)
	{
		if (UDLDuelComponent* C = DuelCompOf(D.Side[i].Get())) { C->Client_DuelStarted(D.Side[1 - i].Get(), D.Arena.Get()); }
	}
	UE_LOG(LogDLSocialDuel, Log, TEXT("Duel %d: %s vs %s"), D.Id, *A->GetPlayerName(), *B->GetPlayerName());
}

void UDLDuelSubsystem::ServerTick()
{
	ExpirePending();
	if (Duels.Num() == 0) { return; }
	const UDLSocialSettings* S = UDLSocialSettings::Get();
	const double T = Now();
	const float R2 = FMath::Square(S->ArenaRadius_m * 100.f);

	TArray<int32> Ids;
	for (const FDuel& D : Duels) { Ids.Add(D.Id); }
	for (const int32 Id : Ids)
	{
		FDuel* D = Duels.FindByPredicate([Id](const FDuel& X) { return X.Id == Id; });
		if (!D) { continue; }

		// Someone vanished (travel, crash): the other side wins.
		int32 Missing = INDEX_NONE;
		for (int32 i = 0; i < 2; ++i) { if (!D->Side[i].IsValid() || !D->Side[i]->GetPawn()) { Missing = i; } }
		if (Missing != INDEX_NONE) { EndDuel(Id, 1 - Missing, EDLDuelEndReason::Disconnected); continue; }

		// Downed or dead by something else (the damage hook normally catches it first).
		bool bInterrupted = false;
		for (int32 i = 0; i < 2; ++i)
		{
			const UDLDeathComponent* Death = UDLDeathComponent::FindFor(D->Side[i]->GetPawn());
			if (Death && !Death->IsAliveState()) { bInterrupted = true; }
		}
		if (bInterrupted) { EndDuel(Id, INDEX_NONE, EDLDuelEndReason::Interrupted); continue; }

		if (D->Phase == EDLDuelPhase::Countdown)
		{
			if (T >= D->CountdownEndsAt)
			{
				D->Phase = EDLDuelPhase::Fighting;
				D->FightStartedAt = T;
				for (int32 i = 0; i < 2; ++i) { SetDuelTags(D->Side[i].Get(), true, false); }
				if (ADLDuelArena* A = D->Arena.Get()) { A->SetPhase(EDLDuelPhase::Fighting); }
				for (int32 i = 0; i < 2; ++i)
				{
					FGameplayEventData Ev;
					Ev.EventTag = DLSocialTags::Event_Duel_Start;
					Ev.Instigator = D->Side[1 - i]->GetPawn();
					UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(D->Side[i]->GetPawn(), Ev.EventTag, Ev);
				}
			}
			continue;
		}

		if (T - D->FightStartedAt >= S->MaxDuelSeconds) { EndDuel(Id, INDEX_NONE, EDLDuelEndReason::TimeUp); continue; }

		// The circle: 3 s outside = forfeit.
		int32 LeftSide = INDEX_NONE;
		for (int32 i = 0; i < 2; ++i)
		{
			const FVector Loc = D->Side[i]->GetPawn()->GetActorLocation();
			const bool bOut = FVector::DistSquared2D(Loc, D->Center) > R2;
			UDLDuelComponent* C = DuelCompOf(D->Side[i].Get());
			if (bOut)
			{
				if (D->OutSince[i] < 0.0) { D->OutSince[i] = T; }
				const float Left = float(S->OutOfBoundsGraceSeconds - (T - D->OutSince[i]));
				if (C) { C->Client_OutOfBounds(FMath::Max(0.f, Left)); }
				if (Left <= 0.f) { LeftSide = i; }
			}
			else if (D->OutSince[i] >= 0.0)
			{
				D->OutSince[i] = -1.0;
				if (C) { C->Client_OutOfBounds(0.f); }
			}
		}
		if (LeftSide != INDEX_NONE) { EndDuel(Id, 1 - LeftSide, EDLDuelEndReason::LeftArena); }
	}
}

void UDLDuelSubsystem::Forfeit(APlayerState* PS, EDLDuelEndReason Reason)
{
	Pending.RemoveAll([PS](const FPending& P) { return P.From.Get() == PS || P.To.Get() == PS; });
	if (const FDuel* D = FindDuel(PS))
	{
		const int32 Side = D->Side[0].Get() == PS ? 0 : 1;
		EndDuel(D->Id, 1 - Side, Reason);
	}
}

void UDLDuelSubsystem::HandleLogout(AGameModeBase* GameMode, AController* Exiting)
{
	if (Exiting && Exiting->GetWorld() == GetWorld() && Exiting->PlayerState)
	{
		Forfeit(Exiting->PlayerState, EDLDuelEndReason::Disconnected);
	}
}

void UDLDuelSubsystem::RemoveOpponentEffects(UAbilitySystemComponent* Victim, UAbilitySystemComponent* Opponent)
{
	if (!Victim || !Opponent) { return; }
	// Bleeds, burns, slows the opponent left behind would keep ticking after the duel. Remove them.
	FGameplayEffectQuery Q;
	Q.CustomMatchDelegate.BindLambda([Opponent](const FActiveGameplayEffect& E)
	{
		return E.Spec.GetContext().GetOriginalInstigatorAbilitySystemComponent() == Opponent
			|| E.Spec.GetContext().GetInstigatorAbilitySystemComponent() == Opponent;
	});
	Victim->RemoveActiveEffects(Q);
}

void UDLDuelSubsystem::ScheduleRestore(APlayerState* PS, float Health, float Mana)
{
	TWeakObjectPtr<APlayerState> Weak(PS);
	FTimerHandle Unused;
	GetWorld()->GetTimerManager().SetTimer(Unused, FTimerDelegate::CreateLambda([Weak, Health, Mana]()
	{
		UAbilitySystemComponent* ASC = ASCOf(Weak.Get());
		const UDLAttributeSet* Set = ASC ? ASC->GetSet<UDLAttributeSet>() : nullptr;
		if (!Set || IsDueling(Weak.Get())) { return; } // already in a new duel: leave it
		const UDLDeathComponent* Death = Weak->GetPawn() ? UDLDeathComponent::FindFor(Weak->GetPawn()) : nullptr;
		if (Death && !Death->IsAliveState()) { return; }
		// Never lower anything: if they healed past the snapshot, keep it.
		ASC->SetNumericAttributeBase(UDLAttributeSet::GetHealthAttribute(), FMath::Min(FMath::Max(Set->GetHealth(), Health), Set->GetLife()));
		ASC->SetNumericAttributeBase(UDLAttributeSet::GetManaCurrentAttribute(), FMath::Min(FMath::Max(Set->GetManaCurrent(), Mana), Set->GetMana()));
	}), FMath::Max(0.01f, UDLSocialSettings::Get()->RestoreDelaySeconds), false);
}

void UDLDuelSubsystem::EndDuel(int32 DuelId, int32 WinnerSide, EDLDuelEndReason Reason)
{
	const int32 Index = Duels.IndexOfByPredicate([DuelId](const FDuel& D) { return D.Id == DuelId; });
	if (Index == INDEX_NONE) { return; }
	const FDuel D = Duels[Index];
	Duels.RemoveAt(Index);
	for (int32 i = 0; i < 2; ++i) { DuelByPlayer.Remove(D.Side[i]); }

	const bool bDraw = WinnerSide == INDEX_NONE;
	APlayerState* Winner = bDraw ? nullptr : D.Side[WinnerSide].Get();
	APlayerState* Loser = bDraw ? nullptr : D.Side[1 - WinnerSide].Get();

	FDLDuelResult R;
	R.Winner = Winner;
	R.Loser = Loser;
	R.WinnerName = Winner ? Winner->GetPlayerName() : FString();
	R.LoserName = Loser ? Loser->GetPlayerName() : FString();
	R.Reason = Reason;
	R.bDraw = bDraw;
	R.DurationSeconds = D.FightStartedAt > 0.0 ? float(Now() - D.FightStartedAt) : 0.f;
	if (bDraw)
	{
		R.WinnerName = D.Side[0].IsValid() ? D.Side[0]->GetPlayerName() : FString();
		R.LoserName = D.Side[1].IsValid() ? D.Side[1]->GetPlayerName() : FString();
	}

	// Tags off and leftover effects removed on both sides, whatever happened.
	for (int32 i = 0; i < 2; ++i) { SetDuelTags(D.Side[i].Get(), false, false); }
	RemoveOpponentEffects(ASCOf(D.Side[0].Get()), ASCOf(D.Side[1].Get()));
	RemoveOpponentEffects(ASCOf(D.Side[1].Get()), ASCOf(D.Side[0].Get()));

	// Stats, quests, account. Interrupted / time-up count for nobody.
	if (Winner && Loser)
	{
		if (UDLHeroStatsComponent* W = UDLHeroStatsComponent::FindFor(Winner))
		{
			W->AddStat(DuelStatWon, 1);
			W->AddStat(DuelStatStreak, 1);
			R.WinnerStreak = int32(W->GetStat(DuelStatStreak));
			W->MaxStat(DuelStatBestStreak, R.WinnerStreak);
		}
		if (UDLHeroStatsComponent* L = UDLHeroStatsComponent::FindFor(Loser))
		{
			L->AddStat(DuelStatLost, 1);
			const int64 Streak = L->GetStat(DuelStatStreak);
			if (Streak > 0) { L->AddStat(DuelStatStreak, -Streak); }
		}
		if (UDLSocialRecordsSubsystem* Rec = UDLSocialRecordsSubsystem::Get(this)) { Rec->ApplyAccountStat(Winner, DuelStatAccWon, 1); }
		UDLQuestEvents::ReportEvent(Winner, TEXT("Duel"), TEXT("Win"));
		UDLQuestEvents::ReportEvent(Loser, TEXT("Duel"), TEXT("Lose"));
	}

	if (UDLSocialSettings::Get()->bRestoreAfterDuel)
	{
		for (int32 i = 0; i < 2; ++i) { if (D.Side[i].IsValid()) { ScheduleRestore(D.Side[i].Get(), D.Health[i], D.Mana[i]); } }
	}
	if (ADLDuelArena* A = D.Arena.Get())
	{
		A->SetResult(R);
		A->SetLifeSpan(4.f); // long enough for the banner
	}
	for (int32 i = 0; i < 2; ++i)
	{
		if (UDLDuelComponent* C = DuelCompOf(D.Side[i].Get())) { C->Client_DuelEnded(R); }
		// Yield / victory animations hang off this event (EventMagnitude 1 = won).
		if (APawn* P = D.Side[i].IsValid() ? D.Side[i]->GetPawn() : nullptr)
		{
			FGameplayEventData Ev;
			Ev.EventTag = DLSocialTags::Event_Duel_End;
			Ev.EventMagnitude = (!bDraw && i == WinnerSide) ? 1.f : 0.f;
			UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(P, Ev.EventTag, Ev);
		}
	}
	UE_LOG(LogDLSocialDuel, Log, TEXT("Duel %d ended (%s): %s"), DuelId, *UEnum::GetValueAsString(Reason),
		bDraw ? TEXT("no winner") : *FString::Printf(TEXT("%s beat %s"), *R.WinnerName, *R.LoserName));
}
