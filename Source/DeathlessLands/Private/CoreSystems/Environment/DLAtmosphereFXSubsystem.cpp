#include "CoreSystems/Environment/DLAtmosphereFXSubsystem.h"
#include "CoreSystems/Environment/DLAtmosphereSettings.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Particles/ParticleSystemComponent.h" // UFXSystemComponent
#include "Scalability.h"

namespace DLAtmoFX
{
	static const FName AmbientTag(TEXT("DL.Ambient"));
	static const FName RotateTag(TEXT("DL.RotateYaw"));
	static const FName AuroraWeather(TEXT("W_Aurora"));
	static const FName P_Intensity(TEXT("Intensity"));
	static const FName P_Wind(TEXT("Wind"));
	static const FName P_LayerIndex(TEXT("LayerIndex"));
	static const FName P_Stars(TEXT("StarVisibility"));
	static const FName P_Aurora(TEXT("AuroraAmount"));
	static const FName P_MoonDir(TEXT("MoonDirection"));
	static const FName P_MoonTint(TEXT("MoonTint"));
	static const FName P_MoonVis(TEXT("MoonVisibility"));
	static const FName P_Dusk(TEXT("DuskAmount"));
}

bool UDLAtmosphereFXSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World || !World->IsGameWorld()) return false;
	return World->GetNetMode() != NM_DedicatedServer;
}

void UDLAtmosphereFXSubsystem::Deinitialize()
{
	if (Host) Host->Destroy();
	Host = nullptr;
	Layers.Empty();
	LayerMIDs.Empty();
	SkySphere = nullptr;
	SkyMID = nullptr;
	Super::Deinitialize();
}

void UDLAtmosphereFXSubsystem::EnsureHost()
{
	if (Host || bHostFailed) return;
	UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay()) return;
	FActorSpawnParameters P;
	P.Name = MakeUniqueObjectName(World, AActor::StaticClass(), TEXT("DL_AtmosphereFX"));
	P.ObjectFlags = RF_Transient;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Host = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P);
	if (!Host) { bHostFailed = true; return; }
	USceneComponent* Root = NewObject<USceneComponent>(Host, TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	Host->SetRootComponent(Root);
	Root->RegisterComponent();

	const UDLAtmosphereSettings* S = UDLAtmosphereSettings::Get();
	auto MakeMesh = [this](UStaticMesh* Mesh, const TCHAR* Name) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Host, Name);
		C->SetMobility(EComponentMobility::Movable);
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetAffectDistanceFieldLighting(false);
		C->SetAffectDynamicIndirectLighting(false);
		C->SetReceivesDecals(false);
		C->bNeverDistanceCull = true;
		C->SetUsingAbsoluteLocation(true);
		C->SetUsingAbsoluteRotation(true);
		C->SetUsingAbsoluteScale(true);
		C->SetVisibility(false);
		C->SetupAttachment(Host->GetRootComponent());
		C->RegisterComponent();
		return C;
	};

	if (UStaticMesh* Cyl = S->PrecipLayerMesh.LoadSynchronous())
	{
		const int32 N = FMath::Clamp(S->PrecipLayerRadii.Num(), 0, 3);
		for (int32 i = 0; i < N; ++i)
		{
			UStaticMeshComponent* C = MakeMesh(Cyl, *FString::Printf(TEXT("PrecipLayer%d"), i));
			C->TranslucencySortPriority = 10 - i; // near layer over far layer
			Layers.Add(C);
			LayerMIDs.Add(nullptr);
		}
	}
	if (UStaticMesh* Sphere = S->NightSkyMesh.LoadSynchronous())
	{
		if (UMaterialInterface* M = S->NightSkyMaterial.LoadSynchronous())
		{
			SkySphere = MakeMesh(Sphere, TEXT("NightSky"));
			SkySphere->TranslucencySortPriority = -100; // behind every other translucency
			SkyMID = UMaterialInstanceDynamic::Create(M, this);
			SkySphere->SetMaterial(0, SkyMID);
			const float R = FMath::Max(1.f, Sphere->GetBounds().SphereRadius);
			SkySphere->SetWorldScale3D(FVector(S->NightSkyRadius / R));
		}
	}
}

void UDLAtmosphereFXSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (!PC || !PC->IsLocalController()) return;
	EnsureHost();
	FVector View; FRotator Rot;
	PC->GetPlayerViewPoint(View, Rot);

	if (const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this))
	{
		const FDLWeatherVisual& V = Env->GetLocalVisual();
		UpdatePrecipLayers(View, V.PrecipType, V.PrecipRate, V.Wind);
	}
	else
	{
		UpdatePrecipLayers(View, NAME_None, 0.f, 0.f);
	}
	UpdateNightSky(View, DeltaTime);
	UpdateAmbient(View, DeltaTime);
}

