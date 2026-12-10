#include "Crafting/DLDungeonLockoutComponent.h"
#include "Crafting/DLCraftingSubsystem.h"
#include "Social/DLSocialEvents.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"

UDLDungeonLockoutComponent::UDLDungeonLockoutComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UDLDungeonLockoutComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UDLDungeonLockoutComponent, Entries, COND_OwnerOnly);
}

void UDLDungeonLockoutComponent::Prune()
{
	const int64 Now = FDateTime::UtcNow().GetTicks();
	Entries.RemoveAll([Now](const FDLLockoutEntry& E) { return E.ExpiresUtcTicks <= Now; });
}

void UDLDungeonLockoutComponent::StartLockout(FName DungeonId, bool bRaid)
{
	const UDLCraftingSubsystem* S = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
	const double Hours = bRaid ? 24.0 * (S ? S->GetGlobal(TEXT("RaidLockoutDays"), 7.f) : 7.f)
		: (S ? S->GetGlobal(TEXT("StaticDungeonLockoutHours"), 24.f) : 24.f);
	Prune();
	Entries.RemoveAll([&](const FDLLockoutEntry& E) { return E.DungeonId == DungeonId; });
	FDLLockoutEntry E;
	E.DungeonId = DungeonId;
	E.bRaid = bRaid;
	E.ExpiresUtcTicks = (FDateTime::UtcNow() + FTimespan::FromHours(Hours)).GetTicks();
	Entries.Add(E);
	OnLockoutsChanged.Broadcast();
	// Social stats (README part B): a lockout starts when the hero loots the final chest / raid boss = a clear.
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		UDLSocialEvents::ReportStat(GetOwner(), bRaid ? FName(TEXT("RaidsCleared")) : FName(TEXT("DungeonsCleared")), 1);
	}
}

void UDLDungeonLockoutComponent::ClearLockout(FName DungeonId)
{
	if (Entries.RemoveAll([&](const FDLLockoutEntry& E) { return E.DungeonId == DungeonId; }) > 0) OnLockoutsChanged.Broadcast();
}

bool UDLDungeonLockoutComponent::IsLockedOut(FName DungeonId) const
{
	return GetRemaining(DungeonId) > FTimespan::Zero();
}

bool UDLDungeonLockoutComponent::IsRaid(FName DungeonId) const
{
	const FDLLockoutEntry* E = Entries.FindByPredicate([&](const FDLLockoutEntry& X) { return X.DungeonId == DungeonId; });
	return E && E->bRaid;
}

FTimespan UDLDungeonLockoutComponent::GetRemaining(FName DungeonId) const
{
	const FDLLockoutEntry* E = Entries.FindByPredicate([&](const FDLLockoutEntry& X) { return X.DungeonId == DungeonId; });
	if (!E) return FTimespan::Zero();
	const FTimespan Left = FDateTime(E->ExpiresUtcTicks) - FDateTime::UtcNow();
	return Left > FTimespan::Zero() ? Left : FTimespan::Zero();
}

void UDLDungeonLockoutComponent::SetEntries(const TArray<FDLLockoutEntry>& InEntries)
{
	Entries = InEntries;
	Prune();
	OnLockoutsChanged.Broadcast();
}

void UDLDungeonLockoutComponent::OnRep_Entries()
{
	OnLockoutsChanged.Broadcast();
}
