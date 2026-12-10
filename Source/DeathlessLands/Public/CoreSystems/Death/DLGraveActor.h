// Grave left by a permanently dead hero. Holds the surviving 80% of their inventory for the loot window.
// The first player to press Loot claims it; only they can loot it after that. Crumbles at the end of the window.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "StructUtils/InstancedStruct.h"
#include "DLGraveActor.generated.h"

class IDLGraveInventory;
class APlayerState;
class UStaticMeshComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnGraveClaimed, APlayerState*, ClaimedBy);

UCLASS(Blueprintable)
class DEATHLESSLANDS_API ADLGraveActor : public AActor
{
	GENERATED_BODY()

public:
	ADLGraveActor();

	/** Server: called once by UDLDeathComponent right after spawning. */
	/** InDeadOwner: the dead hero's PlayerState. It can never loot its own grave (nothing carries over to the next hero). */
	void InitGrave(TArray<FInstancedStruct>&& InItems, int64 InGold, const FString& InHeroName, float LootWindowSeconds, APlayerState* InDeadOwner = nullptr);

	/**
	 * Server: move as much as fits into the looter's inventory. Returns true if anything moved.
	 * The first caller claims the grave. The grave is destroyed when emptied.
	 */
	bool TryLoot(APawn* Looter, IDLGraveInventory& LooterInventory);

	UFUNCTION(BlueprintPure, Category = "Grave") FString GetHeroName() const { return HeroName; }
	UFUNCTION(BlueprintPure, Category = "Grave") int32 GetItemCount() const { return ItemCount; }
	UFUNCTION(BlueprintPure, Category = "Grave") int64 GetGold() const { return Gold; }
	UFUNCTION(BlueprintPure, Category = "Grave") APlayerState* GetClaimedBy() const { return ClaimedBy; }
	UFUNCTION(BlueprintPure, Category = "Grave") bool CanBeLootedBy(const APawn* Looter) const;
	/** Seconds until the grave crumbles (works on clients). */
	UFUNCTION(BlueprintPure, Category = "Grave") float GetSecondsLeft() const;

	/** Server and clients. Use for "X claimed the grave" feedback. */
	UPROPERTY(BlueprintAssignable, Category = "Grave") FDLOnGraveClaimed OnClaimed;

	/** BP: play crumble VFX/sound right before destruction (server + clients via multicast). */
	UFUNCTION(BlueprintImplementableEvent, Category = "Grave") void BP_OnCrumble();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION() void OnRep_ClaimedBy();
	UFUNCTION(NetMulticast, Unreliable) void MulticastCrumble();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grave") TObjectPtr<USceneComponent> Root;
	/** Set a tombstone/mound mesh in the BP child. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grave") TObjectPtr<UStaticMeshComponent> Mesh;

private:
	void Crumble();

	/** Server only: the actual items (not replicated; clients only see the count). */
	TArray<FInstancedStruct> Items;

	UPROPERTY(Replicated) FString HeroName;
	UPROPERTY(Replicated) int32 ItemCount = 0;
	UPROPERTY(Replicated) int64 Gold = 0;
	UPROPERTY(Replicated) float ExpireServerTime = 0.f;
	UPROPERTY(ReplicatedUsing = OnRep_ClaimedBy) TObjectPtr<APlayerState> ClaimedBy;
	/** The permadead hero's PlayerState (same PlayerState as their next hero): never allowed to loot. Replicated so client prompts match. */
	UPROPERTY(Replicated) TObjectPtr<APlayerState> DeadOwner;

	FTimerHandle ExpireTimer;
	bool bCrumbled = false;
};
