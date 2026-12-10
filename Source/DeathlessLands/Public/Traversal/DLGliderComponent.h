// DeathlessLands - the glider item on the hero: ownership (Pell's Last Pilot), skin, upgrades, back mesh + anims,
// hits fold it, storm lightning, launch-spot / long-haul achievement events. Movement itself is in UDLTraversalMovementComponent.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "GameplayEffectTypes.h"
#include "Traversal/DLTraversalTypes.h"
#include "DLGliderComponent.generated.h"

class USkeletalMeshComponent;
class UNiagaraComponent;
class UDLTraversalMovementComponent;
struct FGameplayEventData;

/** What a character save keeps about the glider. */
USTRUCT(BlueprintType) struct FDLGliderSaveData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) bool bHasGlider = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) FName Skin;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) TArray<FName> Upgrades;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) TArray<FName> LaunchSpotsUsed; // Leap of Faith progress
	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame) int32 DiveStrikeKills = 0;     // Death from Above progress
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLGliderLaunchSpot, FName, LaunchSpotId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDLGlideFinished, float, Distance_m);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLGliderSimpleEvent);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLGliderComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLGliderComponent();

	static UDLGliderComponent* FindFor(const AActor* Actor);

	// ---------------- Ownership (server) ----------------
	/** Quest reward of Q_K30_Glider. Lost on death with the rest of the character. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Glider") void ServerGrantGlider(FName Skin = NAME_None);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Glider") void ServerRemoveGlider();
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Glider") bool ServerAddUpgrade(FName UpgradeId);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Glider") void ServerSetSkin(FName SkinId);
	/** Count a Dive Strike kill (call from your kill credit code when the killing ability has Ability.Traversal.DiveStrike). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Glider") void ServerAddDiveStrikeKill();

	UFUNCTION(BlueprintPure, Category = "Glider") bool HasGlider() const { return bHasGlider; }
	UFUNCTION(BlueprintPure, Category = "Glider") FName GetSkin() const { return SkinId; }
	UFUNCTION(BlueprintPure, Category = "Glider") TArray<FName> GetUpgrades() const { return Upgrades; }
	UFUNCTION(BlueprintPure, Category = "Glider") int32 GetDiveStrikeKills() const { return DiveStrikeKills; }

	/** Aggregated upgrade multipliers (read by the movement component; same on server and owner because Upgrades replicate). */
	float GetSpeedMult() const { return CachedSpeedMult; }
	float GetTurnMult() const { return CachedTurnMult; }
	float GetStaminaDrainMult() const { return CachedStaminaMult; }
	bool LightHitsIgnored() const { return bCachedLightHitsNoFold; }

	// ---------------- Save ----------------
	UFUNCTION(BlueprintPure, Category = "Glider|Save") FDLGliderSaveData GetSaveData() const;
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Glider|Save") void LoadSaveData(const FDLGliderSaveData& Data);

	// ---------------- Combat hook (server) ----------------
	/**
	 * Tell the glider the hero took damage. Either call this from your damage exec / attribute set, or send the gameplay
	 * event Event.Traversal.DamageTaken to the hero (EventMagnitude >= 1 = heavy hit / knockback).
	 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Glider") void NotifyDamageTaken(bool bHeavy);

	// ---------------- Called by the movement component (all machines) ----------------
	void HandleGlideStarted();
	void HandleGlideEnded(float Distance_m);

	UPROPERTY(BlueprintAssignable, Category = "Glider") FDLGliderLaunchSpot OnLaunchedFromSpot;   // Leap of Faith
	UPROPERTY(BlueprintAssignable, Category = "Glider") FDLGlideFinished OnGlideFinished;         // Long Haul (>= 3000 m)
	UPROPERTY(BlueprintAssignable, Category = "Glider") FDLGliderSimpleEvent OnGliderGranted;
	UPROPERTY(BlueprintAssignable, Category = "Glider") FDLGliderSimpleEvent OnLightningWarning;

	/** The glider mesh on the back (null on dedicated servers). */
	UFUNCTION(BlueprintPure, Category = "Glider") USkeletalMeshComponent* GetGliderMesh() const { return GliderMesh; }

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION() void OnRep_Glider();
	UFUNCTION() void OnGlideStateChanged(bool bGliding);
	UFUNCTION(NetMulticast, Unreliable) void MulticastLightningWarning();
	UFUNCTION(NetMulticast, Unreliable) void MulticastLightningStrike(FVector Location);

	void RecalcUpgrades();
	void RefreshVisuals();
	void PlayGliderAnim(bool bOpen);
	void OnDamageEvent(const FGameplayEventData* Payload);
	/** Server: any Health loss while gliding folds the glider (prototype DealDamageTo and GAS damage alike). */
	void OnHealthChanged(const FOnAttributeChangeData& Data);
	/** Server, 1 Hz: Pell's Last Pilot (GliderUnlockQuest). Lends the glider from the quest's first Glide objective,
	 *  keeps it once the quest is completed, takes the loan back if the quest is abandoned; Featherfall Charm while active. */
	void QuestTick();
	void LightningTick();
	void LightningStrike();
	void ApplyGlidingEffect(bool bOn);

	UDLTraversalMovementComponent* GetMove() const;

	UPROPERTY(ReplicatedUsing = OnRep_Glider) bool bHasGlider = false;
	UPROPERTY(ReplicatedUsing = OnRep_Glider) FName SkinId;
	UPROPERTY(ReplicatedUsing = OnRep_Glider) TArray<FName> Upgrades;
	UPROPERTY(Replicated) int32 DiveStrikeKills = 0;
	TArray<FName> LaunchSpotsUsed;

	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> GliderMesh;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> GliderExtraMesh;
	UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> WarningFX;

	float CachedSpeedMult = 1.f;
	float CachedTurnMult = 1.f;
	float CachedStaminaMult = 1.f;
	bool bCachedLightHitsNoFold = false;

	FTimerHandle LightningTickTimer;
	FTimerHandle LightningStrikeTimer;
	float NextLightningIn = -1.f;
	FDelegateHandle DamageEventHandle;
	FDelegateHandle HealthChangedHandle;
	FActiveGameplayEffectHandle GlidingEffectHandle;
	bool bQuestLoan = false;          // glider lent by the unlock quest (taken back if the quest is abandoned)
	bool bQuestCharmGiven = false;    // Featherfall Charm handed out for the current quest run
};
