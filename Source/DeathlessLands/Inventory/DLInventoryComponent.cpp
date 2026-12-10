#include "Inventory/DLInventoryComponent.h"
#include "Stable/DLStableSettings.h"   // mounts_pets: DLStableNames::CleanName
#include "Inventory/DLInventoryRules.h"
#include "Inventory/DLInventorySettings.h"
#include "Abilities/DLCurses.h"
#include "Inventory/DLInventoryData.h"
#include "Inventory/DLLootDropActor.h"
#include "Inventory/DLLootDistributionSubsystem.h"
#include "Inventory/DLVendorComponent.h"
#include "Audio/DLLootAudio.h"   // g7 R5: pickup sound by rarity
#include "Inventory/DLPotionFeedback.h"   // potion_feedback: drink clip, sounds, sparkle, +numbers

#include "Loot/DLLootSubsystem.h"
#include "Loot/DLItemCompareLibrary.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLAbilityEffects.h"
#include "Abilities/DLAbilityTags.h"
#include "Abilities/DLAttributeSet.h"
#include "Crafting/DLSkillSupportComponent.h"
#include "Crafting/DLCraftingComponent.h"
#include "Crafting/DLCraftingSubsystem.h"
#include "CoreSystems/Death/DLDeathComponent.h"
#include "CoreSystems/DLCoreTypes.h"
#include "Traversal/DLMountComponent.h"
#include "HUD/DLHUDSubsystem.h"
#include "Quests/DLQuestEvents.h"
#include "Social/DLSocialEvents.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/GameStateBase.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLInventory, Log, All);

#define LOCTEXT_NAMESPACE "DLInventory"

namespace DLInvPrivate
{
	static float ServerNow(const UObject* Ctx)
	{
		const UWorld* W = Ctx ? Ctx->GetWorld() : nullptr;
		const AGameStateBase* GS = W ? W->GetGameState() : nullptr;
		return GS ? GS->GetServerWorldTimeSeconds() : (W ? W->GetTimeSeconds() : 0.f);
	}

	static FText ResultText(EDLInvResult R)
	{
		switch (R)
		{
		case EDLInvResult::BagFull:           return LOCTEXT("BagFull", "Bag is full");
		case EDLInvResult::NotFound:          return LOCTEXT("NotFound", "That item is gone");
		case EDLInvResult::WrongSlot:         return LOCTEXT("WrongSlot", "That doesn't go there");
		case EDLInvResult::OffHandLockedBy2H: return LOCTEXT("OffLocked", "Off hand is locked while a two-hander is equipped");
		case EDLInvResult::InCombat:          return LOCTEXT("InCombat", "Can't change gear in combat");
		case EDLInvResult::Dead:              return LOCTEXT("Dead", "Not while downed");
		case EDLInvResult::Locked:            return LOCTEXT("Locked", "That item is offered in a trade");
		case EDLInvResult::NotEnoughGold:     return LOCTEXT("Gold", "Not enough gold");
		case EDLInvResult::NotEnoughItems:    return LOCTEXT("Items", "Not enough items");
		case EDLInvResult::TooFar:            return LOCTEXT("TooFar", "Too far away");
		case EDLInvResult::OnCooldown:        return LOCTEXT("Cooldown", "Not ready yet");
		case EDLInvResult::CannotUse:         return LOCTEXT("CannotUse", "Can't use that");
		case EDLInvResult::Invalid:           return LOCTEXT("Invalid", "Can't do that");
		default:                              return FText::GetEmpty();
		}
	}

	static FString AttrShort(const FString& Attr)
	{
		FString L, R;
		return Attr.Split(TEXT("."), &L, &R, ESearchCase::IgnoreCase, ESearchDir::FromEnd) ? R : Attr;
	}

	static const FName NAME_Potion(TEXT("Potion"));
}

using namespace DLInvPrivate;

// ================================================================================================ basics

UDLInventoryComponent::UDLInventoryComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	List.Owner = this;
}

const FName UDLInventoryComponent::BaseUnderwearId(TEXT("Base_Underwear_Cloth"));

bool UDLInventoryComponent::EnsureBaseUnderwear()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return false;
	if (FindMutableAt(FDLItemRef::Equip(EDLEquipSlot::Underwear))) return true;
	UDLLootSubsystem* Loot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;
	const FDLItemInstance Item = Loot ? Loot->RollItem(EDLRarity::Common, 1, BaseUnderwearId) : FDLItemInstance();
	if (!Item.IsValid())
	{
		UE_LOG(LogDLInventory, Warning, TEXT("%s: no base underwear (DT_ItemBases row %s missing? run DLCreatorBuild -MetaHuman)"), *GetNameSafe(GetOwner()), *BaseUnderwearId.ToString());
		return false;
	}
	// Straight into the worn slot: it never takes a bag cell, so a full bag cannot stop it.
	FDLInventoryEntry Entry = FDLInventoryEntry::MakeGear(Item);
	Entry.EntryId = Item.ItemId;
	Entry.Bag = EDLBag::Equipped;
	Entry.SlotIndex = (int32)EDLEquipSlot::Underwear;
	Entry.bNew = false;
	Entry.bTradeLocked = false;
	if (UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>())
	{
		if (!LD->ClaimUniqueId(Entry.EntryId, this)) return false;
	}
	MarkDirty(List.Entries.Add_GetRef(Entry));
	Changed(true);
	return true;
}

UDLInventoryComponent* UDLInventoryComponent::FindFor(const AActor* Actor)
{
	if (!Actor) return nullptr;
	if (UDLInventoryComponent* C = Actor->FindComponentByClass<UDLInventoryComponent>()) return C;
	const APlayerState* PS = Cast<APlayerState>(Actor);
	if (!PS)
	{
		if (const APawn* P = Cast<APawn>(Actor)) PS = P->GetPlayerState();
		else if (const AController* C = Cast<AController>(Actor)) PS = C->PlayerState;
		else if (const APawn* OwnerPawn = Cast<APawn>(Actor->GetOwner())) PS = OwnerPawn->GetPlayerState();
	}
	return PS ? PS->FindComponentByClass<UDLInventoryComponent>() : nullptr;
}

void UDLInventoryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLInventoryComponent, List, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLInventoryComponent, Gold, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLInventoryComponent, Cooldowns, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UDLInventoryComponent, Buyback, COND_OwnerOnly);
	DOREPLIFETIME(UDLInventoryComponent, EquipVisuals);
	DOREPLIFETIME(UDLInventoryComponent, bHideHelmet);
	DOREPLIFETIME(UDLInventoryComponent, bHideCoat);
}

void UDLInventoryComponent::BeginPlay()
{
	Super::BeginPlay();
	List.Owner = this;
	if (GetOwner()->HasAuthority())
	{
		if (UDLRelicBarComponent* Bar = UDLRelicBarComponent::FindFor(GetOwner()))
		{
			Bar->OnRelicMoved.AddUniqueDynamic(this, &UDLInventoryComponent::OnRelicMoved);
		}
	}
}

void UDLInventoryComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UDLRelicBarComponent* Bar = UDLRelicBarComponent::FindFor(GetOwner()))
	{
		Bar->OnRelicMoved.RemoveDynamic(this, &UDLInventoryComponent::OnRelicMoved);
	}
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		if (UDLLootDistributionSubsystem* LD = GetWorld() ? GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>() : nullptr)
		{
			LD->HandlePlayerLeft(Cast<APlayerState>(GetOwner()));
		}
	}
	Buyback.Reset();
	Super::EndPlay(Reason);
}

// ================================================================================================ queries

TArray<FDLInventoryEntry> UDLInventoryComponent::GetBag(EDLBag Bag) const
{
	TArray<FDLInventoryEntry> Out;
	for (const FDLInventoryEntry& E : List.Entries) { if (E.Bag == Bag) Out.Add(E); }
	if (Bag != EDLBag::Equipped && Bag != EDLBag::Materials)
	{
		Out.Sort([](const FDLInventoryEntry& A, const FDLInventoryEntry& B) { return A.SlotIndex < B.SlotIndex; });
	}
	return Out;
}

bool UDLInventoryComponent::FindEntry(const FGuid& EntryId, FDLInventoryEntry& Out) const
{
	for (const FDLInventoryEntry& E : List.Entries) { if (E.EntryId == EntryId) { Out = E; return true; } }
	return false;
}

bool UDLInventoryComponent::GetAt(FDLItemRef Ref, FDLInventoryEntry& Out) const
{
	for (const FDLInventoryEntry& E : List.Entries) { if (E.Bag == Ref.Bag && E.SlotIndex == Ref.SlotIndex) { Out = E; return true; } }
	return false;
}

bool UDLInventoryComponent::GetEquipped(EDLEquipSlot Slot, FDLInventoryEntry& Out) const
{
	return GetAt(FDLItemRef::Equip(Slot), Out);
}

TArray<FDLItemInstance> UDLInventoryComponent::GetEquippedItems() const
{
	TArray<FDLItemInstance> Out;
	for (const FDLInventoryEntry& E : List.Entries) { if (E.IsEquipped() && E.Kind == EDLEntryKind::Gear) Out.Add(E.Item); }
	return Out;
}

int32 UDLInventoryComponent::GetBagSize(EDLBag Bag) const
{
	const UDLInventorySettings* S = UDLInventorySettings::Get();
	switch (Bag)
	{
	case EDLBag::Gear:      return S->GearSlots;
	case EDLBag::Gems:      return S->GemSlots;
	case EDLBag::Stable:    return S->StableSlots;
	case EDLBag::Materials: return S->MaterialStackTypesMax > 0 ? S->MaterialStackTypesMax : MAX_int32;
	default:                return 0;
	}
}

int32 UDLInventoryComponent::GetUsedSlots(EDLBag Bag) const
{
	int32 N = 0;
	for (const FDLInventoryEntry& E : List.Entries) { if (E.Bag == Bag) ++N; }
	return N;
}

int32 UDLInventoryComponent::GetFreeSlots(EDLBag Bag) const
{
	const int32 Size = GetBagSize(Bag);
	return Size == MAX_int32 ? MAX_int32 : FMath::Max(0, Size - GetUsedSlots(Bag));
}

int32 UDLInventoryComponent::CountStackTotal(FName StackId, int32 Level) const
{
	int32 N = 0;
	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (E.Kind == EDLEntryKind::Stack && E.StackId == StackId && (Level < 0 || E.StackLevel == Level) && !E.bTradeLocked) N += E.Count;
	}
	return N;
}

bool UDLInventoryComponent::IsOffHandLocked() const
{
	FDLInventoryEntry Main;
	return GetEquipped(EDLEquipSlot::MainHand, Main) && Main.Kind == EDLEntryKind::Gear && UDLItemCompareLibrary::IsTwoHanded(Main.Item);
}

