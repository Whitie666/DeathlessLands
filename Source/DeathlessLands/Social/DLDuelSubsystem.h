// Duels to 1 HP (Whitie, 2 Dec): nobody dies, nothing is lost, each win is +1 "Duels won".
// Server-authoritative rules for requests, the 3-2-1 countdown, the 40 m circle, damage between the two duelists,
// the 1 HP clamp, forfeits, time-outs, stats and the post-duel restore. Static helpers are safe to call anywhere.
//
// Two one-line hooks in the abilities pack (README part B):
//   UDLSkillCombat::IsHostile         -> if (UDLDuelSubsystem::AreDuelOpponents(A, B)) return true;
//   UDLAttributeSet::HandleIncomingDamage, before the death component -> UDLDuelSubsystem::HandleDuelDamage(...)
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GameplayTagContainer.h"
#include "Social/DLSocialTypes.h"
#include "DLDuelSubsystem.generated.h"

class APlayerState;
class AController;
class AGameModeBase;
class ADLDuelArena;
class UAbilitySystemComponent;

UCLASS()
class DEATHLESSLANDS_API UDLDuelSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UDLDuelSubsystem* Get(const UObject* WorldContext);

	// ---------------- Static queries (server and clients) ----------------
	/** The hero (pawn, PlayerState, controller or anything they own) carries State.Dueling. */
	static bool IsDueling(const AActor* Actor);
	/** A and B are the two sides of a duel in its Fighting phase: they may hurt each other. */
	static bool AreDuelOpponents(const AActor* A, const AActor* B);
	/**
	 * Server. Call from the attribute set when a hero takes damage, before the death component.
	 * Returns true when the hit was a duel finisher: the caller sets Health to 1 and skips the death logic.
	 * A hit from anyone else on a duelist cancels the duel (no result) and is processed normally.
	 */
	static bool HandleDuelDamage(AActor* Victim, AActor* Instigator, float NewHealth);
	/** Server. Heals and shields on a duelist from anyone but themselves are ignored (bBlockOutsideHelp). */
	static bool ShouldBlockHelp(const AActor* Source, const AActor* Target);
	static FGameplayTag GetDuelingTag();
	static FGameplayTag GetCountdownTag();

	// ---------------- Server API (UDLDuelComponent RPCs land here) ----------------
	EDLDuelRequestResult RequestDuel(APlayerState* From, APlayerState* To);
	void Respond(APlayerState* To, APlayerState* From, bool bAccept);
	void Forfeit(APlayerState* PS, EDLDuelEndReason Reason = EDLDuelEndReason::Forfeit);
	/** Validation shared by request, accept and the client pre-check. */
	EDLDuelRequestResult CheckCanDuel(const APlayerState* From, const APlayerState* To, bool bCheckRange) const;
	/** Admin: start a duel right away (DL.Social.Duel). */
	void ForceStart(APlayerState* A, APlayerState* B);

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override
	{
		return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
	}

private:
	struct FPending
	{
		TWeakObjectPtr<APlayerState> From;
		TWeakObjectPtr<APlayerState> To;
		double ExpiresAt = 0.0;
	};
	struct FDuel
	{
		int32 Id = 0;
		TWeakObjectPtr<APlayerState> Side[2];
		FVector Center = FVector::ZeroVector;
		EDLDuelPhase Phase = EDLDuelPhase::Countdown;
		double CountdownEndsAt = 0.0;
		double FightStartedAt = 0.0;
		double OutSince[2] = { -1.0, -1.0 };
		float Health[2] = { 0.f, 0.f };
		float Mana[2] = { 0.f, 0.f };
		TWeakObjectPtr<ADLDuelArena> Arena;
	};
	struct FCooldownKey { TWeakObjectPtr<APlayerState> From, To; double Until = 0.0; };

	bool IsServer() const;
	double Now() const;
	FDuel* FindDuel(const APlayerState* PS);
	const FDuel* FindDuel(const APlayerState* PS) const;
	void StartDuel(APlayerState* A, APlayerState* B);
	void EndDuel(int32 DuelId, int32 WinnerSide, EDLDuelEndReason Reason);
	void ServerTick();
	void ExpirePending();
	void HandleLogout(AGameModeBase* GameMode, AController* Exiting);
	void SetDuelTags(APlayerState* PS, bool bDueling, bool bCountdown);
	void RemoveOpponentEffects(UAbilitySystemComponent* Victim, UAbilitySystemComponent* Opponent);
	void ScheduleRestore(APlayerState* PS, float Health, float Mana);
	static UAbilitySystemComponent* ASCOf(const APlayerState* PS);
	static APlayerState* HeroPS(const AActor* Actor);

	TArray<FPending> Pending;
	TArray<FDuel> Duels;
	TArray<FCooldownKey> Cooldowns;
	TMap<TWeakObjectPtr<APlayerState>, int32> DuelByPlayer;
	int32 NextDuelId = 1;
	FTimerHandle TickTimer;
	FDelegateHandle LogoutHandle;
};
