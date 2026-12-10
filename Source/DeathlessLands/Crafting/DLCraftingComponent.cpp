#include "Crafting/DLCraftingComponent.h"
#include "Crafting/DLCraftingSubsystem.h"
#include "Crafting/DLCraftingSettings.h"
#include "Crafting/DLCraftingInventory.h"
#include "Crafting/DLDungeonLockoutComponent.h"
#include "Quests/DLQuestEvents.h"
#include "Social/DLSocialEvents.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"

namespace DLCraftComp
{
	static IDLCraftingInventory* FromActor(AActor* A)
	{
		if (!A) return nullptr;
		if (IDLCraftingInventory* I = Cast<IDLCraftingInventory>(A)) return I;
		for (UActorComponent* C : A->GetComponents())
		{
			if (IDLCraftingInventory* I = Cast<IDLCraftingInventory>(C)) return I;
		}
		return nullptr;
	}
}

UDLCraftingComponent::UDLCraftingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

APawn* UDLCraftingComponent::GetHeroPawn() const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (PC) { return PC->GetPawn(); }
	return Cast<APawn>(GetOwner());
}

IDLCraftingInventory* UDLCraftingComponent::FindInventory() const
{
	if (IDLCraftingInventory* I = DLCraftComp::FromActor(GetHeroPawn())) return I;
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	return PC ? DLCraftComp::FromActor(PC->PlayerState) : nullptr;
}

UDLDungeonLockoutComponent* UDLCraftingComponent::FindLockouts() const
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (PC && PC->PlayerState)
	{
		if (UDLDungeonLockoutComponent* L = PC->PlayerState->FindComponentByClass<UDLDungeonLockoutComponent>()) return L;
	}
	const APawn* P = GetHeroPawn();
	return P ? P->FindComponentByClass<UDLDungeonLockoutComponent>() : nullptr;
}

EDLCraftStation UDLCraftingComponent::GetStationsInRange() const
{
	const APawn* P = GetHeroPawn();
	const UDLCraftingSubsystem* S = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
	if (!P || !S) return EDLCraftStation::None;
	return S->GetStationsNear(P->GetActorLocation(), GetDefault<UDLCraftingSettings>()->StationRange);
}

bool UDLCraftingComponent::PassSpamGuard()
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (Now - LastRequestTime < MinRequestInterval) return false;
	LastRequestTime = Now;
	return true;
}

void UDLCraftingComponent::Deliver(const FDLCraftOutcome& Outcome)
{
	ClientOutcome(Outcome); // on a listen-server host this runs locally
}

// ---------------------------------------------------------------- requests

void UDLCraftingComponent::RequestForge(const FDLForgeRequest& Request) { ServerForge(Request); }
void UDLCraftingComponent::RequestCraft(const FDLCraftRequest& Request) { ServerCraft(Request); }
void UDLCraftingComponent::RequestOpenGems() { ServerOpenGems(); }

void UDLCraftingComponent::ServerForge_Implementation(const FDLForgeRequest& Request)
{
	if (!PassSpamGuard()) return;
	UDLCraftingSubsystem* S = GetWorld()->GetSubsystem<UDLCraftingSubsystem>();
	IDLCraftingInventory* Inv = FindInventory();
	FDLCraftOutcome Out;
	Out.Action = EDLCraftAction::Forge;
	if (!S || !Inv) { Out.Result = EDLCraftResult::InvalidRequest; Deliver(Out); return; }
	if (!EnumHasAnyFlags(GetStationsInRange(), EDLCraftStation::Blacksmith))
	{
		Out.Result = EDLCraftResult::WrongStation;
		Out.Message = NSLOCTEXT("DLCrafting", "NeedSmith", "Visit the Blacksmith.");
		Deliver(Out);
		return;
	}
	const FDLCraftOutcome Forged = S->Forge(*Inv, Request);
	if (Forged.Result == EDLCraftResult::Success)
	{
		// Quests: "Craft <recipe>" steps (Recipe_Any matches any recipe).
		const APlayerController* CraftPC = Cast<APlayerController>(GetOwner());
		UDLQuestEvents::ReportEvent(CraftPC ? CraftPC->PlayerState.Get() : nullptr, TEXT("Craft"), Request.RecipeId);
	}
	Deliver(Forged);
}

void UDLCraftingComponent::ServerCraft_Implementation(const FDLCraftRequest& Request)
{
	if (!PassSpamGuard()) return;
	UDLCraftingSubsystem* S = GetWorld()->GetSubsystem<UDLCraftingSubsystem>();
	IDLCraftingInventory* Inv = FindInventory();
	if (!S || !Inv)
	{
		FDLCraftOutcome Out;
		Out.Action = Request.Action;
		Deliver(Out);
		return;
	}
	const FDLCraftOutcome Done = S->Perform(*Inv, Request, GetStationsInRange(), FindLockouts());
	if (Done.Action == EDLCraftAction::Enchant && Done.Result == EDLCraftResult::Success)
	{
		// Social stat HighestEnchant (Max), README part B.
		const APlayerController* EnchantPC = Cast<APlayerController>(GetOwner());
		UDLSocialEvents::ReportMax(EnchantPC ? EnchantPC->PlayerState.Get() : GetOwner(), TEXT("HighestEnchant"), Done.EnchantAfter);
	}
	Deliver(Done);
}

void UDLCraftingComponent::ServerOpenGems_Implementation()
{
	UDLCraftingSubsystem* S = GetWorld()->GetSubsystem<UDLCraftingSubsystem>();
	if (IDLCraftingInventory* Inv = FindInventory(); S && Inv) Deliver(S->OpenSupportGems(*Inv));
}

void UDLCraftingComponent::GrantGemXP(int64 HeroXP)
{
	UDLCraftingSubsystem* S = GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
	IDLCraftingInventory* Inv = FindInventory();
	if (!S || !Inv) return;
	TArray<FDLGemLevelUp> Ups;
	S->AwardGemXP(*Inv, HeroXP, Ups);
	if (Ups.Num()) ClientGemLevelUps(Ups);
}

void UDLCraftingComponent::ClientOutcome_Implementation(const FDLCraftOutcome& Outcome)
{
	OnCraftOutcome.Broadcast(Outcome);
}

void UDLCraftingComponent::ClientGemLevelUps_Implementation(const TArray<FDLGemLevelUp>& LevelUps)
{
	OnGemLevelUps.Broadcast(LevelUps);
}