int32 UDLInventoryComponent::GetSetPieceCount(FName SetId) const
{
	if (SetId.IsNone()) return 0;
	int32 N = 0;
	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (E.IsEquipped() && E.Kind == EDLEntryKind::Gear && E.Item.SetId == SetId) ++N;
	}
	return N;
}

float UDLInventoryComponent::GetCooldownRemaining(FName Group) const
{
	for (const FDLCooldownEntry& C : Cooldowns) { if (C.Group == Group) return FMath::Max(0.f, C.ReadyServerTime - ServerNow(this)); }
	return 0.f;
}

int64 UDLInventoryComponent::GetSellPrice(const FDLInventoryEntry& E, int32 Count) const
{
	int64 Price = DLInvData::GetSellPrice(E, Count);
	// Equipped title bonus Title.Effect.SellGold15 (social pack): +15% gold from vendors.
	static const FGameplayTag SellTitleTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Title.Effect.SellGold15")), false);
	if (Price > 0 && SellTitleTag.IsValid())
	{
		const UAbilitySystemComponent* TitleASC = GetASC();
		if (TitleASC && TitleASC->HasMatchingGameplayTag(SellTitleTag)) { Price = (int64)FMath::RoundToDouble((double)Price * 1.15); }
	}
	return Price;
}

FText UDLInventoryComponent::GetEquipBlockReason(const FDLInventoryEntry& Entry, EDLEquipSlot Slot) const
{
	if (!UDLInventoryRules::CanEquipInSlot(Entry, Slot)) return ResultText(EDLInvResult::WrongSlot);
	if (Slot == EDLEquipSlot::OffHand && IsOffHandLocked()) return ResultText(EDLInvResult::OffHandLockedBy2H);
	if (Entry.bTradeLocked) return ResultText(EDLInvResult::Locked);
	const EDLInvResult R = CanChangeGearNow();
	return R == EDLInvResult::Ok ? FText::GetEmpty() : ResultText(R);
}

bool UDLInventoryComponent::CanFit(const TArray<FDLInventoryEntry>& Incoming, const TArray<FGuid>& Outgoing) const
{
	FDLBagSpace Space;
	Space.Gear = GetFreeSlots(EDLBag::Gear);
	Space.Gems = GetFreeSlots(EDLBag::Gems);
	Space.Stable = GetFreeSlots(EDLBag::Stable);
	const int32 MatMax = UDLInventorySettings::Get()->MaterialStackTypesMax;
	Space.MaterialTypes = MatMax > 0 ? FMath::Max(0, MatMax - GetUsedSlots(EDLBag::Materials)) : MAX_int32;
	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (E.Kind == EDLEntryKind::Stack && !E.bTradeLocked) Space.ExistingStacks.Add(TPair<FName, int32>(E.StackId, E.StackLevel));
	}
	for (const FGuid& Id : Outgoing)
	{
		FDLInventoryEntry E;
		if (FindEntry(Id, E) && !E.IsEquipped() && E.Kind != EDLEntryKind::Stack) Space.Give(E);
	}
	for (const FDLInventoryEntry& E : Incoming)
	{
		if (!Space.Take(E)) return false;
	}
	return true;
}

// ================================================================================================ list internals

FDLInventoryEntry* UDLInventoryComponent::FindMutable(const FGuid& EntryId)
{
	for (FDLInventoryEntry& E : List.Entries) { if (E.EntryId == EntryId) return &E; }
	return nullptr;
}

FDLInventoryEntry* UDLInventoryComponent::FindMutableAt(FDLItemRef Ref)
{
	for (FDLInventoryEntry& E : List.Entries) { if (E.Bag == Ref.Bag && E.SlotIndex == Ref.SlotIndex) return &E; }
	return nullptr;
}

int32 UDLInventoryComponent::FindFreeCell(EDLBag Bag) const
{
	if (Bag == EDLBag::Materials) return -1;
	const int32 Size = GetBagSize(Bag);
	TBitArray<> Used(false, Size);
	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (E.Bag == Bag && E.SlotIndex >= 0 && E.SlotIndex < Size) Used[E.SlotIndex] = true;
	}
	const int32 Free = Used.Find(false);
	return Free; // INDEX_NONE (-1) when full
}

void UDLInventoryComponent::MarkDirty(FDLInventoryEntry& E)
{
	List.MarkItemDirty(E);
}

void UDLInventoryComponent::RemoveAtIndex(int32 Index)
{
	List.Entries.RemoveAtSwap(Index, 1, EAllowShrinking::No);
	List.MarkArrayDirty();
}

void UDLInventoryComponent::Changed(bool bEquipmentToo)
{
	if (bEquipmentToo) bPendingEquipRefresh = true;
	if (bBatching) return;
	if (bPendingEquipRefresh)
	{
		bPendingEquipRefresh = false;
		RefreshEquipmentEffects();
	}
	OnInventoryChanged.Broadcast(); // server-side listeners (listen server UI, quest Collect objectives)
}

void UDLInventoryComponent::HandleReplicatedEntry(const FDLInventoryEntry& Entry, bool bRemoved)
{
	// Per entry only. A removal arrives before the entry leaves List.Entries, so the list-wide refresh
	// (OnInventoryChanged / OnEquipmentChanged / potion count) waits for HandleReplicatedReceive.
	OnEntryChanged.Broadcast(Entry, bRemoved);
	bRepListDirty = true;
	if (Entry.IsEquipped()) bRepEquipDirty = true;
}

void UDLInventoryComponent::HandleReplicatedReceive()
{
	if (!bRepListDirty) return;
	const bool bEquip = bRepEquipDirty;
	bRepListDirty = false;
	bRepEquipDirty = false;
	OnInventoryChanged.Broadcast();
	if (bEquip) OnEquipmentChanged.Broadcast();
	PushPotionCount(); // the dedicated server's push never reaches this client's HUD (its PC is not local there)
}

void UDLInventoryComponent::OnRep_Gold() { OnGoldChanged.Broadcast(Gold); }
void UDLInventoryComponent::OnRep_EquipVisuals() { OnEquipmentChanged.Broadcast(); }

void UDLInventoryComponent::Notify(EDLInvResult Result, const FText& Message)
{
	ClientResult(Result, Message.IsEmpty() ? ResultText(Result) : Message);
}

void UDLInventoryComponent::ClientResult_Implementation(EDLInvResult Result, const FText& Message) { OnResult.Broadcast(Result, Message); }
void UDLInventoryComponent::ClientLooted_Implementation(const FDLInventoryEntry& Entry, int32 Count)
{
	DLLootAudio::OnLooted(this, UDLInventoryRules::GetEntryRarity(Entry));   // g7 R5: Loot.Pickup.<Rarity>
	OnItemLooted.Broadcast(Entry, Count);
}
void UDLInventoryComponent::ClientRollStarted_Implementation(const FDLLootRollView& View) { OnLootRollStarted.Broadcast(View); }
void UDLInventoryComponent::ClientRollFinished_Implementation(const FDLLootRollResult& Result) { OnLootRollFinished.Broadcast(Result); }
void UDLInventoryComponent::ClientConsumableNeedsUI_Implementation(FName Effect, FGuid EntryId) { OnConsumableNeedsUI.Broadcast(Effect, EntryId); }

// ================================================================================================ add / remove (server)

bool UDLInventoryComponent::AddEntry(FDLInventoryEntry Entry, bool bAnnounce)
{
	if (!GetOwner()->HasAuthority()) return false;
	if (Entry.Kind == EDLEntryKind::Gear && !Entry.Item.IsValid()) return false;
	if (Entry.Kind == EDLEntryKind::Stack && (Entry.StackId.IsNone() || Entry.Count <= 0)) return false;
	if (!Entry.EntryId.IsValid()) Entry.EntryId = FGuid::NewGuid();
	Entry.bTradeLocked = false;
	Entry.bNew = bAnnounce;
	if (Entry.Kind == EDLEntryKind::Gear) Entry.EntryId = Entry.Item.ItemId;
	if (Entry.Kind == EDLEntryKind::Mount) Entry.EntryId = Entry.Mount.ItemId;

	const UDLInventorySettings* S = UDLInventorySettings::Get();

	if (Entry.Kind == EDLEntryKind::Stack)
	{
		int32 Left = Entry.Count;
		for (FDLInventoryEntry& E : List.Entries)
		{
			if (Left <= 0) break;
			if (E.bTradeLocked || !UDLInventoryRules::CanStackTogether(E, Entry)) continue;
			const int32 Room = S->MaxStackCount - E.Count;
			const int32 Add = FMath::Min(Room, Left);
			if (Add <= 0) continue;
			E.Count += Add;
			E.bNew = E.bNew || bAnnounce;
			Left -= Add;
			MarkDirty(E);
		}
		while (Left > 0)
		{
			if (GetFreeSlots(EDLBag::Materials) <= 0) { Changed(); return false; } // partial add happened; caller sees false
			FDLInventoryEntry New = Entry;
			New.EntryId = FGuid::NewGuid();
			New.Bag = EDLBag::Materials;
			New.SlotIndex = -1;
			New.Count = FMath::Min(Left, S->MaxStackCount);
			Left -= New.Count;
			MarkDirty(List.Entries.Add_GetRef(New));
		}
		if (bAnnounce) ClientLooted(Entry, Entry.Count);
		if (Entry.StackId.ToString().StartsWith(TEXT("Potion_"))) PushPotionCount();
		Changed();
		return true;
	}

	// Unique entries: refuse duplicates (anti-dupe: an id can only exist once in a bag).
	if (FindMutable(Entry.EntryId))
	{
		UE_LOG(LogDLInventory, Warning, TEXT("%s: refused duplicate entry %s"), *GetNameSafe(GetOwner()), *Entry.EntryId.ToString());
		return false;
	}
	if (UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>())
	{
		if (!LD->ClaimUniqueId(Entry.EntryId, this)) return false; // the same id is live in someone else's bag
	}

	Entry.Bag = FDLInventoryEntry::HomeBagFor(Entry.Kind);
	Entry.SlotIndex = FindFreeCell(Entry.Bag);
	if (Entry.SlotIndex == INDEX_NONE)
	{
		if (UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>()) LD->ReleaseUniqueId(Entry.EntryId);
		return false;
	}
	MarkDirty(List.Entries.Add_GetRef(Entry));
	if (bAnnounce) ClientLooted(Entry, 1);
	Changed();
	return true;
}

