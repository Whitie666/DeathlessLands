// ADLHeroCharacter: IDLPairedBody for the paired ultimate (group 6, fix pack R5). Kept out of DLHeroCharacter.cpp.
// Body data comes from the replicated character creator look (UDLAppearanceComponent), so server and clients agree.
#include "Characters/DLHeroCharacter.h"
#include "CharacterCreator/DLAppearanceComponent.h"
#include "CharacterCreator/DLAppearanceTypes.h"

#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"

namespace DLHeroPairedPrivate
{
	// Neutral standing height of the two bodies (the creator Height slider scales the mesh by +-10 %).
	constexpr float DLHeroPairedFemaleHeightCm = 168.f;
	constexpr float DLHeroPairedMaleHeightCm = 180.f;
}

FDLPairedBodyInfo ADLHeroCharacter::GetPairedBodyInfo_Implementation() const
{
	using namespace DLHeroPairedPrivate;
	FDLPairedBodyInfo Info;
	const UDLAppearanceComponent* PairedLook = GetAppearanceComponent();
	if (!PairedLook)
	{
		Info.Frame = bFemaleBody ? EDLBodyFrame::Female : EDLBodyFrame::Male;
		return Info;
	}
	const FDLAppearance& A = PairedLook->GetAppearance();
	Info.Frame = A.bFemale ? EDLBodyFrame::Female : EDLBodyFrame::Male;
	// Same scale UDLAppearanceComponent applies to the mesh (1 + 0.10 x slider, slider -1..1).
	Info.HeightCm = (A.bFemale ? DLHeroPairedFemaleHeightCm : DLHeroPairedMaleHeightCm) * (1.f + 0.10f * A.GetSlider(EDLBodySlider::Height));
	Info.ChestSize = A.GetSlider01(EDLBodySlider::Chest);
	Info.WaistSize = A.GetSlider01(EDLBodySlider::Waist);
	Info.HipSize = A.GetSlider01(EDLBodySlider::Hips);
	Info.Muscle = A.GetSlider01(EDLBodySlider::Muscle);
	return Info;
}

void ADLHeroCharacter::SetPairedWeaponsHidden_Implementation(bool bHideWeapons)
{
	if (bHideWeapons)
	{
		// Hide what is visible now and remember it, so the scene end restores exactly that (a sheathed or empty slot
		// stays as it was).
		for (UStaticMeshComponent* C : { MainHandMesh.Get(), OffHandMesh.Get() })
		{
			if (C && C->IsVisible())
			{
				C->SetVisibility(false, true);
				PairedHiddenComponents.Add(C);
			}
		}
		// Gear visuals / townsfolk gear / bows attach their weapon and shield actors to the hero.
		TArray<AActor*> Attached;
		GetAttachedActors(Attached, true, true);
		for (AActor* Att : Attached)
		{
			if (Att && !Att->IsHidden())
			{
				Att->SetActorHiddenInGame(true);
				PairedHiddenActors.Add(Att);
			}
		}
		return;
	}
	for (const TWeakObjectPtr<USceneComponent>& W : PairedHiddenComponents)
	{
		if (USceneComponent* C = W.Get()) { C->SetVisibility(true, true); }
	}
	for (const TWeakObjectPtr<AActor>& W : PairedHiddenActors)
	{
		if (AActor* Att = W.Get()) { Att->SetActorHiddenInGame(false); }
	}
	PairedHiddenComponents.Reset();
	PairedHiddenActors.Reset();
}

void ADLHeroCharacter::SetPairedPartner_Implementation(APawn* Partner, bool bIsLead)
{
	PairedPartner = Partner;
	bPairedLead = Partner ? bIsLead : false;
	if (!Partner) { PairedExpressionWeights.Reset(); }
}

void ADLHeroCharacter::SetPairedExpression_Implementation(FName Expression, float Weight)
{
	if (Expression.IsNone()) { return; }
	const float W = FMath::Clamp(Weight, 0.f, 1.f);
	if (W <= 0.f) { PairedExpressionWeights.Remove(Expression); }
	else { PairedExpressionWeights.Add(Expression, W); }
	// Morph targets of the same name on the body and head meshes (no effect when a mesh has no such morph). The face
	// AnimBP can read GetPairedExpressionWeight instead and drive its curves.
	TArray<USkeletalMeshComponent*> Meshes;
	GetComponents<USkeletalMeshComponent>(Meshes);
	for (USkeletalMeshComponent* M : Meshes)
	{
		if (M && M->GetSkeletalMeshAsset() && M->FindMorphTarget(Expression)) { M->SetMorphTarget(Expression, W); }
	}
}

float ADLHeroCharacter::GetPairedExpressionWeight(FName Expression) const
{
	const float* W = PairedExpressionWeights.Find(Expression);
	return W ? *W : 0.f;
}
