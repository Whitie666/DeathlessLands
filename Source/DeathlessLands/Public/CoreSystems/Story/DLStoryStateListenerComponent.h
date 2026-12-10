// Drop on any actor that reacts to a server story state: spawners (swap/count), settlements (aggro profile),
// vendors, the Unwound Clock, lantern sets, post-process volumes, heat volumes...
// Built-in actions cover show/hide; anything else goes in the BP event OnStoryStateApplied.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DLStoryStateListenerComponent.generated.h"

UENUM(BlueprintType)
enum class EDLStoryListenerAction : uint8
{
	/** Only fire the event. */
	EventOnly,
	/** Actor visible + collidable only while the state is set (e.g. new hamlet vendor stall). */
	ShowWhenSet,
	/** Actor hidden + no collision once the state is set (e.g. oni raid banners). */
	HideWhenSet
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FDLOnStoryStateApplied, bool, bIsSet, bool, bInitial);

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLStoryStateListenerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLStoryStateListenerComponent();

	/** Row name in DT_ServerStoryStates, e.g. SS_HC_OniSpared. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	FName StoryState;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Story")
	EDLStoryListenerAction Action = EDLStoryListenerAction::EventOnly;

	/** Fires once at start (bInitial = true) and again whenever the state flips. Runs on server and clients. */
	UPROPERTY(BlueprintAssignable, Category = "Story")
	FDLOnStoryStateApplied OnStoryStateApplied;

	UFUNCTION(BlueprintPure, Category = "Story") bool IsSet() const { return bLastSet; }
	/** Real seconds since the state flipped (0 if not set). Use for slow blends like the Grey Kingdom colour return. */
	UFUNCTION(BlueprintPure, Category = "Story") float GetSecondsSinceSet() const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void TryBind();
	void HandleGameStateSet(class AGameStateBase* GameState);
	UFUNCTION() void HandleStateChanged(FName State, bool bIsSet, bool bInitial);
	void Apply(bool bIsSet, bool bInitial);

	TWeakObjectPtr<class UDLStoryStateComponent> Bound;
	FDelegateHandle GameStateSetHandle;
	bool bLastSet = false;
	bool bApplied = false;
};