bool UDLInventoryComponent::RemoveEntry(const FGuid& EntryId, int32 Count, FDLInventoryEntry* OutRemoved, bool bIgnoreTradeLock)
{
	if (!GetOwner()->HasAuthority()) return false;
	const int32 Index = List.Entries.IndexOfByPredicate([&](const FDLInventoryEntry& E) { return E.EntryId == EntryId; });
	if (Index == INDEX_NONE) return false;
	FDLInventoryEntry& E = List.Entries[Index];
	if (E.bTradeLocked && !bIgnoreTradeLock) return false;
	if (IsLockedSlot(E.GetEquipSlot())) return false; // base underwear: always worn

	if (E.Kind == EDLEntryKind::Stack && Count > 0 && Count < E.Count)
	{
		E.Count -= Count;
		MarkDirty(E);
		if (OutRemoved)
		{
			*OutRemoved = E;
			OutRemoved->EntryId = FGuid::NewGuid();
			OutRemoved->Count = Count;
			OutRemoved->bTradeLocked = false;
		}
		if (E.StackId.ToString().StartsWith(TEXT("Potion_"))) PushPotionCount();
		Changed();
		return true;
	}
	if (E.Kind == EDLEntryKind::Stack && Count > E.Count) return false;

	const bool bWasEquipped = E.IsEquipped();
	const bool bPotion = E.Kind == EDLEntryKind::Stack && E.StackId.ToString().StartsWith(TEXT("Potion_"));
	if (OutRemoved) { *OutRemoved = E; OutRemoved->bTradeLocked = false; OutRemoved->bNew = false; }
	if (E.Kind != EDLEntryKind::Stack)
	{
		if (UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>()) LD->ReleaseUniqueId(E.EntryId);
	}
	RemoveAtIndex(Index);
	if (bPotion) PushPotionCount();
	Changed(bWasEquipped);
	return true;
}

void UDLInventoryComponent::AddOrDrop(const FDLInventoryEntry& Entry)
{
	if (AddEntry(Entry, true)) return;
	SpawnGroundDrop(Entry, true);
	Notify(EDLInvResult::BagFull, FText::Format(LOCTEXT("OnGround", "Bag is full: {0} was left on the ground"), UDLInventoryRules::GetEntryDisplayName(Entry)));
	if (GetOwner() && GetOwner()->HasAuthority()) { UDLSocialEvents::ReportMax(GetOwner(), TEXT("BagFull"), 1); } // social stat / achievement
}

void UDLInventoryComponent::AddGold(int64 Amount, FName Source)
{
	if (!GetOwner()->HasAuthority() || Amount == 0) return;
	Gold = FMath::Max<int64>(0, Gold + Amount);
	OnRep_Gold();
	// Social stat GoldEarned (README part B): kills, loot, vendors, quests, graves; not trades or admin commands.
	if (Amount > 0 && Source != FName(TEXT("Trade")) && Source != FName(TEXT("Console"))) { UDLSocialEvents::ReportStat(GetOwner(), TEXT("GoldEarned"), Amount); }
}

bool UDLInventoryComponent::SpendGold(int64 Amount)
{
	if (!GetOwner()->HasAuthority() || Amount < 0 || Gold < Amount) return false;
	Gold -= Amount;
	OnRep_Gold();
	return true;
}

void UDLInventoryComponent::SetTradeLocked(const FGuid& EntryId, bool bLocked)
{
	if (FDLInventoryEntry* E = FindMutable(EntryId))
	{
		if (E->bTradeLocked != bLocked) { E->bTradeLocked = bLocked; MarkDirty(*E); }
	}
}

void UDLInventoryComponent::ClearAllTradeLocks()
{
	for (FDLInventoryEntry& E : List.Entries) { if (E.bTradeLocked) { E.bTradeLocked = false; MarkDirty(E); } }
}

ADLLootDropActor* UDLInventoryComponent::SpawnGroundDrop(const FDLInventoryEntry& Entry, bool bOwnerOnly)
{
	APawn* Pawn = GetHeroPawn();
	UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>();
	if (!LD) return nullptr;
	const FVector Loc = Pawn ? Pawn->GetActorLocation() : GetOwner()->GetActorLocation();
	TArray<APlayerState*> Allowed;
	if (bOwnerOnly) Allowed.Add(Cast<APlayerState>(GetOwner()));
	return LD->SpawnDrop(Entry, Loc, Allowed, bOwnerOnly ? UDLInventorySettings::Get()->OwnerLockSeconds : 0.f);
}

// ================================================================================================ equipment (server)

EDLInvResult UDLInventoryComponent::CanChangeGearNow() const
{
	if (!IsHeroAlive()) return EDLInvResult::Dead;
	if (UDLInventorySettings::Get()->bEquipBlockedInCombat && IsInCombat()) return EDLInvResult::InCombat;
	return EDLInvResult::Ok;
}

EDLInvResult UDLInventoryComponent::DoEquip(const FGuid& EntryId, EDLEquipSlot Slot, int32 ReturnCellForOld)
{
	FDLInventoryEntry* E = FindMutable(EntryId);
	if (!E) return EDLInvResult::NotFound;
	if (E->IsEquipped()) return EDLInvResult::Invalid;
	if (E->bTradeLocked) return EDLInvResult::Locked;
	if (!UDLInventoryRules::CanEquipInSlot(*E, Slot)) return EDLInvResult::WrongSlot;
	const EDLInvResult Gate = CanChangeGearNow();
	if (Gate != EDLInvResult::Ok) return Gate;
	if (Slot == EDLEquipSlot::OffHand && IsOffHandLocked()) return EDLInvResult::OffHandLockedBy2H;

	const bool bTwoHand = E->Kind == EDLEntryKind::Gear && Slot == EDLEquipSlot::MainHand && UDLItemCompareLibrary::IsTwoHanded(E->Item);
	// Quest "Equip <item>" target: the item's table id (DT_ItemBases row / stack row), never the entry guid.
	const FName QuestEquipId = E->Kind == EDLEntryKind::Gear ? E->Item.BaseId : E->StackId;
	const EDLBag SourceBag = E->Bag;
	const int32 SourceCell = E->SlotIndex;

	FDLInventoryEntry* Old = FindMutableAt(FDLItemRef::Equip(Slot));
	FDLInventoryEntry* OldOff = bTwoHand ? FindMutableAt(FDLItemRef::Equip(EDLEquipSlot::OffHand)) : nullptr;
	if ((Old && Old->bTradeLocked) || (OldOff && OldOff->bTradeLocked)) return EDLInvResult::Locked;
	if (Old && IsLockedSlot(Slot)) return EDLInvResult::CannotUse; // base underwear is never swapped out

	// Space: the old item takes the source cell; a displaced off-hand needs one more free cell.
	if (OldOff && FindFreeCell(EDLBag::Gear) == INDEX_NONE) return EDLInvResult::BagFull;

	E->Bag = EDLBag::Equipped;
	E->SlotIndex = (int32)Slot;
	E->bNew = false;
	MarkDirty(*E);

	if (Old)
	{
		Old->Bag = SourceBag;
		int32 Cell = SourceCell;
		if (ReturnCellForOld >= 0 && ReturnCellForOld < GetBagSize(SourceBag) && !FindMutableAt(FDLItemRef::Cell(SourceBag, ReturnCellForOld))) Cell = ReturnCellForOld;
		Old->SlotIndex = Cell;
		MarkDirty(*Old);
	}
	if (OldOff)
	{
		const int32 Free = FindFreeCell(EDLBag::Gear);
		OldOff->Bag = EDLBag::Gear;
		OldOff->SlotIndex = Free;
		MarkDirty(*OldOff);
	}
	Changed(true);
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		// Quests: item Equip steps are raised here on the server (the client-trusted path only takes skill slots).
		UDLQuestEvents::ReportEvent(Cast<APlayerState>(GetOwner()), TEXT("Equip"), QuestEquipId);
	}
	return EDLInvResult::Ok;
}

EDLInvResult UDLInventoryComponent::DoUnequip(EDLEquipSlot Slot, int32 PreferredCell)
{
	FDLInventoryEntry* E = FindMutableAt(FDLItemRef::Equip(Slot));
	if (!E) return EDLInvResult::NotFound;
	if (E->bTradeLocked) return EDLInvResult::Locked;
	if (IsLockedSlot(Slot)) return EDLInvResult::CannotUse; // base underwear: always worn
	const EDLInvResult Gate = CanChangeGearNow();
	if (Gate != EDLInvResult::Ok) return Gate;

	const EDLBag Home = FDLInventoryEntry::HomeBagFor(E->Kind);
	int32 Cell = PreferredCell;
	if (Cell < 0 || Cell >= GetBagSize(Home) || FindMutableAt(FDLItemRef::Cell(Home, Cell))) Cell = FindFreeCell(Home);
	if (Cell == INDEX_NONE) return EDLInvResult::BagFull;

	E->Bag = Home;
	E->SlotIndex = Cell;
	MarkDirty(*E);
	Changed(true);
	return EDLInvResult::Ok;
}

EDLInvResult UDLInventoryComponent::DoMove(FDLItemRef From, FDLItemRef To)
{
	if (From.Bag == To.Bag && From.SlotIndex == To.SlotIndex) return EDLInvResult::Ok;
	FDLInventoryEntry* Src = FindMutableAt(From);
	if (!Src) return EDLInvResult::NotFound;
	if (Src->bTradeLocked) return EDLInvResult::Locked;
	FDLInventoryEntry* Dst = FindMutableAt(To);

	// worn -> worn: only Main <-> Off hand with 1h weapons
	if (From.Bag == EDLBag::Equipped && To.Bag == EDLBag::Equipped)
	{
		const EDLEquipSlot A = (EDLEquipSlot)From.SlotIndex, B = (EDLEquipSlot)To.SlotIndex;
		const bool bHands = (A == EDLEquipSlot::MainHand && B == EDLEquipSlot::OffHand) || (A == EDLEquipSlot::OffHand && B == EDLEquipSlot::MainHand);
		if (!bHands) return EDLInvResult::WrongSlot;
		if (!UDLInventoryRules::CanEquipInSlot(*Src, B)) return EDLInvResult::WrongSlot;
		if (Dst && (!UDLInventoryRules::CanEquipInSlot(*Dst, A) || Dst->bTradeLocked)) return Dst->bTradeLocked ? EDLInvResult::Locked : EDLInvResult::WrongSlot;
		const EDLInvResult Gate = CanChangeGearNow();
		if (Gate != EDLInvResult::Ok) return Gate;
		Src->SlotIndex = To.SlotIndex; MarkDirty(*Src);
		if (Dst) { Dst->SlotIndex = From.SlotIndex; MarkDirty(*Dst); }
		Changed(true);
		return EDLInvResult::Ok;
	}

	// bag -> worn
	if (To.Bag == EDLBag::Equipped)
	{
		return DoEquip(Src->EntryId, (EDLEquipSlot)To.SlotIndex, From.SlotIndex);
	}

	// worn -> bag
	if (From.Bag == EDLBag::Equipped)
	{
		const EDLEquipSlot Slot = (EDLEquipSlot)From.SlotIndex;
		if (FDLInventoryEntry::HomeBagFor(Src->Kind) != To.Bag) return EDLInvResult::WrongSlot;
		if (Dst && UDLInventoryRules::CanEquipInSlot(*Dst, Slot) && !(Slot == EDLEquipSlot::OffHand && IsOffHandLocked()))
		{
			return DoEquip(Dst->EntryId, Slot, To.SlotIndex); // swap: the worn item lands in the dropped-on cell
		}
		return DoUnequip(Slot, Dst ? -1 : To.SlotIndex);
	}

	// bag -> bag
	if (From.Bag != To.Bag || To.Bag == EDLBag::Materials) return EDLInvResult::Invalid;
	if (To.SlotIndex < 0 || To.SlotIndex >= GetBagSize(To.Bag)) return EDLInvResult::Invalid;
	if (Dst && Dst->bTradeLocked) return EDLInvResult::Locked;
	Src->SlotIndex = To.SlotIndex; MarkDirty(*Src);
	if (Dst) { Dst->SlotIndex = From.SlotIndex; MarkDirty(*Dst); }
	Changed();
	return EDLInvResult::Ok;
}

