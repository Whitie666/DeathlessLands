// DeathlessLands - server-side hit application shared by abilities, projectiles and area actors.
// A projectile or a burning ground outlives the ability that made it, so everything a hit needs
// travels in FDLSkillHitContext instead of living on the ability instance.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "GameplayEffectTypes.h"
#include "Abilities/DLAbilityTypes.h"
#include "DLSkillCombat.generated.h"

class UAbilitySystemComponent;

USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLSkillHitContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly) TWeakObjectPtr<UAbilitySystemComponent> SourceASC;
	UPROPERTY(BlueprintReadOnly) TWeakObjectPtr<AActor> SourceAvatar;
	UPROPERTY(BlueprintReadOnly) FDLSkillParams Params;
	/** Charge level, tick share, echo/aftershock/extra-hit fractions all multiply in here. */
	UPROPERTY(BlueprintReadOnly) float DamageMult = 1.f;
	/** Beam/Channel ramp: tick index (RampDamage % per tick). */
	UPROPERTY(BlueprintReadOnly) int32 TickIndex = 0;
	/** Set to false for secondary hits (extra hits, splits) so on-hit procs don't loop. */
	UPROPERTY(BlueprintReadOnly) bool bPrimary = true;
	UPROPERTY(BlueprintReadOnly) FVector Origin = FVector::ZeroVector;
};

UCLASS()
class DEATHLESSLANDS_API UDLSkillCombat : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Hostility. Default: AI-controlled vs player-controlled. Duels / PvP flags should extend this (see README). */
	static bool IsHostile(const AActor* A, const AActor* B);
	static bool IsAlive(const AActor* Actor);
	static UAbilitySystemComponent* GetASC(const AActor* Actor);
	static bool IsEliteOrBoss(const AActor* Actor);

	/** Server. One hit: damage, statuses, extra hits, on-hit procs, impact cue. Returns false if ignored. */
	static bool ApplySkillHit(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& HitLocation);

	/** Server. Roll and apply one status (chance %, 100 = always). */
	static void ApplyStatus(const FDLSkillHitContext& Ctx, AActor* Target, FName Status, float ChancePct);

	static void ApplyHeal(UAbilitySystemComponent* Source, AActor* Target, float Amount, const FGameplayTagContainer& Flags);
	static void ApplyShield(UAbilitySystemComponent* Source, AActor* Target, float Amount);
	static void RestoreMana(UAbilitySystemComponent* Target, float Amount);

	/** Hostile, living actors with an ASC overlapping a sphere (optionally limited to a cone around Forward). */
	static void GatherTargets(const UObject* WorldContext, const AActor* Source, const FVector& Center, float Radius,
		TArray<AActor*>& Out, const FVector& Forward = FVector::ZeroVector, float ConeDeg = 360.f, bool bAllies = false);

	/** Capsule sweep along a line (beams, dashes, line skills). Sorted by distance. */
	static void GatherTargetsAlongLine(const UObject* WorldContext, const AActor* Source, const FVector& Start, const FVector& End,
		float Radius, TArray<AActor*>& Out, TArray<FVector>* OutHitPoints = nullptr);

	/** Knockback / knockup / pull. Bosses ignore displacement (they are staggered instead). */
	static void Displace(AActor* Target, const FVector& From, float Strength, float UpStrength, bool bTowards);

	/** Fire one of the generic skill cues; the cue notify picks the VFX slot from element + skill + category. */
	static void ExecuteCue(UAbilitySystemComponent* ASC, const FGameplayTag& CueTag, const FDLSkillParams& Params,
		const FVector& Location, const FVector& Normal = FVector::UpVector, AActor* Target = nullptr, float Scale = 1.f);

	/** Skill.<Name> tag (generated ini) for spec source tags and cue parameters. */
	static FGameplayTag SkillTag(FName Skill);
	static FName SkillFromTags(const FGameplayTagContainer& Tags);
	/** HUD pack id tag: Ability.Skill.<Name>, Ability.Relic.<Name without Relic_>, Ability.Ultimate.PairedUltimate. */
	static FGameplayTag AbilityIdTag(FName Skill);
	/** HUD "buff running" tag Active.<Name> granted by the skill's buff effect. */
	static FGameplayTag ActiveTag(FName Skill);
};
