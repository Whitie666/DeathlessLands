#include "Crafting/DLCraftingWidgetBase.h"
#include "Crafting/DLCraftingComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"

UDLCraftingComponent* UDLCraftingWidgetBase::GetCraftingComponent() const
{
	const APlayerController* PC = GetOwningPlayer();
	return PC ? PC->FindComponentByClass<UDLCraftingComponent>() : nullptr;
}

UDLCraftingSubsystem* UDLCraftingWidgetBase::GetCrafting() const
{
	return GetWorld() ? GetWorld()->GetSubsystem<UDLCraftingSubsystem>() : nullptr;
}

void UDLCraftingWidgetBase::NativeConstruct()
{
	Super::NativeConstruct();
	if (UDLCraftingComponent* C = GetCraftingComponent()) C->OnCraftOutcome.AddUniqueDynamic(this, &UDLCraftingWidgetBase::HandleOutcome);
}

void UDLCraftingWidgetBase::NativeDestruct()
{
	if (UDLCraftingComponent* C = GetCraftingComponent()) C->OnCraftOutcome.RemoveDynamic(this, &UDLCraftingWidgetBase::HandleOutcome);
	Super::NativeDestruct();
}

void UDLCraftingWidgetBase::HandleOutcome(const FDLCraftOutcome& Outcome)
{
	OnOutcome(Outcome);
}

TArray<float> UDLCraftingWidgetBase::GetForgeOdds(FName RecipeId) const
{
	const UDLCraftingSubsystem* S = GetCrafting();
	return S ? S->GetForgeOdds(RecipeId) : TArray<float>();
}

FDLMaterialNeeds UDLCraftingWidgetBase::GetForgeNeeds(FName RecipeId, bool bSurprise, int32 HeroLevel) const
{
	const UDLCraftingSubsystem* S = GetCrafting();
	return S ? S->GetForgeNeeds(RecipeId, bSurprise, HeroLevel) : FDLMaterialNeeds();
}

FDLMaterialNeeds UDLCraftingWidgetBase::GetActionNeeds(EDLCraftAction Action, const FDLItemInstance& Item, int32 HeroLevel, FName DefenseId, int32 StoneLevel) const
{
	const UDLCraftingSubsystem* S = GetCrafting();
	return S ? S->GetActionNeeds(Action, Item, HeroLevel, DefenseId, StoneLevel) : FDLMaterialNeeds();
}

float UDLCraftingWidgetBase::GetEnchantChance(int32 CurrentEnchantLevel) const
{
	const UDLCraftingSubsystem* S = GetCrafting();
	return S ? S->GetEnchantChance(CurrentEnchantLevel) : 0.f;
}

FText UDLCraftingWidgetBase::GetGemDescription(const FDLSocketedGem& Gem) const
{
	const UDLCraftingSubsystem* S = GetCrafting();
	return S ? S->GetGemDescription(Gem) : FText::GetEmpty();
}

float UDLCraftingWidgetBase::GetGemProgress(const FDLSocketedGem& Gem) const
{
	const UDLCraftingSubsystem* S = GetCrafting();
	const int64 Need = S ? S->GetGemXPToNext(Gem.Level) : 0;
	return Need > 0 ? FMath::Clamp(static_cast<float>(static_cast<double>(Gem.XP) / Need), 0.f, 1.f) : 1.f;
}

bool UDLCraftingWidgetBase::IsStationInRange(EDLCraftStation Station) const
{
	const UDLCraftingComponent* C = GetCraftingComponent();
	return C && EnumHasAnyFlags(C->GetStationsInRange(), Station);
}

void UDLCraftingWidgetBase::Forge(const FDLForgeRequest& Request)
{
	if (UDLCraftingComponent* C = GetCraftingComponent()) C->RequestForge(Request);
}

void UDLCraftingWidgetBase::Craft(const FDLCraftRequest& Request)
{
	if (UDLCraftingComponent* C = GetCraftingComponent()) C->RequestCraft(Request);
}
