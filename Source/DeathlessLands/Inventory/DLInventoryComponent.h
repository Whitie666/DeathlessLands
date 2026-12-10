// DeathlessLands - the hero's bags and worn gear. Add to the PlayerState (next to the ASC, UDLSkillComponent,
// UDLRelicBarComponent and UDLDungeonLockoutComponent). Server-authoritative: the client only sends requests.
//
//  Bags (UI tabs): Gear 200 (weapons, armor, relics), Gems 100, Materials (unlimited stacks: materials, stones,
//  scrolls, crystals, sigils, potions, defenses), Stable 10 (mounts). Equipped = 7 armor + Main/Off hand + Mount.
//  No weight, nothing bound, everything tradable. Everything (bags + worn gear + gold) goes to the grave on permadeath.
//
//  Implements the two bridges other packs already call:
//   - IDLGraveInventory   (core-systems: permadeath grave, 20% break, first looter claims)
//   - IDLCraftingInventory (crafting: forge, enchant, sockets, defenses, Reset Scroll; breaches use it for defenses)
//
//  Equipping re-applies (server): one infinite GE with every gear stat + set bonuses (UDLGE_CardAttributes, by
//  SetByCaller name), weapon spells on Z X C V (inputs 21-24) and the full-set spell on G (25) via UDLSkillComponent,
//  support gem links (UDLSkillSupportComponent::RebuildFromEquipped), the mount (UDLMountComponent) and the
//  replicated look of every worn piece (EquipVisuals, for other players).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ActiveGameplayEffectHandle.h"
#include "GameplayTagContainer.h"
#include "CoreSystems/Death/DLGraveInventory.h"
#include "Crafting/DLCraftingInventory.h"
#include "Inventory/DLInventoryTypes.h"
#include "Abilities/DLRelicBarComponent.h"
#include "DLInventoryComponent.generated.h"

class UAbilitySystemComponent;
class ADLLootDropActor;
class UDLVendorComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnInventoryChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnInventoryEntryChanged, const FDLInventoryEntry&, Entry, bool, bRemoved);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnGoldChanged, int64, NewGold);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnEquipmentChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnInventoryResult, EDLInvResult, Result, const FText&, Message);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnItemLooted, const FDLInventoryEntry&, Entry, int32, Count);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnLootRollStarted, const FDLLootRollView&, Roll);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLOnLootRollFinished, const FDLLootRollResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnConsumableNeedsUI, FName, Effect, const FGuid&, EntryId);

USTRUCT()
struct FDLCooldownEntry
{
	GENERATED_BODY()
	UPROPERTY() FName Group;
	UPROPERTY() float ReadyServerTime = 0.f;
};

