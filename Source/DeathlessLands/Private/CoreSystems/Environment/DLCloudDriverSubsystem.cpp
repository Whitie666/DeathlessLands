#include "CoreSystems/Environment/DLCloudDriverSubsystem.h"
#include "CoreSystems/Environment/DLCloudSettings.h"
#include "CoreSystems/Environment/DLWorldEnvironmentComponent.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameters.h"
#include "Scalability.h"

DEFINE_LOG_CATEGORY_STATIC(LogDLClouds, Log, All);

namespace DLClouds
{
	static const FName SunTag(TEXT("DL.Sun"));
	static const FName MoonTag(TEXT("DL.Moon"));

	static TAutoConsoleVariable<int32> CVarEnable(TEXT("dl.Clouds.Enable"), 1,
		TEXT("1 = clouds follow the weather (UDLCloudDriverSubsystem), 0 = the level's own cloud material."), ECVF_Default);
	static TAutoConsoleVariable<float> CVarOverride(TEXT("dl.Clouds.Override"), -1.f,
		TEXT("Force cloud coverage 0..1 (0 clear, 0.5 cloudy, 1 storm). -1 = follow the weather."), ECVF_Cheat);
	static TAutoConsoleVariable<int32> CVarDebug(TEXT("dl.Clouds.Debug"), 0,
		TEXT("1 = print the cloud coverage and its sources on screen."), ECVF_Default);

	static float SmoothStep01(float A, float B, float X)
	{
		if (B <= A) return X >= B ? 1.f : 0.f;
		const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f);
		return T * T * (3.f - 2.f * T);
	}
}

bool UDLCloudDriverSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	if (!World || !World->IsGameWorld()) return false;
	return World->GetNetMode() != NM_DedicatedServer;
}

void UDLCloudDriverSubsystem::Deinitialize()
{
	if (UVolumetricCloudComponent* C = Cloud.Get())
	{
		if (OriginalMaterial) C->SetMaterial(OriginalMaterial);
	}
	if (SpawnedCloud) SpawnedCloud->Destroy();
	SpawnedCloud = nullptr;
	MID = nullptr;
	OriginalMaterial = nullptr;
	KeepAlive.Reset();
	Ramp.Reset();
	Shown = -1.f;
	Super::Deinitialize();
}

bool UDLCloudDriverSubsystem::IsFrozen(const FName& Param) const
{
	const FString S = Param.ToString();
	for (const FString& Sub : UDLCloudSettings::Get()->FrozenParameterSubstrings)
	{
		if (!Sub.IsEmpty() && S.Contains(Sub)) return true;
	}
	return false;
}

void UDLCloudDriverSubsystem::CollectParameterNames(UMaterialInterface* M)
{
	TArray<FMaterialParameterInfo> Infos;
	TArray<FGuid> Ids;
	auto AddGlobal = [](const TArray<FMaterialParameterInfo>& In, TArray<FName>& Out)
	{
		for (const FMaterialParameterInfo& I : In)
		{
			if (I.Association == EMaterialParameterAssociation::GlobalParameter) Out.AddUnique(I.Name);
		}
	};
	M->GetAllScalarParameterInfo(Infos, Ids);  AddGlobal(Infos, ScalarNames);
	Infos.Reset(); Ids.Reset();
	M->GetAllVectorParameterInfo(Infos, Ids);  AddGlobal(Infos, VectorNames);
	Infos.Reset(); Ids.Reset();
	M->GetAllTextureParameterInfo(Infos, Ids); AddGlobal(Infos, TextureNames);

	// Some cooked builds cannot list parameters: try the known StylizedVolClouds names as scalar and vector.
	if (ScalarNames.Num() + VectorNames.Num() == 0)
	{
		for (const FName& N : UDLCloudSettings::Get()->FallbackParameterNames)
		{
			float F; FLinearColor C;
			if (M->GetVectorParameterValue(FHashedMaterialParameterInfo(N), C)) VectorNames.AddUnique(N);
			else if (M->GetScalarParameterValue(FHashedMaterialParameterInfo(N), F)) ScalarNames.AddUnique(N);
		}
		UTexture* T = nullptr;
		if (M->GetTextureParameterValue(FHashedMaterialParameterInfo(FName(TEXT("Mask Texture"))), T)) TextureNames.AddUnique(TEXT("Mask Texture"));
	}
}

