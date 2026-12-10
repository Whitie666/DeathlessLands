#include "Inventory/DLTradeComponent.h"
#include "Inventory/DLInventoryComponent.h"
#include "Inventory/DLInventoryRules.h"
#include "Inventory/DLInventorySettings.h"

#include "Online/DLPartyComponent.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "Social/DLDuelSubsystem.h"

#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLTrade, Log, All);

#define LOCTEXT_NAMESPACE "DLTrade"

namespace DLTradePrivate
{
	static float TradeNow(const UObject* Ctx)
	{
		const UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
		const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
		return GS ? GS->GetServerWorldTimeSeconds() : (W ? W->GetTimeSeconds() : 0.f);
	}

	static bool TradeHeroAlive(const APlayerState* PS)
	{
		const APawn* P = PS ? PS->GetPawn() : nullptr;
		if (!P) return false;
		const UDLDeathComponent* D = UDLDeathComponent::FindFor(P);
		return !D || D->IsAliveState();
	}

	static bool TradeIsLockedState(EDLTradeState S) { return S == EDLTradeState::Locked || S == EDLTradeState::Confirmed; }
}

using namespace DLTradePrivate;

UDLTradeComponent::UDLTradeComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

UDLTradeComponent* UDLTradeComponent::FindFor(const AActor* Actor)
{
	if (!Actor) return nullptr;
	if (UDLTradeComponent* C = Actor->FindComponentByClass<UDLTradeComponent>()) return C;
	const APlayerState* PS = Cast<APlayerState>(Actor);
	if (!PS)
	{
		if (const APawn* P = Cast<APawn>(Actor)) PS = P->GetPlayerState();
		else if (const AController* C = Cast<AController>(Actor)) PS = C->PlayerState;
	}
	return PS ? PS->FindComponentByClass<UDLTradeComponent>() : nullptr;
}

void UDLTradeComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLTradeComponent, View, COND_OwnerOnly);
}

APlayerState* UDLTradeComponent::GetPS() const { return Cast<APlayerState>(GetOwner()); }
UDLInventoryComponent* UDLTradeComponent::GetInv() const { return UDLInventoryComponent::FindFor(GetOwner()); }

void UDLTradeComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (GetOwner() && GetOwner()->HasAuthority()) EndTrade(EDLTradeEndReason::Disconnected);
	Super::EndPlay(Reason);
}

bool UDLTradeComponent::CanConfirmNow() const
{
	return View.bActive && TradeIsLockedState(View.Mine.State) && TradeIsLockedState(View.Theirs.State) && TradeNow(this) >= View.ConfirmAllowedServerTime;
}

bool UDLTradeComponent::IsAllowedPair(const APlayerState* A, const APlayerState* B, FText* OutWhy) const
{
	auto Fail = [OutWhy](const FText& T) { if (OutWhy) *OutWhy = T; return false; };
	if (!A || !B || A == B) return Fail(LOCTEXT("Self", "Can't trade with that"));
	if (!TradeHeroAlive(A) || !TradeHeroAlive(B)) return Fail(LOCTEXT("Dead", "Not while downed"));
	// Social pack: State.Dueling blocks trading (and ends an open trade through the watchdog).
	if (UDLDuelSubsystem::IsDueling(A) || UDLDuelSubsystem::IsDueling(B)) return Fail(LOCTEXT("Dueling", "Not during a duel"));
	const UDLInventorySettings* S = UDLInventorySettings::Get();
	if (S->bTradeBlockedInCombat)
	{
		const UDLInventoryComponent* IA = A->FindComponentByClass<UDLInventoryComponent>();
		const UDLInventoryComponent* IB = B->FindComponentByClass<UDLInventoryComponent>();
		if ((IA && IA->IsInCombat()) || (IB && IB->IsInCombat())) return Fail(LOCTEXT("Combat", "Not in combat"));
	}
	const UDLPartyComponent* Parties = UDLPartyComponent::Get(this);
	const bool bAllies = Parties && Parties->AreAllies(A, B);
	if (!bAllies)
	{
		const APawn* PA = A->GetPawn();
		const APawn* PB = B->GetPawn();
		if (!PA || !PB || FVector::DistSquared(PA->GetActorLocation(), PB->GetActorLocation()) > FMath::Square(S->TradeRangeStrangers))
		{
			return Fail(LOCTEXT("Far", "Too far away (party and alliance members can trade from anywhere)"));
		}
	}
	return true;
}

