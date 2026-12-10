// DeathlessLands - put on a vendor NPC (BP_Vendor_*), set VendorId to a DT_Vendors row.
// Stock and random gear are shared by everyone on the server and restock every RestockHours (real time, 4 h = one
// in-game day). Buying, selling, buyback and "Sell junk" are requests on the player's UDLInventoryComponent
// (Server_VendorBuy, Server_VendorSell ...), which check range, gold and bag space. Every vendor buys everything.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Inventory/DLInventoryTypes.h"
#include "DLVendorComponent.generated.h"

USTRUCT(BlueprintType)
struct FDLVendorStockState
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName StockRow;
	UPROPERTY(BlueprintReadOnly) int32 Left = -1;   // -1 = unlimited
};

USTRUCT(BlueprintType)
struct FDLVendorGearOffer
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FDLItemInstance Item;
	UPROPERTY(BlueprintReadOnly) int64 Price = 0;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnVendorStockChanged);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLVendorComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UDLVendorComponent();

	/** DT_Vendors row. Replicated (initial only) so vendors added at runtime by DLTownAutoSetup price the same on clients. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Replicated, Category = "Vendor") FName VendorId;
	/** Item level of the vendor's random gear (0 = the region level of the town from DT_RegionLoot is not known here: set it per NPC). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Vendor") int32 GearItemLevel = 5;

	UFUNCTION(BlueprintPure, Category = "Vendor") FText GetVendorName() const;
	UFUNCTION(BlueprintPure, Category = "Vendor") const TArray<FDLVendorStockState>& GetStock() const { return Stock; }
	UFUNCTION(BlueprintPure, Category = "Vendor") const TArray<FDLVendorGearOffer>& GetGearOffers() const { return Gear; }
	UFUNCTION(BlueprintPure, Category = "Vendor") int64 GetBuyPrice(FName StockRow, int32 HeroLevel) const;
	UFUNCTION(BlueprintPure, Category = "Vendor") bool BuysItems() const;
	/** g7 R5: raid-victory morale discount of the town this vendor stands in (0..0.9; 0 = none). */
	UFUNCTION(BlueprintPure, Category = "Vendor") float GetMoraleDiscount() const;
	/** g7 R5: price of random gear offer Index with the morale discount (what the server charges); 0 if invalid. */
	UFUNCTION(BlueprintPure, Category = "Vendor") int64 GetGearPrice(int32 Index) const;
	/** Seconds until the next restock (clients too). */
	UFUNCTION(BlueprintPure, Category = "Vendor") float GetSecondsToRestock() const;

	const FDLVendorStockRow* FindStock(FName StockRow) const;
	bool HasStock(FName StockRow, int32 Count) const;

	// ---- server (called by UDLInventoryComponent)
	void ConsumeStock(FName StockRow, int32 Count);
	bool PeekGear(int32 Index, FDLItemInstance& OutItem, int64& OutPrice) const;
	bool TakeGear(int32 Index, FDLItemInstance& OutItem);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Vendor") void Restock();

	UPROPERTY(BlueprintAssignable, Category = "Vendor") FDLOnVendorStockChanged OnStockChanged;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	UFUNCTION() void OnRep_Stock();

	UPROPERTY(ReplicatedUsing = OnRep_Stock) TArray<FDLVendorStockState> Stock;
	UPROPERTY(ReplicatedUsing = OnRep_Stock) TArray<FDLVendorGearOffer> Gear;
	/** UTC unix seconds of the next restock (real time, keeps counting while the server is off). */
	UPROPERTY(Replicated) int64 NextRestockUtc = 0;

	FTimerHandle RestockTimer;
};
