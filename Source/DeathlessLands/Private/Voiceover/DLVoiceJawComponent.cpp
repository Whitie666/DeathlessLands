#include "Voiceover/DLVoiceJawComponent.h"
#include "Voiceover/DLVoiceoverTypes.h"

#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

UDLVoiceJawComponent::UDLVoiceJawComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(false);
}

UDLVoiceJawComponent* UDLVoiceJawComponent::FindOrAdd(AActor* Speaker)
{
	if (!Speaker || Speaker->GetNetMode() == NM_DedicatedServer) return nullptr;
	if (UDLVoiceJawComponent* Existing = Speaker->FindComponentByClass<UDLVoiceJawComponent>()) return Existing;
	UDLVoiceJawComponent* C = NewObject<UDLVoiceJawComponent>(Speaker, TEXT("DLVoiceJaw"));
	C->RegisterComponent();
	return C;
}

void UDLVoiceJawComponent::Follow(UAudioComponent* AC)
{
	if (UAudioComponent* Old = Audio.Get()) Old->OnAudioSingleEnvelopeValue.RemoveDynamic(this, &UDLVoiceJawComponent::HandleEnvelope);
	Audio = AC;
	Envelope = 0.f;
	LastEnvelopeTime = -1.0;
	FlapTime = 0.f;
	if (AC) AC->OnAudioSingleEnvelopeValue.AddUniqueDynamic(this, &UDLVoiceJawComponent::HandleEnvelope);
	SetComponentTickEnabled(AC != nullptr);
}

void UDLVoiceJawComponent::HandleEnvelope(const USoundWave*, const float EnvelopeValue)
{
	Envelope = EnvelopeValue;
	if (const UWorld* W = GetWorld()) LastEnvelopeTime = W->GetTimeSeconds();
}

void UDLVoiceJawComponent::CacheMorphs()
{
	bMorphsCached = true;
	Morphs.Reset();
	const TArray<FName>& Names = UDLVoiceoverSettings::Get()->JawMorphTargets;
	TArray<USkeletalMeshComponent*> Meshes;
	if (AActor* O = GetOwner()) O->GetComponents(Meshes);
	for (USkeletalMeshComponent* M : Meshes)
	{
		const USkeletalMesh* Asset = M ? M->GetSkeletalMeshAsset() : nullptr;
		if (!Asset) continue;
		for (const FName& N : Names)
		{
			if (Asset->FindMorphTarget(N)) { Morphs.Emplace(M, N); break; }
		}
	}
}

void UDLVoiceJawComponent::Apply(float Value)
{
	JawOpen = Value;
	if (!bMorphsCached) CacheMorphs();
	for (const TPair<TWeakObjectPtr<USkeletalMeshComponent>, FName>& P : Morphs)
	{
		if (USkeletalMeshComponent* M = P.Key.Get()) M->SetMorphTarget(P.Value, Value);
	}
}

void UDLVoiceJawComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const UDLVoiceoverSettings* S = UDLVoiceoverSettings::Get();
	UAudioComponent* AC = Audio.Get();
	const bool bPlaying = AC && AC->IsPlaying();

	float Target = 0.f;
	if (bPlaying)
	{
		const double Now = GetWorld()->GetTimeSeconds();
		if (LastEnvelopeTime >= 0.0 && Now - LastEnvelopeTime < 0.25)
		{
			Target = FMath::Clamp(Envelope * S->JawGain, 0.f, S->JawMax);
		}
		else
		{
			// No envelope from the mixer (or not yet): a soft open/close at speaking rate.
			FlapTime += DeltaTime;
			Target = S->JawMax * 0.5f * (0.5f + 0.5f * FMath::Sin(FlapTime * S->FallbackFlapHz * 2.f * UE_PI));
		}
	}
	// Open fast, close a bit slower, so syllables read.
	const float Speed = Target > JawOpen ? 28.f : 14.f;
	Apply(FMath::FInterpTo(JawOpen, Target, DeltaTime, Speed));

	if (!bPlaying && JawOpen < 0.01f)
	{
		Apply(0.f);
		if (AC) AC->OnAudioSingleEnvelopeValue.RemoveDynamic(this, &UDLVoiceJawComponent::HandleEnvelope);
		Audio.Reset();
		SetComponentTickEnabled(false);
	}
}

void UDLVoiceJawComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UAudioComponent* AC = Audio.Get()) AC->OnAudioSingleEnvelopeValue.RemoveDynamic(this, &UDLVoiceJawComponent::HandleEnvelope);
	Audio.Reset();
	Morphs.Reset();
	Super::EndPlay(EndPlayReason);
}
