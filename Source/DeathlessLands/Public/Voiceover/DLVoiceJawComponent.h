// Simple talk movement for any NPC: follows the loudness of the voice line that is playing.
// Added at runtime by UDLVoiceoverSubsystem to the speaker. Sets the morph targets listed in UDLVoiceoverSettings on
// the speaker's skeletal meshes, and exposes JawOpen (0..1) for face AnimBPs (MetaHuman face: Modify Curve
// CTRL_expressions_jawOpen = JawOpen). Client only, ticks only while a line plays.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DLVoiceJawComponent.generated.h"

class UAudioComponent;
class USkeletalMeshComponent;

UCLASS(ClassGroup = (DeathlessLands), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLVoiceJawComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UDLVoiceJawComponent();

	static UDLVoiceJawComponent* FindOrAdd(AActor* Speaker);

	/** Follow this audio component until it stops. */
	void Follow(UAudioComponent* AC);

	UPROPERTY(BlueprintReadOnly, Category = "Voiceover") float JawOpen = 0.f;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION() void HandleEnvelope(const class USoundWave* PlayingSoundWave, const float EnvelopeValue);
	void Apply(float Value);
	void CacheMorphs();

	TWeakObjectPtr<UAudioComponent> Audio;
	float Envelope = 0.f;
	double LastEnvelopeTime = -1.0;
	float FlapTime = 0.f;
	bool bMorphsCached = false;
	TArray<TPair<TWeakObjectPtr<USkeletalMeshComponent>, FName>> Morphs;
};
