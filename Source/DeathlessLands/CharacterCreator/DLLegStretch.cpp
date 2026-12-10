#include "CharacterCreator/DLLegStretch.h"

#include "BonePose.h"
#include "BoneContainer.h"
#include "GameFramework/Actor.h"
#include "CharacterCreator/DLAppearanceComponent.h"
#include "CharacterCreator/DLAppearanceTypes.h"

namespace
{
	// Change at the slider ends.
	constexpr float LegRange = 0.12f;       // +-12 % leg length
	constexpr float HeadRange = 0.10f;      // +-10 % head size
	constexpr float NeckRange = 0.30f;      // +-30 % neck length (about 2.5 cm)
	constexpr float ShoulderRange = 0.14f;  // +-14 % collar bone length (about 2 cm a side)
	constexpr float ArmRange = 0.10f;       // +-10 % upper arm and forearm length

	FTransform RefComponentSpace(const FReferenceSkeleton& Ref, int32 Bone)
	{
		FTransform T = FTransform::Identity;
		for (int32 B = Bone; B != INDEX_NONE; B = Ref.GetParentIndex(B))
		{
			T = T * Ref.GetRefBonePose()[B];
		}
		return T;
	}

	// Lengthens a bone: every child of it (the next joint, twist and corrective bones) moves along the bone's own
	// direction (towards AxisChild in the reference pose), in proportion to how far along the bone it sits.
	void StretchBone(FCompactPose& Pose, const FBoneContainer& Bones, const FReferenceSkeleton& Ref, int32 Bone, int32 AxisChild, float Scale)
	{
		if (Bone == INDEX_NONE || AxisChild == INDEX_NONE || FMath::IsNearlyEqual(Scale, 1.f, 1.e-3f))
		{
			return;
		}
		const FVector Axis = Ref.GetRefBonePose()[AxisChild].GetTranslation().GetSafeNormal();
		for (const FCompactPoseBoneIndex B : Pose.ForEachBoneIndex())
		{
			const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(B);
			if (Parent.IsValid() && Bones.MakeMeshPoseIndex(Parent).GetInt() == Bone)
			{
				FTransform& T = Pose[B];
				const FVector Tr = T.GetTranslation();
				T.SetTranslation(Tr + Axis * (FVector::DotProduct(Tr, Axis) * (Scale - 1.f)));
			}
		}
	}
}

namespace DLCreator
{
	FBodyProportions GetProportions(const AActor* Owner)
	{
		FBodyProportions P;
		if (const UDLAppearanceComponent* Component = Owner ? Owner->FindComponentByClass<UDLAppearanceComponent>() : nullptr)
		{
			const FDLAppearance& A = Component->GetAppearance();
			P.Leg = 1.f + LegRange * A.GetSlider(EDLBodySlider::LegLength);
			// Head, neck, shoulders and arms only on the MetaHuman heroes: the older bodies have morphs for them.
			if (Component->HasHumanBody())
			{
				P.Head = 1.f + HeadRange * A.GetSlider(EDLBodySlider::HeadSize);
				P.Neck = 1.f + NeckRange * A.GetSlider(EDLBodySlider::Neck);
				P.Shoulders = 1.f + ShoulderRange * A.GetSlider(EDLBodySlider::Shoulders);
				P.Arm = 1.f + ArmRange * A.GetSlider(EDLBodySlider::ArmLength);
			}
		}
		return P;
	}

	float GetLegScale(const AActor* Owner)
	{
		return GetProportions(Owner).Leg;
	}

	void StretchLegs(FCompactPose& Pose, float LegScale)
	{
		FBodyProportions P;
		P.Leg = LegScale;
		ApplyProportions(Pose, P);
	}

