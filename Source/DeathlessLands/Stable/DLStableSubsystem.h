// DeathlessLands - mounts_pets pack (6 Dec 2026): opens the stable window (F9 = keybind row UI.Stable, the pet frame's STABLE button,
// DL.Stable.Open) through the Royal window stack (Escape closes it, cursor handled there) and keeps the pet frame on
// screen while a mount is equipped. Local player only; nothing runs on a dedicated server.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Tickable.h"
#include "DLStableSubsystem.generated.h"

class UUserWidget;
class UDLRoyalStableWindow;
class UDLRoyalPetFrame;
class APlayerController;

UCLASS()
class DEATHLESSLANDS_API UDLStableSubsystem : public ULocalPlayerSubsystem, public FTickableGameObject
{
	GENERATED_BODY()
public:
	virtual void Deinitialize() override;

	// FTickableGameObject
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	UFUNCTION(BlueprintCallable, Category = "Stable") void ToggleStable();
	UFUNCTION(BlueprintCallable, Category = "Stable") void SetStableOpen(bool bOpen);
	UFUNCTION(BlueprintPure, Category = "Stable") bool IsStableOpen() const;

	/** Pet frame shows only with an equipped mount (unless bHidePetFrameWithoutMount is off). */
	void UpdatePetFrameVisibility();
	/** Alt+drag on the pet frame. */
	void MovePetFrameTo(const FVector2D& ScreenPos, const FVector2D& GrabOffset);
	void SavePetFramePos();

private:
	APlayerController* GetPC() const;
	void EnsurePetFrame();
	void ApplyPetFramePos();

	UPROPERTY(Transient) TObjectPtr<UUserWidget> StableWindow;
	UPROPERTY(Transient) TObjectPtr<UUserWidget> PetFrame;
	TWeakObjectPtr<APlayerController> BoundPC;
	FVector2D PetFramePos = FVector2D(-1.f, -1.f);
	bool bWasOpen = false;
};