UAbilitySystemComponent* UDLInventoryComponent::GetASC() const
{
	return UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
}

APawn* UDLInventoryComponent::GetHeroPawn() const
{
	if (const APlayerState* PS = Cast<APlayerState>(GetOwner())) return PS->GetPawn();
	return Cast<APawn>(GetOwner());
}

bool UDLInventoryComponent::IsHeroAlive() const
{
	const APawn* P = GetHeroPawn();
	const UDLDeathComponent* D = P ? UDLDeathComponent::FindFor(P) : nullptr;
	return !D || D->IsAliveState();
}

int32 UDLInventoryComponent::GetHeroLevel() const
{
	if (const UAbilitySystemComponent* ASC = GetASC())
	{
		bool bFound = false;
		const float L = ASC->GetGameplayAttributeValue(UDLAttributeSet::GetLevelAttribute(), bFound);
		if (bFound) return FMath::Max(1, FMath::RoundToInt(L));
	}
	return 1;
}

bool UDLInventoryComponent::IsInCombat() const
{
	const UAbilitySystemComponent* ASC = GetASC();
	return ASC && ASC->HasMatchingGameplayTag(DLAbilityTags::State_InCombat);
}

void UDLInventoryComponent::RefreshEquipmentEffects()
{
	if (!GetOwner()->HasAuthority()) return;
	ApplyStatsEffect();
	ApplyItemSpells();
	ApplyMount();
	RebuildVisuals();

	if (APawn* Pawn = GetHeroPawn())
	{
		if (UDLSkillSupportComponent* Sup = Pawn->FindComponentByClass<UDLSkillSupportComponent>())
		{
			Sup->RebuildFromEquipped(GetEquippedItems());
		}
	}
	OnEquipmentChanged.Broadcast();
}

void UDLInventoryComponent::ApplyStatsEffect()
{
	UAbilitySystemComponent* ASC = GetASC();
	UDLLootSubsystem* Loot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;
	if (!ASC) return;
	if (GearEffectHandle.IsValid()) { ASC->RemoveActiveGameplayEffect(GearEffectHandle); GearEffectHandle = FActiveGameplayEffectHandle(); }

	TMap<FName, float> Sum;
	const FDLInventoryEntry* Main = nullptr;
	const FDLInventoryEntry* Off = nullptr;
	TMap<TPair<FName, EDLRarity>, int32> SetPieces;   // (SetId, quality) -> pieces

	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (!E.IsEquipped() || E.Kind != EDLEntryKind::Gear) continue;
		const EDLEquipSlot Slot = E.GetEquipSlot();
		if (Slot == EDLEquipSlot::MainHand) Main = &E;
		if (Slot == EDLEquipSlot::OffHand) Off = &E;
		if (!E.Item.SetId.IsNone() && Slot >= EDLEquipSlot::Helmet && Slot <= EDLEquipSlot::Coat) SetPieces.FindOrAdd(TPair<FName, EDLRarity>(E.Item.SetId, E.Item.Rarity))++;

		const TMap<FName, float> Stats = UDLItemCompareLibrary::GetItemStats(E.Item);
		// A weapon's own Attack Speed affix is already baked into its AttacksPerSecond (GetItemStats), which goes in
		// below: counting it again through the AttackSpeedPct attribute would apply it twice.
		const bool bWeaponInHand = (Slot == EDLEquipSlot::MainHand || Slot == EDLEquipSlot::OffHand)
			&& (UDLItemCompareLibrary::IsOneHandWeapon(E.Item) || UDLItemCompareLibrary::IsTwoHanded(E.Item));
		for (const TPair<FName, float>& S : Stats)
		{
			if (bWeaponInHand && S.Key == TEXT("AttackSpeedPct")) continue;
			const FDLItemStatRow* Row = Loot ? Loot->FindStat(S.Key) : nullptr;
			if (!Row || Row->Attribute.IsEmpty()) continue; // WeaponDamage / AttacksPerSecond handled below, Reach/Sockets are display only
			Sum.FindOrAdd(FName(*(TEXT("Data.Attr.") + AttrShort(Row->Attribute)))) += S.Value;
		}
		// winter_gem: support gems whose mod key starts "Gear." are worn-gear traits, not skill mods: a socketed
		// Gem_WinterWard ("Gear.WinterWard" 1) counts like the Winter Ward cold trait on the piece, in any socket.
		if (const UDLCraftingSubsystem* GemSys = E.Item.Gems.Num() > 0 && GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr)
		{
			for (const FDLSocketedGem& Gem : E.Item.Gems)
			{
				const FDLSupportGemRow* GemRow = Gem.IsValid() ? GemSys->FindGem(Gem.GemId) : nullptr;
				if (!GemRow) continue;
				const FName GemKeys[3] = { GemRow->Mod1Key, GemRow->Mod2Key, GemRow->Mod3Key };
				for (int32 k = 0; k < 3; ++k)
				{
					const FString GemKey = GemKeys[k].ToString();
					if (!GemKey.StartsWith(TEXT("Gear."))) continue;
					Sum.FindOrAdd(FName(*(TEXT("Data.Attr.") + GemKey.Mid(5)))) += GemSys->GetGemModValue(Gem, k);
				}
			}
		}
	}

	// Weapon damage and speed. Dual wield (two 1h weapons, not a shield) alternates hands: average damage, x1.5 speed (DT_LootGlobals).
	if (Main)
	{
		const TMap<FName, float> MS = UDLItemCompareLibrary::GetItemStats(Main->Item);
		float Damage = MS.FindRef(TEXT("WeaponDamage"));
		float APS = MS.FindRef(TEXT("AttacksPerSecond"));
		const bool bDual = Off && UDLItemCompareLibrary::IsOneHandWeapon(Off->Item);
		if (bDual)
		{
			const TMap<FName, float> OS = UDLItemCompareLibrary::GetItemStats(Off->Item);
			Damage = 0.5f * (Damage + OS.FindRef(TEXT("WeaponDamage")));
			APS = 0.5f * (APS + OS.FindRef(TEXT("AttacksPerSecond"))) * (Loot ? Loot->GetGlobal(TEXT("DualWieldSpeedBonus"), 1.5f) : 1.5f);
		}
		if (Loot) APS = FMath::Min(APS, Loot->GetGlobal(TEXT("AttackSpeedCap"), 3.f));
		Sum.FindOrAdd(TEXT("Data.Attr.WeaponDamage")) += Damage;
		// The attribute's base is the unarmed speed; the GE moves it to the weapon's speed.
		if (APS > 0.f)
		{
			const float Base = ASC->GetNumericAttributeBase(UDLAttributeSet::GetAttacksPerSecondAttribute());
			Sum.FindOrAdd(TEXT("Data.Attr.AttacksPerSecond")) += APS - Base;
		}
	}

	// Armor sets: each worn piece gives 1/N of its quality's full-set bonus (grows evenly per piece, capped at the full set).
	// N is the row's PiecesInSet (smaller sets complete sooner), else PiecesPerSet (7).
	const int32 DefaultPerSet = FMath::Max(1, UDLInventorySettings::Get()->PiecesPerSet);
	for (const TPair<TPair<FName, EDLRarity>, int32>& It : SetPieces)
	{
		if (const FDLArmorSetBonusRow* Row = DLInvData::FindSetBonus(It.Key.Key, It.Key.Value))
		{
			const int32 PerSet = Row->PiecesInSet > 0 ? Row->PiecesInSet : DefaultPerSet;
			UDLInventoryRules::AccumulateSetBonus(Row->Bonuses, FMath::Min(1.f, (float)It.Value / PerSet), Sum);
		}
	}

	ApplyEnvironmentTags(Sum.FindRef(TEXT("Data.Attr.WinterWard")));

	if (Sum.Num() == 0) return;
	TSubclassOf<UGameplayEffect> GE = UDLGE_CardAttributes::StaticClass();
	FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(GE, 1.f, ASC->MakeEffectContext());
	if (!Spec.IsValid()) return;
	// Additive 0 / MultiplyAdditive 1 + fraction (Data.AttrPct sums are fractions; a 0 there would zero the stat).
	UDLGE_CardAttributes::FillSpec(*Spec.Data.Get(), Sum);
	GearEffectHandle = ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
}

void UDLInventoryComponent::ApplyEnvironmentTags(float WarmTotal)
{
	UAbilitySystemComponent* ASC = GetASC();
	if (!ASC) return;
	FGameplayTagContainer Want;
	FDLInventoryEntry E;
	if (GetEquipped(EDLEquipSlot::Chest, E)) Want.AddTag(DLTags::Equipment_Slot_Chest);
	if (GetEquipped(EDLEquipSlot::Coat, E)) Want.AddTag(DLTags::Equipment_Slot_Coat);
	if (WarmTotal >= 1.f) Want.AddTag(DLTags::Trait_Warm);
	if (UDLLootSubsystem* Loot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr)
	{
		for (EDLEquipSlot Hand : { EDLEquipSlot::MainHand, EDLEquipSlot::OffHand })
		{
			const FDLItemBaseRow* B = GetEquipped(Hand, E) && E.Kind == EDLEntryKind::Gear ? Loot->FindBase(E.Item.BaseId) : nullptr;
			if (B && B->WeaponType == TEXT("Torch")) Want.AddTag(DLTags::Equipment_Hand_Torch);
		}
	}
	for (const FGameplayTag& T : AppliedEquipTags) { if (!Want.HasTagExact(T)) { ASC->RemoveLooseGameplayTag(T, 1, EGameplayTagReplicationState::TagAndCountToAll); } }
	for (const FGameplayTag& T : Want) { if (!AppliedEquipTags.HasTagExact(T)) { ASC->AddLooseGameplayTag(T, 1, EGameplayTagReplicationState::TagAndCountToAll); } }
	AppliedEquipTags = Want;
}

