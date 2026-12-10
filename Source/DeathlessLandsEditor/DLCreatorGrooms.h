// Character creator: strand hair for the MetaHuman hero heads. Fits the project's grooms (hair, eyebrows) to each head,
// and grows the "proc:" styles and the beards strand by strand on the head itself.
#pragma once

#include "CoreMinimal.h"

class UPackage;
class USkeletalMesh;

namespace DLCreatorGrooms
{
	// Makes /Game/CharacterCreator/Hair/Grooms/GR_<Style>_<Sex> (the strands) and GB_<Style>_<Sex> (binding to the head)
	// for every style in DLCreator::GetGroomStyles(), the eyebrows and the beards (DLCreator::GetBeardStyles(), men).
	// Only: comma separated style names to build just those (empty = all). Returns the number of errors.
	// Hair volume is baked into the strands (roots lift off the scalp, fuller silhouette, varied locks, flyaways):
	// amounts from the console variables dl.Look.HairVolume / dl.Look.HairFlyaways (default 1 = the porcelain look),
	// overridden on the command line by -HairVolume=<0..3> / -HairFlyaways=<0..3>; -NoHairVolume = the old shapes.
	// The strands of eyebrows and beards are not moved by it (every groom gets thicker strands on its lower LODs).
	int32 Build(TArray<UPackage*>& ToSave, bool bDump, const FString& Only);

	// The scalp of a hero head, for a point on its skin (any LOD). Growth: where scalp hair grows (0..1), from the
	// hairline of the MetaHuman reference groom with its holes closed. Shade: how strongly the skin under the hair
	// takes the hair's colour (0..1); it is gone at the hairline. Both unset when the reference groom or its head is
	// missing.
	struct FScalp
	{
		TFunction<float(const FVector3f&)> Growth;
		TFunction<float(const FVector3f&)> Shade;
		bool IsValid() const { return (bool)Growth && (bool)Shade; }
	};
	FScalp MakeScalp(USkeletalMesh* Head);
}
