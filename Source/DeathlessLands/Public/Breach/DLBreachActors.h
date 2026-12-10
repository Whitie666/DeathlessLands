// Actors that live inside a Breach interior: rooms, the Breach Heart, chests and the exit.
// All server-authoritative. Rooms replicate only their row name and door state; every machine spawns the
// room's visual (a Packed Level Actor made from a Fab dungeon kit) locally, so nothing heavy replicates.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "UObject/Interface.h"
#include "Breach/DLBreachTypes.h"
#include "Loot/DLLootTypes.h"
#include "DLBreachActors.generated.h"

class ADLBreachPortal;
class USphereComponent;
class UStaticMeshComponent;
class UDLEnemyBrainComponent;

// ---------------------------------------------------------------------------------------------
// Interaction (portal, exit, chest, building repair). Your interact key calls
// UDLWorldEventsPlayerComponent::ServerInteract(Target), which range-checks and calls this.
// ---------------------------------------------------------------------------------------------

UINTERFACE(MinimalAPI, BlueprintType)
class UDLWorldEventInteractable : public UInterface
{
	GENERATED_BODY()
};

class DEATHLESSLANDS_API IDLWorldEventInteractable
{
	GENERATED_BODY()
public:
	/** Server. Return false to refuse (HUD shows the reason from GetInteractPrompt). */
	virtual bool ServerInteract(APawn* User) = 0;
	virtual float GetInteractRange_cm() const { return 500.f; }
	virtual FText GetInteractPrompt(const APawn* User) const { return FText::GetEmpty(); }
};

// ---------------------------------------------------------------------------------------------
// Room
// ---------------------------------------------------------------------------------------------

USTRUCT()
struct FDLRoomSpawn
{
	GENERATED_BODY()
	UPROPERTY() FName EnemyId;
	UPROPERTY() EDLRaidRole Role = EDLRaidRole::Fodder;
	UPROPERTY() int32 SpawnPoint = 0;
};

UCLASS(NotBlueprintable)
class DEATHLESSLANDS_API ADLBreachRoom : public AActor
{
	GENERATED_BODY()

public:
	ADLBreachRoom();

	/** Server, before FinishSpawning. */
	void Setup(ADLBreachPortal* InPortal, FName InRoomRow, EDLBreachRoomKind InKind, int32 InUsedDoors, int32 InAuthoredDoorsRotated, int32 InDepth);

	EDLBreachRoomKind GetKind() const { return Kind; }
	int32 GetDepth() const { return Depth; }
	bool IsAwake() const { return bAwake; }
	bool IsCleared() const { return bCleared; }

	/** Server: wake the room (spawns its roster over the next frames). */
	void Wake();
	/** Server: called by the portal's tick while awake. Spawns pending enemies within the spawn budget. */
	void ServerTick();
	/** World-space spawn point i (falls back to a ring). */
	FVector GetSpawnPoint(int32 Index) const;
	FVector GetFeaturePoint() const;

	UPROPERTY() TArray<FDLRoomSpawn> Roster;
	/** Levels for this room's enemies (Breach level at wake time). */
	int32 EnemyLevel = 1;
	/** Index of this room in the Breach layout (stable across interior rebuilds from the same seed). */
	int32 LayoutIndex = INDEX_NONE;

	/** Living enemies (server). */
	TArray<TWeakObjectPtr<APawn>> Living;
	int32 WardensAlive() const;
	/** Server: a spawned roster enemy died (brain OnDied, or found dead by ServerTick). Reports its roster slot to
	 *  the portal once, so a rebuilt interior does not bring it back. */
	void ReportRosterDeath(APawn* Pawn, AActor* Killer);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION() void OnRep_Sealed();
	UFUNCTION() void HandleEnemyDied(UDLEnemyBrainComponent* Brain, AActor* Killer);

	void SpawnVisuals();
	void UpdateSeals();

	/** Replicated so clients can spawn the same visual. */
	UPROPERTY(Replicated) FName RoomRow;
	/** Doors the layout uses (grid space). Others get a wall cap. */
	UPROPERTY(Replicated) int32 UsedDoors = 0;
	/** The authored mesh's doors after rotation (grid space). */
	UPROPERTY(Replicated) int32 MeshDoors = 0;
	UPROPERTY(Replicated) EDLBreachRoomKind Kind = EDLBreachRoomKind::Combat;
	UPROPERTY(ReplicatedUsing = OnRep_Sealed) bool bSealed = false;

	UPROPERTY(Transient) TObjectPtr<AActor> Visual;
	UPROPERTY(Transient) TArray<TObjectPtr<AActor>> Caps;
	UPROPERTY(Transient) TArray<TObjectPtr<AActor>> Seals;

