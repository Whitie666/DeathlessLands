// DL.Townsfolk.Gallery line-up member: a local, non-replicated body with a label, dressed like any townsfolk.
// For screenshots of variety and clipping. Never placed in levels, never saved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DLTownsfolkGalleryActor.generated.h"

class USkeletalMeshComponent;
class UTextRenderComponent;

UCLASS(NotPlaceable, Transient)
class DEATHLESSLANDS_API ADLTownsfolkGalleryActor : public AActor
{
	GENERATED_BODY()

public:
	ADLTownsfolkGalleryActor();

	USkeletalMeshComponent* GetBody() const { return Body; }
	void SetLabel(const FString& Text);

private:
	UPROPERTY(VisibleAnywhere, Category = "Gallery") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, Category = "Gallery") TObjectPtr<USkeletalMeshComponent> Body;
	UPROPERTY(VisibleAnywhere, Category = "Gallery") TObjectPtr<UTextRenderComponent> Label;
};
