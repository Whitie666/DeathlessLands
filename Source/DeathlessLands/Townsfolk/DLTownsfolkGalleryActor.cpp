#include "Townsfolk/DLTownsfolkGalleryActor.h"

#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextRenderComponent.h"

ADLTownsfolkGalleryActor::ADLTownsfolkGalleryActor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetCanBeDamaged(false);

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Root);
	Body->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));   // mannequin skeleton faces +Y
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetGenerateOverlapEvents(false);

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Root);
	Label->SetRelativeLocation(FVector(0.f, 0.f, 215.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetVerticalAlignment(EVRTA_TextBottom);
	Label->SetWorldSize(6.f);
	Label->SetTextRenderColor(FColor(235, 225, 200));
	Label->SetCastShadow(false);
}

void ADLTownsfolkGalleryActor::SetLabel(const FString& Text)
{
	// One gear piece per line ("Chest:Clot"), so labels of neighbours 1.1 m apart do not run into each other.
	TArray<FString> Words;
	Text.Replace(TEXT("\n"), TEXT(" ")).ParseIntoArray(Words, TEXT(" "), true);
	FString Out;
	for (const FString& W : Words)
	{
		if (!Out.IsEmpty())
		{
			Out += (W.Contains(TEXT(":")) || Out.EndsWith(TEXT(","))) ? TEXT("\n") : TEXT(" ");
		}
		Out += W;
	}
	Label->SetText(FText::FromString(Out));
}
