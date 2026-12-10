// DeathlessLands - one item lying on the ground (a kill drop, a dropped item, overflow from a full bag).
// Server spawns it through UDLLootDistributionSubsystem::SpawnDrop. While reserved it only replicates to the players
// allowed to take it (solo killer, the group, or a roll winner); after the reserve time anyone nearby may take it.
// Gold and materials never lie on the ground: they go straight into bags.
// Make a BP child (BP_LootDrop) for the mesh/beam. The rarity look is C++ (ApplyRarityLook, server + clients when the entry
// is set): the RarityLight point light takes the DT_Rarity colour (UDLItemRarityLibrary, Whitie's colours), and every mesh
// of the actor gets the vector parameter RarityColorParam and the scalar RarityGlowParam (1 Common .. 6 Legendary, times
// RarityGlowScale) on its materials, so BP_LootDrop needs no graph. BP_OnEntrySet is still called for extra effects.
// R4: each mesh material slot gets a dynamic material instance with MeshColorParam ("Color", the parameter of the engine
// BasicShapeMaterial on the placeholder cube) as well, so the cube shows its rarity instead of the default pale yellow;
// other point lights of the BP (LootGlow) take the rarity colour too. Light budget (clients): only the MaxLitDrops drops
// nearest to the local player keep their lights on, and they dim when many drops lie within CrowdRadius (one update per
// world every 0.5 s), so 100+ drops no longer add up to a white blur.
// R4 pass 2: the Look component (UDLLootDropLookComponent, pouch / chest) is applied first in ApplyRarityLook; once its
// mesh is on, it owns the colour (Custom Primitive Data) and the MID tint skips that mesh. The light budget covers both.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Inventory/DLInventoryTypes.h"
#include "DLLootDropActor.generated.h"

class APlayerState;
class USphereComponent;
class UPointLightComponent;
class UDLLootDropLookComponent;

UCLASS(Blueprintable)
class DEATHLESSLANDS_API ADLLootDropActor : public AActor
{
	GENERATED_BODY()

public:
	ADLLootDropActor();

	/** Server: set right after spawning. Allowed empty = public. LockSeconds 0 = reserved forever (until despawn) when Allowed is set. */
	void InitDrop(const FDLInventoryEntry& InEntry, const TArray<APlayerState*>& InAllowed, float LockSeconds, float DespawnSeconds);

	UFUNCTION(BlueprintPure, Category = "Loot") const FDLInventoryEntry& GetEntry() const { return Entry; }
	UFUNCTION(BlueprintPure, Category = "Loot") EDLRarity GetRarity() const;
	UFUNCTION(BlueprintPure, Category = "Loot") FText GetDisplayName() const;
	UFUNCTION(BlueprintPure, Category = "Loot") bool IsRolling() const { return bRolling; }
	UFUNCTION(BlueprintPure, Category = "Loot") bool IsConsumed() const { return bConsumed; }
	/** Seconds until anyone may take it (0 = public now). Works on clients. */
	UFUNCTION(BlueprintPure, Category = "Loot") float GetReserveSecondsLeft() const;
	/** Client: may the local player press G on it? (Server checks again.) */
	UFUNCTION(BlueprintPure, Category = "Loot") bool CanBePickedUpBy(const APlayerState* PS) const;

	// ---- server
	void SetRolling(bool bInRolling);
	/** Reserve for these players for Seconds (roll winner, everyone-passed group). */
	void Reserve(const TArray<APlayerState*>& Players, float Seconds);
	/** Mark taken and destroy. Releases the item id so the bag can claim it. */
	void ConsumeForPickup();
	/** The bag refused (full): put it back. */
	void RestoreAfterFailedPickup(const FDLInventoryEntry& InEntry);

	virtual bool IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** BP: set the mesh / beam colour / label. Called on server and clients when the entry arrives. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Loot") void BP_OnEntrySet(EDLRarity Rarity, const FText& DisplayName);
	UFUNCTION(BlueprintImplementableEvent, Category = "Loot") void BP_OnRollingChanged(bool bIsRolling);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	UFUNCTION() void OnRep_Entry();
	UFUNCTION() void OnRep_Rolling();
	void Despawn();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Loot") TObjectPtr<USphereComponent> Interact;
	/** Pouch/chest mesh, rarity rim and sparkle per rarity (code/loot-visuals). Drives BP_LootDrop's LootMesh. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Loot") TObjectPtr<UDLLootDropLookComponent> Look;

	/** Rarity glow on the ground (colour and strength from the entry's rarity). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Loot") TObjectPtr<UPointLightComponent> RarityLight;

	/** Material parameters set on every mesh of the drop (BP_LootDrop's mesh / beam). None = skip. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") FName RarityColorParam = TEXT("RarityColor");
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") FName RarityGlowParam = TEXT("RarityGlow");
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") float RarityGlowScale = 1.f;
	/** Vector parameter of the mesh's own material that tints it (engine BasicShapeMaterial: "Color"). None = skip. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") FName MeshColorParam = TEXT("Color");

	/** Light budget (clients): only this many drops nearest to the local player keep their lights on. 0 = no limit. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") int32 MaxLitDrops = 16;
	/** More than CrowdSoftCap drops within CrowdRadius (cm) of the local player: lit drops dim by sqrt(CrowdSoftCap / count). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") float CrowdRadius = 1000.f;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") int32 CrowdSoftCap = 6;
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") float CrowdMinIntensityScale = 0.25f;

	/** Light budget: on/off and intensity scale for every point light of this drop (keeps the rarity intensity as base). */
	void SetLightBudget(bool bLit, float IntensityScale);
	/** Timer (clients, every 0.5 s): the first drop of a world whose timer fires re-ranks all drops of that world. */
	void UpdateLightBudget();

	/** Rarity colour on the light and the meshes (not on a dedicated server). */
	void ApplyRarityLook();

	UPROPERTY(ReplicatedUsing = OnRep_Entry) FDLInventoryEntry Entry;
	UPROPERTY(ReplicatedUsing = OnRep_Rolling) bool bRolling = false;
	UPROPERTY(Replicated) float ReserveEndServerTime = 0.f;
	/** Who may see/take it while reserved (replicated so a client's CanBePickedUpBy works). */
	UPROPERTY(Replicated) TArray<TObjectPtr<APlayerState>> Allowed;

	bool bConsumed = false;
	FTimerHandle DespawnTimer;
	FTimerHandle LightBudgetTimer;

	/** Point lights of the drop (RarityLight + BP lights) and their rarity intensity before the budget scale. */
	TArray<TPair<TWeakObjectPtr<UPointLightComponent>, float>> BudgetLights;
	bool bBudgetLit = true;
	float BudgetScale = 1.f;
};
