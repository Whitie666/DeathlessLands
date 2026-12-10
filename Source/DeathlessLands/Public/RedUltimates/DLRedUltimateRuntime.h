// DeathlessLands - red ultimates: the static hooks the skill pack calls (one line each, like FDLSupportGemRuntime).
//
//   UDLSkillDataSubsystem::ResolveParams  -> AdjustParams          (Param_* effects, so tooltips show them)
//   UDLGameplayAbility_Skill::Activate    -> OnSkillCast           (server, after CommitAbility: Sig_/Cast_/After_ effects)
//   UDLSkillCombat::ApplySkillHit         -> HitBonusPct, DecorateDamageSpec (before the damage GE), OnSkillHit (after it)
//   UDLAttributeSet::PreGameplayEffectExecute -> PreExecute        (damage taken/dealt multipliers, reflect, split, no-heal)
//   UDLAttributeSet::HandleZeroHealth     -> TryCheatDeath         (Phoenix, Rewind, Last Stand, ally saves)
//   UDLSkillComponent::NotifyDodge        -> OnDodge               (counter-slash, dodge i-frames)
//   UDLQuestEvents::ReportKill            -> FDLRedBossKillScope   (red boss: bonus loot, DefeatBoss credit for holders)
// Every hook returns at once for skills that are not ULT_* and heroes without a red ultimate.
#pragma once

#include "CoreMinimal.h"
#include "RedUltimates/DLRedUltimateTypes.h"

class AActor;
class APlayerState;
class UAbilitySystemComponent;
class UDLAttributeSet;
struct FDLSkillParams;
struct FDLSkillHitContext;
struct FDLCardPick;
struct FDLQuestKillInfo;
struct FGameplayEffectSpec;
struct FGameplayEffectSpecHandle;
struct FGameplayEffectModCallbackData;

struct DEATHLESSLANDS_API FDLRedUltRuntime
{
	// ---------------- data
	static bool IsRedUltimate(FName Skill);
	/** "ULT_Ember_Supernova" / "UPG_Wolf_3" -> "Ember" / "Wolf". */
	static FName ThemeKeyOf(FName Row);
	/** Effect row: the table row when EffectsTable is set and has it, else the built-in row. Null if neither. */
	static const FDLRedUltEffectRow* FindEffect(FName Row);
	/** Every built-in row name (tests). */
	static void GetBuiltInRowNames(TArray<FName>& Out);
	/** Red boss ids (both tables) -> theme key; used by the boss kill hook. */
	static bool IsRedBoss(FName EnemyId, FName* OutThemeKey = nullptr, int32* OutTier = nullptr);
	static FText GetBossName(FName BossId);
	static FName GetBossForTheme(FName ThemeKey);

	// ---------------- skill pack hooks
	static void AdjustParams(FName Skill, const TArray<FDLCardPick>& Picks, const UAbilitySystemComponent* ASC, FDLSkillParams& P);
	static void OnSkillCast(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& AimPoint, const FVector& AimDir);
	static float HitBonusPct(const FDLSkillHitContext& Ctx, AActor* Target);
	static void DecorateDamageSpec(const FDLSkillHitContext& Ctx, AActor* Target, FGameplayEffectSpecHandle& Spec);
	static void OnSkillHit(const FDLSkillHitContext& Ctx, AActor* Target, const FVector& HitLocation);
	static void PreExecute(FGameplayEffectModCallbackData& Data);
	/** True: the hero was saved and its Health already set; the caller must not run the death logic. */
	static bool TryCheatDeath(AActor* Avatar, AActor* Instigator, UDLAttributeSet& Set);
	static void OnDodge(UAbilitySystemComponent* ASC);

	// ---------------- helpers shared with UDLRedUltimateComponent (server)
	/** A secondary hit of the ultimate: Frac of its damage, no on-hit procs, optional status (chance %). */
	static void HitWithFrac(const FDLSkillHitContext& Base, AActor* Target, const FVector& Location, float Frac,
		const FString& Status = FString(), float StatusChance = 0.f, bool bForceCrit = false);
	/** Hits every hostile within Radius of Center (optional cone) once. Returns how many. */
	static int32 HitArea(const FDLSkillHitContext& Base, const FVector& Center, float RadiusCm, float Frac,
		const FString& Status = FString(), float StatusChance = 0.f, const FVector& Forward = FVector::ZeroVector, float ConeDeg = 360.f,
		bool bAreaCue = true, TSet<TWeakObjectPtr<AActor>>* Exclude = nullptr);
	/** One status with an exact duration / magnitude (see the header of DLRedUltimateTypes.h for V1). */
	static void ApplyStatusExact(const FDLSkillHitContext& Base, AActor* Target, FName Status, float MagnitudeOrMult, float Duration, float ChancePct);
	/** Damage that skips the attacker's scaling and crits (DoT path) but still meets armor/resist; tagged Damage.RedUlt.Echo. */
	static void DealFlat(UAbilitySystemComponent* Source, AActor* Target, float Amount, FName Element);
	static bool IsBoss(const AActor* Actor);
	static bool IsEliteNotBoss(const AActor* Actor);
	static bool IsBreachOrScar(const AActor* Actor);
	static float HealthFrac(const AActor* Actor);
	static void SplitStatuses(const FString& Status, TArray<FName>& Out);
};

/** UDLQuestEvents::ReportKill: built before the quest fan-out (holders still have their DefeatBoss step) and
 *  paid out when it goes out of scope (bonus loot, holder credit, toasts). Does nothing for other enemies. */
struct DEATHLESSLANDS_API FDLRedBossKillScope
{
	FDLRedBossKillScope(APlayerState* Killer, const FDLQuestKillInfo& Kill);
	~FDLRedBossKillScope();

private:
	TWeakObjectPtr<APlayerState> Killer;
	FName BossId;
	FName ThemeKey;
	FVector Location = FVector::ZeroVector;
	int32 Level = 1;
	FText BossName;
	TArray<TWeakObjectPtr<APlayerState>> Group;
	TArray<TWeakObjectPtr<APlayerState>> Holders;
	bool bActive = false;
};
