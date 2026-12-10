// DeathlessLands (g7 R5) - town defence placement ghost and paid building repair, all in C++ (breaches README step 7).
// On the PlayerController (DLHosts). Local player only, except the repair request (server RPC).
//
// Keys (polled with WasInputKeyJustPressed, like the Royal UI, so no input assets are needed):
//   T            not placing: repair the ruined town building you stand next to, else start placing the first
//                defence (DEF_* stack) in your bag. Placing: place it.
//   Enter / LMB  place (LMB also swings your weapon: use T or Enter in a fight)
//   X / RMB      cancel placing
//   Mouse wheel  turn the defence (15 degrees a step)
// Using a defence item from the bag (UDLInventoryComponent::OnConsumableNeedsUI "Defense") also starts placing it.
// The ghost is green where UDLWorldEventsPlayerComponent::CanPlaceAt says Ok and red otherwise; the server re-checks
// everything in RequestPlaceDefense. The prompt and the last result are drawn by DrawHUD (ADLHUD calls it).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "Breach/DLWorldEventsPlayerComponent.h"
#include "DLDefensePlacementComponent.generated.h"

class AHUD;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UDLInventoryComponent;
class UDLRaidTargetComponent;

/** Local-only preview of the defence being placed (engine cylinder, tinted green / red). */
UCLASS(NotBlueprintable, Transient)
class DEATHLESSLANDS_API ADLDefenseGhost : public AActor
{
	GENERATED_BODY()
public:
	ADLDefenseGhost();
	void SetValid(bool bValid);

	UPROPERTY(VisibleAnywhere, Category = "Ghost") TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(VisibleAnywhere, Category = "Ghost") TObjectPtr<UStaticMeshComponent> Arrow;

private:
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> MID;
	int32 LastValid = -1;
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLDefensePlacementComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLDefensePlacementComponent();

	/** Start placing StackId (DEF_<Name>_Q<n>) of crafter level StackLevel. Local player. */
	UFUNCTION(BlueprintCallable, Category = "Town Defense") void BeginPlacement(FName StackId, int32 StackLevel);
	UFUNCTION(BlueprintCallable, Category = "Town Defense") void CancelPlacement();
	UFUNCTION(BlueprintPure, Category = "Town Defense") bool IsPlacing() const { return !PlacingStack.IsNone(); }

	/** Repair the nearest ruined building within RepairReach of your hero (server finds it; materials are checked there). */
	UFUNCTION(BlueprintCallable, Category = "Town Defense") void RequestRepairNearest();

	/** Canvas prompt (placing help / repair hint / last result). Called by ADLHUD::DrawHUD. */
	void DrawHUD(AHUD* HUD, float UIScale);

	UPROPERTY(EditAnywhere, Category = "Keys") FKey PlaceKey = EKeys::Comma;   // R6: T is the emote (g5)
	UPROPERTY(EditAnywhere, Category = "Keys") FKey CancelKey = EKeys::X;
	UPROPERTY(EditAnywhere, Category = "Town Defense", meta = (Units = "cm")) float RepairReach = 1500.f;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION(Server, Reliable) void ServerRepairNearest();

private:
	APlayerController* GetPC() const;
	UDLWorldEventsPlayerComponent* GetWorldEventsPC() const;
	UDLInventoryComponent* GetInventory() const;
	UDLRaidTargetComponent* FindRuinedBuildingNear(const APawn* Pawn) const;
	bool FindFirstDefenseStack(FName& OutStack, int32& OutLevel) const;
	void TryBindInventory();
	void UpdateGhost();
	void Confirm();
	void SetMessage(const FText& Text, bool bGood);

	UFUNCTION() void HandleConsumableNeedsUI(FName Effect, const FGuid& EntryId);
	UFUNCTION() void HandlePlaceResult(FName StackId, EDLPlaceResult Result);

	FName PlacingStack;
	int32 PlacingLevel = 0;
	float YawOffset = 0.f;
	FVector GhostLocation = FVector::ZeroVector;
	float GhostYaw = 0.f;
	EDLPlaceResult GhostResult = EDLPlaceResult::Blocked;
	TWeakObjectPtr<ADLDefenseGhost> Ghost;
	TWeakObjectPtr<UDLInventoryComponent> BoundInventory;
	bool bBoundPlaceResult = false;
	FText Message;
	bool bMessageGood = true;
	double MessageUntil = 0.0;
	double NextRepairScan = 0.0;
	FText RepairHint;
};
