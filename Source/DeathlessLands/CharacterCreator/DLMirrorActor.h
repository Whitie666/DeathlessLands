// The town mirror: a standing mirror where a living hero changes hair, beard, brows, accessories and eye colour.
// F (or the pad's interact button) next to it opens the character creator in mirror mode (ADLPlayerController::OpenMirror);
// DONE sends the look to the server, which checks that a mirror is in reach (ServerRange) before it applies anything.
// Place it in a town map, or let DLTownAutoSetup put one beside a town vendor (or at an actor tagged "DLMirror").
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLMirrorActor.generated.h"

class UStaticMeshComponent;
class UTextRenderComponent;

UCLASS(Blueprintable)
class DEATHLESSLANDS_API ADLMirrorActor : public AActor
{
	GENERATED_BODY()

public:
	ADLMirrorActor();

	// Client: how close the hero must be for F to open the mirror.
	static constexpr float UseRange = 250.f;
	// Server: how close the hero must be when the new look arrives (a little more, for lag and nudges).
	static constexpr float ServerRange = 450.f;

	// The nearest mirror within Range of From, or null.
	static ADLMirrorActor* FindNear(const AActor* From, float Range);

	// Where a hero stands to look into it (in front of the glass).
	FVector GetUseSpot() const { return GetActorLocation() + GetActorForwardVector() * 140.f + FVector(0.f, 0.f, 90.f); }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, Category = "Mirror")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "Mirror")
	TObjectPtr<UStaticMeshComponent> Frame;

	UPROPERTY(VisibleAnywhere, Category = "Mirror")
	TObjectPtr<UStaticMeshComponent> Glass;

	// "MIRROR / [F] change your look", shown to the local hero when near.
	UPROPERTY(VisibleAnywhere, Category = "Mirror")
	TObjectPtr<UTextRenderComponent> Label;

	UPROPERTY(EditAnywhere, Category = "Mirror")
	FLinearColor FrameColor = FLinearColor(0.20f, 0.12f, 0.04f);

	UPROPERTY(EditAnywhere, Category = "Mirror")
	FLinearColor GlassColor = FLinearColor(0.70f, 0.78f, 0.86f);

private:
	float LabelRefresh = 0.f;
};
