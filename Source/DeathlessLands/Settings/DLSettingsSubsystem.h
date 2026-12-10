// DeathlessLands - applies saved settings once all plugins (DLSS, FSR, Streamline) are loaded,
// and runs the hardware auto-detect on the very first launch. Client only.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "DLSettingsSubsystem.generated.h"

UCLASS()
class DEATHLESSLANDS_API UDLSettingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** True if this launch ran the first-time auto-detect (menu shows "We picked High for your PC"). */
	UFUNCTION(BlueprintPure, Category = "DL|Settings")
	bool DidAutoDetectThisLaunch() const { return bAutoDetectedThisLaunch; }

private:
	/** Capability probe + auto-detect or apply, on the first engine tick (vendor plugins loaded). */
	void DoInitialApply();

	bool bAutoDetectedThisLaunch = false;
	FTSTicker::FDelegateHandle InitialApplyHandle;
};
