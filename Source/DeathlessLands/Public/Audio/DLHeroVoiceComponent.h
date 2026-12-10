// g7 R5: hero voice barks that no animation notify covers (hurt, downed, death, fall scream, drowning, surfacing gasp).
// Purely cosmetic: polls the replicated state at ~10 Hz on every non-dedicated machine and plays
// Hero.<VoiceSet>.<Event> through UDLSoundLibrary::PlayHeroVoice. Turn off with dl.Audio.HeroVoiceBarks 0.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Audio/DLAudioTypes.h"
#include "DLHeroVoiceComponent.generated.h"

UCLASS(ClassGroup = (Audio), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLHeroVoiceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLHeroVoiceComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Health lost in one poll, as a fraction of max life, before a Hurt bark plays. */
	UPROPERTY(EditAnywhere, Category = "Hero Voice") float HurtThreshold = 0.02f;
	/** Above this fraction HurtHeavy plays instead. */
	UPROPERTY(EditAnywhere, Category = "Hero Voice") float HeavyHurtThreshold = 0.20f;
	UPROPERTY(EditAnywhere, Category = "Hero Voice") float HurtCooldown = 1.2f;
	/** Downward speed (cm/s) that starts the fall scream. */
	UPROPERTY(EditAnywhere, Category = "Hero Voice") float FallScreamSpeed = 1800.f;
	UPROPERTY(EditAnywhere, Category = "Hero Voice") float DrownInterval = 2.5f;
	/** Breath fraction below which surfacing plays a gasp. */
	UPROPERTY(EditAnywhere, Category = "Hero Voice") float GaspBreathAlpha = 0.35f;

private:
	FName ResolveVoiceSet() const;
	void Bark(EDLHeroVoice Event);

	float PrevHealth = -1.f;
	float LastHurtTime = -100.f;
	float LastDrownTime = -100.f;
	float MinBreathWhileUnder = 1.f;
	bool bWasDowned = false;
	bool bWasDead = false;
	bool bWasUnderwater = false;
	bool bScreamedThisFall = false;
};