void UDLAtmosphereFXSubsystem::UpdatePrecipLayers(const FVector& ViewLoc, FName Type, float Rate, float Wind)
{
	if (Layers.Num() == 0) return;
	const UDLAtmosphereSettings* S = UDLAtmosphereSettings::Get();

	if (Type != LayerType)
	{
		LayerType = Type;
		UMaterialInterface* M = nullptr;
		if (const TSoftObjectPtr<UMaterialInterface>* Soft = Type.IsNone() ? nullptr : S->PrecipLayerMaterials.Find(Type))
		{
			M = Soft->LoadSynchronous();
		}
		for (int32 i = 0; i < Layers.Num(); ++i)
		{
			LayerMIDs[i] = M ? UMaterialInstanceDynamic::Create(M, this) : nullptr;
			if (LayerMIDs[i])
			{
				LayerMIDs[i]->SetScalarParameterValue(DLAtmoFX::P_LayerIndex, float(i));
				Layers[i]->SetMaterial(0, LayerMIDs[i]);
			}
		}
	}

	const int32 Fx = Scalability::GetQualityLevels().EffectsQuality; // 0 Low .. 3 Epic
	const int32 MaxLayers = Fx <= 0 ? 1 : (Fx == 1 ? 2 : 3);
	const float H = FMath::Max(500.f, S->PrecipLayerHeight);
	for (int32 i = 0; i < Layers.Num(); ++i)
	{
		UStaticMeshComponent* C = Layers[i];
		const bool bOn = LayerMIDs[i] && Rate > 0.01f && i < MaxLayers;
		if (C->IsVisible() != bOn) C->SetVisibility(bOn);
		if (!bOn) continue;
		const float R = S->PrecipLayerRadii.IsValidIndex(i) ? S->PrecipLayerRadii[i] : 1000.f;
		// BasicShapes/Cylinder: 100 cm wide and tall, pivot at the centre.
		C->SetWorldLocationAndRotation(ViewLoc + FVector(0.f, 0.f, H * 0.2f), FRotator::ZeroRotator);
		C->SetWorldScale3D(FVector(R / 50.f, R / 50.f, H / 100.f));
		LayerMIDs[i]->SetScalarParameterValue(DLAtmoFX::P_Intensity, FMath::Clamp(Rate, 0.f, 1.5f));
		LayerMIDs[i]->SetScalarParameterValue(DLAtmoFX::P_Wind, FMath::Clamp(Wind, 0.f, 1.5f));
	}
}

void UDLAtmosphereFXSubsystem::UpdateNightSky(const FVector& ViewLoc, float DeltaTime)
{
	if (!SkySphere || !SkyMID) return;
	const UDLAtmosphereSettings* S = UDLAtmosphereSettings::Get();
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(this);

	FVector RealSun = FVector(0.f, 0.f, -1.f), ShownSun = RealSun;
	float Cloud = 0.f;
	FLinearColor MoonTint(0.75f, 0.82f, 1.f);
	float AuroraTarget = 0.f;
	if (Env)
	{
		RealSun = Env->GetSunDirection();
		ShownSun = Env->GetDisplayedSunDirection();
		Cloud = Env->GetLocalVisual().CloudCoverage;
		MoonTint = Env->GetLocalMoonTint();
		if (const float* A = S->AuroraRegions.Find(Env->GetLocalRegion())) AuroraTarget = *A;
		if (Env->GetLocalWeather() == DLAtmoFX::AuroraWeather) AuroraTarget = 1.f;
	}
	// Stars from the sky actually shown (Kurayami's held dusk keeps them faint), clouds hide them.
	const float Night = FMath::Clamp(-ShownSun.Z * 6.f + 0.1f, 0.f, 1.f);
	const float Dusk = FMath::Clamp(1.f - FMath::Abs(ShownSun.Z) * 8.f, 0.f, 1.f);
	const float ClearSky = 1.f - 0.92f * FMath::Clamp(Cloud, 0.f, 1.f);
	const float StarTarget = Night * ClearSky;
	const float MoonDirZ = -RealSun.Z; // the moon sits opposite the real sun (matches DL_Moon)
	const float MoonVis = FMath::Clamp(MoonDirZ * 8.f + 0.2f, 0.f, 1.f) * (1.f - 0.75f * FMath::Clamp(Cloud, 0.f, 1.f));
	AuroraTarget *= Night * ClearSky;

	const float K = 1.f - FMath::Exp(-DeltaTime / 2.f); // ~2 s smoothing
	StarVisibility = FMath::Lerp(StarVisibility, StarTarget, K);
	AuroraAmount = FMath::Lerp(AuroraAmount, AuroraTarget, K * 0.5f);

	const bool bVisible = StarVisibility > 0.003f || MoonVis > 0.003f || AuroraAmount > 0.003f || Dusk > 0.01f;
	if (SkySphere->IsVisible() != bVisible) SkySphere->SetVisibility(bVisible);
	if (!bVisible) return;
	SkySphere->SetWorldLocation(ViewLoc);
	SkyMID->SetScalarParameterValue(DLAtmoFX::P_Stars, StarVisibility);
	SkyMID->SetScalarParameterValue(DLAtmoFX::P_Aurora, AuroraAmount);
	SkyMID->SetScalarParameterValue(DLAtmoFX::P_MoonVis, MoonVis);
	SkyMID->SetScalarParameterValue(DLAtmoFX::P_Dusk, Dusk);
	const FVector MoonDir = -RealSun.GetSafeNormal();
	SkyMID->SetVectorParameterValue(DLAtmoFX::P_MoonDir, FLinearColor(MoonDir.X, MoonDir.Y, MoonDir.Z, 0.f));
	SkyMID->SetVectorParameterValue(DLAtmoFX::P_MoonTint, MoonTint);
}

