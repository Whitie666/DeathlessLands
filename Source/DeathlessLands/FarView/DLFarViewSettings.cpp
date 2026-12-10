#include "FarView/DLFarViewSettings.h"

UDLFarViewSettings::UDLFarViewSettings()
{
	// Defaults (DefaultGame.ini may override every value). Low keeps the engine's landscape LODs; higher tiers keep far
	// hills finer. Cost is landscape triangles only (no shadows, no extra draw calls); measured budget in README.
	auto Tier = [](float Land, float Land0, float SM, float BeaconM, float LabelM)
	{
		FDLFarViewTier T;
		T.LandscapeLODDistribution = Land;
		T.LandscapeLOD0Distribution = Land0;
		T.StaticMeshLODDistanceScale = SM;
		T.BeaconMaxDistanceM = BeaconM;
		T.LabelMaxDistanceM = LabelM;
		return T;
	};
	Tiers.Add(Tier(1.00f, 1.00f, 1.00f, 4000.f, 6000.f));    // Low
	Tiers.Add(Tier(1.15f, 1.00f, 1.00f, 5000.f, 7000.f));    // Medium
	Tiers.Add(Tier(1.30f, 1.15f, 0.90f, 6000.f, 8000.f));    // High
	Tiers.Add(Tier(1.50f, 1.30f, 0.80f, 8000.f, 10000.f));   // Epic
	Tiers.Add(Tier(1.75f, 1.50f, 0.70f, 10000.f, 12000.f));  // Cinematic

	BeaconMaterial = FSoftObjectPath(TEXT("/Game/DL/FarView/M_DL_FarBeacon.M_DL_FarBeacon"));
	BeaconMesh = FSoftObjectPath(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	BeaconHeightM = { 250.f, 280.f, 320.f, 360.f, 400.f, 550.f, 700.f };
	BeaconColour = {
		FLinearColor(0.30f, 0.90f, 0.60f),   // I
		FLinearColor(0.30f, 0.60f, 1.00f),   // II
		FLinearColor(0.62f, 0.35f, 1.00f),   // III
		FLinearColor(1.00f, 0.55f, 0.20f),   // IV
		FLinearColor(1.00f, 0.25f, 0.15f),   // V
		FLinearColor(1.00f, 0.80f, 0.30f),   // S
		FLinearColor(0.90f, 0.10f, 0.25f),   // SS
	};
}

const FDLFarViewTier& UDLFarViewSettings::TierFor(int32 ViewDistanceQuality) const
{
	static const FDLFarViewTier Fallback;
	if (Tiers.Num() == 0)
	{
		return Fallback;
	}
	return Tiers[FMath::Clamp(ViewDistanceQuality, 0, Tiers.Num() - 1)];
}
