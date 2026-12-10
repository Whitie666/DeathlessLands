// DeathlessLands - traversal pack: native Gameplay Effects (R5 fix pack, group 4).
// These replace the GE_* assets listed in the traversal README section 4, so nothing has to be made in the editor.
// They are the defaults of the matching UDLTraversalSettings properties (a BP GE set in Project Settings still wins).
//
//   UDLGE_TraversalFallDamage     Instant   Health -= Life x SetByCaller Data.FallDamagePct (no armor, no shield)
//   UDLGE_TraversalFallStagger    Duration  SetByCaller Data.Seconds (C++ adds State.FallStagger as a granted tag)
//   UDLGE_TraversalFallCripple    Duration  SetByCaller Data.Seconds (C++ adds State.FallCripple as a granted tag)
//   UDLGE_TraversalGliding        Infinite  AttackSpeedPct += (DT_GliderFlight.RangedAttackSpeedMult - 1) x 100
//   UDLGE_TraversalLightning      Instant   Health -= Life x SetByCaller Data.LightningPct
//   UDLGE_TraversalPetDamage      Instant   UDLDamageExecution (C++ sets Data.Damage.WeaponPct = Data.PetDamagePct x 100)
//   UDLGE_TraversalPetHeal        Instant   IncomingHeal += Life x SetByCaller Data.PetHealPct
//   UDLGE_TraversalPetMark        Duration  SetByCaller Data.Duration, DamageReduction -= Data.PetMarkPct x 100
//   UDLGE_TraversalPetGuardian    Infinite  DamageReduction += Data.PetTraitMagnitude x 100 (DT_PetTraits PT_Guardian)
//   UDLGE_TraversalPetScavenger   Infinite  GoldFind and MaterialFind += Data.PetTraitMagnitude x 100 (PT_Scavenger)
#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "GameplayModMagnitudeCalculation.h"
#include "NativeGameplayTags.h"
#include "DLTraversalEffects.generated.h"

namespace DLTraversalEffectTags
{
	DEATHLESSLANDS_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Damage_Source_Pet);   // Damage.Source.Pet (DPS meter split)
}

/**
 * Base MMC for the traversal effects: SetByCaller(DataTag) x Scale (Scale alone when DataTag is empty), optionally x the
 * target's max life (Life).
 * Subclasses only set the members in their constructor.
 */
UCLASS(Abstract) class DEATHLESSLANDS_API UDLMMC_TraversalBase : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	UDLMMC_TraversalBase();
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
protected:
	FGameplayTag DataTag;
	float Scale = 1.f;
	bool bTimesTargetLife = false;
	FGameplayEffectAttributeCaptureDefinition LifeDef;
};

UCLASS() class DEATHLESSLANDS_API UDLMMC_TraversalFallDamage : public UDLMMC_TraversalBase { GENERATED_BODY() public: UDLMMC_TraversalFallDamage(); };
UCLASS() class DEATHLESSLANDS_API UDLMMC_TraversalLightning : public UDLMMC_TraversalBase { GENERATED_BODY() public: UDLMMC_TraversalLightning(); };
UCLASS() class DEATHLESSLANDS_API UDLMMC_TraversalPetHeal : public UDLMMC_TraversalBase { GENERATED_BODY() public: UDLMMC_TraversalPetHeal(); };
UCLASS() class DEATHLESSLANDS_API UDLMMC_TraversalPetMark : public UDLMMC_TraversalBase { GENERATED_BODY() public: UDLMMC_TraversalPetMark(); };
UCLASS() class DEATHLESSLANDS_API UDLMMC_TraversalPetTrait : public UDLMMC_TraversalBase { GENERATED_BODY() public: UDLMMC_TraversalPetTrait(); };

/** (DT_GliderFlight.RangedAttackSpeedMult - 1) x 100 attack speed points (0.5 -> -50). */
UCLASS() class DEATHLESSLANDS_API UDLMMC_TraversalGlidingAttackSpeed : public UGameplayModMagnitudeCalculation
{
	GENERATED_BODY()
public:
	virtual float CalculateBaseMagnitude_Implementation(const FGameplayEffectSpec& Spec) const override;
};

UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalFallDamage : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalFallDamage(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalFallStagger : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalFallStagger(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalFallCripple : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalFallCripple(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalGliding : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalGliding(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalLightning : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalLightning(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalPetDamage : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalPetDamage(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalPetHeal : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalPetHeal(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalPetMark : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalPetMark(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalPetGuardian : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalPetGuardian(); };
UCLASS() class DEATHLESSLANDS_API UDLGE_TraversalPetScavenger : public UGameplayEffect { GENERATED_BODY() public: UDLGE_TraversalPetScavenger(); };

/** Helpers used by the traversal components (server). */
struct DEATHLESSLANDS_API FDLTraversalEffects
{
	/** Native passive GE for a pet trait row whose PassiveEffect is empty or does not load (PT_Guardian, PT_Scavenger). */
	static TSubclassOf<UGameplayEffect> NativePassiveForTrait(FName TraitId);
};
