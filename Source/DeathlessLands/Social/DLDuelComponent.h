// Duel requests and duel UI events for one player. Add ONE to the PlayerController (next to the online pack's
// UDLSocialComponent). The context menu "Duel" entry calls RequestDuel; WBP_RequestToast binds OnDuelRequested and
// answers with RespondToDuel. Rules: UDLDuelSubsystem.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Social/DLSocialTypes.h"
#include "DLDuelComponent.generated.h"

class APlayerState;
class ADLDuelArena;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnDuelRequested, APlayerState*, From, float, ExpiresInSeconds);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnDuelRequestResult, APlayerState*, Target, EDLDuelRequestResult, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnDuelStarted, APlayerState*, Opponent, ADLDuelArena*, Arena);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnDuelEnded, const FDLDuelResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnDuelOutOfBounds, float, SecondsToForfeit);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLDuelComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLDuelComponent();

	UFUNCTION(BlueprintPure, Category = "Duel") static UDLDuelComponent* FindFor(const AActor* Actor);
	UFUNCTION(BlueprintPure, Category = "Duel", meta = (WorldContext = "WorldContext")) static UDLDuelComponent* GetLocal(const UObject* WorldContext);

	// ---------------- Client ----------------
	UFUNCTION(BlueprintCallable, Category = "Duel") void RequestDuel(APlayerState* Target) { Server_RequestDuel(Target); }
	UFUNCTION(BlueprintCallable, Category = "Duel") void RespondToDuel(APlayerState* From, bool bAccept) { Server_RespondDuel(From, bAccept); }
	/** "/yield" or the Forfeit button. */
	UFUNCTION(BlueprintCallable, Category = "Duel") void Forfeit() { Server_Forfeit(); }
	/** Settings > Social > Auto-decline duels. */
	UFUNCTION(BlueprintCallable, Category = "Duel") void SetAutoDecline(bool bOn) { Server_SetAutoDecline(bOn); }
	/**
	 * Context menu pre-check (client side, the server checks again): greys out "Duel" with a reason.
	 * Checks: self, alive, in combat, already duelling, distance, blocked tags.
	 */
	UFUNCTION(BlueprintCallable, Category = "Duel") bool CanRequestDuel(APlayerState* Target, FText& OutReason) const;
	/** Chat commands: "/duel Name", "/yield". Returns true if handled. */
	UFUNCTION(BlueprintCallable, Category = "Duel") bool HandleChatCommand(const FString& Line);

	UFUNCTION(BlueprintPure, Category = "Duel") ADLDuelArena* GetCurrentArena() const { return CurrentArena.Get(); }
	UFUNCTION(BlueprintPure, Category = "Duel") bool GetAutoDecline() const { return bAutoDecline; }
	UFUNCTION(BlueprintPure, Category = "Duel") static FText DescribeRequestResult(EDLDuelRequestResult Result);

	// ---------------- Events (owning client) ----------------
	UPROPERTY(BlueprintAssignable, Category = "Duel") FDLOnDuelRequested OnDuelRequested;
	UPROPERTY(BlueprintAssignable, Category = "Duel") FDLOnDuelRequestResult OnDuelRequestResult;
	UPROPERTY(BlueprintAssignable, Category = "Duel") FDLOnDuelStarted OnDuelStarted;
	UPROPERTY(BlueprintAssignable, Category = "Duel") FDLOnDuelEnded OnDuelEnded;
	/** Fires every 0.25 s while outside the ring (show "Return to the circle: 2.3 s"). 0 = back inside. */
	UPROPERTY(BlueprintAssignable, Category = "Duel") FDLOnDuelOutOfBounds OnOutOfBounds;

	// ---------------- Server -> client (called by UDLDuelSubsystem) ----------------
	UFUNCTION(Client, Reliable) void Client_DuelRequested(APlayerState* From, float ExpiresIn);
	UFUNCTION(Client, Reliable) void Client_RequestResult(APlayerState* Target, EDLDuelRequestResult Result);
	UFUNCTION(Client, Reliable) void Client_DuelStarted(APlayerState* Opponent, ADLDuelArena* Arena);
	UFUNCTION(Client, Reliable) void Client_DuelEnded(const FDLDuelResult& Result);
	UFUNCTION(Client, Unreliable) void Client_OutOfBounds(float SecondsToForfeit);

	bool IsAutoDecline() const { return bAutoDecline; }

protected:
	UFUNCTION(Server, Reliable) void Server_RequestDuel(APlayerState* Target);
	UFUNCTION(Server, Reliable) void Server_RespondDuel(APlayerState* From, bool bAccept);
	UFUNCTION(Server, Reliable) void Server_Forfeit();
	UFUNCTION(Server, Reliable) void Server_SetAutoDecline(bool bOn);

private:
	APlayerState* GetPlayerState() const;
	TWeakObjectPtr<ADLDuelArena> CurrentArena;
	bool bAutoDecline = false;
};