bool UDLCloudDriverSubsystem::ReadLook(UMaterialInterface* M, float Coverage, FLook& Out) const
{
	if (!M) return false;
	Out.Coverage = Coverage;
	for (const FName& N : ScalarNames)
	{
		float V = 0.f;
		if (M->GetScalarParameterValue(FHashedMaterialParameterInfo(N), V)) Out.Scalars.Add(N, V);
	}
	for (const FName& N : VectorNames)
	{
		FLinearColor V;
		if (M->GetVectorParameterValue(FHashedMaterialParameterInfo(N), V)) Out.Vectors.Add(N, V);
	}
	for (const FName& N : TextureNames)
	{
		UTexture* T = nullptr;
		if (M->GetTextureParameterValue(FHashedMaterialParameterInfo(N), T) && T) Out.Textures.Add(N, T);
	}
	return true;
}

bool UDLCloudDriverSubsystem::Setup()
{
	UWorld* World = GetWorld();
	const UDLCloudSettings* S = UDLCloudSettings::Get();

	// 1) The cloud layer: the map's DL_Clouds (setup_world_env.py, always loaded) or any other.
	UVolumetricCloudComponent* C = nullptr;
	for (TActorIterator<AVolumetricCloud> It(World); It; ++It)
	{
		C = It->FindComponentByClass<UVolumetricCloudComponent>();
		if (C) break;
	}

	// 2) The ramp looks.
	TArray<FDLCloudKey> Keys = S->CoverageKeys;
	Keys.Sort([](const FDLCloudKey& A, const FDLCloudKey& B) { return A.Coverage < B.Coverage; });
	TArray<UMaterialInterface*> Mats;
	TArray<float> Covs;
	for (const FDLCloudKey& K : Keys)
	{
		if (UMaterialInterface* M = K.Material.LoadSynchronous())
		{
			Mats.Add(M);
			Covs.Add(K.Coverage);
		}
		else
		{
			UE_LOG(LogDLClouds, Warning, TEXT("Clouds: key %.2f material %s not found (not cooked?)."), K.Coverage, *K.Material.ToString());
		}
	}
	if (Mats.Num() == 0)
	{
		UE_LOG(LogDLClouds, Warning, TEXT("Clouds: no cloud key materials load; leaving the level's clouds as they are."));
		return false;
	}

	if (!C)
	{
		if (!S->bSpawnCloudsIfMissing) return false;
		FActorSpawnParameters P;
		P.Name = MakeUniqueObjectName(World, AVolumetricCloud::StaticClass(), TEXT("DL_Clouds_Runtime"));
		P.ObjectFlags = RF_Transient;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AVolumetricCloud* A = World->SpawnActor<AVolumetricCloud>(AVolumetricCloud::StaticClass(), FTransform::Identity, P);
		SpawnedCloud = A;
		C = A ? A->FindComponentByClass<UVolumetricCloudComponent>() : nullptr;
		if (!C) return false;
		UE_LOG(LogDLClouds, Log, TEXT("Clouds: the map has no volumetric cloud actor, spawned one at runtime."));
	}

	ScalarNames.Reset(); VectorNames.Reset(); TextureNames.Reset();
	for (UMaterialInterface* M : Mats) CollectParameterNames(M);
	UMaterialInterface* Fog = S->FogMaterial.IsNull() ? nullptr : S->FogMaterial.LoadSynchronous();
	if (Fog) CollectParameterNames(Fog);

	Ramp.Reset();
	for (int32 i = 0; i < Mats.Num(); ++i)
	{
		FLook L;
		if (ReadLook(Mats[i], Covs[i], L)) Ramp.Add(MoveTemp(L));
	}
	bHasFogLook = Fog && ReadLook(Fog, 0.f, FogLook);

	KeepAlive.Reset();
	for (UMaterialInterface* M : Mats) KeepAlive.Add(M);
	if (Fog) KeepAlive.Add(Fog);
	auto KeepTextures = [this](const FLook& L) { for (const auto& KV : L.Textures) if (KV.Value) KeepAlive.AddUnique(KV.Value.Get()); };
	for (const FLook& L : Ramp) KeepTextures(L);
	if (bHasFogLook) KeepTextures(FogLook);

	OriginalMaterial = C->GetMaterial();
	MID = UMaterialInstanceDynamic::Create(Mats[0], this);
	if (!MID) return false;
	C->SetMaterial(MID);
	Cloud = C;

	UE_LOG(LogDLClouds, Log, TEXT("Clouds: driving %s with %d looks (+fog %d), %d scalar / %d vector / %d texture parameters."),
		*C->GetOwner()->GetName(), Ramp.Num(), bHasFogLook ? 1 : 0, ScalarNames.Num(), VectorNames.Num(), TextureNames.Num());
	LastScalars.Reset(); LastVectors.Reset(); LastTextures.Reset();
	LastQuality = -1;
	return true;
}

