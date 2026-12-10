#include "Abilities/DLRelicBarComponent.h"
#include "Abilities/DLSkillComponent.h"
#include "Abilities/DLSkillDataSubsystem.h"
#include "Abilities/DLAbilityTags.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Net/UnrealNetwork.h"
#include "Inventory/DLInventoryComponent.h"

#define LOCTEXT_NAMESPACE "DLRelics"

UDLRelicBarComponent::UDLRelicBarComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	Slots.SetNum(NumSlots);
}

UDLRelicBarComponent* UDLRelicBarComponent::FindFor(const AActor* Actor)
{
	if (!Actor) { return nullptr; }
	if (UDLRelicBarComponent* C = Actor->FindComponentByClass<UDLRelicBarComponent>()) { return C; }
	if (const APawn* P = Cast<APawn>(Actor); P && P->GetPlayerState()) { return P->GetPlayerState()->FindComponentByClass<UDLRelicBarComponent>(); }
	return nullptr;
}

void UDLRelicBarComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLRelicBarComponent, Slots, COND_OwnerOnly);
}

UDLSkillComponent* UDLRelicBarComponent::GetSkills() const { return UDLSkillComponent::FindFor(GetOwner()); }

bool UDLRelicBarComponent::CanSwapNow() const
{
	const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
	if (!ASC) { if (const APlayerState* PS = Cast<APlayerState>(GetOwner())) { ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(PS->GetPawn()); } }
	return !ASC || !ASC->HasMatchingGameplayTag(DLAbilityTags::State_InCombat);
}

FText UDLRelicBarComponent::GetEquipBlockReason(FName Skill, int32 SlotIndex) const
{
	if (!Slots.IsValidIndex(SlotIndex)) { return LOCTEXT("BadSlot", "No such slot."); }
	if (!CanSwapNow()) { return LOCTEXT("InCombat", "Can't change relics in combat."); }
	const UDLSkillDataSubsystem* Data = UDLSkillDataSubsystem::Get(this);
	const FDLSkillTuningRow* T = Data ? Data->GetTuning(Skill) : nullptr;
	if (!T || T->Source != EDLSkillSource::Relic) { return LOCTEXT("NotRelic", "Only relic spells go on the relic bar."); }
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		if (i != SlotIndex && Slots[i].Skill == Skill) { return LOCTEXT("Dupe", "That relic is already on the bar."); }
	}
	return FText::GetEmpty();
}

void UDLRelicBarComponent::Server_Equip_Implementation(int32 SlotIndex, FName Skill, FGuid ItemId, float CooldownLeft)
{
	if (!GetEquipBlockReason(Skill, SlotIndex).IsEmpty()) { return; }
	// Never trust the client: the item must be a relic of that skill in this player's bag, and its cooldown is the
	// server's copy (else any junk entry becomes any relic, and cooldowns reset).
	{
		const UDLInventoryComponent* Inv = UDLInventoryComponent::FindFor(GetOwner());
		FDLInventoryEntry E;
		if (!Inv || !Inv->FindEntry(ItemId, E) || E.Kind != EDLEntryKind::Relic || E.RelicSkill != Skill || E.bTradeLocked) { return; }
		CooldownLeft = E.RelicCooldownLeft;
	}
	RevokeSlot(SlotIndex, true); // the old relic goes back to the inventory with its cooldown
	FDLRelicSlot& S = Slots[SlotIndex];
	S.Skill = Skill;
	S.ItemId = ItemId;
	S.CooldownLeft = FMath::Max(0.f, CooldownLeft);
	GrantSlot(SlotIndex);
	OnRelicMoved.Broadcast(SlotIndex, S, true);
	OnRep_Slots();
}

void UDLRelicBarComponent::Server_Unequip_Implementation(int32 SlotIndex)
{
	if (!Slots.IsValidIndex(SlotIndex) || Slots[SlotIndex].Skill.IsNone() || !CanSwapNow()) { return; }
	RevokeSlot(SlotIndex, true);
	OnRep_Slots();
}