void UDLInventoryComponent::ApplyItemSpells()
{
	UDLSkillComponent* Skills = UDLSkillComponent::FindFor(GetOwner());
	if (!Skills) return;
	UDLLootSubsystem* Loot = GetWorld() ? GetWorld()->GetSubsystem<UDLLootSubsystem>() : nullptr;

	// Pull everything out first, keeping each item's cooldown.
	for (const TPair<int32, FGuid>& It : GrantedSpellInputs)
	{
		const float Left = Skills->RevokeItemSkill(It.Key);
		if (Left > 0.f) ItemSpellCooldowns.Add(It.Value, Left); else ItemSpellCooldowns.Remove(It.Value);
	}
	GrantedSpellInputs.Reset();

	const UDLInventorySettings* S = UDLInventorySettings::Get();
	int32 Next = 0;
	auto GrantFrom = [&](const FDLInventoryEntry* E)
	{
		if (!E) return;
		TArray<FName> Spells = E->Item.GrantedSpells;
		if (!E->Item.LegendarySpell.IsNone()) Spells.Add(E->Item.LegendarySpell);
		for (const FName& Spell : Spells)
		{
			if (Spell.IsNone() || !S->WeaponSpellInputs.IsValidIndex(Next)) continue;
			const int32 Input = S->WeaponSpellInputs[Next++];
			if (Skills->GrantItemSkill(Spell, Input, E->EntryId, ItemSpellCooldowns.FindRef(E->EntryId)))
			{
				GrantedSpellInputs.Add(Input, E->EntryId);
			}
		}
	};

	FDLInventoryEntry Main, Off;
	const bool bMain = GetEquipped(EDLEquipSlot::MainHand, Main);
	const bool bOff = GetEquipped(EDLEquipSlot::OffHand, Off);
	GrantFrom(bMain ? &Main : nullptr);
	GrantFrom(bOff ? &Off : nullptr);

	// Weapon type drives montages and the trainer pool.
	FName WeaponType;
	if (bMain && Loot) { if (const FDLItemBaseRow* B = Loot->FindBase(Main.Item.BaseId)) WeaponType = FName(*B->WeaponType); }
	Skills->SetEquippedWeaponType(WeaponType);

	// Full set spell on G.
	TMap<TPair<FName, EDLRarity>, int32> Counts;
	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (E.IsEquipped() && E.Kind == EDLEntryKind::Gear && !E.Item.SetId.IsNone()) Counts.FindOrAdd(TPair<FName, EDLRarity>(E.Item.SetId, E.Item.Rarity))++;
	}
	// A full set may mix qualities: count per SetId, use the lowest quality worn for the spell row.
	TMap<FName, TPair<int32, EDLRarity>> BySet;
	for (const auto& It : Counts)
	{
		TPair<int32, EDLRarity>& V = BySet.FindOrAdd(It.Key.Key, TPair<int32, EDLRarity>(0, EDLRarity::Legendary));
		V.Key += It.Value;
		V.Value = (EDLRarity)FMath::Min((uint8)V.Value, (uint8)It.Key.Value);
	}
	for (const auto& It : BySet)
	{
		const FDLArmorSetBonusRow* Row = DLInvData::FindSetBonus(It.Key, It.Value.Value);
		if (It.Value.Key < ((Row && Row->PiecesInSet > 0) ? Row->PiecesInSet : S->PiecesPerSet)) continue;
		if (Row && !Row->FullSetSpell.IsNone())
		{
			const FGuid SetKey = FGuid(GetTypeHash(It.Key), 0x5E7, 0, 0);
			if (Skills->GrantItemSkill(Row->FullSetSpell, S->SetSpellInput, SetKey, ItemSpellCooldowns.FindRef(SetKey)))
			{
				GrantedSpellInputs.Add(S->SetSpellInput, SetKey);
			}
			break;
		}
	}
}

void UDLInventoryComponent::ApplyMount()
{
	APawn* Pawn = GetHeroPawn();
	UDLMountComponent* M = Pawn ? UDLMountComponent::FindFor(Pawn) : UDLMountComponent::FindFor(GetOwner());
	if (!M) return;
	FDLInventoryEntry E;
	if (GetEquipped(EDLEquipSlot::Mount, E) && E.Kind == EDLEntryKind::Mount)
	{
		if (M->GetEquippedMount().ItemId != E.Mount.ItemId) M->ServerEquipMount(E.Mount);
	}
	else if (M->GetEquippedMount().IsValid())
	{
		M->ServerUnequipMount();
	}
}

void UDLInventoryComponent::RebuildVisuals()
{
	TArray<FDLEquipVisual> New;
	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (!E.IsEquipped() || E.Kind != EDLEntryKind::Gear) continue;
		FDLEquipVisual V;
		V.Slot = E.GetEquipSlot();
		V.BaseId = E.Item.BaseId;
		V.Rarity = E.Item.Rarity;
		V.LookSeed = E.Item.LookSeed;
		V.EnchantLevel = E.Item.EnchantLevel;
		V.NamedTheme = E.Item.NamedTheme;
		V.SetId = E.Item.SetId;
		New.Add(V);
	}
	New.Sort([](const FDLEquipVisual& A, const FDLEquipVisual& B) { return (uint8)A.Slot < (uint8)B.Slot; });
	if (New != EquipVisuals) { EquipVisuals = MoveTemp(New); OnRep_EquipVisuals(); }
}

// ================================================================================================ relic bar bridge

void UDLInventoryComponent::Server_EquipRelic_Implementation(FGuid EntryId, int32 BarSlot)
{
	UDLRelicBarComponent* Bar = UDLRelicBarComponent::FindFor(GetOwner());
	FDLInventoryEntry* E = FindMutable(EntryId);
	if (!Bar || !E || E->Kind != EDLEntryKind::Relic) { Notify(EDLInvResult::NotFound); return; }
	if (E->bTradeLocked) { Notify(EDLInvResult::Locked); return; }
	if (BarSlot < 0)
	{
		const TArray<FDLRelicSlot>& Slots = Bar->GetSlots();
		BarSlot = Slots.IndexOfByPredicate([](const FDLRelicSlot& S) { return S.Skill.IsNone(); });
		if (BarSlot == INDEX_NONE) BarSlot = 0;
	}
	const FText Why = Bar->GetEquipBlockReason(E->RelicSkill, BarSlot);
	if (!Why.IsEmpty()) { Notify(EDLInvResult::CannotUse, Why); return; }
	Bar->Server_Equip(BarSlot, E->RelicSkill, E->EntryId, E->RelicCooldownLeft); // runs locally on the server; OnRelicMoved removes the bag copy
}

void UDLInventoryComponent::OnRelicMoved(int32 SlotIndex, const FDLRelicSlot& Relic, bool bEquipped)
{
	if (!GetOwner()->HasAuthority()) return;
	if (bEquipped)
	{
		if (!RemoveEntry(Relic.ItemId, 1))
		{
			// The bar was given an item this bag doesn't hold (a client called the bar directly): take it back off, add nothing.
			UE_LOG(LogDLInventory, Warning, TEXT("%s: relic %s put on the bar without owning it - removed"), *GetNameSafe(GetOwner()), *Relic.ItemId.ToString());
			SuppressRelicReturn.Add(Relic.ItemId);
			if (UDLRelicBarComponent* Bar = UDLRelicBarComponent::FindFor(GetOwner())) Bar->Server_Unequip(SlotIndex);
		}
		return;
	}
	if (SuppressRelicReturn.Remove(Relic.ItemId) > 0) return;
	AddOrDrop(FDLInventoryEntry::MakeRelic(Relic.Skill, Relic.CooldownLeft, Relic.ItemId));
}

// ================================================================================================ client requests

void UDLInventoryComponent::Server_Move_Implementation(FDLItemRef From, FDLItemRef To)
{
	const EDLInvResult R = DoMove(From, To);
	if (R != EDLInvResult::Ok) Notify(R);
}

void UDLInventoryComponent::Server_Equip_Implementation(FGuid EntryId, bool bOffHand)
{
	FDLInventoryEntry E;
	if (!FindEntry(EntryId, E)) { Notify(EDLInvResult::NotFound); return; }
	const EDLEquipSlot Slot = UDLInventoryRules::DefaultSlotFor(E, bOffHand);
	const EDLInvResult R = Slot == EDLEquipSlot::None ? EDLInvResult::WrongSlot : DoEquip(EntryId, Slot);
	if (R != EDLInvResult::Ok) Notify(R);
}

void UDLInventoryComponent::Server_Unequip_Implementation(EDLEquipSlot Slot)
{
	const EDLInvResult R = DoUnequip(Slot);
	if (R != EDLInvResult::Ok) Notify(R);
}

void UDLInventoryComponent::Server_Split_Implementation(FGuid EntryId, int32 Count)
{
	FDLInventoryEntry* E = FindMutable(EntryId);
	if (!E || E->Kind != EDLEntryKind::Stack || E->bTradeLocked || Count <= 0 || Count >= E->Count) { Notify(EDLInvResult::Invalid); return; }
	if (GetFreeSlots(EDLBag::Materials) <= 0) { Notify(EDLInvResult::BagFull); return; }
	{
		// Anti-spam: with MaterialStackTypesMax = 0 the bag never fills, so cap the separate stacks of one material.
		int32 SameStacks = 0;
		for (const FDLInventoryEntry& O : List.Entries)
		{
			if (O.Kind == EDLEntryKind::Stack && O.StackId == E->StackId && O.StackLevel == E->StackLevel) ++SameStacks;
		}
		const int32 MaxSplit = UDLInventorySettings::Get()->MaxSplitStacksPerMaterial;
		if (MaxSplit > 0 && SameStacks >= MaxSplit) { Notify(EDLInvResult::BagFull); return; }
	}
	FDLInventoryEntry Part = *E;
	E->Count -= Count;
	MarkDirty(*E);
	Part.EntryId = FGuid::NewGuid();
	Part.Count = Count;
	Part.bNew = false;
	MarkDirty(List.Entries.Add_GetRef(Part)); // no merge on purpose
	Changed();
}

void UDLInventoryComponent::Server_Drop_Implementation(FGuid EntryId, int32 Count)
{
	// Downed / dead: the bags belong to the grave (20% break chance), not to whoever stands next to the body.
	if (!IsHeroAlive()) { Notify(EDLInvResult::Dead); return; }
	FDLInventoryEntry E;
	if (!FindEntry(EntryId, E)) { Notify(EDLInvResult::NotFound); return; }
	if (IsLockedSlot(E.GetEquipSlot())) { Notify(EDLInvResult::CannotUse); return; }
	if (E.IsEquipped()) { const EDLInvResult Gate = CanChangeGearNow(); if (Gate != EDLInvResult::Ok) { Notify(Gate); return; } }
	FDLInventoryEntry Removed;
	if (!RemoveEntry(EntryId, Count, &Removed)) { Notify(E.bTradeLocked ? EDLInvResult::Locked : EDLInvResult::Invalid); return; }
	SpawnGroundDrop(Removed, false);
}

