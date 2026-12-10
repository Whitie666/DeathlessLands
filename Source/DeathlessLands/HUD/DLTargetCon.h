// target_aggro (8 Dec 2026): level "con" colour of a target compared with your hero, shared by the canvas target
// frame (ADLHUD) and the Royal target frame (UDLTargetFrameWidget). Linear colours, all <= 1 (SDR/HDR safe).
//   5+ levels above you   red      (deadly)
//   3-4 above             orange   (hard)
//   -2 .. +2              white    (even)
//   3-9 below             green    (easy)
//   10+ below             grey     (trivial)
#pragma once

#include "CoreMinimal.h"

namespace DLTargetCon
{
	inline FLinearColor LevelColor(int32 TargetLevel, int32 HeroLevel)
	{
		const int32 D = TargetLevel - HeroLevel;
		if (D >= 5)   { return FLinearColor(0.90f, 0.06f, 0.04f, 1.f); }
		if (D >= 3)   { return FLinearColor(1.00f, 0.38f, 0.03f, 1.f); }
		if (D >= -2)  { return FLinearColor(0.86f, 0.82f, 0.74f, 1.f); }
		if (D >= -9)  { return FLinearColor(0.20f, 0.70f, 0.18f, 1.f); }
		return FLinearColor(0.35f, 0.35f, 0.35f, 1.f);
	}
}
