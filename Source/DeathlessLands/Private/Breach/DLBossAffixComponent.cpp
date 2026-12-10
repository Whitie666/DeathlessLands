#include "Breach/DLBossAffixComponent.h"

#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

UDLBossAffixComponent::UDLBossAffixComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLBossAffixComponent::SetRoll(const FDLBossAffixRoll& InRoll, FName InContext, FName InTier, int32 InSeed)
{
	Roll = InRoll;
	Context = InContext;
	Tier = InTier;
	Seed = InSeed;
	DisplayName = InRoll.DisplayName;
	SubTitle = InRoll.SubTitle;
	NameColour = InRoll.NameColour;
	Hints = InRoll.Hints;
	PrefixId = InRoll.PrefixId;
	SuffixId = InRoll.SuffixId;
	OnRep_Affix();
}

void UDLBossAffixComponent::OnRep_Affix()
{
	OnAffixChanged.Broadcast();
}

void UDLBossAffixComponent::GetLootBonus(const AActor* Boss, float& RarityBonus, float& QuantityBonus, float& GoldMult)
{
	RarityBonus = 0.f;
	QuantityBonus = 0.f;
	GoldMult = 1.f;
	if (const UDLBossAffixComponent* C = Boss ? Boss->FindComponentByClass<UDLBossAffixComponent>() : nullptr)
	{
		RarityBonus = C->Roll.LootRarityBonus;
		QuantityBonus = C->Roll.LootQuantityBonus;
		GoldMult = C->Roll.GoldMult;
	}
}

FText UDLBossAffixComponent::GetBossName(const AActor* Boss, const FText& Fallback)
{
	const UDLBossAffixComponent* C = Boss ? Boss->FindComponentByClass<UDLBossAffixComponent>() : nullptr;
	return (C && !C->DisplayName.IsEmpty()) ? C->DisplayName : Fallback;
}

void UDLBossAffixComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UDLBossAffixComponent, DisplayName);
	DOREPLIFETIME(UDLBossAffixComponent, SubTitle);
	DOREPLIFETIME(UDLBossAffixComponent, NameColour);
	DOREPLIFETIME(UDLBossAffixComponent, Hints);
	DOREPLIFETIME(UDLBossAffixComponent, PrefixId);
	DOREPLIFETIME(UDLBossAffixComponent, SuffixId);
}
