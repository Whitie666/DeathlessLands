// Life state of a hero: Alive -> Downed (60 s revive window) -> Dead (permadeath, grave).
// Add to the hero Character. Server-authoritative, replicated.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CoreSystems/DLCoreTypes.h"
#include "DLDeathComponent.generated.h"

class ADLGraveActor;
class UAbilitySystemComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnLifeStateChanged, EDLLifeState, NewState, EDLLifeState, OldState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnRevived, EDLReviveSource, Source, AActor*, Reviver);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnPermadeath, AActor*, DeadHero, ADLGraveActor*, Grave);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLDeathComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLDeathComponent();

	static UDLDeathComponent* FindFor(const AActor* Actor);

	// ---------- Server API ----------

	/**
	 * Call from the attribute set when Health would reach 0 (PostGameplayEffectExecute) or from fall damage.
	 * Returns true if the hit was absorbed by going Downed (clamp Health to 1 and do NOT run normal death).
	 * Duels: the duel system must clamp to 1 HP BEFORE calling this, duels never down anyone.
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Death")
	bool HandleLethalDamage(AActor* Killer);

	/** Revive by an ally's Revive skill. Fails outside the window or if not downed. Does not use the free revive. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Death")
	bool ReviveBy(AActor* Reviver);

	/** +N free revives (lvl 50 black quest Q_K50_*: +1). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Death")
	void AddFreeRevives(int32 Count);

	/** Load from the character save. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Death")
	void SetFreeRevives(int32 Count);

	/** Admin / test: skip the window and die now. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Death")
	void ForcePermadeath();

	/**
	 * Server: the downed hero asked for its free revive (ServerUseFreeRevive, ADLPlayerController::Server_RequestFreeRevive,
	 * or a press on the listen host). Changes nothing and returns false without authority, when not Downed, or with no
	 * free revive left. Via names the path for the log.
	 */
	bool ServerHandleFreeReviveRequest(const TCHAR* Via = TEXT("direct"));

	// ---------- Client requests ----------

	/**
	 * The downed player pressed "Use free revive". With authority (listen host, Play Solo) it is handled at once; a
	 * client sends it through its ADLPlayerController (Server_RequestFreeRevive, the controller always has the owning
	 * connection). Nothing changes on the client until the server's LifeState / FreeRevivesRemaining replicate.
	 */
	UFUNCTION(BlueprintCallable, Category = "Death")
	void RequestUseFreeRevive();

	/** The player pressed Loot on a grave (the first presser claims it). */
	UFUNCTION(BlueprintCallable, Category = "Death")
	void RequestLootGrave(ADLGraveActor* Grave) { ServerLootGrave(Grave); }

	// ---------- Queries ----------

	UFUNCTION(BlueprintPure, Category = "Death") EDLLifeState GetLifeState() const { return LifeState; }
	UFUNCTION(BlueprintPure, Category = "Death") bool IsDowned() const { return LifeState == EDLLifeState::Downed; }
	UFUNCTION(BlueprintPure, Category = "Death") bool IsAliveState() const { return LifeState == EDLLifeState::Alive; }
	UFUNCTION(BlueprintPure, Category = "Death") int32 GetFreeRevives() const { return FreeRevivesRemaining; }
	/** Seconds left to be revived (0 when not downed). Works on clients. */
	UFUNCTION(BlueprintPure, Category = "Death") float GetReviveSecondsLeft() const;
	/** Seconds of post-revive damage immunity left (0 when none). Works on clients (HUD "Protected 3s"). */
	UFUNCTION(BlueprintPure, Category = "Death") float GetReviveProtectionSecondsLeft() const;

	// ---------- Events ----------

	/** Fires on server and clients (OnRep). Drive the downed UI, camera, ragdoll/kneel anim from here. */
	UPROPERTY(BlueprintAssignable, Category = "Death") FDLOnLifeStateChanged OnLifeStateChanged;
	/** Server only. */
	UPROPERTY(BlueprintAssignable, Category = "Death") FDLOnRevived OnRevived;
	/**
	 * Server only. The save system binds here to DELETE the character save, post to the Hall of the Fallen
	 * leaderboard, and send the player back to character creation.
	 */
	UPROPERTY(BlueprintAssignable, Category = "Death") FDLOnPermadeath OnPermadeath;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Kept for compatibility; RequestUseFreeRevive uses it only when no ADLPlayerController controls the pawn. */
	UFUNCTION(Server, Reliable) void ServerUseFreeRevive();
	UFUNCTION(Server, Reliable) void ServerLootGrave(ADLGraveActor* Grave);

	UFUNCTION() void OnRep_LifeState(EDLLifeState OldState);

private:
	void SetLifeState(EDLLifeState NewState);
	void EnterDowned(AActor* Killer);
	void DoRevive(EDLReviveSource Source, AActor* Reviver);
	void OnReviveWindowExpired();
	/** Server: State.ReviveProtection for UDLCoreSystemsSettings::ReviveProtectionSeconds (called from DoRevive). */
	void StartReviveProtection();
	void EndReviveProtection();
	void DoPermadeath();
	void ApplyLocalStateEffects(EDLLifeState NewState, EDLLifeState OldState);
	void SendLifeEvent(const FGameplayTag& EventTag, AActor* Instigator);
	UAbilitySystemComponent* GetASC() const;
	UObject* FindGraveInventoryOwner() const;

	UPROPERTY(ReplicatedUsing = OnRep_LifeState)
	EDLLifeState LifeState = EDLLifeState::Alive;

	UPROPERTY(Replicated, SaveGame)
	int32 FreeRevivesRemaining = 1;

	/** Server world time the revive window closes (GameState->GetServerWorldTimeSeconds). */
	UPROPERTY(Replicated)
	float ReviveDeadlineServerTime = 0.f;

	/** Server world time the post-revive protection ends (0 = none). Replicated for the HUD only; the server decides by tag. */
	UPROPERTY(Replicated)
	float ReviveProtectionEndServerTime = 0.f;

	TWeakObjectPtr<AActor> LastKiller;
	FTimerHandle ReviveWindowTimer;
	FTimerHandle AutoReviveTimer;
	FTimerHandle ReviveProtectionTimer;
	bool bInitializedRevives = false;
};