float UDLCloudDriverSubsystem::ComputeTargetCoverage(float& OutFogWeight) const
{
	const UDLCloudSettings* S = UDLCloudSettings::Get();
	OutFogWeight = 0.f;

	const float Forced = DLClouds::CVarOverride.GetValueOnGameThread();
	if (Forced >= 0.f) return FMath::Clamp(Forced, 0.f, 1.f);

	const UWorld* World = GetWorld();
	const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(World);
	// The environment fills its local visual only when its tables loaded (else LocalWeather stays None).
	const bool bWeather = Env && !Env->GetLocalWeather().IsNone();
	float Base = S->NoWeatherCoverage;
	FName Region = NAME_None;
	if (bWeather)
	{
		const FDLWeatherVisual& V = Env->GetLocalVisual();
		Base = FMath::Max(V.CloudCoverage, S->FairWeatherMinCoverage);
		Region = Env->GetLocalRegion();
		OutFogWeight = DLClouds::SmoothStep01(S->FogLookStart, S->FogLookFull, V.FogDensity) * S->FogLookMaxWeight;
	}

	// Slow drift: same on every client (server world time + region), no replication. Smaller near a full storm.
	float Drift = 0.f;
	if (S->VariationAmplitude > 0.f)
	{
		const AGameStateBase* GS = World ? World->GetGameState() : nullptr;
		const double T = GS ? GS->GetServerWorldTimeSeconds() : (World ? World->GetTimeSeconds() : 0.0);
		const float Seed = float(GetTypeHash(Region) % 1000u) * 0.731f;
		const float X = float(T / FMath::Max(60.0, double(S->VariationPeriodSeconds))) + Seed;
		// Two octaves: a slow swing plus a little faster texture.
		const float N = 0.75f * FMath::PerlinNoise1D(X) + 0.25f * FMath::PerlinNoise1D(X * 3.1f + 17.f);
		Drift = S->VariationAmplitude * FMath::Clamp(N * 1.6f, -1.f, 1.f) * (1.f - 0.6f * Base);
	}
	return FMath::Clamp(Base + Drift, 0.f, 1.f);
}

