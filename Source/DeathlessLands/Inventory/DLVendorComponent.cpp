#include "Inventory/DLVendorComponent.h"
#include "Inventory/DLInventoryData.h"
#include "Loot/DLLootSubsystem.h"
#include "Breach/DLTown.h"   // g7 R5: raid-victory morale discount

#include "EngineUtils.h"

#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Misc/DateTime.h"

namespace DLVendorPrivate
{
	static int64 VendorUtcNow() { return FDateTime::UtcNow().ToUnixTimestamp(); }
}

UDLVendorComponent::UDLVendorComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLVendorComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLVendorComponent, Stock);
	DOREPLIFETIME(UDLVendorComponent, Gear);
	DOREPLIFETIME(UDLVendorComponent, NextRestockUtc);
	DOREPLIFETIME_CONDITION(UDLVendorComponent, VendorId, COND_InitialOnly);   // g7 R5
}

void UDLVendorComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority()) Restock();
}

void UDLVendorComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* W = GetWorld()) W->GetTimerManager().ClearTimer(RestockTimer);
	Super::EndPlay(Reason);
}

FText UDLVendorComponent::GetVendorName() const
{
	const FDLVendorRow* V = DLInvData::FindVendor(VendorId);
	return V ? V->DisplayName : FText::FromName(VendorId);
}

bool UDLVendorComponent::BuysItems() const
{
	const FDLVendorRow* V = DLInvData::FindVendor(VendorId);
	return !V || V->BuysItems;
}

const FDLVendorStockRow* UDLVendorComponent::FindStock(FName StockRow) const
{
	// Only rows this vendor actually sells.
	if (!Stock.ContainsByPredicate([StockRow](const FDLVendorStockState& S) { return S.StockRow == StockRow; })) return nullptr;
	return DLInvData::FindStock(StockRow);
}

bool UDLVendorComponent::HasStock(FName StockRow, int32 Count) const
{
	const FDLVendorStockState* S = Stock.FindByPredicate([StockRow](const FDLVendorStockState& X) { return X.StockRow == StockRow; });
	return S && (S->Left < 0 || S->Left >= Count);
}

int64 UDLVendorComponent::GetBuyPrice(FName StockRow, int32 HeroLevel) const
{
	const FDLVendorStockRow* Row = DLInvData::FindStock(StockRow);
	const FDLVendorRow* V = DLInvData::FindVendor(VendorId);
	if (!Row) return 0;
	double Mult = V ? V->PriceMult : 1.0;
	// g7 R5: a town that won its last raid has morale: its vendors are cheaper (UDLBreachSettings::MoraleVendorDiscount).
	Mult *= 1.0 - GetMoraleDiscount();
	return FMath::Max<int64>(1, (int64)((Row->PriceGold + Row->PricePerLevel * FMath::Max(1, HeroLevel)) * Mult));
}

float UDLVendorComponent::GetMoraleDiscount() const
{
	// MoraleSecondsLeft replicates, so clients show the same price the server charges.
	const AActor* VendorActor = GetOwner();
	if (!VendorActor || !GetWorld()) return 0.f;
	for (TActorIterator<ADLTown> It(GetWorld()); It; ++It)
	{
		if (It->IsInside(VendorActor->GetActorLocation())) return FMath::Clamp(It->GetVendorDiscount(), 0.f, 0.9f);
	}
	return 0.f;
}

int64 UDLVendorComponent::GetGearPrice(int32 Index) const
{
	if (!Gear.IsValidIndex(Index)) return 0;
	return FMath::Max<int64>(1, (int64)(Gear[Index].Price * (1.0 - GetMoraleDiscount())));
}

float UDLVendorComponent::GetSecondsToRestock() const
{
	return (float)FMath::Max<int64>(0, NextRestockUtc - DLVendorPrivate::VendorUtcNow());
}

void UDLVendorComponent::ConsumeStock(FName StockRow, int32 Count)
{
	FDLVendorStockState* S = Stock.FindByPredicate([StockRow](const FDLVendorStockState& X) { return X.StockRow == StockRow; });
	if (S && S->Left >= 0) { S->Left = FMath::Max(0, S->Left - Count); OnRep_Stock(); }
}

bool UDLVendorComponent::PeekGear(int32 Index, FDLItemInstance& OutItem, int64& OutPrice) const
{
	if (!Gear.IsValidIndex(Index)) return false;
	OutItem = Gear[Index].Item;
	OutPrice = GetGearPrice(Index);   // g7 R5: morale discount
	return true;
}

bool UDLVendorComponent::TakeGear(int32 Index, FDLItemInstance& OutItem)
{
	if (!Gear.IsValidIndex(Index)) return false;
	OutItem = Gear[Index].Item;
	Gear.RemoveAt(Index);
	OnRep_Stock();
	return true;
}

void UDLVendorComponent::Restock()
{
	if (!GetOwner()->HasAuthority()) return;
	const FDLVendorRow* V = DLInvData::FindVendor(VendorId);
	Stock.Reset();
	Gear.Reset();
	if (V)
	{
		TArray<FString> Rows;
		V->Stock.ParseIntoArray(Rows, TEXT("|"));
		for (const FString& R : Rows)
		{
			const FName RowName(*R.TrimStartAndEnd());
			const FDLVendorStockRow* Row = DLInvData::FindStock(RowName);
			if (!Row) continue;
			FDLVendorStockState S;
			S.StockRow = RowName;
			S.Left = Row->StockPerRestock > 0 ? Row->StockPerRestock : -1;
			Stock.Add(S);
		}
		if (UDLLootSubsystem* Loot = GetWorld()->GetSubsystem<UDLLootSubsystem>())
		{
			for (int32 i = 0; i < V->RandomGearCount; ++i)
			{
				// Vendors sell Common..Rare only (weights 60/30/10): drops and the forge stay the way to great gear.
				const float Roll = FMath::FRand();
				const EDLRarity R = Roll < 0.6f ? EDLRarity::Common : (Roll < 0.9f ? EDLRarity::Magic : EDLRarity::Rare);
				FDLVendorGearOffer O;
				O.Item = Loot->RollItem(R, GearItemLevel);
				if (!O.Item.IsValid()) continue;
				FDLInventoryEntry Tmp = FDLInventoryEntry::MakeGear(O.Item);
				O.Price = (int64)(DLInvData::GetSellPrice(Tmp, 1) * V->RandomGearPriceMult * V->PriceMult);
				Gear.Add(O);
			}
		}
	}
	const float Hours = V ? FMath::Max(0.25f, V->RestockHours) : 4.f;
	NextRestockUtc = DLVendorPrivate::VendorUtcNow() + (int64)(Hours * 3600.f);
	GetWorld()->GetTimerManager().SetTimer(RestockTimer, this, &UDLVendorComponent::Restock, Hours * 3600.f, false);
	OnRep_Stock();
}

void UDLVendorComponent::OnRep_Stock() { OnStockChanged.Broadcast(); }