FText UDLTradeComponent::GetRequestBlockReason(const APlayerState* Target) const
{
	FText Why;
	if (View.bActive) return LOCTEXT("Busy", "You are already trading");
	return IsAllowedPair(GetPS(), Target, &Why) ? FText::GetEmpty() : Why;
}

// ================================================================================================ request / respond

void UDLTradeComponent::Server_RequestTrade_Implementation(APlayerState* Target)
{
	UDLTradeComponent* Other = Target ? Target->FindComponentByClass<UDLTradeComponent>() : nullptr;
	FText Why;
	if (!Other || Partner.IsValid() || Other->Partner.IsValid() || Other->PendingFrom.IsValid() || !IsAllowedPair(GetPS(), Target, &Why))
	{
		if (UDLInventoryComponent* Inv = GetInv()) Inv->Notify(EDLInvResult::Invalid, Why.IsEmpty() ? LOCTEXT("Busy2", "They are busy") : Why);
		return;
	}
	Partner = Other;              // waiting for their answer (View stays inactive)
	Other->PendingFrom = this;
	Other->ClientTradeRequested(GetPS()->GetPlayerName(), GetPS());
	TWeakObjectPtr<UDLTradeComponent> WeakThis(this);
	GetWorld()->GetTimerManager().SetTimer(RequestTimer, FTimerDelegate::CreateWeakLambda(this, [WeakThis]()
	{
		if (WeakThis.IsValid() && !WeakThis->View.bActive) WeakThis->EndTrade(EDLTradeEndReason::TimedOut);
	}), UDLInventorySettings::Get()->TradeRequestTimeout, false);
}

void UDLTradeComponent::Server_RespondToRequest_Implementation(bool bAccept)
{
	UDLTradeComponent* From = PendingFrom.Get();
	PendingFrom.Reset();
	if (!From || From->Partner.Get() != this || From->View.bActive) return;
	if (!bAccept) { From->EndTrade(EDLTradeEndReason::Declined); return; }
	FText Why;
	if (!IsAllowedPair(GetPS(), From->GetPS(), &Why))
	{
		From->EndTrade(EDLTradeEndReason::Invalid);
		if (UDLInventoryComponent* Inv = GetInv()) Inv->Notify(EDLInvResult::Invalid, Why);
		return;
	}
	From->OpenWith(this);
}

void UDLTradeComponent::OpenWith(UDLTradeComponent* Other)
{
	GetWorld()->GetTimerManager().ClearTimer(RequestTimer);
	Partner = Other;
	Other->Partner = this;
	for (UDLTradeComponent* C : { this, Other })
	{
		C->Offer = FDLTradeOffer();
		C->Offer.State = EDLTradeState::Open;
		C->ConfirmAllowedAt = TradeNow(this) + UDLInventorySettings::Get()->TradeConfirmDelay;
		C->Revision = 0;
		C->View = FDLTradeView();
		C->View.bActive = true;
		C->GetWorld()->GetTimerManager().SetTimer(C->WatchTimer, C, &UDLTradeComponent::Watchdog, 0.5f, true);
	}
	PushViews();
}

void UDLTradeComponent::ClientTradeRequested_Implementation(const FString& FromName, APlayerState* From) { OnTradeRequested.Broadcast(FromName, From); }
void UDLTradeComponent::ClientTradeEnded_Implementation(EDLTradeEndReason Reason) { OnTradeEnded.Broadcast(Reason); }
void UDLTradeComponent::OnRep_View() { OnTradeUpdated.Broadcast(View); }

// ================================================================================================ offer edits

