// Per-player entry point for world events. Add to your PlayerController (BP or C++).
//  - RequestInteract: portal / exit / chest (your interact key calls it on the client)
//  - RequestPlaceDefense: place a town defence from the bag (max 3 each, a 4th removes the oldest)
//  - RequestRepair: repair a ruined town building with materials
// Inventory: the defaults use the crafting pack's IDLCraftingInventory (found on the pawn, its PlayerState or
// the controller). Defence items are the crafting pack's stacks DEF_<Name>_Q<0-3> with Level = crafter level.
// No inventory found = the item check is skipped with a warning, so you can test placement before the bags exist.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Breach/DLBreachTypes.h"
#include "DLWorldEventsPlayerComponent.generated.h"

class ADLTownDefense;
class UDLRaidTargetComponent;
class IDLCraftingInventory;

UENUM(BlueprintType)
enum class EDLPlaceResult : uint8
{
	Ok,
	NoItem,
	TooFar,
	NotAllowedHere,   // outside a town's defence radius and away from any march route
	Blocked,          // overlaps something / too close to another defence / no ground
	InsideBreach,
	UnknownDefense
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLPlaceResultEvent, FName, StackId, EDLPlaceResult, Result);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent), Blueprintable)
class DEATHLESSLANDS_API UDLWorldEventsPlayerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLWorldEventsPlayerComponent();

	// ---- Client calls ---------------------------------------------------------------------------

	UFUNCTION(BlueprintCallable, Category = "World Events") void RequestInteract(AActor* Target);
	/** Owning client: interact with the nearest usable portal / exit / chest in its range (the hero's interact key).
	 *  False = nothing usable in range. The server re-checks range and that the pawn is alive. */
	UFUNCTION(BlueprintCallable, Category = "World Events") bool TryInteractNearest();
	/** The nearest usable portal / exit / chest in range of the pawn, or null (any machine; HUD prompt). */
	UFUNCTION(BlueprintPure, Category = "World Events") AActor* FindNearestInteractable() const;
	/** StackId = DEF_ArrowTurret_Q2 (crafting pack), StackLevel = that stack's crafter level. */
	UFUNCTION(BlueprintCallable, Category = "World Events") void RequestPlaceDefense(FName StackId, int32 StackLevel, FVector Location, float Yaw);
	UFUNCTION(BlueprintCallable, Category = "World Events") void RequestRepair(UDLRaidTargetComponent* Building);

	/** Client-side ghost check (same rules as the server, minus the inventory). Green / red preview. */
	UFUNCTION(BlueprintPure, Category = "World Events") EDLPlaceResult CanPlaceAt(FName StackId, const FVector& Location) const;

	/** DEF_ArrowTurret_Q2 -> DEF_ArrowTurret + 2. False if it is not a defence stack id. */
	UFUNCTION(BlueprintPure, Category = "World Events") static bool ParseDefenseStack(FName StackId, FName& OutDefenseRow, int32& OutQuality);

	UPROPERTY(BlueprintAssignable) FDLPlaceResultEvent OnPlaceResult;

	// ---- Inventory hooks (server). Override in a BP child if your bags are not IDLCraftingInventory. -----

	/** Remove one defence stack item. Default: IDLCraftingInventory::RemoveStack(StackId, 1, StackLevel). */
	UFUNCTION(BlueprintNativeEvent, Category = "World Events|Inventory")
	bool ConsumeDefenseItem(FName StackId, int32 StackLevel);
	/** Check and remove the building's RepairCost materials ("Mat_IronScrap:20;Mat_Timber:10"). */
	UFUNCTION(BlueprintNativeEvent, Category = "World Events|Inventory")
	bool ConsumeRepairMaterials(const FString& RepairCost);

	// ---- Server ------------------------------------------------------------------------------------

	APawn* GetPawn() const;
	void ForgetDefense(ADLTownDefense* Defense);
	EDLPlaceResult ValidatePlacement(FName StackId, const FVector& Location, FVector& OutGround) const;
	IDLCraftingInventory* FindInventory() const;

protected:
	UFUNCTION(Server, Reliable) void ServerInteract(AActor* Target);
	UFUNCTION(Server, Reliable) void ServerPlaceDefense(FName StackId, int32 StackLevel, FVector_NetQuantize Location, float Yaw);
	UFUNCTION(Server, Reliable) void ServerRepair(UDLRaidTargetComponent* Building);
	UFUNCTION(Client, Reliable) void ClientPlaceResult(FName StackId, EDLPlaceResult Result);

	/** Oldest first. Server only. */
	TArray<TWeakObjectPtr<ADLTownDefense>> Placed;
	double LastPlaceTime = -10.0;
};
