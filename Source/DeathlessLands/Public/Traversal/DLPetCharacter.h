// DeathlessLands - the mount walking beside you as a pet. Cannot be hurt, ignored by enemies, never blocks players.
// Server-driven follow (0.4 s timer, no Behavior Tree), teleports back when too far. Make BP_Pet_Base as a child.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Traversal/DLTraversalTypes.h"
#include "DLPetCharacter.generated.h"

class UAnimMontage;

UCLASS(Blueprintable)
class DEATHLESSLANDS_API ADLPetCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	ADLPetCharacter(const FObjectInitializer& ObjectInitializer);

	/** Server: set by UDLMountComponent right after spawning. */
	void InitPet(ACharacter* InOwnerHero, FName InMountId, int32 InLookSeed, EDLRarity InRarity);

	/** Server: Fighter trait points the pet at a target (null = follow the owner again). */
	void SetAttackTarget(AActor* Target, float AttackRange_m);
	/** Server: play the bite / ram montage on everyone. */
	UFUNCTION(NetMulticast, Unreliable) void MulticastPlayAttack();
	/** Server: snap next to the owner (mount -> pet, long distance, owner left water). */
	void TeleportToOwner();
	/** Hide while ridden (the rider draws the mount mesh instead). */
	void SetPetHidden(bool bNewHidden);

	UFUNCTION(BlueprintPure, Category = "Pet") ACharacter* GetOwnerHero() const { return OwnerHero; }
	UFUNCTION(BlueprintPure, Category = "Pet") FName GetMountId() const { return MountId; }
	UFUNCTION(BlueprintPure, Category = "Pet") bool IsInRange(const AActor* Target, float Range_m) const;

	/** Bite / ram / kick montage (per mount BP). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Pet") TObjectPtr<UAnimMontage> AttackMontage;
	/** Material vector parameter set from LookSeed (random tint like gear). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Pet") FName TintParameter = TEXT("DL_Tint");
	/** Run speed = owner's max walk speed x this, so it keeps up. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Pet") float FollowSpeedMult = 1.25f;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool ShouldTakeDamage(float Damage, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) const override { return false; }

	/** Applies mesh + anim class + tint for MountId on this machine. Also used by UDLMountComponent for the ridden mesh. */
	static void ApplyMountLook(USkeletalMeshComponent* Mesh, FName MountId, int32 LookSeed, FName TintParam);

protected:
	UFUNCTION() void OnRep_Look();
	UFUNCTION(BlueprintImplementableEvent, Category = "Pet") void OnLookApplied();
	void FollowTick();

	UPROPERTY(Replicated) TObjectPtr<ACharacter> OwnerHero;
	UPROPERTY(ReplicatedUsing = OnRep_Look) FName MountId;
	UPROPERTY(ReplicatedUsing = OnRep_Look) int32 LookSeed = 0;
	UPROPERTY(Replicated) EDLRarity Rarity = EDLRarity::Common;

	TWeakObjectPtr<AActor> AttackTarget;
	float AttackRangeCm = 300.f;
	float FollowDistanceCm = 300.f;
	FTimerHandle FollowTimer;
	bool bPetHidden = false;
};