void UDLTradeComponent::Server_OfferItem_Implementation(FGuid EntryId, int32 Count)
{
	UDLTradeComponent* Other = Partner.Get();
	UDLInventoryComponent* Inv = GetInv();
	if (!View.bActive || !Other || !Inv) return;

	const int32 Existing = Offer.Lines.IndexOfByPredicate([&](const FDLTradeOfferLine& L) { return L.EntryId == EntryId; });
	if (Count <= 0)
	{
		if (Existing != INDEX_NONE) { Offer.Lines.RemoveAt(Existing); Inv->SetTradeLocked(EntryId, false); OfferChanged(); }
		return;
	}

	FDLInventoryEntry E;
	if (!Inv->FindEntry(EntryId, E) || E.IsEquipped()) { Inv->Notify(EDLInvResult::Invalid, LOCTEXT("Worn", "Take it off first")); return; }
	if (E.bTradeLocked && Existing == INDEX_NONE) return;
	const int32 N = E.IsStack() ? FMath::Clamp(Count, 1, E.Count) : 1;
	if (Existing == INDEX_NONE && Offer.Lines.Num() >= UDLInventorySettings::Get()->TradeMaxLines) { Inv->Notify(EDLInvResult::Invalid, LOCTEXT("Full", "The trade window is full")); return; }

	FDLTradeOfferLine Line;
	Line.EntryId = EntryId;
	Line.Count = N;
	Line.Preview = E;
	Line.Preview.Count = N;
	Line.Preview.bTradeLocked = false;
	Line.Preview.bNew = false;
	if (Existing != INDEX_NONE) Offer.Lines[Existing] = Line; else Offer.Lines.Add(Line);
	Inv->SetTradeLocked(EntryId, true);
	OfferChanged();
}

void UDLTradeComponent::Server_OfferGold_Implementation(int64 Amount)
{
	UDLInventoryComponent* Inv = GetInv();
	if (!View.bActive || !Inv) return;
	Offer.Gold = FMath::Clamp<int64>(Amount, 0, Inv->GetGoldAmount());
	OfferChanged();
}

void UDLTradeComponent::OfferChanged()
{
	UDLTradeComponent* Other = Partner.Get();
	if (!Other) return;
	// Any change unlocks both sides and restarts the safety delay (no last-second swaps).
	const float Allowed = TradeNow(this) + UDLInventorySettings::Get()->TradeConfirmDelay;
	for (UDLTradeComponent* C : { this, Other })
	{
		C->Offer.State = EDLTradeState::Open;
		C->ConfirmAllowedAt = Allowed;
		++C->Revision;
	}
	PushViews();
}

void UDLTradeComponent::Server_Lock_Implementation()
{
	if (!View.bActive || !Partner.IsValid()) return;
	Offer.State = EDLTradeState::Locked;
	// Locking starts the delay too, so Trade lights up 3 s after the second lock at the earliest.
	const float Allowed = FMath::Max(ConfirmAllowedAt, TradeNow(this) + UDLInventorySettings::Get()->TradeConfirmDelay);
	ConfirmAllowedAt = Partner->ConfirmAllowedAt = Allowed;
	PushViews();
}

void UDLTradeComponent::Server_Confirm_Implementation()
{
	UDLTradeComponent* Other = Partner.Get();
	if (!View.bActive || !Other) return;
	if (!TradeIsLockedState(Offer.State) || !TradeIsLockedState(Other->Offer.State) || TradeNow(this) < ConfirmAllowedAt) return;
	Offer.State = EDLTradeState::Confirmed;
	PushViews();
	if (Other->Offer.State == EDLTradeState::Confirmed) TryExecute();
}

void UDLTradeComponent::Server_Cancel_Implementation()
{
	if (PendingFrom.IsValid()) { Server_RespondToRequest_Implementation(false); return; }
	EndTrade(EDLTradeEndReason::Cancelled);
}

void UDLTradeComponent::PushViews()
{
	UDLTradeComponent* Other = Partner.Get();
	if (!Other) return;
	for (UDLTradeComponent* C : { this, Other })
	{
		UDLTradeComponent* O = C->Partner.Get();
		FDLTradeView V;
		V.bActive = true;
		V.PartnerName = O->GetPS() ? O->GetPS()->GetPlayerName() : FString();
		V.PartnerLevel = O->GetInv() ? O->GetInv()->GetHeroLevel() : 0;
		V.Mine = C->Offer;
		V.Theirs = O->Offer;
		V.ConfirmAllowedServerTime = C->ConfirmAllowedAt;
		V.Revision = C->Revision;
		C->View = V;
		C->OnRep_View(); // listen server host
	}
}

// ================================================================================================ watchdog / end

