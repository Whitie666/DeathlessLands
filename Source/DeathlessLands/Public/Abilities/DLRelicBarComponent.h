// DeathlessLands - Relic bar: 8 keybindable slots (default Shift+1..8, InputID 101..108) for relic spell items
// (pool of 50, DT_RelicSpells, dropped by raid / static dungeon / S-SS Breach bosses). Add to the PlayerState next
// to UDLSkillComponent. Drag in/out of the inventory: the inventory widget calls Server_Equip / Server_Unequip.
//
//  - Relics are ITEMS: the cooldown left is stored on the item (FDLRelicSlot.CooldownLeft) when it leaves the bar,
//    so swapping a relic out and back in can't reset its cooldown.
//  - Swaps only out of combat (State.InCombat), one copy of the same relic spell per bar.
//  - No cards on relics (tuning bCardsAllowed = false); gear "GrantedSpellLevel" still scales them.
//  - There is no generic inventory component yet: the bar keeps its own copy of the relic item (id + skill) and the
//    inventory removes/adds the item when OnRelicEquipped / OnRelicUnequipped fire.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DLRelicBarComponent.generated.h"

class UDLSkillComponent;

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLRelicSlot
{
	GENERATED_BODY()
	/** DT_RelicSpells / DT_SkillTuning row, e.g. Relic_StarfallCrown. None = empty slot. */
	UPROPERTY(BlueprintReadOnly, SaveGame) FName Skill;
	UPROPERTY(BlueprintReadOnly, SaveGame) FGuid ItemId;
	/** Seconds of cooldown left while the relic sits in the inventory (counts down only while equipped). */
	UPROPERTY(BlueprintReadOnly, SaveGame) float CooldownLeft = 0.f;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnRelicBarChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FDLOnRelicMoved, int32, SlotIndex, const FDLRelicSlot&, Relic, bool, bEquipped);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLRelicBarComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLRelicBarComponent();
	static constexpr int32 NumSlots = 8;

	UFUNCTION(BlueprintPure, Category = "Relics") static UDLRelicBarComponent* FindFor(const AActor* Actor);

	/** Drag a relic item from the inventory onto slot 0..7 (replaces what is there; the old one goes back to the inventory). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Relics") void Server_Equip(int32 SlotIndex, FName Skill, FGuid ItemId, float CooldownLeft);
	/** Drag out of the bar. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Relics") void Server_Unequip(int32 SlotIndex);
	/** Drag one bar slot onto another. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Relics") void Server_Swap(int32 A, int32 B);

	/** Why an equip would fail right now (empty text = OK). The UI greys the slot and shows this. */
	UFUNCTION(BlueprintPure, Category = "Relics") FText GetEquipBlockReason(FName Skill, int32 SlotIndex) const;
	UFUNCTION(BlueprintPure, Category = "Relics") const TArray<FDLRelicSlot>& GetSlots() const { return Slots; }

	/** Server: permadeath (the grave takes the items) and save/load. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics") TArray<FDLRelicSlot> TakeAllForGrave();
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics") TArray<FDLRelicSlot> ExportSave() const;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics") void ImportSave(const TArray<FDLRelicSlot>& Saved);
	/** Re-grant after the skill component re-granted (respawn / possession). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Relics") void RefreshGranted();

	UPROPERTY(BlueprintAssignable) FDLOnRelicBarChanged OnRelicBarChanged;
	/** Server: the inventory removes (bEquipped) or adds back (!bEquipped) the item, with Relic.CooldownLeft stored on it. */
	UPROPERTY(BlueprintAssignable) FDLOnRelicMoved OnRelicMoved;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	bool CanSwapNow() const;
	void GrantSlot(int32 SlotIndex);
	void RevokeSlot(int32 SlotIndex, bool bNotifyInventory);
	UDLSkillComponent* GetSkills() const;
	UFUNCTION() void OnRep_Slots();

	UPROPERTY(ReplicatedUsing = OnRep_Slots) TArray<FDLRelicSlot> Slots;
};
