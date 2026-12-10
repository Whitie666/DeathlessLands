// Place ONE in the persistent world. Maps story states to World Partition Data Layers
// (DL_SC_DesertersGone, DL_IW_Healed, DL_TR_SsarakRuin, DL_BM_DenBurned, DL_EV_RaidersGone, lantern layers...).
// Server sets runtime states; World Partition replicates them to clients by itself.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLStoryDataLayerController.generated.h"

class UDataLayerAsset;

USTRUCT(BlueprintType)
struct FDLStoryDataLayerBinding
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly) FName StoryState;
	/** Activated while the state is set (Unloaded otherwise). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UDataLayerAsset> LayerWhenSet;
	/** Activated while the state is NOT set (Unloaded once it flips). E.g. the old thorn valley. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly) TObjectPtr<UDataLayerAsset> LayerWhenUnset;
};

UCLASS()
class DEATHLESSLANDS_API ADLStoryDataLayerController : public AActor
{
	GENERATED_BODY()

public:
	ADLStoryDataLayerController();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	TArray<FDLStoryDataLayerBinding> Bindings;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION() void HandleStateChanged(FName State, bool bIsSet, bool bInitial);
	void ApplyBinding(const FDLStoryDataLayerBinding& B, bool bIsSet);
	void ApplyAll();

	TWeakObjectPtr<class UDLStoryStateComponent> Bound;
	FTimerHandle RetryTimer;
};
