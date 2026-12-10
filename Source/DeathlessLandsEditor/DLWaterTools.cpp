#include "DLWaterTools.h"

#include "WaterBodyActor.h"
#include "WaterBodyComponent.h"
#include "GerstnerWaterWaves.h"

bool UDLWaterTools::RebuildWaterBody(AWaterBody* WaterBody)
{
	UWaterBodyComponent* Component = WaterBody ? WaterBody->GetWaterBodyComponent() : nullptr;
	if (!Component)
	{
		return false;
	}
	FOnWaterBodyChangedParams Params;
	Params.bShapeOrPositionChanged = true;
	Params.bUserTriggered = true;
	Component->UpdateAll(Params);
	Component->UpdateWaterBodyRenderData();
	Component->MarkRenderStateDirty();
	WaterBody->MarkPackageDirty();
	return true;
}

bool UDLWaterTools::SetGerstnerWaves(AWaterBody* WaterBody, int32 NumWaves, float MinWavelengthM, float MaxWavelengthM, float MinAmplitudeM,
	float MaxAmplitudeM, float Steepness, float DirectionSpreadDeg, float WindAngleDeg, int32 Seed)
{
	if (!WaterBody || !WaterBody->GetWaterBodyComponent())
	{
		return false;
	}
	UGerstnerWaterWaves* Waves = NewObject<UGerstnerWaterWaves>(WaterBody, NAME_None, RF_Transactional);
	UGerstnerWaterWaveGeneratorSimple* Gen = NewObject<UGerstnerWaterWaveGeneratorSimple>(Waves, NAME_None, RF_Transactional);
	Gen->NumWaves = FMath::Clamp(NumWaves, 1, 64);
	Gen->Seed = Seed;
	Gen->MinWavelength = MinWavelengthM * 100.f;
	Gen->MaxWavelength = FMath::Max(MaxWavelengthM, MinWavelengthM) * 100.f;
	Gen->MinAmplitude = FMath::Max(MinAmplitudeM * 100.f, 0.01f);
	Gen->MaxAmplitude = FMath::Max(MaxAmplitudeM, MinAmplitudeM) * 100.f;
	Gen->WindAngleDeg = WindAngleDeg;
	Gen->DirectionAngularSpreadDeg = DirectionSpreadDeg;
	Gen->SmallWaveSteepness = FMath::Clamp(Steepness, 0.f, 1.f);
	Gen->LargeWaveSteepness = FMath::Clamp(Steepness * 0.5f, 0.f, 1.f);
	Waves->GerstnerWaveGenerator = Gen;
	Waves->RecomputeWaves(false);
	WaterBody->SetWaterWaves(Waves);
	return RebuildWaterBody(WaterBody);
}