void UDLInventoryComponent::Server_Destroy_Implementation(FGuid EntryId, int32 Count)
{
	if (!IsHeroAlive()) { Notify(EDLInvResult::Dead); return; }
	FDLInventoryEntry E;
	if (!FindEntry(EntryId, E)) { Notify(EDLInvResult::NotFound); return; }
	if (IsLockedSlot(E.GetEquipSlot())) { Notify(EDLInvResult::CannotUse); return; }
	if (E.IsEquipped()) { const EDLInvResult Gate = CanChangeGearNow(); if (Gate != EDLInvResult::Ok) { Notify(Gate); return; } }
	if (!RemoveEntry(EntryId, Count)) Notify(E.bTradeLocked ? EDLInvResult::Locked : EDLInvResult::Invalid);
}

void UDLInventoryComponent::Server_RenameMount_Implementation(FGuid EntryId, const FString& NewName)
{
	FDLInventoryEntry* E = FindMutable(EntryId);
	if (!E || E->Kind != EDLEntryKind::Mount) { Notify(EDLInvResult::NotFound); return; }
	if (E->bTradeLocked) { Notify(EDLInvResult::Locked); return; }
	const FString Clean = DLStableNames::CleanName(NewName.Left(64));   // the server cleans again: never trust the client
	if (E->Mount.CustomName == Clean) return;
	E->Mount.CustomName = Clean;
	MarkDirty(*E);
	Changed(false);
	// The equipped copy in the mount component keeps the old name until the next equip; the UI reads the inventory.
}

void UDLInventoryComponent::Server_Use_Implementation(FGuid EntryId)
{
	FDLInventoryEntry* E = FindMutable(EntryId);
	if (!E) { Notify(EDLInvResult::NotFound); return; }
	if (E->bTradeLocked) { Notify(EDLInvResult::Locked); return; }
	switch (E->Kind)
	{
	case EDLEntryKind::Gear:
	case EDLEntryKind::Mount:
		if (E->IsEquipped()) { Server_Unequip_Implementation(E->GetEquipSlot()); }
		else { Server_Equip_Implementation(EntryId, false); }
		return;
	case EDLEntryKind::Relic:
		Server_EquipRelic_Implementation(EntryId, -1);
		return;
	case EDLEntryKind::Gem:
		ClientConsumableNeedsUI(TEXT("GemSockets"), EntryId); // opens WBP_GemSockets (crafting pack)
		return;
	case EDLEntryKind::Stack:
	{
		// Unopened support gems: right-click opens them into the gem pouch (crafting pack). E is not used after
		// this, because opening removes stacks and can move the entry array.
		if (E->StackId == FName(TEXT("ITEM_SupportGem")))
		{
			const APlayerState* GemPS = Cast<APlayerState>(GetOwner());
			APlayerController* GemPC = GemPS ? GemPS->GetPlayerController() : nullptr;
			if (!GemPC) { if (const APawn* GemPawn = Cast<APawn>(GetOwner())) GemPC = Cast<APlayerController>(GemPawn->GetController()); }
			if (UDLCraftingComponent* Crafting = GemPC ? GemPC->FindComponentByClass<UDLCraftingComponent>() : nullptr)
			{
				Crafting->RequestOpenGems(); // on the server this runs ServerOpenGems directly and sends the outcome to the UI
			}
			else if (UDLCraftingSubsystem* CraftSys = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr)
			{
				const FDLCraftOutcome GemOut = CraftSys->OpenSupportGems(*this);
				if (GemOut.Result != EDLCraftResult::Success) Notify(EDLInvResult::Invalid, GemOut.Message);
			}
			else
			{
				Notify(EDLInvResult::CannotUse);
			}
			return;
		}
		const EDLInvResult R = UseConsumable(*E);
		if (R != EDLInvResult::Ok) Notify(R);
		return;
	}
	}
}

EDLInvResult UDLInventoryComponent::UseConsumable(FDLInventoryEntry& E)
{
	const FDLConsumableRow* Row = DLInvData::FindConsumable(E.StackId);
	if (!Row) return EDLInvResult::CannotUse;
	if (!IsHeroAlive()) return EDLInvResult::Dead;
	if (!Row->UsableInCombat && IsInCombat()) return EDLInvResult::InCombat;
	const FName Group = Row->CooldownGroup.IsNone() ? E.StackId : Row->CooldownGroup;
	if (GetCooldownRemaining(Group) > 0.f) return EDLInvResult::OnCooldown;

	static const FName HealPct(TEXT("HealPct")), ManaPct(TEXT("ManaPct")), HealManaPct(TEXT("HealManaPct")), Reroll(TEXT("RerollCrystal"));
	UAbilitySystemComponent* ASC = GetASC();
	const FGuid Id = E.EntryId;

	if (Row->Effect == HealPct || Row->Effect == ManaPct || Row->Effect == HealManaPct)
	{
		if (!ASC) return EDLInvResult::CannotUse;
		if (DLCurses::ArePotionsBlocked(ASC)) return EDLInvResult::CannotUse; // Red Mist curse: no potions below 40% health
		bool bFound = false;
		float PotionHealth = 0.f, PotionMana = 0.f;   // potion_feedback: what this drink really restored
		if (Row->Effect != ManaPct)
		{
			const float Life = ASC->GetGameplayAttributeValue(UDLAttributeSet::GetLifeAttribute(), bFound);
			// Equipped title bonus Title.Effect.PotionHeal20 (social pack): potions heal 20% more.
			static const FGameplayTag PotionTitleTag = FGameplayTag::RequestGameplayTag(FName(TEXT("Title.Effect.PotionHeal20")), false);
			const float TitleHealMult = (PotionTitleTag.IsValid() && ASC->HasMatchingGameplayTag(PotionTitleTag)) ? 1.2f : 1.f;
			FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(UDLGE_Heal::StaticClass(), 1.f, ASC->MakeEffectContext());
			if (Spec.IsValid())
			{
				Spec.Data->SetSetByCallerMagnitude(DLAbilityTags::Data_Heal, Life * Row->Magnitude * TitleHealMult);
				const float HealthBefore = ASC->GetNumericAttribute(UDLAttributeSet::GetHealthAttribute());   // potion_feedback
				ASC->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
				PotionHealth = FMath::Max(0.f, ASC->GetNumericAttribute(UDLAttributeSet::GetHealthAttribute()) - HealthBefore);
			}
		}
		if (Row->Effect != HealPct)
		{
			const float MaxMana = ASC->GetGameplayAttributeValue(UDLAttributeSet::GetManaAttribute(), bFound);
			const float CurMana = ASC->GetGameplayAttributeValue(UDLAttributeSet::GetManaCurrentAttribute(), bFound);
			// Never push the ManaCurrent base above max (the clamp on the current value alone made the next cast free).
			const float AddMana = FMath::Min(MaxMana * Row->Magnitude, FMath::Max(0.f, MaxMana - CurMana));
			PotionMana = AddMana;   // potion_feedback
			if (AddMana > 0.f) ASC->ApplyModToAttribute(UDLAttributeSet::GetManaCurrentAttribute(), EGameplayModOp::Additive, AddMana);
		}
		// potion_feedback (Whitie 8 Dec: no sound, animation or number when drinking): +N green / blue over the hero,
		// and the drink clip, sounds and sparkle everywhere.
		DLPotionFeedback::ShowNumbers(GetHeroPawn(), PotionHealth, PotionMana);
		MulticastPotionDrunk(Row->Effect != ManaPct, Row->Effect != HealPct);
		if (GetOwner() && GetOwner()->HasAuthority()) { UDLSocialEvents::ReportStat(GetOwner(), TEXT("PotionsDrunk"), 1); } // social stat
	}
	else if (Row->Effect == Reroll)
	{
		UDLSkillComponent* Skills = UDLSkillComponent::FindFor(GetOwner());
		if (!Skills) return EDLInvResult::CannotUse;
		Skills->AddRerollCrystals(1); // loads the crystal into the draft (it leaves the bag and can't be traded after)
	}
	else
	{
		// ResetScroll (dungeon picker -> crafting UseResetScroll), Defense (placement ghost -> breaches RequestPlaceDefense), Torch, Custom.
		ClientConsumableNeedsUI(Row->Effect, Id);
		return EDLInvResult::Ok;
	}
	StartCooldown(Group, Row->CooldownSec);
	const FName UsedStackId = E.StackId; // E may point into the list RemoveEntry shrinks
	RemoveEntry(Id, 1);
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		UDLQuestEvents::ReportEvent(Cast<APlayerState>(GetOwner()), TEXT("Use"), UsedStackId); // quests: "Use <item>" steps
	}
	return EDLInvResult::Ok;
}

void UDLInventoryComponent::MulticastPotionDrunk_Implementation(bool bHeal, bool bMana)
{
	DLPotionFeedback::PlayLocal(GetHeroPawn(), bHeal, bMana);   // skips a dedicated server itself
}

void UDLInventoryComponent::StartCooldown(FName Group, float Seconds)
{
	if (Seconds <= 0.f) return;
	const float Ready = ServerNow(this) + Seconds;
	for (FDLCooldownEntry& C : Cooldowns) { if (C.Group == Group) { C.ReadyServerTime = Ready; return; } }
	Cooldowns.Add({ Group, Ready });
}

void UDLInventoryComponent::PushPotionCount()
{
	// HUD quick potion counter (hud pack). Only the owning client's HUD cares; the listen-server host updates here too.
	int32 N = 0;
	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (E.Kind == EDLEntryKind::Stack)
		{
			const FDLConsumableRow* Row = DLInvData::FindConsumable(E.StackId);
			if (Row && Row->QuickSlot) N += E.Count;
		}
	}
	if (const APlayerState* PS = Cast<APlayerState>(GetOwner()))
	{
		if (APlayerController* PC = PS->GetPlayerController())
		{
			if (PC->IsLocalController())
			{
				if (UDLHUDSubsystem* HUD = UDLHUDSubsystem::Get(PC)) HUD->SetPotionCount(N);
			}
		}
	}
}

void UDLInventoryComponent::Server_Sort_Implementation(EDLBag Bag)
{
	if (Bag == EDLBag::Equipped || Bag == EDLBag::Materials) return;
	TArray<FDLInventoryEntry*> Items;
	for (FDLInventoryEntry& E : List.Entries) { if (E.Bag == Bag) Items.Add(&E); }
	Items.Sort([](const FDLInventoryEntry& A, const FDLInventoryEntry& B) { return UDLInventoryRules::SortLess(A, B); });
	for (int32 i = 0; i < Items.Num(); ++i)
	{
		if (Items[i]->SlotIndex != i) { Items[i]->SlotIndex = i; MarkDirty(*Items[i]); }
	}
	Changed();
}

void UDLInventoryComponent::Server_ToggleJunk_Implementation(FGuid EntryId)
{
	if (FDLInventoryEntry* E = FindMutable(EntryId)) { E->bJunk = !E->bJunk; MarkDirty(*E); Changed(); }
}

void UDLInventoryComponent::Server_SetJunkRules_Implementation(const TArray<FName>& Rules)
{
	JunkRules = Rules;
	if (JunkRules.Num() > 64) JunkRules.SetNum(64);
}