void UDLRelicBarComponent::Server_Swap_Implementation(int32 A, int32 B)
{
	if (A == B || !Slots.IsValidIndex(A) || !Slots.IsValidIndex(B) || !CanSwapNow()) { return; }
	UDLSkillComponent* Skills = GetSkills();
	if (Skills)
	{
		// Keep the cooldowns: pull both out, swap, put both back.
		if (!Slots[A].Skill.IsNone()) { Slots[A].CooldownLeft = Skills->RevokeItemSkill(UDLSkillComponent::FirstRelicInput + A); }
		if (!Slots[B].Skill.IsNone()) { Slots[B].CooldownLeft = Skills->RevokeItemSkill(UDLSkillComponent::FirstRelicInput + B); }
	}
	Slots.Swap(A, B);
	GrantSlot(A);
	GrantSlot(B);
	OnRep_Slots();
}

void UDLRelicBarComponent::GrantSlot(int32 SlotIndex)
{
	const FDLRelicSlot& S = Slots[SlotIndex];
	if (S.Skill.IsNone()) { return; }
	if (UDLSkillComponent* Skills = GetSkills())
	{
		Skills->GrantItemSkill(S.Skill, UDLSkillComponent::FirstRelicInput + SlotIndex, S.ItemId, S.CooldownLeft);
	}
}

void UDLRelicBarComponent::RevokeSlot(int32 SlotIndex, bool bNotifyInventory)
{
	FDLRelicSlot& S = Slots[SlotIndex];
	if (S.Skill.IsNone()) { return; }
	if (UDLSkillComponent* Skills = GetSkills()) { S.CooldownLeft = Skills->RevokeItemSkill(UDLSkillComponent::FirstRelicInput + SlotIndex); }
	const FDLRelicSlot Old = S;
	S = FDLRelicSlot();
	if (bNotifyInventory) { OnRelicMoved.Broadcast(SlotIndex, Old, false); }
}

TArray<FDLRelicSlot> UDLRelicBarComponent::TakeAllForGrave()
{
	TArray<FDLRelicSlot> Out;
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		if (Slots[i].Skill.IsNone()) { continue; }
		if (UDLSkillComponent* Skills = GetSkills()) { Slots[i].CooldownLeft = Skills->RevokeItemSkill(UDLSkillComponent::FirstRelicInput + i); }
		Out.Add(Slots[i]);
		Slots[i] = FDLRelicSlot();
	}
	OnRep_Slots();
	return Out;
}

TArray<FDLRelicSlot> UDLRelicBarComponent::ExportSave() const
{
	TArray<FDLRelicSlot> Out = Slots;
	if (const UDLSkillComponent* Skills = GetSkills())
	{
		for (int32 i = 0; i < Out.Num(); ++i)
		{
			if (Out[i].Skill.IsNone()) { continue; }
			float Rem = 0.f, Dur = 0.f;
			Skills->GetCooldown(Out[i].Skill, UDLSkillComponent::FirstRelicInput + i, Rem, Dur);
			Out[i].CooldownLeft = Rem;
		}
	}
	return Out;
}

void UDLRelicBarComponent::ImportSave(const TArray<FDLRelicSlot>& Saved)
{
	for (int32 i = 0; i < NumSlots; ++i) { RevokeSlot(i, false); }
	for (int32 i = 0; i < NumSlots && i < Saved.Num(); ++i) { Slots[i] = Saved[i]; GrantSlot(i); }
	OnRep_Slots();
}

void UDLRelicBarComponent::RefreshGranted()
{
	// The skill component re-grants everything it knows; only fill slots it lost (e.g. imported before the ASC existed).
	const UDLSkillComponent* Skills = GetSkills();
	for (int32 i = 0; i < NumSlots; ++i)
	{
		if (Skills && !Slots[i].Skill.IsNone() && Skills->GetSkillInSlot(UDLSkillComponent::FirstRelicInput + i) != Slots[i].Skill) { GrantSlot(i); }
	}
}

void UDLRelicBarComponent::OnRep_Slots() { OnRelicBarChanged.Broadcast(); }

#undef LOCTEXT_NAMESPACE
