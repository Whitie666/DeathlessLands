// Body proportions that are done on the bones of the evaluated pose (not with morphs), so the skin, the separate head
// mesh, the hair, the armour and every animation follow: leg length, head size, neck length, shoulder width and arm length.
#pragma once

#include "CoreMinimal.h"

class AActor;
struct FCompactPose;

namespace DLCreator
{
	// 1 = unchanged, each one.
	struct FBodyProportions
	{
		float Leg = 1.f;        // thigh and shin length (the pelvis is lifted to keep the feet on the ground)
		float Head = 1.f;       // size of the head
		float Neck = 1.f;       // length of the neck
		float Shoulders = 1.f;  // length of the collar bones (shoulder width)
		float Arm = 1.f;        // upper arm and forearm length

		bool IsNeutral() const
		{
			return FMath::IsNearlyEqual(Leg, 1.f, 1.e-3f) && FMath::IsNearlyEqual(Head, 1.f, 1.e-3f)
				&& FMath::IsNearlyEqual(Neck, 1.f, 1.e-3f) && FMath::IsNearlyEqual(Shoulders, 1.f, 1.e-3f)
				&& FMath::IsNearlyEqual(Arm, 1.f, 1.e-3f);
		}
	};

	// From the actor's UDLAppearanceComponent sliders (leg length, head size, neck, shoulders, arm length); neutral when it has none.
	DEATHLESSLANDS_API FBodyProportions GetProportions(const AActor* Owner);

	// Call on the worker thread, after the pose is evaluated.
	DEATHLESSLANDS_API void ApplyProportions(FCompactPose& Pose, const FBodyProportions& Proportions);

	// Leg length only, for bodies that take nothing else from the sliders (townsfolk).
	DEATHLESSLANDS_API float GetLegScale(const AActor* Owner);
	DEATHLESSLANDS_API void StretchLegs(FCompactPose& Pose, float LegScale);
}
