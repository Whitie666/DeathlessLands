// DeathlessLands - GA_PairedUltimate (C++). Set DT_SkillTuning row "PairedUltimate" AbilityClassOverride to
// /Script/DeathlessLands.DLGameplayAbility_PairedUltimate (or a BP child of it for custom combo deliveries).
//
// Server only. Activated by UDLPairedUltimateComponent after the partner said yes. Timeline (default scene 3.4 s):
//   0.00  meter spent, both heroes Entwined (80% DR, CC immune, skills locked), enemies in 6 m shoved back,
//         scene actor spawned -> slots, montages, camera on every machine. Cue: Paired.Start (rose-gold ring)
//   ~2.7  burst: the combo of the two ultimate themes (DT_PairedCombos), half the damage from each hero's ASC,
//         plus Heartbound on both (15 s: +15% damage, +5% lifesteal, +15% DR while within 15 m of each other)
//   3.4   scene ends, 0.45 s blend out, cooldowns: each hero 120 s, the pair 300 s
// Abort (either hero downed / dead / gone before the burst): blend out at once, 50% meter refunded, no cooldowns.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "PairedUltimate/DLPairedTypes.h"
#include "DLGameplayAbility_PairedUltimate.generated.h"

class ADLPairedScene;
class UAbilitySystemComponent;

UCLASS(Blueprintable)
class DEATHLESSLANDS_API UDLGameplayAbility_PairedUltimate : public UGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGameplayAbility_PairedUltimate();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	UFUNCTION(BlueprintPure, Category = "Paired") APawn* GetPartnerPawn() const { return Partner.Get(); }
	UFUNCTION(BlueprintPure, Category = "Paired") FName GetComboRow() const { return ComboRow; }

protected:
	/**
	 * BP hook for bespoke combos (Summon / Barrier / Shards with a SpawnClass, or anything special).
	 * Return true if you delivered the damage yourself. C++ still applies Heartbound, shields, heals and buffs.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = "Paired")
	bool K2_DeliverCombo(FName Row, FVector ComboCenter, APawn* Lead, APawn* Follow);
	virtual bool K2_DeliverCombo_Implementation(FName Row, FVector ComboCenter, APawn* Lead, APawn* Follow) { return false; }

private:
	void OnImpact();
	void OnSceneEnd();
	void Abort();
	void OnLifeTagChanged(const FGameplayTag Tag, int32 Count);

	void ApplyEntwined(UAbilitySystemComponent* ASC, bool bOn);
	void ShoveEnemies(const FVector& Center);
	void DeliverCombo(const FDLPairedComboRow& Combo, const FVector& Center);
	void HitFrom(APawn* Source, const FDLPairedComboRow& Combo, const FVector& Center, float DamageShare, bool bDisplace);
	void ApplyBuffs(const FDLPairedComboRow& Combo, APawn* Source, APawn* Target);

	TWeakObjectPtr<APawn> Me;
	TWeakObjectPtr<APawn> Partner;
	TWeakObjectPtr<APlayerState> PartnerPS;
	TWeakObjectPtr<ADLPairedScene> Scene;
	FName SceneRow;
	FName ComboRow;
	FVector Center = FVector::ZeroVector;
	bool bBurstDone = false;
	bool bEnding = false;
	TMap<TWeakObjectPtr<UAbilitySystemComponent>, FActiveGameplayEffectHandle> EntwinedHandles;
	TArray<TPair<TWeakObjectPtr<UAbilitySystemComponent>, FDelegateHandle>> TagWatches;
	FTimerHandle ImpactTimer;
	FTimerHandle EndTimer;
	/** Last scene per pair (server memory) so the same two don't see the same animation twice in a row. */
	static TMap<FString, FName> LastSceneByPair;
};