void UDLCloudDriverSubsystem::Apply(float Coverage, float FogWeight)
{
	if (!MID || Ramp.Num() == 0) return;

	// Ramp segment.
	int32 I0 = 0, I1 = 0;
	float T = 0.f;
	if (Coverage <= Ramp[0].Coverage) { I0 = I1 = 0; }
	else if (Coverage >= Ramp.Last().Coverage) { I0 = I1 = Ramp.Num() - 1; }
	else
	{
		for (int32 i = 0; i + 1 < Ramp.Num(); ++i)
		{
			if (Coverage <= Ramp[i + 1].Coverage)
			{
				I0 = i; I1 = i + 1;
				const float Span = FMath::Max(KINDA_SMALL_NUMBER, Ramp[i + 1].Coverage - Ramp[i].Coverage);
				T = FMath::Clamp((Coverage - Ramp[i].Coverage) / Span, 0.f, 1.f);
				T = T * T * (3.f - 2.f * T); // ease, so a key's look holds a little around its coverage
				break;
			}
		}
	}
	const FLook& A = Ramp[I0];
	const FLook& B = Ramp[I1];
	const FLook& First = Ramp[0];
	const float W = bHasFogLook ? FMath::Clamp(FogWeight, 0.f, 1.f) : 0.f;

	for (const FName& N : ScalarNames)
	{
		const float* Fa = A.Scalars.Find(N);
		const float* Fb = B.Scalars.Find(N);
		if (!Fa && !Fb) continue;
		float V;
		if (IsFrozen(N)) { const float* F0 = First.Scalars.Find(N); V = F0 ? *F0 : (Fa ? *Fa : *Fb); }
		else
		{
			V = FMath::Lerp(Fa ? *Fa : *Fb, Fb ? *Fb : *Fa, T);
			const float* Ff = W > 0.f ? FogLook.Scalars.Find(N) : nullptr;
			if (Ff) V = FMath::Lerp(V, *Ff, W);
		}
		const float* Last = LastScalars.Find(N);
		if (!Last || !FMath::IsNearlyEqual(*Last, V, 1e-4f))
		{
			MID->SetScalarParameterValue(N, V);
			LastScalars.Add(N, V);
		}
	}
	for (const FName& N : VectorNames)
	{
		const FLinearColor* Ca = A.Vectors.Find(N);
		const FLinearColor* Cb = B.Vectors.Find(N);
		if (!Ca && !Cb) continue;
		FLinearColor V;
		if (IsFrozen(N)) { const FLinearColor* C0 = First.Vectors.Find(N); V = C0 ? *C0 : (Ca ? *Ca : *Cb); }
		else
		{
			V = FMath::Lerp(Ca ? *Ca : *Cb, Cb ? *Cb : *Ca, T);
			const FLinearColor* Cf = W > 0.f ? FogLook.Vectors.Find(N) : nullptr;
			if (Cf) V = FMath::Lerp(V, *Cf, W);
		}
		const FLinearColor* Last = LastVectors.Find(N);
		if (!Last || !Last->Equals(V, 1e-4f))
		{
			MID->SetVectorParameterValue(N, V);
			LastVectors.Add(N, V);
		}
	}
	// Textures cannot blend: take the dominant look's (the default ramp shares one texture, so nothing switches).
	const FLook& Dom = W > 0.5f ? FogLook : (T < 0.5f ? A : B);
	for (const FName& N : TextureNames)
	{
		const TObjectPtr<UTexture>* Tex = Dom.Textures.Find(N);
		if (!Tex || !*Tex) continue;
		const TObjectPtr<UTexture>* Last = LastTextures.Find(N);
		if (!Last || *Last != *Tex)
		{
			MID->SetTextureParameterValue(N, *Tex);
			LastTextures.Add(N, *Tex);
		}
	}
}

void UDLCloudDriverSubsystem::ApplyQuality(bool bForce)
{
	UVolumetricCloudComponent* C = Cloud.Get();
	if (!C) return;
	const int32 Q = FMath::Clamp(Scalability::GetQualityLevels().EffectsQuality, 0, 3);
	if (!bForce && Q == LastQuality) return;
	LastQuality = Q;
	const UDLCloudSettings* S = UDLCloudSettings::Get();
	auto Pick = [Q](const TArray<float>& A, float Def) { return A.IsValidIndex(Q) ? A[Q] : (A.Num() ? A.Last() : Def); };
	C->SetViewSampleCountScale(FMath::Max(0.05f, Pick(S->ViewSampleScaleByQuality, 1.f)));
	C->SetShadowViewSampleCountScale(FMath::Max(0.05f, Pick(S->ShadowSampleScaleByQuality, 1.f)));
	C->SetReflectionViewSampleCountScale(FMath::Max(0.05f, Pick(S->ReflectionSampleScaleByQuality, 1.f)));
	LastSunStrength = -1.f; // re-evaluate cloud shadows for the new tier
	UE_LOG(LogDLClouds, Log, TEXT("Clouds: effects quality %d -> view x%.2f shadow x%.2f reflection x%.2f"), Q,
		Pick(S->ViewSampleScaleByQuality, 1.f), Pick(S->ShadowSampleScaleByQuality, 1.f), Pick(S->ReflectionSampleScaleByQuality, 1.f));
}

