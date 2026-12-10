// DeathlessLands - what a loot drop looks like on the ground (pouch instead of the placeholder cube).
// Lives on ADLLootDropActor (native subobject "Look"). ADLLootDropActor::ApplyRarityLook calls ApplyLook on server
// (skipped on a dedicated server) and clients whenever the entry arrives.
//
// Per rarity (RarityLooks, index = EDLRarity: Common, Magic, Rare, Epic, Heroic, Legendary):
//   mesh + optional material, size (mesh is scaled so its longest side = SizeCm), hover gap, bob and spin
//   (material World Position Offset, no tick), and an optional Niagara sparkle tinted with the rarity colour.
// Colour and glow go into Custom Primitive Data (CPD 0-2 = rarity colour, CPD 3 = glow 1..6) instead of a
// dynamic material instance, so every drop with the same look shares one material and UE auto-instances them.
// M_DL_LootDrop / M_DL_LootRimOverlay (made by code/loot-visuals/ue_python/setup_loot_look.py) read those slots.
// When a look's material is not one of ours (a pack material), RimOverlayMaterial is put on as an overlay so the
// rarity rim still shows.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Loot/DLLootTypes.h"
#include "DLLootDropLookComponent.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;
class UNiagaraSystem;
class UNiagaraComponent;

USTRUCT(BlueprintType)
struct FDLLootDropLook
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") TSoftObjectPtr<UStaticMesh> Mesh;
	/** Replaces every material slot of the mesh. Empty = keep the mesh's own materials. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") TSoftObjectPtr<UMaterialInterface> Material;
	/** The mesh is scaled so its longest side is this long (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look", meta = (ClampMin = "1")) float SizeCm = 32.f;
	/** Gap between the ground and the bottom of the mesh (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") float HoverCm = 3.f;
	/** Only read by M_DL_LootDrop (CPD 4/5); pack materials ignore them. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") float BobCm = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") float SpinTurnsPerSec = 0.f;
	/** Optional sparkle/beam, attached at the drop. Its user colour parameters get the rarity colour. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") TSoftObjectPtr<UNiagaraSystem> Sparkle;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") float SparkleScale = 1.f;
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLLootDropLookComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLLootDropLookComponent();

	/** Index = EDLRarity. A rarity past the end uses the last row. Defaults are set in the constructor. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") TArray<FDLLootDropLook> RarityLooks;

	/** The mesh component to drive (BP_LootDrop's "LootMesh"). Missing = first static mesh component, else one is made. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") FName MeshComponentName = TEXT("LootMesh");

	/** Overlay for looks whose material is not M_DL_LootDrop (keeps the rarity rim). None = no overlay. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") TSoftObjectPtr<UMaterialInterface> RimOverlayMaterial;
	/** Materials that already draw the rim themselves (no overlay needed). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") FString RimMaterialPrefix = TEXT("MI_DL_Loot");

	/** Niagara user parameters that receive the rarity colour. The LootDropVFX systems colour each emitter from its own
	 *  user parameter (User.C_Rays, User.C_Smoke, ...); User.Color alone leaves the beam in the pack's tint (seen 6 Dec). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") TArray<FName> SparkleColorParams;
	/** The rarity colour is multiplied by this for the sparkle (HDR glow). Keep low: emissives must not clip in SDR/HDR. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look", meta = (ClampMin = "0")) float SparkleColorBoost = 3.f;

	/** Bob/spin stop beyond this distance (cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") int32 WPODisableDistance = 4000;
	/** Mesh and sparkle are not drawn beyond this distance (cm); the rarity light still is. 0 = never culled. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") float DrawDistance = 9000.f;

	/** The actor's origin sits this far above the ground (UDLLootDistributionSubsystem::SpawnDrop adds 10 cm). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Loot|Look") float OriginAboveGroundCm = 10.f;

	/** Apply the look for this rarity. Colour is the DT_Rarity colour; Glow is 1 (Common) .. 6 (Legendary). Not on a dedicated server. */
	UFUNCTION(BlueprintCallable, Category = "Loot|Look")
	void ApplyLook(EDLRarity Rarity, FLinearColor Color, float Glow);

	UFUNCTION(BlueprintPure, Category = "Loot|Look") UStaticMeshComponent* GetLootMesh() const { return LootMesh.Get(); }
	/** True once ApplyLook put a look mesh (SM_LootPouch / SM_LootChest ...) on the mesh component: this component then
	 *  owns the drop's colour (CPD), and ADLLootDropActor::ApplyRarityLook skips its MID tint on that mesh. False while
	 *  the look meshes are missing (setup_loot_look.py not run yet: the placeholder cube keeps the MID tint). */
	UFUNCTION(BlueprintPure, Category = "Loot|Look") bool HasValidLook() const { return bLookMeshApplied && LootMesh.IsValid(); }

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UStaticMeshComponent* ResolveMeshComponent();
	void ApplySparkle(const FDLLootDropLook& L, const FLinearColor& Color, float Scale);

	TWeakObjectPtr<UStaticMeshComponent> LootMesh;
	UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> SparkleComp;
	int32 AppliedIndex = INDEX_NONE;
	bool bLookMeshApplied = false;
};