void UDLAtmosphereFXSubsystem::UpdateAmbient(const FVector& ViewLoc, float DeltaTime)
{
	AmbientRescan -= DeltaTime;
	if (AmbientRescan <= 0.f)
	{
		AmbientRescan = 5.f; // World Partition streams cells in and out
		Ambient.RemoveAll([](const FAmbient& A) { return !A.Actor.IsValid(); });
		TSet<const AActor*> Known;
		for (const FAmbient& A : Ambient) Known.Add(A.Actor.Get());
		Rotators.RemoveAll([](const TWeakObjectPtr<AActor>& A) { return !A.IsValid(); });
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			AActor* A = *It;
			if (A->ActorHasTag(DLAtmoFX::RotateTag) && !Rotators.Contains(A))
			{
				if (USceneComponent* Root = A->GetRootComponent()) Root->SetMobility(EComponentMobility::Movable);
				Rotators.Add(A);
			}
			if (!A->ActorHasTag(DLAtmoFX::AmbientTag) || Known.Contains(A)) continue;
			FAmbient E;
			E.Actor = A;
			TArray<UFXSystemComponent*> Fx;
			A->GetComponents(Fx);
			for (UFXSystemComponent* C : Fx) E.Effects.Add(C);
			if (E.Effects.Num()) Ambient.Add(MoveTemp(E));
		}
	}

	if (Rotators.Num())
	{
		const float Step = UDLAtmosphereSettings::Get()->RotateYawDegPerSec * DeltaTime;
		for (const TWeakObjectPtr<AActor>& W : Rotators)
		{
			if (AActor* A = W.Get()) A->AddActorWorldRotation(FRotator(0.f, Step, 0.f));
		}
	}

	AmbientRank -= DeltaTime;
	if (AmbientRank > 0.f) return;
	AmbientRank = 0.5f;
	const UDLAtmosphereSettings* S = UDLAtmosphereSettings::Get();
	const bool bLow = Scalability::GetQualityLevels().EffectsQuality <= 0;
	const int32 MaxOn = FMath::Max(0, bLow ? S->LowTierMaxActiveAmbient : S->MaxActiveAmbient);
	const float CullSq = FMath::Square(S->AmbientEffectCullDistance);
	TArray<TPair<float, int32>> Cand;
	for (int32 i = 0; i < Ambient.Num(); ++i)
	{
		if (const AActor* A = Ambient[i].Actor.Get())
		{
			const float D = FVector::DistSquared(ViewLoc, A->GetActorLocation());
			if (D <= CullSq) Cand.Emplace(D, i);
		}
	}
	Cand.Sort([](const TPair<float, int32>& X, const TPair<float, int32>& Y) { return X.Key < Y.Key; });
	TSet<int32> Want;
	for (int32 n = 0; n < Cand.Num() && n < MaxOn; ++n) Want.Add(Cand[n].Value);
	for (int32 i = 0; i < Ambient.Num(); ++i)
	{
		FAmbient& A = Ambient[i];
		const bool bOn = Want.Contains(i);
		if (bOn == A.bOn) continue;
		A.bOn = bOn;
		for (const TWeakObjectPtr<UFXSystemComponent>& W : A.Effects)
		{
			if (UFXSystemComponent* C = W.Get())
			{
				if (bOn) C->Activate(true); else C->Deactivate();
			}
		}
	}
}
