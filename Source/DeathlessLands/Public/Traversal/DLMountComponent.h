// DeathlessLands - mounts that double as pets (Whitie 2 Dec): equip a mount item in the Mount slot, the mount toggle
// skill (H) switches between riding it and having it follow you as a pet. Rider-driven design: the rider stays the
// possessed, client-predicted character; the mount is a mesh under the rider while ridden and an AI pet pawn otherwise.
// Pets cannot be hurt. Only legendary mounts allow fighting from the saddle; other mounts dismount when you attack.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayEffectTypes.h"
#include "Traversal/DLTraversalTypes.h"
#include "DLMountComponent.generated.h"

class ADLPetCharacter;
class UDLPetTraitBase;
class USkeletalMeshComponent;
class UAbilitySystemComponent;
class UGameplayAbility;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLMountStateChanged, EDLMountState, NewState, EDLMountState, OldState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLMountFailed, const FText&, Reason);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLMountComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLMountComponent();

	static UDLMountComponent* FindFor(const AActor* Actor);

	// ---------------- Equipment (server; call from the inventory when the Mount slot changes) ----------------
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount") void ServerEquipMount(const FDLMountInstance& Mount);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount") void ServerUnequipMount();
	UFUNCTION(BlueprintPure, Category = "Mount") FDLMountInstance GetEquippedMount() const { return Equipped; }

	// ---------------- Toggle (server; GA_MountToggle calls these) ----------------
	/** Pet/Stowed -> Mounted, Mounted -> Pet. Returns false with a reason for the UI. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount") bool ServerToggleMount(FText& OutFailReason);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount") bool ServerMount(FText& OutFailReason);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount") void ServerDismount(bool bStow = false);
	/** Dismiss the pet (menu / hold H). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount") void ServerStow();
	/** Call the pet back after stowing. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount") bool ServerSummonPet();
	/** Rider hard landing / big knockback: mount runs off for Seconds. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount") void ServerSpook(float Seconds);
	UFUNCTION(BlueprintPure, Category = "Mount") bool CanMountNow(FText& OutFailReason) const;
	/** Owning client asks the server to toggle (when you don't route through the ability). */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Mount") void ServerRequestToggle();
	/** mounts_pets: owning client asks the server to dismiss the pet (stable window / pet frame). */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Mount") void ServerRequestStow();
	/** mounts_pets: owning client asks the server to call the pet back (stable window / pet frame). */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Mount") void ServerRequestSummonPet();
	/** Server -> owning client: why mounting failed (the toggle ability is ServerOnly, so its own event fires on the server). */
	UFUNCTION(Client, Unreliable) void ClientMountFailed(const FText& Reason);

	// ---------------- Combat link (server) ----------------
	/** Optional override of what Fighter and Hunter attack. When unset, the hero's own target (tab target /
	 *  auto-target, ADLHeroCharacter::GetCurrentTarget, replicated) is used. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount") void SetCombatTarget(AActor* Target) { CombatTarget = Target; }
	UFUNCTION(BlueprintPure, Category = "Mount") AActor* GetCombatTarget() const;

	// ---------------- State (all machines) ----------------
	UFUNCTION(BlueprintPure, Category = "Mount") EDLMountState GetMountState() const { return Visual.State; }
	UFUNCTION(BlueprintPure, Category = "Mount") bool IsMounted() const { return Visual.State == EDLMountState::Mounted; }
	UFUNCTION(BlueprintPure, Category = "Mount") bool CanFightMounted() const { return IsMounted() && Visual.bCanFight; }
	UFUNCTION(BlueprintPure, Category = "Mount") float GetMountedSpeedMult() const { return IsMounted() ? Visual.SpeedMult : 1.f; }
	UFUNCTION(BlueprintPure, Category = "Mount") EDLRiderPose GetRiderPose() const;
	UFUNCTION(BlueprintPure, Category = "Mount") FName GetMountId() const { return Visual.MountId; }
	UFUNCTION(BlueprintPure, Category = "Mount") ADLPetCharacter* GetPet() const { return Pet; }
	UFUNCTION(BlueprintPure, Category = "Mount") USkeletalMeshComponent* GetMountMesh() const { return MountMesh; }
	UFUNCTION(BlueprintPure, Category = "Mount") float GetResummonCooldownLeft() const;
	const FDLMountDefRow* GetMountDef() const;
	float GetSwimSpeedMult() const;
	bool MountCanSwim() const;

	/** Movement component hook: glider deploy while riding (falling off a cliff) dismounts first. */
	void HandleGlideDeployWhileMounted();

	UPROPERTY(BlueprintAssignable, Category = "Mount") FDLMountStateChanged OnMountStateChanged;
	/** Owning client: mount failure reason for a toast (also written to the hero log). */
	UPROPERTY(BlueprintAssignable, Category = "Mount") FDLMountFailed OnMountFailedClient;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION() void OnRep_Visual(const FDLMountVisualState& Old);
	void SetState(EDLMountState NewState);
	void ApplyStateLocal(const FDLMountVisualState& Old);   // capsule, mesh, speed, tags (every machine)
	void SpawnPet();
	void DespawnPet();
	void RefreshTraits();
	void ClearTraits();
	void TickTraits();
	void ServerRulesTick();
	void OnAbilityActivated(UGameplayAbility* Ability);
	UAbilitySystemComponent* GetASC() const;

	UPROPERTY(Replicated) FDLMountInstance Equipped;                    // owner only
	UPROPERTY(ReplicatedUsing = OnRep_Visual) FDLMountVisualState Visual;
	UPROPERTY(Replicated) TObjectPtr<ADLPetCharacter> Pet;
	UPROPERTY(Replicated) float ResummonReadyServerTime = 0.f;

	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> MountMesh;
	UPROPERTY(Transient) TArray<TObjectPtr<UDLPetTraitBase>> Traits;
	TArray<FActiveGameplayEffectHandle> PassiveHandles;
	TWeakObjectPtr<AActor> CombatTarget;

	FTimerHandle TraitTimer;
	FTimerHandle RulesTimer;
	FTimerHandle SpookTimer;
	FDelegateHandle AbilityActivatedHandle;

	// Defaults captured at BeginPlay to restore on dismount
	float DefaultCapsuleRadius = 0.f;
	float DefaultCapsuleHalfHeight = 0.f;
	FVector DefaultMeshRelLoc = FVector::ZeroVector;
	float DefaultJumpZ = 0.f;
	bool bDefaultsCaptured = false;
	bool bAutoResummon = true;   // false after the player dismissed the pet
};
