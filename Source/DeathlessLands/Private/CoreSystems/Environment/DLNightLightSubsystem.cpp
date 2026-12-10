#include "CoreSystems/Environment/DLNightLightSubsystem.h"
#include "CoreSystems/Environment/DLAtmosphereSettings.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"

#include "Components/LightComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Particles/ParticleSystemComponent.h" // UFXSystemComponent
#include "Scalability.h"

namespace DLNightLights
{
	static const FName Tag(TEXT("DL.NightLight"));
	static const FName AlwaysTag(TEXT("DL.NightLight.Always"));
	static constexpr float RescanSeconds = 5.f;
	static constexpr float RankSeconds = 0.5f;
}

bool UDLNightLightSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World || !World->IsGameWorld()) return false;
	return World->GetNetMode() != NM_DedicatedServer;
}

void UDLNightLightSubsystem::DoRescan()
{
	// Keep what still exists, add new tagged actors (World Partition streams cells in and out).
	Tracked.RemoveAll([](const FTrackedLight& L) { return !L.Actor.IsValid(); });
	TSet<const AActor*> Known;
	for (const FTrackedLight& L : Tracked) Known.Add(L.Actor.Get());

	for (TActorIterator<AActor> It(GetWorld()); It; ++It)
	{
		AActor* A = *It;
		const bool bAlways = A->ActorHasTag(DLNightLights::AlwaysTag);
		if ((!bAlways && !A->ActorHasTag(DLNightLights::Tag)) || Known.Contains(A)) continue;
		FTrackedLight L;
		L.Actor = A;
		L.bAlways = bAlways;
		TArray<ULightComponent*> Lights;
		A->GetComponents(Lights);
		for (ULightComponent* C : Lights)
		{
			L.Lights.Add(C);
			L.BaseIntensity.Add(C->Intensity);
		}
		TArray<UFXSystemComponent*> Fx;
		A->GetComponents(Fx);
		for (UFXSystemComponent* C : Fx) L.Effects.Add(C);
		if (L.Lights.Num() || L.Effects.Num())
		{
			Tracked.Add(MoveTemp(L));
		}
	}
}

void UDLNightLightSubsystem::ApplyFade(FTrackedLight& L, float Value)
{
	if (FMath::IsNearlyEqual(L.Current, Value, 0.002f)) return;
	const bool bFirst = L.Current < 0.f;
	const bool bWasOn = L.Current > 0.f;
	L.Current = Value;
	for (int32 i = 0; i < L.Lights.Num(); ++i)
	{
		if (ULightComponent* C = L.Lights[i].Get())
		{
			C->SetIntensity(L.BaseIntensity[i] * Value);
			C->SetVisibility(Value > 0.f); // an invisible light costs nothing
		}
	}
	const bool bOn = Value > 0.f;
	if (bOn != bWasOn || bFirst)
	{
		for (const TWeakObjectPtr<UFXSystemComponent>& W : L.Effects)
		{
			if (UFXSystemComponent* C = W.Get())
			{
				if (bOn) C->Activate(true); else C->Deactivate();
			}
		}
	}
}

void UDLNightLightSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController()) return;
	const UDLAtmosphereSettings* S = UDLAtmosphereSettings::Get();

	RescanTimer -= DeltaTime;
	if (RescanTimer <= 0.f)
	{
		RescanTimer = DLNightLights::RescanSeconds;
		DoRescan();
	}

	// Night amount from the real sun (not the held Kurayami dusk sun): 0 above LightsOnSunElevationDeg, 1 at -3 deg.
	if (const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this))
	{
		const float ElevDeg = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Env->GetSunDirection().Z, -1.f, 1.f)));
		NightAmount = FMath::Clamp((S->LightsOnSunElevationDeg - ElevDeg) / (S->LightsOnSunElevationDeg + 3.f), 0.f, 1.f);
	}
	else
	{
		NightAmount = 1.f; // no environment (test maps): lights on
	}

	RankTimer -= DeltaTime;
	if (RankTimer <= 0.f)
	{
		RankTimer = DLNightLights::RankSeconds;
		FVector View; FRotator Rot;
		PC->GetPlayerViewPoint(View, Rot);
		const bool bLow = Scalability::GetQualityLevels().EffectsQuality <= 0;
		const int32 MaxOn = FMath::Max(0, bLow ? S->LowTierMaxActiveNightLights : S->MaxActiveNightLights);
		const float CullSq = FMath::Square(S->NightLightCullDistance);

		TArray<TPair<float, int32>> Candidates;
		for (int32 i = 0; i < Tracked.Num(); ++i)
		{
			FTrackedLight& L = Tracked[i];
			L.bWanted = false;
			const AActor* A = L.Actor.Get();
			if (!A) continue;
			if (!L.bAlways && NightAmount <= 0.01f) continue;
			const float DistSq = FVector::DistSquared(View, A->GetActorLocation());
			if (DistSq > CullSq) continue;
			Candidates.Emplace(DistSq, i);
		}
		Candidates.Sort([](const TPair<float, int32>& X, const TPair<float, int32>& Y) { return X.Key < Y.Key; });
		for (int32 n = 0; n < Candidates.Num() && n < MaxOn; ++n)
		{
			Tracked[Candidates[n].Value].bWanted = true;
		}
	}

	const float Step = DeltaTime / FMath::Max(0.1f, S->NightLightFadeSeconds);
	for (FTrackedLight& L : Tracked)
	{
		if (!L.Actor.IsValid()) continue;
		const float Target = L.bWanted ? (L.bAlways ? 1.f : NightAmount) : 0.f;
		const float From = L.Current < 0.f ? 0.f : L.Current;
		ApplyFade(L, From + FMath::Clamp(Target - From, -Step, Step));
	}
}
