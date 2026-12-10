// Builds the character creator's assets (editor only):
//   - SKM_DL_Female / SKM_DL_Male: copies of the UE5 mannequins with body-slider and jiggle morph targets,
//     generated from the mesh itself (vertex positions, skin weights, reference skeleton).
//   - M_DL_Skin / M_DL_Hair: simple tintable materials.
//   - SM_Hair_*: hair pieces generated from the head shape, plus Source/.../DLHairLayout.inl (where they sit).
// Everything is saved under /Game/CharacterCreator and rebuilt in place on every run.
//
// UnrealEditor-Cmd.exe DeathlessLands.uproject -run=DLCreatorBuild [-Dump] [-SkipMaterials] [-Hair]
//   -EyeMaterial: only M_DL_Eye + MI_DL_EyeL/R (iris colours and patterns, pupil shapes, sclera, glow), then exits.
//   -Makeup: only the makeup masks (Materials/Makeup/T_DL_MakeupA/B_<Sex>) + M_DL_HumanFace(Male), then exits.
//   -SkinLook: only the porcelain skin look (Materials/SSP_DL_Porcelain, M_DL_Skin, M_DL_HumanBody, the makeup masks and
//    M_DL_HumanFace(Male): SkinSmooth / SkinSheen / SkinGlow / SkinRosy params), then exits. -Makeup does the same.
//   -KeepSkinProfile: the skin materials keep SSP_skin_unified instead of SSP_DL_Porcelain.
//   -MetaHuman also builds all of them.
#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "DLCreatorBuild.generated.h"

UCLASS()
class UDLCreatorBuildCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UDLCreatorBuildCommandlet();
	virtual int32 Main(const FString& Params) override;
};