	TWeakObjectPtr<ADLBreachPortal> Portal;
	/** Spawned pawn -> its roster slot (FDLRoomSpawn::SpawnPoint, unique per room). Removed once reported dead. */
	TArray<TPair<TWeakObjectPtr<APawn>, int32>> SpawnedSlots;
	int32 Depth = 0;
	int32 NextRoster = 0;
	bool bAwake = false;
	bool bCleared = false;
};

// ---------------------------------------------------------------------------------------------
// Breach Heart: smash it to clear the Breach. Immune while its Warden(s) live.
// ---------------------------------------------------------------------------------------------

UCLASS()
class DEATHLESSLANDS_API ADLBreachHeart : public AActor
{
	GENERATED_BODY()

public:
	ADLBreachHeart();

	void Setup(ADLBreachPortal* InPortal, float InMaxHP);
	void SetVulnerable(bool bInVulnerable);

	/** Server. Your damage execution calls this when the target is a Breach Heart (or use TakeDamage). */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Breach")
	void ApplyHeartDamage(float Amount, AActor* DamageInstigator);

	virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/**
	 * Server: hero hits that reach a Heart. Hero damage only queries ADLCharacterBase targets, so the melee arc,
	 * skill AoE/segment and projectile blast call this with the damage they already rolled.
	 * MinDot > -1 limits it to a forward arc around Forward (same meaning as FindHostilesInArc). Safe anywhere:
	 * it does nothing on clients, on shattered or still-shielded Hearts, or outside Reach (+150 cm slack).
	 */
	static void DamageHeartsNear(AActor* Source, const FVector& Origin, const FVector& Forward, float Reach, float MinDot, float Amount);

	UFUNCTION(BlueprintPure, Category = "Breach") float GetHPFraction() const { return MaxHP > 0.f ? HP / MaxHP : 0.f; }
	UFUNCTION(BlueprintPure, Category = "Breach") bool IsVulnerable() const { return bVulnerable; }

	/** Cosmetic: BP plays crack / shield VFX. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Breach") void OnHeartChanged();
	UFUNCTION(BlueprintImplementableEvent, Category = "Breach") void OnHeartShattered();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION() void OnRep_Heart();

	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(ReplicatedUsing = OnRep_Heart) float HP = 1.f;
	UPROPERTY(Replicated) float MaxHP = 1.f;
	UPROPERTY(ReplicatedUsing = OnRep_Heart) bool bVulnerable = false;

	TWeakObjectPtr<ADLBreachPortal> Portal;
	bool bShattered = false;
};

// ---------------------------------------------------------------------------------------------
// Chest: Heart chest (tier loot) or vault chest. One open per chest; loot goes to your drop system.
// ---------------------------------------------------------------------------------------------

UCLASS()
class DEATHLESSLANDS_API ADLBreachChest : public AActor, public IDLWorldEventInteractable
{
	GENERATED_BODY()

public:
	ADLBreachChest();

	/** Server, before it is opened. Context.NearbyPlayers is filled at open time. */
	void Setup(const FDLLootContext& InContext, int32 InExtraItemRolls, int32 InGuaranteedLegendaries, ADLBreachPortal* InPortal);

	/** Vault chests: layout index of their room (so an opened vault stays empty after a rebuild). INDEX_NONE = Heart chest. */
	int32 VaultRoomIndex = INDEX_NONE;

	virtual bool ServerInteract(APawn* User) override;
	virtual FText GetInteractPrompt(const APawn* User) const override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Breach") void OnOpened();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	UFUNCTION() void OnRep_Opened() { OnOpened(); }

	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(ReplicatedUsing = OnRep_Opened) bool bOpened = false;

	FDLLootContext Context;
	int32 ExtraItemRolls = 0;
	int32 GuaranteedLegendaries = 0;
	TWeakObjectPtr<ADLBreachPortal> Portal;
};

// ---------------------------------------------------------------------------------------------
// Exit: the way back out (entrance room). Players may leave mid-run; the timer keeps running.
// ---------------------------------------------------------------------------------------------

UCLASS()
class DEATHLESSLANDS_API ADLBreachExit : public AActor, public IDLWorldEventInteractable
{
	GENERATED_BODY()

public:
	ADLBreachExit();
	void Setup(ADLBreachPortal* InPortal);
	virtual bool ServerInteract(APawn* User) override;
	virtual FText GetInteractPrompt(const APawn* User) const override;

protected:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mesh;
	TWeakObjectPtr<ADLBreachPortal> Portal;
};