void UDLCloudDriverSubsystem::ApplySunShadows(float Coverage)
{
	UDirectionalLightComponent* L = Sun.Get();
	if (!L)
	{
		for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
		{
			if (It->ActorHasTag(DLClouds::MoonTag)) continue;
			UDirectionalLightComponent* D = Cast<UDirectionalLightComponent>(It->GetLightComponent());
			if (!D) continue;
			if (It->ActorHasTag(DLClouds::SunTag) || D->IsUsedAsAtmosphereSunLight()) { L = D; break; }
		}
		Sun = L;
		if (!L) return;
	}
	const UDLCloudSettings* S = UDLCloudSettings::Get();
	const bool bShadows = LastQuality >= S->CloudShadowsMinQuality;
	const float Strength = FMath::Lerp(S->CloudShadowStrengthClear, S->CloudShadowStrengthOvercast, FMath::Clamp(Coverage, 0.f, 1.f));
	// Light properties have no setters: write + re-create the render state, rarely (only on real change).
	if (bool(L->bCastCloudShadows) != bShadows || LastSunStrength < 0.f || FMath::Abs(Strength - LastSunStrength) > 0.04f)
	{
		L->bCastCloudShadows = bShadows;
		L->CloudShadowStrength = Strength;
		L->MarkRenderStateDirty();
		LastSunStrength = Strength;
	}
}

void UDLCloudDriverSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->HasBegunPlay()) return;
	APlayerController* PC = World->GetFirstPlayerController();
	if (!PC || !PC->IsLocalController()) return;

	const UDLCloudSettings* S = UDLCloudSettings::Get();
	const bool bOn = S->bEnabled && DLClouds::CVarEnable.GetValueOnGameThread() != 0;
	if (!bOn)
	{
		if (!bDisabledApplied && Cloud.IsValid() && OriginalMaterial)
		{
			Cloud->SetMaterial(OriginalMaterial);
			bDisabledApplied = true;
		}
		return;
	}
	if (bDisabledApplied && Cloud.IsValid() && MID)
	{
		Cloud->SetMaterial(MID);
		bDisabledApplied = false;
	}

	if (!bSetupDone)
	{
		if (bSetupFailed) return;
		SetupRetry -= DeltaTime;
		if (SetupRetry > 0.f) return;
		SetupRetry = 5.f; // the cloud actor may stream in later
		if (Setup()) { bSetupDone = true; ApplyQuality(true); }
		else if (++SetupTries >= 6) { bSetupFailed = true; UE_LOG(LogDLClouds, Warning, TEXT("Clouds: giving up (no cloud actor or key materials).")); }
		return;
	}
	if (!Cloud.IsValid()) { bSetupDone = false; return; }

	QualityTimer -= DeltaTime;
	if (QualityTimer <= 0.f) { QualityTimer = 2.f; ApplyQuality(false); }

	UpdateAccum += DeltaTime;
	const float Step = 1.f / FMath::Clamp(S->UpdateHz, 1.f, 30.f);
	if (UpdateAccum < Step) return;
	const float Dt = UpdateAccum;
	UpdateAccum = 0.f;

	float FogW = 0.f;
	const float Target = ComputeTargetCoverage(FogW);
	if (Shown < 0.f || DLClouds::CVarOverride.GetValueOnGameThread() >= 0.f) Shown = Target;
	else Shown = FMath::Lerp(Shown, Target, 1.f - FMath::Exp(-Dt / FMath::Max(0.1f, S->SmoothSeconds)));
	Apply(Shown, FogW);

	SunTimer -= Dt;
	if (SunTimer <= 0.f) { SunTimer = 2.f; ApplySunShadows(Shown); }

	if (DLClouds::CVarDebug.GetValueOnGameThread() != 0 && GEngine)
	{
		const UDLWorldEnvironmentComponent* Env = UDLWorldEnvironmentComponent::Get(World);
		GEngine->AddOnScreenDebugMessage(int32(0xC10D5), 0.5f, FColor::Cyan, FString::Printf(
			TEXT("Clouds %.2f (target %.2f, fog look %.2f) region %s weather %s%s"), Shown, Target, FogW,
			Env ? *Env->GetLocalRegion().ToString() : TEXT("-"), Env ? *Env->GetLocalWeather().ToString() : TEXT("-"),
			(Env && !Env->GetLocalWeather().IsNone()) ? TEXT("") : TEXT("  [NO WEATHER DATA: tables not loaded]")));
	}
}
