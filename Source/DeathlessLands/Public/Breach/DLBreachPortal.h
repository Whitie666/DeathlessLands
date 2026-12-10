// The overworld entrance of one Breach, and the owner of its interior.
// The World Director decides WHEN (open, swell, expire, overflow). The portal decides HOW: it builds the
// interior off-map on first entry, wakes rooms as players walk in, applies modifiers, and reports the clear.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ActiveGameplayEffectHandle.h"
#include "Breach/DLBreachTypes.h"
#include "Breach/DLBreachActors.h"
#include "DLBreachPortal.generated.h"

class ADLBreachRoom;
class ADLBreachHeart;
class ADLBreachExit;
class ADLBreachChest;
class USphereComponent;
class UDLEnemyBrainComponent;
class UDLBreachEmergenceComponent;   // DLBreachEmergence

UCLASS()
class DEATHLESSLANDS_API ADLBreachPortal : public AActor, public IDLWorldEventInteractable
{
	GENERATED_BODY()

public:
	ADLBreachPortal();

	// ---- Director API (server) ------------------------------------------------------------------

	void InitFromSpec(const FDLBreachSpec& InSpec);
	/** Tier/level changed (swell). Rooms not yet awake use the new level. */
	void UpdateSpec(const FDLBreachSpec& InSpec);
	void SetRemainingSeconds(float Seconds);
	/** Timer ran out or the director closes it: everyone inside is pushed out, interior removed. */
	void CloseAndEject(EDLBreachState FinalState);

	const FDLBreachSpec& GetSpec() const { return Spec; }
	int32 GetBreachId() const { return Spec.BreachId; }
	bool HasPlayersInside() const { return PlayersInside.Num() > 0; }
	int32 NumPlayersInside() const { return PlayersInside.Num(); }

	// ---- Entry ----------------------------------------------------------------------------------

	virtual bool ServerInteract(APawn* User) override;
	virtual FText GetInteractPrompt(const APawn* User) const override;
	virtual float GetInteractRange_cm() const override { return 600.f; }

	/** Server: move a player into the entrance room (builds the interior first if needed). */
	bool EnterPlayer(APawn* Player);
	/** Server: back to the overworld entrance. */
	void EjectPlayer(APawn* Player);

	// ---- Interior callbacks (server) -------------------------------------------------------------

	/** RosterSlot = the enemy's FDLRoomSpawn::SpawnPoint in that room (INDEX_NONE = unknown). */
	void OnRoomEnemyDied(ADLBreachRoom* Room, APawn* Enemy, AActor* Killer, int32 RosterSlot = INDEX_NONE);
	void OnHeartDestroyed(AActor* Killer);
	void OnChestOpened(ADLBreachChest* Chest, APawn* User, const struct FDLLootResult& Result);

	const TArray<TSubclassOf<class UGameplayEffect>>& GetEnemyModifierEffects() const { return EnemyModEffects; }
	FRandomStream& GetRoomStream() { return RoomStream; }
	TArray<APawn*> GetPlayersInside() const;

	// ---- Presentation (replicated) ---------------------------------------------------------------

	UFUNCTION(BlueprintPure, Category = "Breach") EDLBreachTier GetTier() const { return RepTier; }
	UFUNCTION(BlueprintPure, Category = "Breach") int32 GetBreachLevel() const { return RepLevel; }
	UFUNCTION(BlueprintPure, Category = "Breach") EDLBreachState GetState() const { return RepState; }
	UFUNCTION(BlueprintPure, Category = "Breach") const TArray<FName>& GetModifiers() const { return RepModifiers; }
	UFUNCTION(BlueprintPure, Category = "Breach") FName GetTheme() const { return RepTheme; }
	/** Seconds left, counted down locally between server updates. */
	UFUNCTION(BlueprintPure, Category = "Breach") float GetRemainingSeconds() const;

	/** BP: tint VFX by tier, show the floating countdown and modifier icons. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Breach") void OnPresentationChanged();
	UFUNCTION(BlueprintImplementableEvent, Category = "Breach") void OnBreachClosing(EDLBreachState FinalState);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION() void OnRep_Presentation();
	UFUNCTION() void OnRep_Remaining();

	bool BuildInterior();
	void TeardownInterior();
	void ServerInteriorTick();
	void ApplyPlayerModifiers(APawn* Player);
	void RemovePlayerModifiers(APawn* Player);
	FBox GetInteriorBounds() const;
	FName PickRoomRow(EDLBreachRoomKind Kind, int32 NeededDoors, int32& OutQuarter, int32& OutMeshDoors) const;
	int32 RoomPoints(int32 Depth, FRandomStream& Rand) const;

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USphereComponent> InteractSphere;
	/** Cave rising out of the ground, tier flames, tremor (DLBreachEmergence). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Breach") TObjectPtr<UDLBreachEmergenceComponent> Emergence;

	UPROPERTY(ReplicatedUsing = OnRep_Presentation) EDLBreachTier RepTier = EDLBreachTier::I;
	UPROPERTY(ReplicatedUsing = OnRep_Presentation) int32 RepLevel = 1;
	UPROPERTY(ReplicatedUsing = OnRep_Presentation) EDLBreachState RepState = EDLBreachState::Open;
	UPROPERTY(ReplicatedUsing = OnRep_Presentation) TArray<FName> RepModifiers;
	UPROPERTY(ReplicatedUsing = OnRep_Presentation) FName RepTheme;
	UPROPERTY(ReplicatedUsing = OnRep_Remaining) float RepRemaining = 0.f;
	double RemainingStamp = 0.0;

	FDLBreachSpec Spec;
	FRandomStream RoomStream;

	// Interior (server only)
	int32 Slot = INDEX_NONE;
	FVector InteriorOrigin = FVector::ZeroVector;
	UPROPERTY(Transient) TArray<TObjectPtr<ADLBreachRoom>> Rooms;
	UPROPERTY(Transient) TObjectPtr<ADLBreachHeart> Heart;
	UPROPERTY(Transient) TObjectPtr<ADLBreachExit> Exit;
	UPROPERTY(Transient) TArray<TObjectPtr<ADLBreachChest>> Chests;
	UPROPERTY(Transient) TArray<TSubclassOf<class UGameplayEffect>> EnemyModEffects;
	UPROPERTY(Transient) TArray<TSubclassOf<class UGameplayEffect>> PlayerModEffects;
	TSet<TWeakObjectPtr<APawn>> PlayersInside;
	TMap<TWeakObjectPtr<APawn>, TArray<FActiveGameplayEffectHandle>> PlayerModHandles;
	/** Loot bonus from boss affixes killed in this Breach (added to the Heart chest). */
	float AffixRarityBonus = 0.f;
	float AffixQuantityBonus = 0.f;
	float AffixGoldMult = 1.f;
	TSet<TWeakObjectPtr<APawn>> Contributors;   // everyone who was inside at some point (clear XP)
	/** Progress that survives an empty-interior teardown (the rebuild from the seed must not respawn or re-loot it). */
	TSet<int32> OpenedVaultRooms;          // layout room index
	TSet<FIntPoint> KilledRosterSlots;     // (layout room index, roster slot)
	double EmptySince = 0.0;
	double NextInteriorTick = 0.0;
	float CachedRoomPointsMult = 1.f;
	float CachedExtraEliteChance = 0.f;
	int32 CachedExtraWardens = 0;
};
