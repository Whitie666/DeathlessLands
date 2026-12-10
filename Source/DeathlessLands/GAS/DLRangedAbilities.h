// Fix pack "bows": the two attacks of a bow or crossbow. ADLHeroCharacter::TryActivateInputId sends the light / heavy
// attack input here (ids 152 / 153) while the attacking hand holds one; every other weapon keeps UDLGA_WeaponAttack.
//
//   Left click   bow: hold to draw, release to shoot (a tap is a weak quick shot). Crossbow: shoots at once.
//                Flies at the tab target when there is one, else where the crosshair points.
//   Right click  power shot: hold to aim with the camera zoomed in, release to shoot. Always goes where the
//                crosshair points, hits harder, takes two attack intervals and passes through enemies.
//
// The draw runs on the owning client (predicted) and on the server; the server measures its own draw time, works out
// the aim itself and spawns the arrow. No ammunition.
#pragma once

#include "CoreMinimal.h"
#include "GAS/DLGameplayAbility.h"
#include "Characters/DLHeroCharacter.h"
#include "Combat/DLRangedSettings.h"
#include "DLRangedAbilities.generated.h"

UCLASS(Abstract)
class DEATHLESSLANDS_API UDLGA_ArrowShot : public UDLGameplayAbility
{
	GENERATED_BODY()

public:
	UDLGA_ArrowShot();

	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr,
		FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void InputReleased(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) override;

	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

protected:
	/** Runs every 0.05 s while the string is held: breaks the draw off when the hero can no longer shoot. */
	UFUNCTION()
	void OnDrawPoll();

	/** The arrow leaves (the server spawns it). */
	UFUNCTION()
	void OnLoose();

	UFUNCTION()
	void OnShotDone();

	void ReleaseString();

	// True for the right-click power shot.
	UPROPERTY(EditDefaultsOnly, Category = "Attack")
	bool bPowerShot = false;

	FDLAttackHand Hand;
	EDLArrowWeaponKind Kind = EDLArrowWeaponKind::None;
	float Interval = 1.f;
	float DrawStartTime = 0.f;
	float FullDrawSeconds = 0.5f;
	float Charge = 1.f;          // 0..1 at release
	bool bCameraAim = false;
	bool bHoldsDraw = false;     // this shot has a draw phase (bow, or any power shot)
	bool bDrawing = false;
	bool bReleased = false;
	bool bLoosed = false;
	bool bChangedOrient = false;
	bool bOrientBefore = true;
};

UCLASS()
class DEATHLESSLANDS_API UDLGA_ArrowLightShot : public UDLGA_ArrowShot
{
	GENERATED_BODY()
public:
	UDLGA_ArrowLightShot();
};

UCLASS()
class DEATHLESSLANDS_API UDLGA_ArrowPowerShot : public UDLGA_ArrowShot
{
	GENERATED_BODY()
public:
	UDLGA_ArrowPowerShot();
};

namespace DLRangedSkills
{
	/**
	 * Server. A Projectile skill from a bow's or crossbow's spell pool flies as real arrows instead of bolts.
	 * Returns false for every other skill (the caller then fires its normal bolts). Fills the cue's Start / End.
	 */
	DEATHLESSLANDS_API bool FireSkillArrows(ADLHeroCharacter* Hero, const FDLSkillDef& Def, float FinalMult, float FinalRadius,
		EDLElement Element, FDLSpellCue& InOutCue);
}
