// DeathlessLands - player-to-player trade window. Add to the PlayerState next to UDLInventoryComponent.
// Loot doc: everything is tradable, nothing bound, no auction house; gold is the one currency.
//
// Flow (all server-checked):
//   A: RequestTrade(B)  ->  B sees a prompt (30 s)  ->  B: RespondToRequest(true)  ->  window opens on both.
//   Both drag items / stacks (any part of a stack) and type gold. Offered items are locked in the bag.
//   Lock: "I'm happy with this". Any change by either side unlocks BOTH and restarts a 3 s safety timer.
//   When both are locked and the timer has run out, Trade becomes active. Both press Trade -> one atomic swap.
// Anti-scam: the swap re-checks every item, count and the gold, and both bags' space, right before it happens;
// nothing moves unless everything fits. Party and alliance members can trade from anywhere on the server
// (Whitie: trading works across the alliance); strangers need to stand within 10 m. Closes on death, combat
// (setting), distance, logout. Every completed trade is written to the log (LogDLTrade) for disputes.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Inventory/DLInventoryTypes.h"
#include "DLTradeComponent.generated.h"

class APlayerState;
class UDLInventoryComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnTradeRequested, const FString&, FromName, APlayerState*, From);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnTradeUpdated, const FDLTradeView&, View);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnTradeEnded, EDLTradeEndReason, Reason);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLTradeComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UDLTradeComponent();
	UFUNCTION(BlueprintPure, Category = "Trade") static UDLTradeComponent* FindFor(const AActor* Actor);

	// ---- client requests
	/** Player menu "Trade" (or drag an item onto a player). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Trade") void Server_RequestTrade(APlayerState* Target);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Trade") void Server_RespondToRequest(bool bAccept);
	/** Count 0 = take it back out of the offer. Stacks may offer part of the stack. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Trade") void Server_OfferItem(FGuid EntryId, int32 Count);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Trade") void Server_OfferGold(int64 Amount);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Trade") void Server_Lock();
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Trade") void Server_Confirm();
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Trade") void Server_Cancel();

	// ---- queries (owning client)
	UFUNCTION(BlueprintPure, Category = "Trade") const FDLTradeView& GetView() const { return View; }
	UFUNCTION(BlueprintPure, Category = "Trade") bool IsTrading() const { return View.bActive; }
	/** True when both sides are locked and the safety delay has passed. */
	UFUNCTION(BlueprintPure, Category = "Trade") bool CanConfirmNow() const;
	/** Client-side pre-check for the menu: greyed "Trade" + reason. Server checks again. */
	UFUNCTION(BlueprintPure, Category = "Trade") FText GetRequestBlockReason(const APlayerState* Target) const;

	UPROPERTY(BlueprintAssignable, Category = "Trade") FDLOnTradeRequested OnTradeRequested;
	UPROPERTY(BlueprintAssignable, Category = "Trade") FDLOnTradeUpdated OnTradeUpdated;
	UPROPERTY(BlueprintAssignable, Category = "Trade") FDLOnTradeEnded OnTradeEnded;

	/** Server: end any trade (death, logout, permadeath grave). */
	void EndTrade(EDLTradeEndReason Reason);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION(Client, Reliable) void ClientTradeRequested(const FString& FromName, APlayerState* From);
	UFUNCTION(Client, Reliable) void ClientTradeEnded(EDLTradeEndReason Reason);
	UFUNCTION() void OnRep_View();

private:
	APlayerState* GetPS() const;
	UDLInventoryComponent* GetInv() const;
	EDLTradeEndReason CheckPairStillValid() const;
	bool IsAllowedPair(const APlayerState* A, const APlayerState* B, FText* OutWhy) const;
	void OpenWith(UDLTradeComponent* Other);
	void OfferChanged();
	void PushViews();
	void Watchdog();
	void TryExecute();
	bool ValidateOffer(FText& OutWhy) const;
	void ResetLocal(EDLTradeEndReason Reason, bool bNotifyClient);

	UPROPERTY(ReplicatedUsing = OnRep_View) FDLTradeView View;   // owner only

	// server
	TWeakObjectPtr<UDLTradeComponent> Partner;
	TWeakObjectPtr<UDLTradeComponent> PendingFrom;   // someone asked us
	FDLTradeOffer Offer;                             // what I give
	float ConfirmAllowedAt = 0.f;
	int32 Revision = 0;
	FTimerHandle RequestTimer;
	FTimerHandle WatchTimer;
};