USTRUCT()
struct FDLBuybackEntry
{
	GENERATED_BODY()
	UPROPERTY() FDLInventoryEntry Entry;
	UPROPERTY() int64 Price = 0;
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLInventoryComponent : public UActorComponent, public IDLGraveInventory, public IDLCraftingInventory
{
	GENERATED_BODY()

public:
	UDLInventoryComponent();

	/** Finds the component on an actor, its PlayerState (pawn / controller) or its owner chain. */
	UFUNCTION(BlueprintPure, Category = "Inventory")
	static UDLInventoryComponent* FindFor(const AActor* Actor);

	// Base underwear (Whitie 6 Dec): every hero always wears one item in EDLEquipSlot::Underwear (DT_ItemBases row
	// Base_Underwear_Cloth, look GL_Underwear_Cloth_Base). It is never taken off, swapped, dropped, destroyed, sold, traded,
	// broken or left in a grave. Server: adds and wears it when it is missing (new hero, save from before the slot).
	bool EnsureBaseUnderwear();
	static bool IsLockedSlot(EDLEquipSlot Slot) { return Slot == EDLEquipSlot::Underwear; }
	static const FName BaseUnderwearId;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// =========================================================================================== queries (client + server)

	UFUNCTION(BlueprintPure, Category = "Inventory") const TArray<FDLInventoryEntry>& GetEntries() const { return List.Entries; }
	UFUNCTION(BlueprintPure, Category = "Inventory") TArray<FDLInventoryEntry> GetBag(EDLBag Bag) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") bool FindEntry(const FGuid& EntryId, FDLInventoryEntry& OutEntry) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") bool GetAt(FDLItemRef Ref, FDLInventoryEntry& OutEntry) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") bool GetEquipped(EDLEquipSlot Slot, FDLInventoryEntry& OutEntry) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") TArray<FDLItemInstance> GetEquippedItems() const;
	UFUNCTION(BlueprintPure, Category = "Inventory") int32 GetBagSize(EDLBag Bag) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") int32 GetUsedSlots(EDLBag Bag) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") int32 GetFreeSlots(EDLBag Bag) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") int64 GetGoldAmount() const { return Gold; }
	UFUNCTION(BlueprintPure, Category = "Inventory") int32 CountStackTotal(FName StackId, int32 Level = -1) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") bool IsOffHandLocked() const;
	UFUNCTION(BlueprintPure, Category = "Inventory") const TArray<FDLEquipVisual>& GetEquipVisuals() const { return EquipVisuals; }
	/** The player's saved "hide helmet" / "hide coat" options (read by DLGear::SyncFromInventory). */
	UFUNCTION(BlueprintPure, Category = "Inventory") bool IsHelmetHidden() const { return bHideHelmet; }
	UFUNCTION(BlueprintPure, Category = "Inventory") bool IsCoatHidden() const { return bHideCoat; }
	UFUNCTION(BlueprintPure, Category = "Inventory") int32 GetSetPieceCount(FName SetId) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") float GetCooldownRemaining(FName Group) const;
	UFUNCTION(BlueprintPure, Category = "Inventory") int32 GetLegendaryDryDrops() const { return LegendaryDryDrops; }
	UFUNCTION(BlueprintPure, Category = "Inventory") const TArray<FName>& GetJunkRules() const { return JunkRules; }
	/** Vendor price for selling this entry (Count = how many of a stack). */
	UFUNCTION(BlueprintPure, Category = "Inventory|Vendor") int64 GetSellPrice(const FDLInventoryEntry& Entry, int32 Count = 1) const;
	/** Why equipping would fail right now (empty = OK). For greying out in the UI. */
	UFUNCTION(BlueprintPure, Category = "Inventory") FText GetEquipBlockReason(const FDLInventoryEntry& Entry, EDLEquipSlot Slot) const;
	/** Would all of these fit (after Outgoing leaves)? Server uses it for trades, loot and graves. */
	bool CanFit(const TArray<FDLInventoryEntry>& Incoming, const TArray<FGuid>& Outgoing = TArray<FGuid>()) const;

	// =========================================================================================== client requests (UI)

	/** Drag and drop: bag cell <-> bag cell, bag <-> equip slot, Main <-> Off hand. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_Move(FDLItemRef From, FDLItemRef To);
	/** Right-click (bOffHand = Shift+right-click). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_Equip(FGuid EntryId, bool bOffHand);
	/** Double-click a worn slot. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_Unequip(EDLEquipSlot Slot);
	/** Split Count off a stack (stays in the Materials bag as a separate entry, e.g. for trading part of it). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_Split(FGuid EntryId, int32 Count);
	/** Drop on the ground near the hero (anyone can pick it up). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_Drop(FGuid EntryId, int32 Count);
	/** Destroy for good (confirm in the UI first). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_Destroy(FGuid EntryId, int32 Count);
	/** Right-click a consumable / relic / gem / mount. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_Use(FGuid EntryId);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_Sort(EDLBag Bag);
	/** mounts_pets: names a mount (empty = back to "<Rarity> <Type>"). Letters, digits, space, ' and - only; cut to the stable setting's length. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_RenameMount(FGuid EntryId, const FString& NewName);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_ToggleJunk(FGuid EntryId);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_SetJunkRules(const TArray<FName>& Rules);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_SetHideFlags(bool bInHideHelmet, bool bInHideCoat);
	/** Drag a relic item onto the relic bar slot 0..7 (out of combat). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_EquipRelic(FGuid EntryId, int32 BarSlot);
	/** Pick up a ground item (G / interact). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_PickUp(ADLLootDropActor* Drop);
	/** Need/Greed/Pass on a group roll. */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Requests") void Server_RollChoice(int32 RollId, EDLRollChoice Choice);
	/** Clear the NEW badge after hover (client-side flag; this keeps it cleared after a re-replication). */
	UFUNCTION(BlueprintCallable, Server, Unreliable, Category = "Inventory|Requests") void Server_ClearNew(FGuid EntryId);

	// ---- vendors (the NPC has a UDLVendorComponent; range is checked)
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Vendor") void Server_VendorBuy(UDLVendorComponent* Vendor, FName StockRow, int32 Count);
	/** Buy one of the vendor's rolled gear items (index into its replicated RandomGear list). */
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Vendor") void Server_VendorBuyGear(UDLVendorComponent* Vendor, int32 Index);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Vendor") void Server_VendorSell(UDLVendorComponent* Vendor, FGuid EntryId, int32 Count);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Vendor") void Server_VendorSellJunk(UDLVendorComponent* Vendor);
	UFUNCTION(BlueprintCallable, Server, Reliable, Category = "Inventory|Vendor") void Server_VendorBuyback(UDLVendorComponent* Vendor, int32 Index);
	UFUNCTION(BlueprintPure, Category = "Inventory|Vendor") TArray<FDLInventoryEntry> GetBuybackList() const;
	UFUNCTION(BlueprintPure, Category = "Inventory|Vendor") TArray<int64> GetBuybackPrices() const;

	// =========================================================================================== server API (other systems)

	/** Adds an entry (stacks merge). False = no room; nothing changes. bAnnounce = "you looted" toast + NEW badge. */
	bool AddEntry(FDLInventoryEntry Entry, bool bAnnounce = true);
	/** Removes Count (stacks) or the whole entry; OutRemoved receives what left (with Count set). Works on equipped entries (unequips first). */
	bool RemoveEntry(const FGuid& EntryId, int32 Count, FDLInventoryEntry* OutRemoved = nullptr, bool bIgnoreTradeLock = false);
	/** Adds what fits; what doesn't fit drops on the ground reserved for this player. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory") void AddOrDrop(const FDLInventoryEntry& Entry);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory") void AddGold(int64 Amount, FName Source);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory") void SetLegendaryDryDrops(int32 Value) { LegendaryDryDrops = FMath::Max(0, Value); }
	/** Re-applies GE, spells, gem links, mount, visuals. Call after loading or when the pawn / ASC changes. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory") void RefreshEquipmentEffects();
	/** Server -> owning client toast / error line. */
	void Notify(EDLInvResult Result, const FText& Message = FText::GetEmpty());
	/** Roll window pushed by UDLLootDistributionSubsystem. */
	void SendRollStarted(const FDLLootRollView& View) { ClientRollStarted(View); }
	void SendRollFinished(const FDLLootRollResult& Result) { ClientRollFinished(Result); }
	/** Trades lock offered entries so they can't be equipped, sold or dropped meanwhile. */
	void SetTradeLocked(const FGuid& EntryId, bool bLocked);
	void ClearAllTradeLocks();

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Save") FDLInventorySaveData ExportSave() const;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory|Save") void ImportSave(const FDLInventorySaveData& Save);
	/** New hero: empty bags, starting gold. (Permadeath already emptied everything into the grave.) */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory") void ResetForNewLife(int64 StartingGold = 0);

	// =========================================================================================== events

	UPROPERTY(BlueprintAssignable, Category = "Inventory") FDLOnInventoryChanged OnInventoryChanged;
	UPROPERTY(BlueprintAssignable, Category = "Inventory") FDLOnInventoryEntryChanged OnEntryChanged;
	UPROPERTY(BlueprintAssignable, Category = "Inventory") FDLOnGoldChanged OnGoldChanged;
	UPROPERTY(BlueprintAssignable, Category = "Inventory") FDLOnEquipmentChanged OnEquipmentChanged;
	/** Owning client: errors ("Bag is full") and confirmations. */
	UPROPERTY(BlueprintAssignable, Category = "Inventory") FDLOnInventoryResult OnResult;
	/** Owning client: loot toast. */
	UPROPERTY(BlueprintAssignable, Category = "Inventory") FDLOnItemLooted OnItemLooted;
	UPROPERTY(BlueprintAssignable, Category = "Inventory") FDLOnLootRollStarted OnLootRollStarted;
	UPROPERTY(BlueprintAssignable, Category = "Inventory") FDLOnLootRollFinished OnLootRollFinished;
	/** Owning client: a used item needs a picker first (Reset Scroll -> dungeon list, Defense -> placement ghost). */
	UPROPERTY(BlueprintAssignable, Category = "Inventory") FDLOnConsumableNeedsUI OnConsumableNeedsUI;

	// =========================================================================================== IDLGraveInventory
	virtual void TakeAllItemsForGrave(TArray<FInstancedStruct>& OutItems, int64& OutGold) override;
	virtual bool GiveItemFromGrave(const FInstancedStruct& Item) override;
	virtual void GiveGoldFromGrave(int64 InGold) override;
	virtual bool CanBreakOnDeath(const FInstancedStruct& Item) const override;

	// =========================================================================================== IDLCraftingInventory
	virtual int32 GetHeroLevel() const override;
	virtual bool IsInCombat() const override;
	virtual int64 GetGold() const override { return Gold; }
	virtual bool SpendGold(int64 Amount) override;
	virtual int32 CountStack(FName StackId, int32 Level = -1) const override { return CountStackTotal(StackId, Level); }
	virtual bool RemoveStack(FName StackId, int32 Count, int32 Level = -1) override;
	virtual void AddStack(FName StackId, int32 Count, int32 Level = 0) override;
	virtual bool GetItem(const FGuid& ItemId, FDLItemInstance& OutItem) const override;
	virtual bool UpdateItem(const FDLItemInstance& Item) override;
	virtual bool AddItem(const FDLItemInstance& Item) override { return AddEntry(FDLInventoryEntry::MakeGear(Item)); }
	virtual bool RemoveItem(const FGuid& ItemId) override { return RemoveEntry(ItemId, 1); }
	virtual bool HasFreeItemSlot() const override { return GetFreeSlots(EDLBag::Gear) > 0; }
	virtual bool IsEquipped(const FGuid& ItemId) const override;
	virtual void GetEquippedItemIds(TArray<FGuid>& OutIds) const override;
	virtual int32 GetGemCount() const override;
	virtual bool GetGem(int32 Index, FDLSocketedGem& OutGem) const override;
	virtual bool AddGem(const FDLSocketedGem& InGem) override { return AddEntry(FDLInventoryEntry::MakeGem(InGem)); }
	virtual bool RemoveGemAt(int32 Index) override;
	virtual int32 GetFreeGemSlots() const override { return GetFreeSlots(EDLBag::Gems); }

	/** Called by FDLInventoryList on the owning client. */
	void HandleReplicatedEntry(const FDLInventoryEntry& Entry, bool bRemoved);
	/** Called by FDLInventoryList::PostReplicatedReceive on the owning client, after adds/changes/removes are applied. */
	void HandleReplicatedReceive();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION(Client, Reliable) void ClientResult(EDLInvResult Result, const FText& Message);
	UFUNCTION(Client, Unreliable) void ClientLooted(const FDLInventoryEntry& Entry, int32 Count);
	UFUNCTION(Client, Reliable) void ClientRollStarted(const FDLLootRollView& View);
	UFUNCTION(Client, Reliable) void ClientRollFinished(const FDLLootRollResult& Result);
	UFUNCTION(Client, Reliable) void ClientConsumableNeedsUI(FName Effect, FGuid EntryId);
	/** potion_feedback: drink clip, sounds and sparkle on every machine that sees the hero (PlayerStates are always relevant). */
	UFUNCTION(NetMulticast, Unreliable) void MulticastPotionDrunk(bool bHeal, bool bMana);

	UFUNCTION() void OnRep_Gold();
	UFUNCTION() void OnRep_EquipVisuals();
	UFUNCTION() void OnRelicMoved(int32 SlotIndex, const FDLRelicSlot& Relic, bool bEquipped);

