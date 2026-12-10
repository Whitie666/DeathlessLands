// DeathlessLands - traversal pack: IMC_Glider / IMC_Swim while gliding / swimming (R5 fix pack, group 4).
// Created at runtime by UDLGliderComponent::BeginPlay on every hero; only does work on the locally controlled hero.
// When the settings-pack input assets are in use (UDLKeybindSubsystem has IA_Move), it adds IMC_Glider while gliding and
// IMC_Swim while swimming (priority UDLTraversalSettings::GliderSwimContextPriority, default 5, so they win over Space /
// Left Ctrl / face buttons), removes them afterwards, and binds their actions:
//   IA_GliderClose  -> UDLTraversalMovementComponent::RequestCloseGlider
//   IA_SwimUp       -> Jump + bWantsToClimb (the same as Space in water, climbs out at a bank)
//   IA_SwimDown     -> Crouch (the swim code dives while crouch is held)
// Remapped keys (keybind menu, rows Glider.Close / Swim.Up / Swim.Down) apply through Enhanced Input user settings.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DLTraversalInputContexts.generated.h"

class UInputMappingContext;
class UInputAction;
class UInputComponent;
class UEnhancedInputLocalPlayerSubsystem;

UCLASS(ClassGroup = (DeathlessLands))
class DEATHLESSLANDS_API UDLTraversalInputContextComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLTraversalInputContextComponent();

	/** Adds the component to Owner at runtime (once). Not on a dedicated server. */
	static UDLTraversalInputContextComponent* EnsureFor(AActor* Owner);

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void LoadContextsOnce();
	void SetContextActive(UInputMappingContext* Context, bool bOn, bool& bInOutActive);
	void BindActionsIfNeeded();
	void ReleaseSwimInput();

	void HandleGliderClose();
	void HandleSwimUpStarted();
	void HandleSwimUpCompleted();
	void HandleSwimDownStarted();
	void HandleSwimDownCompleted();

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> GliderContext;
	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> SwimContext;

	TWeakObjectPtr<UInputComponent> BoundInputComponent;
	/** The local player's Enhanced Input subsystem the contexts were added to (removal still works after unpossess). */
	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> CachedEnhancedInput;
	bool bContextsLoaded = false;
	bool bGliderContextActive = false;
	bool bSwimContextActive = false;
	bool bSwimUpHeld = false;
	bool bSwimDownHeld = false;
};
