// IMC_PairedInvite built in C++ (group 6, fix pack R5), so no input assets are needed on the PC.
// While a paired invite is on screen the owning client adds a runtime mapping context at priority 10:
//   Accept  = Y, Gamepad D-pad Up      (DT_InputActions rows Paired.Accept / Paired.Accept.Pad)
//   Decline = N, Gamepad D-pad Down    (Paired.Decline / Paired.Decline.Pad)
// Both actions consume their keys, so D-pad Up does not also call the mount while the prompt is up.
// When the keybind subsystem has the pack mappings Paired.Accept / Paired.Decline (after the DT rows are imported),
// their current keys are used instead of the defaults. Lives on the PlayerController, created on demand.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "InputCoreTypes.h"
#include "DLPairedInviteInput.generated.h"

class APlayerController;
class UDLPairedUltimateComponent;
class UInputAction;
class UInputMappingContext;

UCLASS(ClassGroup = (DeathlessLands))
class DEATHLESSLANDS_API UDLPairedInviteInput : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLPairedInviteInput();

	/** Owning client: show (true) or hide (false) the invite keys for this PlayerController. */
	static void SetInviteOpen(APlayerController* PC, UDLPairedUltimateComponent* Paired, bool bOpen);

protected:
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void Build();
	void Apply(bool bOpen);
	void Watch();
	void HandleAccept();
	void HandleDecline();

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> Context;
	UPROPERTY(Transient) TObjectPtr<UInputAction> AcceptAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> DeclineAction;
	TWeakObjectPtr<UDLPairedUltimateComponent> Paired;
	TWeakObjectPtr<class UInputComponent> BoundTo;
	bool bAdded = false;
	FTimerHandle WatchTimer;
};