private:
	// ---- core list ops (server)
	FDLInventoryEntry* FindMutable(const FGuid& EntryId);
	FDLInventoryEntry* FindMutableAt(FDLItemRef Ref);
	int32 FindFreeCell(EDLBag Bag) const;
	void MarkDirty(FDLInventoryEntry& E);
	void RemoveAtIndex(int32 Index);
	void Changed(bool bEquipmentToo = false);

	// ---- equipment (server)
	EDLInvResult DoEquip(const FGuid& EntryId, EDLEquipSlot Slot, int32 ReturnCellForOld = -1);
	EDLInvResult DoUnequip(EDLEquipSlot Slot, int32 PreferredCell = -1);
	EDLInvResult DoMove(FDLItemRef From, FDLItemRef To);
	EDLInvResult CanChangeGearNow() const;
	void ApplyStatsEffect();
	/** core-systems weather: Equipment.Hand.Torch, Equipment.Slot.Chest/Coat, Trait.Warm as replicated loose tags on the ASC. */
	void ApplyEnvironmentTags(float WarmTotal);
	void ApplyItemSpells();
	void ApplyMount();
	void RebuildVisuals();
	UAbilitySystemComponent* GetASC() const;
	APawn* GetHeroPawn() const;
	bool IsHeroAlive() const;

	// ---- consumables (server)
	EDLInvResult UseConsumable(FDLInventoryEntry& E);
	void StartCooldown(FName Group, float Seconds);
	void PushPotionCount();

	// ---- vendors / drops (server)
	bool VendorInRange(const UDLVendorComponent* Vendor) const;
	void PushBuyback(const FDLInventoryEntry& Entry, int64 Price);
	ADLLootDropActor* SpawnGroundDrop(const FDLInventoryEntry& Entry, bool bOwnerOnly);

	UPROPERTY(Replicated) FDLInventoryList List;                       // owner only
	UPROPERTY(ReplicatedUsing = OnRep_Gold) int64 Gold = 0;            // owner only
	UPROPERTY(ReplicatedUsing = OnRep_EquipVisuals) TArray<FDLEquipVisual> EquipVisuals; // everyone
	UPROPERTY(ReplicatedUsing = OnRep_EquipVisuals) bool bHideHelmet = false;   // OnRep re-runs the gear bridge on clients
	UPROPERTY(ReplicatedUsing = OnRep_EquipVisuals) bool bHideCoat = false;   // OnRep re-runs the gear bridge on clients
	UPROPERTY(Replicated) TArray<FDLCooldownEntry> Cooldowns;          // owner only
	UPROPERTY(Replicated) TArray<FDLBuybackEntry> Buyback;             // owner only, cleared on logout
	UPROPERTY() TArray<FName> JunkRules;
	int32 LegendaryDryDrops = 0;
	// Owning client: a replicated bunch touched the list / an equipped entry; the list-level events fire once in
	// HandleReplicatedReceive (after removals are applied), not per entry.
	bool bRepListDirty = false;
	bool bRepEquipDirty = false;

	FActiveGameplayEffectHandle GearEffectHandle;
	FGameplayTagContainer AppliedEquipTags;
	TMap<int32, FGuid> GrantedSpellInputs;   // input -> item that granted it
	TMap<FGuid, float> ItemSpellCooldowns;   // weapon spell cooldown kept per item while it is unequipped
	TSet<FGuid> SuppressRelicReturn;
	bool bBatching = false;
	bool bPendingEquipRefresh = false;
};