	void ApplyProportions(FCompactPose& Pose, const FBodyProportions& Proportions)
	{
		if (Proportions.IsNeutral() || Pose.GetNumBones() == 0)
		{
			return;
		}
		const FBoneContainer& Bones = Pose.GetBoneContainer();
		const FReferenceSkeleton& Ref = Bones.GetReferenceSkeleton();

		// ---- legs ----
		if (!FMath::IsNearlyEqual(Proportions.Leg, 1.f, 1.e-3f))
		{
			const int32 Pelvis = Ref.FindBoneIndex(TEXT("pelvis"));
			float Lift = 0.f;
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const int32 Thigh = Ref.FindBoneIndex(Side == 0 ? TEXT("thigh_l") : TEXT("thigh_r"));
				const int32 Calf = Ref.FindBoneIndex(Side == 0 ? TEXT("calf_l") : TEXT("calf_r"));
				const int32 Foot = Ref.FindBoneIndex(Side == 0 ? TEXT("foot_l") : TEXT("foot_r"));
				if (Thigh == INDEX_NONE || Calf == INDEX_NONE || Foot == INDEX_NONE)
				{
					continue;
				}
				Lift = FMath::Max(Lift, (RefComponentSpace(Ref, Thigh).GetLocation().Z - RefComponentSpace(Ref, Foot).GetLocation().Z) * (Proportions.Leg - 1.f));
				StretchBone(Pose, Bones, Ref, Thigh, Calf, Proportions.Leg);
				StretchBone(Pose, Bones, Ref, Calf, Foot, Proportions.Leg);
			}
			// Lift the pelvis by the extra leg height (component up, expressed in the pelvis's parent space).
			if (Pelvis != INDEX_NONE && Lift != 0.f)
			{
				const FCompactPoseBoneIndex P = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Pelvis));
				if (P.IsValid())
				{
					const int32 ParentRef = Ref.GetParentIndex(Pelvis);
					const FVector Up = ParentRef == INDEX_NONE ? FVector::UpVector : RefComponentSpace(Ref, ParentRef).GetRotation().UnrotateVector(FVector::UpVector);
					Pose[P].AddToTranslation(Up * Lift);
				}
			}
		}

		// ---- shoulders: longer or shorter collar bones ----
		for (int32 Side = 0; Side < 2; ++Side)
		{
			StretchBone(Pose, Bones, Ref, Ref.FindBoneIndex(Side == 0 ? TEXT("clavicle_l") : TEXT("clavicle_r")),
				Ref.FindBoneIndex(Side == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r")), Proportions.Shoulders);
		}

		// ---- arm length: upper arm and forearm (the hand follows) ----
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const int32 UpperArm = Ref.FindBoneIndex(Side == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"));
			const int32 LowerArm = Ref.FindBoneIndex(Side == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
			const int32 Hand = Ref.FindBoneIndex(Side == 0 ? TEXT("hand_l") : TEXT("hand_r"));
			StretchBone(Pose, Bones, Ref, UpperArm, LowerArm, Proportions.Arm);
			StretchBone(Pose, Bones, Ref, LowerArm, Hand, Proportions.Arm);
		}

		// ---- neck length: the two neck bones, each along its own direction ----
		const int32 Neck1 = Ref.FindBoneIndex(TEXT("neck_01"));
		const int32 Neck2 = Ref.FindBoneIndex(TEXT("neck_02"));
		const int32 Head = Ref.FindBoneIndex(TEXT("head"));
		if (Neck2 != INDEX_NONE)
		{
			StretchBone(Pose, Bones, Ref, Neck1, Neck2, Proportions.Neck);
			StretchBone(Pose, Bones, Ref, Neck2, Head, Proportions.Neck);
		}
		else
		{
			StretchBone(Pose, Bones, Ref, Neck1, Head, Proportions.Neck);
		}

		// ---- head size: scale of the head bone (the face mesh, hair and head accessories follow it) ----
		if (Head != INDEX_NONE && !FMath::IsNearlyEqual(Proportions.Head, 1.f, 1.e-3f))
		{
			const FCompactPoseBoneIndex H = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Head));
			if (H.IsValid())
			{
				Pose[H].SetScale3D(Pose[H].GetScale3D() * Proportions.Head);
			}
		}
	}
}
