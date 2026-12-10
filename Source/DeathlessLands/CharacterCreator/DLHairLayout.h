// Where each hair piece sits on the head. The numbers in DLHairLayout.inl are written by
// the DLCreatorBuild commandlet (-Hair) together with the meshes, so the two always match.
#pragma once

#include "CoreMinimal.h"
#include "CharacterCreator/DLAppearanceTypes.h"

namespace DLHair
{
	struct FPartFrame
	{
		EDLHairPart Part;
		// Root of the piece in mesh space (cm), relative to the head bone in the reference pose. Mesh space: Z up, face towards +Y.
		FVector Location;
		// Turns the piece's own space (growth along +Z) into mesh space.
		FRotator Rotation;
		// Length of the piece at scale 1 (cm), used for sway.
		float Length;
	};

	// Centre of the head relative to the head bone (mesh space, cm). Head-size changes scale around it.
	DEATHLESSLANDS_API FVector GetHeadCenter(bool bFemale);
	// The pieces are made on the female head; the male head is a little larger (per axis).
	DEATHLESSLANDS_API FVector GetHeadScale(bool bFemale);
	// How much the head grows at Head size = +1 (must match the DL_HeadSize morph target).
	constexpr float HeadSizeRange = 0.12f;

	DEATHLESSLANDS_API const FPartFrame& GetFrame(EDLHairPart Part);
}