void UDLInventoryComponent::Server_SetHideFlags_Implementation(bool bInHideHelmet, bool bInHideCoat)
{
	bHideHelmet = bInHideHelmet;
	bHideCoat = bInHideCoat;
	OnEquipmentChanged.Broadcast();
}

void UDLInventoryComponent::Server_ClearNew_Implementation(FGuid EntryId)
{
	if (FDLInventoryEntry* E = FindMutable(EntryId)) { if (E->bNew) { E->bNew = false; MarkDirty(*E); } }
}

void UDLInventoryComponent::Server_PickUp_Implementation(ADLLootDropActor* Drop)
{
	APlayerState* PS = Cast<APlayerState>(GetOwner());
	APawn* Pawn = GetHeroPawn();
	if (!Drop || !PS || !Pawn || Drop->IsConsumed()) return;
	if (!IsHeroAlive()) { Notify(EDLInvResult::Dead); return; }
	if (FVector::DistSquared(Pawn->GetActorLocation(), Drop->GetActorLocation()) > FMath::Square(UDLInventorySettings::Get()->PickupRange)) { Notify(EDLInvResult::TooFar); return; }
	if (!Drop->CanBePickedUpBy(PS)) { Notify(EDLInvResult::Invalid, LOCTEXT("NotYours", "That belongs to someone else for now")); return; }
	if (Drop->IsRolling()) { Notify(EDLInvResult::Invalid, LOCTEXT("Rolling", "Your group is still rolling for that")); return; }

	FDLInventoryEntry Entry = Drop->GetEntry();
	// The ground copy releases its id before the bag claims it.
	Drop->ConsumeForPickup();
	if (!AddEntry(Entry, true))
	{
		Drop->RestoreAfterFailedPickup(Entry);
		Notify(EDLInvResult::BagFull);
	}
	else if (Entry.Kind == EDLEntryKind::Gear && UDLInventoryRules::GetEntryRarity(Entry) == EDLRarity::Legendary)
	{
		UDLSocialEvents::ReportStat(PS, TEXT("LegendariesFound"), 1);   // social stat (loot pickup)
	}
}

void UDLInventoryComponent::Server_RollChoice_Implementation(int32 RollId, EDLRollChoice Choice)
{
	if (UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>())
	{
		LD->SubmitRollChoice(Cast<APlayerState>(GetOwner()), RollId, Choice);
	}
}

// ================================================================================================ vendors

bool UDLInventoryComponent::VendorInRange(const UDLVendorComponent* Vendor) const
{
	const APawn* Pawn = GetHeroPawn();
	return Vendor && Pawn && Vendor->GetOwner() &&
		FVector::DistSquared(Pawn->GetActorLocation(), Vendor->GetOwner()->GetActorLocation()) <= FMath::Square(UDLInventorySettings::Get()->VendorRange);
}

void UDLInventoryComponent::PushBuyback(const FDLInventoryEntry& Entry, int64 Price)
{
	FDLBuybackEntry B;
	B.Entry = Entry;
	B.Entry.bJunk = false;
	B.Price = Price;
	Buyback.Insert(B, 0);
	const int32 Max = UDLInventorySettings::Get()->BuybackSlots;
	if (Buyback.Num() > Max) Buyback.SetNum(Max); // oldest is gone for good
}

TArray<FDLInventoryEntry> UDLInventoryComponent::GetBuybackList() const
{
	TArray<FDLInventoryEntry> Out;
	for (const FDLBuybackEntry& B : Buyback) Out.Add(B.Entry);
	return Out;
}

TArray<int64> UDLInventoryComponent::GetBuybackPrices() const
{
	TArray<int64> Out;
	for (const FDLBuybackEntry& B : Buyback) Out.Add(B.Price);
	return Out;
}

void UDLInventoryComponent::Server_VendorBuy_Implementation(UDLVendorComponent* Vendor, FName StockRow, int32 Count)
{
	if (!VendorInRange(Vendor)) { Notify(EDLInvResult::TooFar); return; }
	const FDLVendorStockRow* Row = Vendor->FindStock(StockRow);
	if (!Row || Count <= 0 || Count > Row->MaxPerPurchase) { Notify(EDLInvResult::Invalid); return; }
	if (!Vendor->HasStock(StockRow, Count)) { Notify(EDLInvResult::NotEnoughItems, LOCTEXT("SoldOut", "Sold out until the next restock")); return; }
	const int64 Price = Vendor->GetBuyPrice(StockRow, GetHeroLevel()) * Count;
	if (Gold < Price) { Notify(EDLInvResult::NotEnoughGold); return; }

	// winter_gem: a stock row whose ItemId is a DT_SupportGems row sells that gem (level 1, Normal) into the gem pouch.
	const UDLCraftingSubsystem* BuyGemSys = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
	if (BuyGemSys && BuyGemSys->FindGem(Row->ItemId))
	{
		TArray<FDLInventoryEntry> Gems;
		for (int32 i = 0; i < Count; ++i)
		{
			FDLSocketedGem Gem;
			Gem.GemId = Row->ItemId;
			Gem.Level = 1;
			Gem.Grade = EDLGemGrade::Normal;
			Gems.Add(FDLInventoryEntry::MakeGem(Gem));
		}
		if (!CanFit(Gems)) { Notify(EDLInvResult::BagFull); return; }
		SpendGold(Price);
		Vendor->ConsumeStock(StockRow, Count);
		for (const FDLInventoryEntry& G : Gems) AddEntry(G, true);
		return;
	}

	const FDLInventoryEntry New = FDLInventoryEntry::MakeStack(Row->ItemId, Count, Row->StackLevel);
	if (!CanFit({ New })) { Notify(EDLInvResult::BagFull); return; }
	SpendGold(Price);
	Vendor->ConsumeStock(StockRow, Count);
	AddEntry(New, true);
}

void UDLInventoryComponent::Server_VendorBuyGear_Implementation(UDLVendorComponent* Vendor, int32 Index)
{
	if (!VendorInRange(Vendor)) { Notify(EDLInvResult::TooFar); return; }
	FDLItemInstance Item;
	int64 Price = 0;
	if (!Vendor->PeekGear(Index, Item, Price)) { Notify(EDLInvResult::NotFound); return; }
	if (Gold < Price) { Notify(EDLInvResult::NotEnoughGold); return; }
	if (GetFreeSlots(EDLBag::Gear) <= 0) { Notify(EDLInvResult::BagFull); return; }
	if (!Vendor->TakeGear(Index, Item)) { Notify(EDLInvResult::NotFound); return; }
	SpendGold(Price);
	AddEntry(FDLInventoryEntry::MakeGear(Item), true);
}

void UDLInventoryComponent::Server_VendorSell_Implementation(UDLVendorComponent* Vendor, FGuid EntryId, int32 Count)
{
	if (!IsHeroAlive()) { Notify(EDLInvResult::Dead); return; }
	if (!VendorInRange(Vendor) || !Vendor->BuysItems()) { Notify(EDLInvResult::TooFar); return; }
	FDLInventoryEntry E;
	if (!FindEntry(EntryId, E)) { Notify(EDLInvResult::NotFound); return; }
	if (E.IsEquipped()) { Notify(EDLInvResult::Invalid, LOCTEXT("TakeOff", "Take it off first")); return; }
	const int32 N = E.IsStack() ? FMath::Clamp(Count, 1, E.Count) : 1;
	const int64 Price = GetSellPrice(E, N);
	FDLInventoryEntry Removed;
	if (!RemoveEntry(EntryId, N, &Removed)) { Notify(E.bTradeLocked ? EDLInvResult::Locked : EDLInvResult::Invalid); return; }
	AddGold(Price, TEXT("VendorSell"));
	PushBuyback(Removed, Price);
	// Quests: "Sell <item>" steps, by the item's table id as for Equip (AnyItem matches any).
	UDLQuestEvents::ReportEvent(Cast<APlayerState>(GetOwner()), TEXT("Sell"), E.Kind == EDLEntryKind::Gear ? E.Item.BaseId : E.StackId, N);
}

void UDLInventoryComponent::Server_VendorSellJunk_Implementation(UDLVendorComponent* Vendor)
{
	if (!IsHeroAlive()) { Notify(EDLInvResult::Dead); return; }
	if (!VendorInRange(Vendor) || !Vendor->BuysItems()) { Notify(EDLInvResult::TooFar); return; }
	TArray<FGuid> Ids;
	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (!E.IsEquipped() && !E.bTradeLocked && (E.bJunk || UDLInventoryRules::MatchesJunkRules(E, JunkRules))) Ids.Add(E.EntryId);
	}
	int64 Total = 0;
	bBatching = true;
	for (const FGuid& Id : Ids)
	{
		FDLInventoryEntry E;
		if (!FindEntry(Id, E)) continue;
		const int64 Price = GetSellPrice(E, E.IsStack() ? E.Count : 1);
		FDLInventoryEntry Removed;
		if (RemoveEntry(Id, E.IsStack() ? E.Count : 1, &Removed))
		{
			Total += Price;
			PushBuyback(Removed, Price);
			UDLQuestEvents::ReportEvent(Cast<APlayerState>(GetOwner()), TEXT("Sell"), E.Kind == EDLEntryKind::Gear ? E.Item.BaseId : E.StackId, E.IsStack() ? E.Count : 1);
		}
	}
	bBatching = false;
	Changed();
	if (Total > 0)
	{
		AddGold(Total, TEXT("VendorSellJunk"));
		Notify(EDLInvResult::Ok, FText::Format(LOCTEXT("SoldJunk", "Sold {0} junk for {1} gold"), FText::AsNumber(Ids.Num()), FText::AsNumber(Total)));
	}
}

void UDLInventoryComponent::Server_VendorBuyback_Implementation(UDLVendorComponent* Vendor, int32 Index)
{
	if (!VendorInRange(Vendor)) { Notify(EDLInvResult::TooFar); return; }
	if (!Buyback.IsValidIndex(Index)) { Notify(EDLInvResult::NotFound); return; }
	const FDLBuybackEntry B = Buyback[Index];
	if (Gold < B.Price) { Notify(EDLInvResult::NotEnoughGold); return; }
	if (!CanFit({ B.Entry })) { Notify(EDLInvResult::BagFull); return; }
	SpendGold(B.Price);
	Buyback.RemoveAt(Index);
	AddEntry(B.Entry, false);
}

// ================================================================================================ grave (core-systems)

