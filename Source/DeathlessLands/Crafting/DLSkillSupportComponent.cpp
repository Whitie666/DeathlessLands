#include "Crafting/DLSkillSupportComponent.h"
#include "Crafting/DLCraftingSubsystem.h"
#include "GameplayEffect.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

UDLSkillSupportComponent::UDLSkillSupportComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLSkillSupportComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLSkillSupportComponent, Supports); // everyone: other clients need area/element changes to draw the spell right
}

void UDLSkillSupportComponent::RebuildFromEquipped(const TArray<FDLItemInstance>& EquippedItems)
{
	const UDLCraftingSubsystem* S = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
	if (!S) return;
	Supports = S->BuildSupportMods(EquippedItems);
	OnSupportsChanged.Broadcast();
}

void UDLSkillSupportComponent::OnRep_Supports()
{
	OnSupportsChanged.Broadcast();
}

const FDLSkillSupportMods* UDLSkillSupportComponent::Find(FName SkillId) const
{
	return Supports.FindByPredicate([&](const FDLSkillSupportMods& M) { return M.SkillId == SkillId; });
}

bool UDLSkillSupportComponent::GetSupports(FName SkillId, FDLSkillSupportMods& Out) const
{
	if (const FDLSkillSupportMods* M = Find(SkillId)) { Out = *M; return true; }
	return false;
}

float UDLSkillSupportComponent::GetModValue(FName SkillId, FName Key, float Default) const
{
	const FDLSkillSupportMods* M = Find(SkillId);
	return M ? M->Get(Key, Default) : Default;
}

float UDLSkillSupportComponent::GetManaMultiplier(FName SkillId) const
{
	const FDLSkillSupportMods* M = Find(SkillId);
	if (!M) return 1.f;
	return FMath::Max(0.f, M->ManaMult * (1.f + M->Get(TEXT("ManaCostPct")) / 100.f));
}

bool UDLSkillSupportComponent::HasSupport(FName SkillId, FGameplayTag GemTag) const
{
	const FDLSkillSupportMods* M = Find(SkillId);
	return M && M->Tags.HasTag(GemTag);
}

void UDLSkillSupportComponent::ApplyToSpec(FGameplayEffectSpecHandle SpecHandle, FName SkillId) const
{
	FGameplayEffectSpec* Spec = SpecHandle.Data.Get();
	const FDLSkillSupportMods* M = Find(SkillId);
	if (!Spec || !M) return;
	for (int32 i = 0; i < M->Keys.Num(); ++i)
	{
		Spec->SetSetByCallerMagnitude(FName(*(TEXT("Support.") + M->Keys[i].ToString())), M->Values[i]);
	}
	Spec->AppendDynamicAssetTags(M->Tags);
}
