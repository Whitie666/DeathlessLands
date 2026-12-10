// DeathlessLands - fix pack playtest_8dec_b (8 Dec 2026): feedback for the held right-click (heavy) charge.
//
// Whitie 8 Dec: "charging should show a charge bar, and on release there should be a sound and effect".
//  - UDLHeavyChargeFXComponent (added to a hero on its first charge, every machine except a dedicated server):
//    while charging a low hum (sound slot Skill.Charge.phys, loop) and a weapon glow (VFX slot Aura.phys); at full
//    charge a short flash (Cast.phys, small) and ping; on release a burst at the swing (VFX Cast.phys + Impact.phys
//    scaled by the charge, sound Skill.Cast.phys + Skill.Impact.phys). Remote heroes use their own start time.
//  - UDLChargeBarSubsystem (local player): a Royal style bar under the crosshair while the local hero charges,
//    gold fill, brighter and pulsing at full charge; fades out after release.
// Console: dl.Heavy.ChargeFX 0 (no sound/VFX), dl.Heavy.ChargeBar 0 (no bar), dl.Heavy.ChargeBarY 0.62 (screen height).
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Tickable.h"
#include "DLHeavyChargeFX.generated.h"

class ACharacter;
class UAudioComponent;
class UFXSystemComponent;

UCLASS(ClassGroup = (DeathlessLands))
class DEATHLESSLANDS_API UDLHeavyChargeFXComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLHeavyChargeFXComponent();

	/** Hero hooks (PlayActionLocal: HeavyCharge / HeavyAttack / HeavyChargeCancel). Safe on any machine. */
	static void OnChargeStart(ACharacter* Hero);
	static void OnChargeRelease(ACharacter* Hero);
	static void OnChargeCancel(ACharacter* Hero);

	/** 0..1 while charging, -1 when not. */
	float GetChargeFrac() const;
	/** Seconds since the last release (for the bar fade), large when none. */
	float GetSinceRelease() const;
	float GetLastReleaseFrac() const { return LastReleaseFrac; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	static UDLHeavyChargeFXComponent* Find(ACharacter* Hero, bool bCreate);
	void Begin();
	void Finish(bool bReleased);
	USceneComponent* FXAttach() const;

	double StartTime = -1.0;
	double ReleaseTime = -100.0;
	float LastReleaseFrac = 0.f;
	bool bFullPinged = false;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Loop;
	UPROPERTY(Transient) TObjectPtr<UFXSystemComponent> Glow;
};

UCLASS()
class DEATHLESSLANDS_API UDLChargeBarSubsystem : public ULocalPlayerSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UDLChargeBarSubsystem, STATGROUP_Tickables); }
	virtual ETickableTickType GetTickableTickType() const override { return IsTemplate() ? ETickableTickType::Never : ETickableTickType::Always; }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	/** Read by the bar widget: -1 = hidden. */
	float GetBarFrac(float& OutAlpha, bool& bOutFull) const;

private:
	TSharedPtr<class SWidget> Bar;
	TWeakObjectPtr<class UGameViewportClient> AddedTo;
};