void UDLInventoryComponent::TakeAllItemsForGrave(TArray<FInstancedStruct>& OutItems, int64& OutGold)
{
	if (!GetOwner()->HasAuthority()) return;

	// Relics on the bar are items too.
	if (UDLRelicBarComponent* Bar = UDLRelicBarComponent::FindFor(GetOwner()))
	{
		for (const FDLRelicSlot& S : Bar->TakeAllForGrave())
		{
			if (!S.Skill.IsNone()) OutItems.Add(FInstancedStruct::Make(FDLInventoryEntry::MakeRelic(S.Skill, S.CooldownLeft, S.ItemId)));
		}
	}

	UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>();
	for (FDLInventoryEntry E : List.Entries)
	{
		if (IsLockedSlot(E.GetEquipSlot())) // base underwear: never in a grave; the next hero gets a new one
		{
			if (LD) LD->ReleaseUniqueId(E.EntryId);
			continue;
		}
		E.bTradeLocked = false;
		E.bNew = false;
		E.Bag = FDLInventoryEntry::HomeBagFor(E.Kind);
		if (LD && !E.IsStack()) LD->ReleaseUniqueId(E.EntryId);
		OutItems.Add(FInstancedStruct::Make(E));
	}
	List.Entries.Reset();
	List.MarkArrayDirty();
	OutGold = Gold;
	Gold = 0;
	OnRep_Gold();
	LegendaryDryDrops = 0;
	Buyback.Reset();
	RefreshEquipmentEffects(); // strips the gear GE, weapon spells, mount and visuals
	OnInventoryChanged.Broadcast();
}

bool UDLInventoryComponent::GiveItemFromGrave(const FInstancedStruct& Item)
{
	bool bGiven = false;
	if (const FDLInventoryEntry* E = Item.GetPtr<FDLInventoryEntry>()) bGiven = AddEntry(*E, true);
	else if (const FDLItemInstance* I = Item.GetPtr<FDLItemInstance>()) bGiven = AddEntry(FDLInventoryEntry::MakeGear(*I), true);
	else if (const FDLMountInstance* M = Item.GetPtr<FDLMountInstance>()) bGiven = AddEntry(FDLInventoryEntry::MakeMount(*M), true);
	if (bGiven) { UDLSocialEvents::ReportStat(GetOwner(), TEXT("GraveItemsLooted"), 1); }   // social stat (grave loot)
	return bGiven;
}

void UDLInventoryComponent::GiveGoldFromGrave(int64 InGold)
{
	AddGold(InGold, TEXT("Grave"));
}

bool UDLInventoryComponent::CanBreakOnDeath(const FInstancedStruct& Item) const
{
	// Whitie: 20% per item, any rarity. Quest items never break (they'd soft-lock a quest chain).
	if (const FDLInventoryEntry* E = Item.GetPtr<FDLInventoryEntry>())
	{
		if (E->Kind == EDLEntryKind::Gear && E->Item.BaseId == BaseUnderwearId) return false;
		if (E->Kind == EDLEntryKind::Stack && E->StackId.ToString().StartsWith(TEXT("Quest_"))) return false;
		// HF1: the 54 quest items (Item_Ember_1, Item_SpireKey ...) are DT_SpecialDrops rows with Kind QuestItem.
		if (E->Kind == EDLEntryKind::Stack)
		{
			const UDataTable* Special = UDLInventorySettings::Get()->SpecialDrops.LoadSynchronous();
			const FDLSpecialDropRow* Row = Special ? Special->FindRow<FDLSpecialDropRow>(E->StackId, TEXT("CanBreakOnDeath"), false) : nullptr;
			if (Row && Row->Kind.Equals(TEXT("QuestItem"), ESearchCase::IgnoreCase)) return false;
		}
	}
	return true;
}

// ================================================================================================ crafting bridge

bool UDLInventoryComponent::RemoveStack(FName StackId, int32 Count, int32 Level)
{
	if (CountStackTotal(StackId, Level) < Count) return false;
	int32 Left = Count;
	bBatching = true;
	// Smallest stacks first so the bag stays tidy.
	TArray<FDLInventoryEntry> Matches;
	for (const FDLInventoryEntry& E : List.Entries)
	{
		if (E.Kind == EDLEntryKind::Stack && E.StackId == StackId && (Level < 0 || E.StackLevel == Level) && !E.bTradeLocked) Matches.Add(E);
	}
	Matches.Sort([](const FDLInventoryEntry& A, const FDLInventoryEntry& B) { return A.Count < B.Count; });
	for (const FDLInventoryEntry& E : Matches)
	{
		if (Left <= 0) break;
		const int32 Take = FMath::Min(Left, E.Count);
		RemoveEntry(E.EntryId, Take);
		Left -= Take;
	}
	bBatching = false;
	Changed();
	return Left <= 0;
}

void UDLInventoryComponent::AddStack(FName StackId, int32 Count, int32 Level)
{
	AddOrDrop(FDLInventoryEntry::MakeStack(StackId, Count, Level));
}

bool UDLInventoryComponent::GetItem(const FGuid& ItemId, FDLItemInstance& OutItem) const
{
	FDLInventoryEntry E;
	// Trade-locked items are refused here so crafting fails before anything is paid or given (no dupes while offered).
	// Base underwear is never improved (enchant, rarity, sockets): refused here, before anything is paid.
	if (FindEntry(ItemId, E) && E.Kind == EDLEntryKind::Gear && !E.bTradeLocked && E.Item.BaseId != BaseUnderwearId) { OutItem = E.Item; return true; }
	return false;
}

bool UDLInventoryComponent::UpdateItem(const FDLItemInstance& Item)
{
	FDLInventoryEntry* E = FindMutable(Item.ItemId);
	if (!E || E->Kind != EDLEntryKind::Gear || E->bTradeLocked || E->Item.BaseId == BaseUnderwearId) return false;
	// Gem XP ticks on every kill: when only Gems[i].XP changed, skip the gear effect / weapon spell refresh
	// (re-granting weapon spells mid-fight cancels them). A gem level-up changes Level and still refreshes.
	bool bOnlyGemXP = E->Item.Gems.Num() == Item.Gems.Num();
	if (bOnlyGemXP)
	{
		FDLItemInstance Probe = Item;
		for (int32 GemIdx = 0; GemIdx < Probe.Gems.Num(); ++GemIdx) Probe.Gems[GemIdx].XP = E->Item.Gems[GemIdx].XP;
		bOnlyGemXP = FDLItemInstance::StaticStruct()->CompareScriptStruct(&Probe, &E->Item, PPF_None);
	}
	E->Item = Item;
	MarkDirty(*E);
	Changed(E->IsEquipped() && !bOnlyGemXP);
	return true;
}

bool UDLInventoryComponent::IsEquipped(const FGuid& ItemId) const
{
	FDLInventoryEntry E;
	return FindEntry(ItemId, E) && E.IsEquipped();
}

void UDLInventoryComponent::GetEquippedItemIds(TArray<FGuid>& OutIds) const
{
	for (const FDLInventoryEntry& E : List.Entries) { if (E.IsEquipped()) OutIds.Add(E.EntryId); }
}

int32 UDLInventoryComponent::GetGemCount() const { return GetUsedSlots(EDLBag::Gems); }

bool UDLInventoryComponent::GetGem(int32 Index, FDLSocketedGem& OutGem) const
{
	// Index = position in the pouch sorted by cell (what the gem UI shows).
	const TArray<FDLInventoryEntry> Gems = GetBag(EDLBag::Gems);
	if (!Gems.IsValidIndex(Index) || Gems[Index].bTradeLocked) return false; // offered in a trade: not usable
	OutGem = Gems[Index].Gem;
	return true;
}

bool UDLInventoryComponent::RemoveGemAt(int32 Index)
{
	const TArray<FDLInventoryEntry> Gems = GetBag(EDLBag::Gems);
	return Gems.IsValidIndex(Index) && RemoveEntry(Gems[Index].EntryId, 1);
}

// ================================================================================================ save

FDLInventorySaveData UDLInventoryComponent::ExportSave() const
{
	FDLInventorySaveData S;
	S.Entries = List.Entries;
	for (FDLInventoryEntry& E : S.Entries) { E.bNew = false; E.bTradeLocked = false; }
	S.Gold = Gold;
	S.LegendaryDryDrops = LegendaryDryDrops;
	S.JunkRules = JunkRules;
	S.bHideHelmet = bHideHelmet;
	S.bHideCoat = bHideCoat;
	return S;
}

void UDLInventoryComponent::ImportSave(const FDLInventorySaveData& Save)
{
	if (!GetOwner()->HasAuthority()) return;
	UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>();
	List.Entries.Reset();
	TSet<TPair<uint8, int32>> UsedCells;
	TSet<FGuid> Ids;
	for (FDLInventoryEntry E : Save.Entries)
	{
		if (!E.EntryId.IsValid() || Ids.Contains(E.EntryId)) continue;        // corrupted / duplicated rows are dropped
		if (!E.IsStack() && LD && !LD->ClaimUniqueId(E.EntryId, this)) continue;
		Ids.Add(E.EntryId);
		E.bNew = false;
		E.bTradeLocked = false;
		if (E.Bag != EDLBag::Materials)
		{
			const TPair<uint8, int32> Key((uint8)E.Bag, E.SlotIndex);
			const bool bBadCell = E.Bag != EDLBag::Equipped && (E.SlotIndex < 0 || E.SlotIndex >= GetBagSize(E.Bag));
			if (UsedCells.Contains(Key) || bBadCell) { E.Bag = FDLInventoryEntry::HomeBagFor(E.Kind); E.SlotIndex = INDEX_NONE; }
		}
		List.Entries.Add(E);
		if (E.SlotIndex != INDEX_NONE) UsedCells.Add(TPair<uint8, int32>((uint8)E.Bag, E.SlotIndex));
	}
	for (FDLInventoryEntry& E : List.Entries)
	{
		if (E.Bag != EDLBag::Materials && E.SlotIndex == INDEX_NONE) E.SlotIndex = FindFreeCell(E.Bag); // still -1 if the bag shrank: kept, shown at the end
	}
	List.MarkArrayDirty();
	Gold = FMath::Max<int64>(0, Save.Gold);
	OnRep_Gold();
	LegendaryDryDrops = Save.LegendaryDryDrops;
	JunkRules = Save.JunkRules;
	bHideHelmet = Save.bHideHelmet;
	bHideCoat = Save.bHideCoat;
	RefreshEquipmentEffects();
	PushPotionCount();
	OnInventoryChanged.Broadcast();
}

void UDLInventoryComponent::ResetForNewLife(int64 StartingGold)
{
	if (!GetOwner()->HasAuthority()) return;
	if (UDLLootDistributionSubsystem* LD = GetWorld()->GetSubsystem<UDLLootDistributionSubsystem>())
	{
		for (const FDLInventoryEntry& E : List.Entries) { if (!E.IsStack()) LD->ReleaseUniqueId(E.EntryId); }
	}
	List.Entries.Reset();
	List.MarkArrayDirty();
	Gold = StartingGold;
	OnRep_Gold();
	LegendaryDryDrops = 0;
	Cooldowns.Reset();
	Buyback.Reset();
	RefreshEquipmentEffects();
	OnInventoryChanged.Broadcast();
}

#undef LOCTEXT_NAMESPACE
