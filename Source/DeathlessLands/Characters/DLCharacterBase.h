#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AbilitySystemInterface.h"
#include "Core/DLTypes.h"
#include "DLCharacterBase.generated.h"

class UAbilitySystemComponent;
class UDLAttributeSet;
class UDLCharacterMovementComponent;
class ADLGraveActor;

/**
 * Shared base for heroes and enemies: ability system, stats, damage, death, and the
 * multicast hooks clients use to draw hits and spell effects.
 */
UCLASS(Abstract)
class DEATHLESSLANDS_API ADLCharacterBase : public ACharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	ADLCharacterBase(const FObjectInitializer& ObjectInitializer);

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	UDLAttributeSet* GetAttributes() const { return Attributes; }
	UDLCharacterMovementComponent* GetDLMovement() const;

	virtual bool IsHero() const { return false; }
	bool IsDead() const { return bDead; }
	/** Hero in the core-systems revive window (UDLDeathComponent LifeState == Downed). Replicated, valid on clients. Enemies: always false. */
	bool IsDowned() const;
	/** Heroes vs enemies; hero vs hero only between the two sides of a running duel (UDLDuelSubsystem). */
	bool IsHostileTo(const ADLCharacterBase* Other) const;
	int32 GetCharacterLevel() const { return CharacterLevel; }
	virtual FString GetDisplayName() const { return GetName(); }

	float GetHealth() const;
	float GetMaxHealth() const;
	float GetMana() const;
	float GetMaxMana() const;
	float GetMoveSpeedMultiplier() const;
	float GetAttacksPerSecond() const;
	float GetAreaMultiplier() const;

	// ---------- Combat (server) ----------
	virtual void HandleDeath(AActor* Killer);
	virtual void OnDamageTaken(float Amount, bool bCrit, AActor* DamageInstigator);
	// Pack attribute set hooks (server): every landed hit, and 0 health on actors without a DLDeathComponent.
	void OnAttrDamageApplied(AActor* Victim, AActor* DamageInstigator, float Amount, bool bCrit);
	void OnAttrOutOfHealth(AActor* Victim, AActor* DamageInstigator, float Amount);
	// Heroes: the core-systems death component decides (free revive, Revive window); this runs on permadeath.
	UFUNCTION()
	void OnHeroPermadeath(AActor* DeadHero, ADLGraveActor* Grave);
	TWeakObjectPtr<AActor> LastDamageInstigator;

	// Rolls one hit's damage from this character's stats. Mult is the skill/attack multiplier.
	// WeaponDamageOverride lets dual wielders hit with each hand's own weapon (<0 = use the stat).
	float RollDamage(float Mult, bool bSpell, float ExtraCritChance, bool& bOutCrit, float WeaponDamageOverride = -1.f) const;
	void DealDamageTo(ADLCharacterBase* Target, float Amount, bool bCrit, float LeechPct = 0.f, float Knockback = 0.f);
	void Heal(float Amount);
	TArray<ADLCharacterBase*> FindHostilesInRadius(const FVector& Center, float Radius) const;
	TArray<ADLCharacterBase*> FindHostilesInArc(float Range, float MinDot) const;
	TArray<ADLCharacterBase*> FindHostilesAlongSegment(const FVector& Start, const FVector& End, float Radius) const;
	void StartInvulnerability(float Duration);

	// Floating combat text and spell visuals, sent to every client.
	void ShowFloatingText(const FString& Text, FLinearColor Color);

	// Rebuild M1: cosmetic hit-stop and camera kick on every machine (see Combat/DLHitFeel.h).
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_HitFeel(ADLCharacterBase* HitTarget, bool bHeavy);

	// Rebuild M1: shield block. Server state, replicated so the guard pose shows on every client.
	void SetBlocking(bool bNew);   // server
	bool IsBlocking() const { return bBlocking; }
	UPROPERTY(Replicated)
	bool bBlocking = false;
	float BlockStartTime = -100.f;
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_FloatingText(const FString& Text, FLinearColor Color, FVector_NetQuantize WorldLocation);

	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_SpellCue(const FDLSpellCue& Cue);

	// Weapon impact sound on every client (instigator's weapon family x this actor's hit material, crit layer, hit confirm).
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_HitSound(AActor* HitInstigator, bool bCrit);

	// Plays the animation for an attack or skill. Call it where the action starts: the owning
	// player sees it at once (predicted) and the server tells everyone else.
	void PlayAction(FName ActionId, float Duration);
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_Action(FName ActionId, float Duration);

	// Called by the movement component when a dodge actually happens.
	virtual void OnDodgeExecuted();

	// Where attacks and spells go: the locked target if any, else where the camera/AI faces.
	virtual FVector GetAimDirection() const;
	virtual ADLCharacterBase* GetAimTarget() const { return nullptr; }
	void FaceDirection(const FVector& Direction);

	// A teleport while airborne (breach eject, waystone) starts a new fall at the destination, so the old
	// jump height is not counted as fall damage.
	virtual void TeleportSucceeded(bool bIsATest) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void InitAbilityActorInfo();
	void SetAttributeBase(const struct FGameplayAttribute& Attribute, float Value);
	void RegenTick();
	virtual void OnDeathVisuals();
	virtual bool WantsRagdoll() const { return true; }
	/** The body plays its own death clip when it cannot ragdoll (enemies with a single-node DeathAnim): no collapse. */
	virtual bool HasDeathAnimation() const { return false; }
	// Picks and plays the animation on this machine. Duration is how long the action lasts.
	virtual void PlayActionLocal(FName ActionId, float Duration) {}
	// Plays an animation sequence through the anim blueprint's DefaultSlot, fitted to Duration.
	void PlaySequenceFitted(class UAnimSequenceBase* Sequence, float Duration, float MinRate = 0.6f, float MaxRate = 2.5f);

	UFUNCTION()
	void OnRep_Dead();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Abilities")
	TObjectPtr<UAbilitySystemComponent> AbilitySystem;

	UPROPERTY()
	TObjectPtr<UDLAttributeSet> Attributes;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Stats")
	int32 CharacterLevel = 1;

	/** Killing blow push for the death ragdoll (cm/s velocity change), set on the server just before bDead so both
	 *  arrive in the same update. */
	UPROPERTY(Replicated)
	FVector_NetQuantize10 DeathImpulse = FVector::ZeroVector;

	UPROPERTY(ReplicatedUsing = OnRep_Dead, BlueprintReadOnly, Category = "Stats")
	bool bDead = false;

	FTimerHandle RegenTimer;
	FTimerHandle InvulnerableTimer;
	FTimerHandle ActionStopTimer;
	bool bDeathVisualsPlayed = false;
};
