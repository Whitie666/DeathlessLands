// g3 (R5 audio gaps): hero effort voices without touching the combat code.
// Runs on every machine that plays sound (never on a dedicated server) and watches the replicated hero state:
//   health drops -> Hurt / HurtHeavy (chance + per-hero cooldown), IsDowned -> Downed / Revived, IsDead -> Death,
//   long fall -> FallScream, out of breath under water -> Drown, surfacing after a long dive -> GaspSurface.
// Plays Hero.<VoiceSet>.<Event> through UDLSoundLibrary::PlayHeroVoice. The local player's "Hero voice: None"
// (Settings > Audio, UDLAudioUserSettings::DefaultHeroVoice) silences their own hero.
// Rollback: console "dl.Audio.HeroVoiceWatcher 0".
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Audio/DLAudioTypes.h"
#include "DLHeroVoiceWatcher.generated.h"

class ADLCharacterBase;

UCLASS()
class DEATHLESSLANDS_API UDLHeroVoiceWatcher : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	struct FHeroVoiceState
	{
		float LastHealth = -1.f;
		bool bDowned = false;
		bool bDead = false;
		bool bScreamed = false;
		bool bWasUnderwater = false;
		float MinBreathUnderwater = 1.f;
		double LastHurtTime = -100.0;
		double LastDrownTime = -100.0;
	};

	void TickHero(ADLCharacterBase* Hero, FHeroVoiceState& State, double Now);
	void Play(ADLCharacterBase* Hero, EDLHeroVoice Event) const;

	TMap<TWeakObjectPtr<ADLCharacterBase>, FHeroVoiceState> States;
	float Accumulator = 0.f;
};