EDLTradeEndReason UDLTradeComponent::CheckPairStillValid() const
{
	const UDLTradeComponent* Other = Partner.Get();
	if (!Other || !Other->GetPS()) return EDLTradeEndReason::Disconnected;
	if (!TradeHeroAlive(GetPS()) || !TradeHeroAlive(Other->GetPS())) return EDLTradeEndReason::Died;
	FText Why;
	if (!IsAllowedPair(GetPS(), Other->GetPS(), &Why))
	{
		const UDLInventoryComponent* IA = GetInv();
		const UDLInventoryComponent* IB = Other->GetInv();
		if ((IA && IA->IsInCombat()) || (IB && IB->IsInCombat())) return EDLTradeEndReason::Combat;
		if (UDLDuelSubsystem::IsDueling(GetPS()) || UDLDuelSubsystem::IsDueling(Other->GetPS())) return EDLTradeEndReason::Combat; // a duel counts as a fight
		return EDLTradeEndReason::TooFar;
	}
	return EDLTradeEndReason::Completed; // "still fine"
}

void UDLTradeComponent::Watchdog()
{
	if (!View.bActive) { GetWorld()->GetTimerManager().ClearTimer(WatchTimer); return; }
	const EDLTradeEndReason R = CheckPairStillValid();
	if (R != EDLTradeEndReason::Completed) EndTrade(R);
}

void UDLTradeComponent::ResetLocal(EDLTradeEndReason Reason, bool bNotifyClient)
{
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(WatchTimer);
		W->GetTimerManager().ClearTimer(RequestTimer);
	}
	if (UDLInventoryComponent* Inv = GetInv())
	{
		for (const FDLTradeOfferLine& L : Offer.Lines) Inv->SetTradeLocked(L.EntryId, false);
	}
	Offer = FDLTradeOffer();
	Partner.Reset();
	View = FDLTradeView();
	OnRep_View();
	if (bNotifyClient) ClientTradeEnded(Reason);
}

void UDLTradeComponent::EndTrade(EDLTradeEndReason Reason)
{
	UDLTradeComponent* Other = Partner.Get();
	if (Other && Other->Partner.Get() == this) Other->ResetLocal(Reason, true);
	if (Other && Other->PendingFrom.Get() == this) Other->PendingFrom.Reset();
	if (Partner.IsValid() || View.bActive) ResetLocal(Reason, true);
}

// ================================================================================================ the swap

bool UDLTradeComponent::ValidateOffer(FText& OutWhy) const
{
	const UDLInventoryComponent* Inv = GetInv();
	if (!Inv) { OutWhy = LOCTEXT("NoInv", "No bags"); return false; }
	if (Inv->GetGoldAmount() < Offer.Gold) { OutWhy = LOCTEXT("NoGold", "Not enough gold any more"); return false; }
	for (const FDLTradeOfferLine& L : Offer.Lines)
	{
		FDLInventoryEntry E;
		if (!Inv->FindEntry(L.EntryId, E) || E.IsEquipped()) { OutWhy = LOCTEXT("Gone", "An offered item is gone"); return false; }
		if (E.IsStack() && E.Count < L.Count) { OutWhy = LOCTEXT("Short", "An offered stack is smaller now"); return false; }
		if (E.IsStack() ? (E.StackId != L.Preview.StackId) : (E.Kind != L.Preview.Kind)) { OutWhy = LOCTEXT("Changed", "An offered item changed"); return false; }
		if (E.Kind == EDLEntryKind::Gear && (E.Item.EnchantLevel != L.Preview.Item.EnchantLevel || E.Item.Rarity != L.Preview.Item.Rarity || E.Item.Gems.Num() != L.Preview.Item.Gems.Num()))
		{
			OutWhy = LOCTEXT("Changed2", "An offered item changed"); return false; // e.g. enchanted after it was offered
		}
	}
	return true;
}

