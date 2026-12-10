// DeathlessLands - support gems -> skills. Add to the hero Character (next to its AbilitySystemComponent).
//
// Server: the equipment code calls RebuildFromEquipped(EquippedItems) whenever gear, gems or a link changes.
// Everyone: the GAS ability code asks for the mods of the skill it is activating:
//
//   const UDLSkillSupportComponent* Sup = Hero->FindComponentByClass<UDLSkillSupportComponent>();
//   const float Area   = 1.f + Sup->GetModValue(SkillId, "AreaPct") / 100.f;           // visuals scale with it
//   const float Mana   = BaseMana * Sup->GetManaMultiplier(SkillId);                    // gem multipliers x Mana Discount
//   const int32 Chains = (int32)Sup->GetModValue(SkillId, "ChainCount");
//   Sup->ApplyToSpec(DamageSpecHandle, SkillId);   // SetByCaller "Support.<Key>" + Support.Gem.* asset tags
//
// Mod keys are the Mod*Key columns of DT_SupportGems (AreaPct, AddedFirePct, EchoCount, LeechPct, CooldownPct, ...).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayEffectTypes.h"
#include "Crafting/DLCraftingTypes.h"
#include "DLSkillSupportComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnSupportsChanged);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLSkillSupportComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UDLSkillSupportComponent();

	/** Server. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Gems")
	void RebuildFromEquipped(const TArray<FDLItemInstance>& EquippedItems);

	UFUNCTION(BlueprintPure, Category = "Gems")
	bool GetSupports(FName SkillId, FDLSkillSupportMods& Out) const;

	UFUNCTION(BlueprintPure, Category = "Gems")
	float GetModValue(FName SkillId, FName Key, float Default = 0.f) const;

	/** Product of the linked gems' mana multipliers, then x (1 + ManaCostPct/100). Never below 0. */
	UFUNCTION(BlueprintPure, Category = "Gems")
	float GetManaMultiplier(FName SkillId) const;

	UFUNCTION(BlueprintPure, Category = "Gems")
	bool HasSupport(FName SkillId, FGameplayTag GemTag) const;

	/** Puts every mod on the spec as SetByCaller "Support.<Key>" and adds the Support.Gem.* tags as dynamic asset tags. */
	UFUNCTION(BlueprintCallable, Category = "Gems")
	void ApplyToSpec(FGameplayEffectSpecHandle SpecHandle, FName SkillId) const;

	UFUNCTION(BlueprintPure, Category = "Gems")
	const TArray<FDLSkillSupportMods>& GetAllSupports() const { return Supports; }

	UPROPERTY(BlueprintAssignable, Category = "Gems")
	FDLOnSupportsChanged OnSupportsChanged;

protected:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	UFUNCTION() void OnRep_Supports();
	const FDLSkillSupportMods* Find(FName SkillId) const;

	UPROPERTY(ReplicatedUsing = OnRep_Supports)
	TArray<FDLSkillSupportMods> Supports;
};
