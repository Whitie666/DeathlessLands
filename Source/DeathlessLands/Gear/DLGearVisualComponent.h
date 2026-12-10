// Draws worn armor on a hero: one visible piece per slot, mixed freely across cloth / leather / mail / plate.
//
//  - Soft parts are skeletal meshes that follow the body's bones (leader pose) and carry copies of the body's slider and
//    jiggle morph targets (made by the DLGearBuild commandlet), so they fit every body the creator can make.
//  - Hard parts (helmets, pauldrons, greaves...) are static meshes on DLG_* sockets of the body mesh, nudged per slider
//    from DT_GearSocketFit.
//  - Which model and colours an item gets comes only from data the inventory already replicates (base, rarity, LookSeed,
//    set), so every client draws the same thing without extra network traffic.
//
// Lives on ADLHeroCharacter next to UDLAppearanceComponent. Does nothing on a dedicated server.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Gear/DLGearVisualTypes.h"
#include "DLGearVisualComponent.generated.h"

class USkeletalMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UDLAppearanceComponent;
class UDataTable;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FDLOnGearVisualsChanged);

/** DT_GearSocketFit (made by DLGearBuild, not hand-edited). Row name "<F|M>_<Socket>". Values are in socket space. */
USTRUCT(BlueprintType)
struct DEATHLESSLANDS_API FDLGearSocketFitRow : public FTableRowBase
{
	GENERATED_BODY()
	/** Morph target name (DL_Weight, DL_Shoulders ...) -> movement in cm at morph weight 1. "_Neg" morphs have their own entries. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TMap<FName, FVector> Offset;
	/** Morph target name -> uniform scale change at weight 1 (0.08 = 8% bigger). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TMap<FName, float> Scale;
};

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLGearVisualComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLGearVisualComponent();

	/** Replaces everything worn. Slots not in the list are emptied. Safe to call with the same list again (no work). */
	UFUNCTION(BlueprintCallable, Category = "Gear") void SetPieces(const TArray<FDLGearPieceDesc>& Pieces);
	UFUNCTION(BlueprintCallable, Category = "Gear") void SetPiece(const FDLGearPieceDesc& Piece);
	UFUNCTION(BlueprintCallable, Category = "Gear") void ClearSlot(EDLGearSlot Slot);
	UFUNCTION(BlueprintCallable, Category = "Gear") void ClearAll();

	/** Show or hide a worn slot (the inventory's saved "Show helmet" / "Show coat" options are pushed here by DLGear::SyncFromInventory).
	 *  Local only: the inventory component replicates the player's choice. */
	UFUNCTION(BlueprintCallable, Category = "Gear") void SetSlotShown(EDLGearSlot Slot, bool bShown);
	UFUNCTION(BlueprintPure, Category = "Gear") bool IsSlotShown(EDLGearSlot Slot) const { return (int32)Slot < (int32)EDLGearSlot::Count && !bSlotHidden[(int32)Slot]; }
	/** Preview helpers (creator / inventory preview). */
	void SetHelmetShown(bool bShown) { SetSlotShown(EDLGearSlot::Helmet, bShown); }
	bool IsHelmetShown() const { return IsSlotShown(EDLGearSlot::Helmet); }

	/** The look a piece resolves to (model row, palette, glow). Pure function of the description and the tables. */
	UFUNCTION(BlueprintPure, Category = "Gear") static bool ResolveLook(const FDLGearPieceDesc& Piece, FDLGearResolvedLook& OutLook);

	UFUNCTION(BlueprintPure, Category = "Gear") bool GetWorn(EDLGearSlot Slot, FDLGearPieceDesc& OutPiece) const;
	/** Union of EDLBodyRegion bits hidden by what is worn. */
	UFUNCTION(BlueprintPure, Category = "Gear") int32 GetHiddenBodyRegions() const { return HiddenRegions; }
	UFUNCTION(BlueprintPure, Category = "Gear") EDLGearHairMode GetHairMode() const { return HairMode; }

	/** Which body to dress. Defaults to the owner's UDLAppearanceComponent target mesh. */
	void SetBodyMesh(USkeletalMeshComponent* Body);

	/** For the creator / inventory preview: dress a preview actor's body without replication. */
	void SetPreviewMode(bool bPreview) { bPreviewMode = bPreview; }

	UPROPERTY(BlueprintAssignable, Category = "Gear") FDLOnGearVisualsChanged OnGearVisualsChanged;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FSlotVisual
	{
		bool bWorn = false;
		FDLGearPieceDesc Desc;
		FDLGearResolvedLook Look;
		FDLGearLookRow RowData;                // own copy: the table can be unloaded or re-imported while the piece is worn
		const FDLGearLookRow* Row = nullptr;   // &RowData while a look is resolved
		TArray<FSoftObjectPath> Requested;     // asset paths asked for by the last rebuild
		TWeakObjectPtr<USkeletalMeshComponent> Deform;
		TArray<TWeakObjectPtr<UStaticMeshComponent>> Rigid;
		TArray<FName> RigidSockets;
		TArray<float> RigidFit;     // size correction per rigid part (oversized source models), kept through socket fit
		TSharedPtr<FStreamableHandle> Loading;
		int32 Generation = 0;      // bumps on every change so a late async load cannot overwrite a newer piece
		double LoadStart = 0.0;    // when the async load was asked for (stuck loads finish synchronously)
		bool bBuilt = false;
	};

	bool IsVisual() const;
	USkeletalMeshComponent* GetBody() const;
	bool IsFemaleBody() const;
	void EnsureTables();

	void RebuildSlot(EDLGearSlot Slot);
	void DestroySlot(FSlotVisual& V);
	void OnSlotLoaded(EDLGearSlot Slot, int32 Generation);
	void BuildSlotComponents(EDLGearSlot Slot);
	void ApplyLookMaterials(FSlotVisual& V);
	void RefreshDerived();            // hidden body regions, hair mode, helmet visibility
	void ApplyHiddenRegions();
	void ApplyHairMode();
	void CopyBodyMorphs(bool bSliders, bool bJiggle);
	void ApplySocketFit();

	FSlotVisual Slots[(int32)EDLGearSlot::Count];

	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> BodyOverride;
	UPROPERTY(Transient) TObjectPtr<UDataTable> LooksTable;       // held so rows and lookups survive garbage collection
	UPROPERTY(Transient) TObjectPtr<UDataTable> PalettesTable;
	UPROPERTY(Transient) TObjectPtr<UDataTable> SocketFitTable;
	bool bSocketFitTried = false;   // DT_GearSocketFit is written by DLGearBuild and may not exist yet: try once per hero
	UPROPERTY(Transient) TObjectPtr<UObject> LastBodyAsset;                              // rebuild when the body mesh swaps (sex change in the creator)

	bool bSlotHidden[(int32)EDLGearSlot::Count] = {};

	int32 HiddenRegions = 0;
	int32 AppliedHiddenRegions = -1;
	EDLGearHairMode HairMode = EDLGearHairMode::Show;
	bool bPreviewMode = false;
	TArray<float> LastSliderWeights;   // slider morph weights last copied to the pieces
	TArray<float> LastJiggleWeights;   // body jiggle weights last copied to the pieces
	float HairRecheck = 0.f;
};