void UDLTradeComponent::TryExecute()
{
	UDLTradeComponent* Other = Partner.Get();
	UDLInventoryComponent* InvA = GetInv();
	UDLInventoryComponent* InvB = Other ? Other->GetInv() : nullptr;
	if (!Other || !InvA || !InvB) { EndTrade(EDLTradeEndReason::Invalid); return; }

	FText Why;
	if (CheckPairStillValid() != EDLTradeEndReason::Completed) { EndTrade(CheckPairStillValid()); return; }
	if (!ValidateOffer(Why) || !Other->ValidateOffer(Why))
	{
		InvA->Notify(EDLInvResult::Invalid, Why);
		InvB->Notify(EDLInvResult::Invalid, Why);
		OfferChanged(); // back to editing, both unlocked
		return;
	}

	// Space check both ways before anything moves.
	auto Incoming = [](const FDLTradeOffer& O) { TArray<FDLInventoryEntry> Out; for (const FDLTradeOfferLine& L : O.Lines) Out.Add(L.Preview); return Out; };
	auto Outgoing = [](const FDLTradeOffer& O, const UDLInventoryComponent* Inv)
	{
		TArray<FGuid> Out;
		for (const FDLTradeOfferLine& L : O.Lines)
		{
			FDLInventoryEntry E;
			if (Inv->FindEntry(L.EntryId, E) && (!E.IsStack() || E.Count == L.Count)) Out.Add(L.EntryId);
		}
		return Out;
	};
	if (!InvA->CanFit(Incoming(Other->Offer), Outgoing(Offer, InvA)) || !InvB->CanFit(Incoming(Offer), Outgoing(Other->Offer, InvB)))
	{
		const FText NoSpace = LOCTEXT("NoSpace", "Not enough bag space for this trade");
		InvA->Notify(EDLInvResult::BagFull, NoSpace);
		InvB->Notify(EDLInvResult::BagFull, NoSpace);
		OfferChanged();
		return;
	}

	// Pull everything out of both bags first, then hand it over.
	auto PullAll = [](const FDLTradeOffer& O, UDLInventoryComponent* Inv)
	{
		TArray<FDLInventoryEntry> Out;
		for (const FDLTradeOfferLine& L : O.Lines)
		{
			FDLInventoryEntry Removed;
			if (Inv->RemoveEntry(L.EntryId, L.Count, &Removed, /*bIgnoreTradeLock*/ true)) Out.Add(Removed);
		}
		return Out;
	};
	const TArray<FDLInventoryEntry> FromA = PullAll(Offer, InvA);
	const TArray<FDLInventoryEntry> FromB = PullAll(Other->Offer, InvB);
	// A partial stack offer leaves the rest of the stack in the giver's bag: unlock it. Fully moved entries are gone
	// (SetTradeLocked does nothing for unknown ids).
	for (const FDLTradeOfferLine& L : Offer.Lines) InvA->SetTradeLocked(L.EntryId, false);
	for (const FDLTradeOfferLine& L : Other->Offer.Lines) InvB->SetTradeLocked(L.EntryId, false);
	const int64 GoldA = Offer.Gold, GoldB = Other->Offer.Gold;
	InvA->SpendGold(GoldA);
	InvB->SpendGold(GoldB);
	for (const FDLInventoryEntry& E : FromA) InvB->AddOrDrop(E);   // AddOrDrop can't really drop here (space was checked) but never loses an item
	for (const FDLInventoryEntry& E : FromB) InvA->AddOrDrop(E);
	InvB->AddGold(GoldA, TEXT("Trade"));
	InvA->AddGold(GoldB, TEXT("Trade"));

	auto Describe = [](const TArray<FDLInventoryEntry>& Es, int64 G)
	{
		FString S;
		for (const FDLInventoryEntry& E : Es) S += FString::Printf(TEXT("[%s x%d %s] "), *UDLInventoryRules::GetEntryDisplayName(E).ToString(), E.IsStack() ? E.Count : 1, *E.EntryId.ToString(EGuidFormats::Short));
		return S + FString::Printf(TEXT("+%lld gold"), G);
	};
	UE_LOG(LogDLTrade, Log, TEXT("TRADE %s gave %s | %s gave %s"), *GetPS()->GetPlayerName(), *Describe(FromA, GoldA), *Other->GetPS()->GetPlayerName(), *Describe(FromB, GoldB));

	// The items are gone and partial remainders were unlocked above; just close both windows.
	Offer.Lines.Reset();
	Other->Offer.Lines.Reset();
	EndTrade(EDLTradeEndReason::Completed);
}

#undef LOCTEXT_NAMESPACE
