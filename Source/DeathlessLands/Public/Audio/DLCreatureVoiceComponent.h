// Enemy voices: Creature.<VoiceSet>.<Event> (Beast, Undead, Spirit, Oni, Construct ... = enemy family from DT_EnemyArchetypes).
// Add to every enemy pawn BP. VoiceSet is read from the brain's archetype family when left empty.
// Hooks the brain's replicated AI state: Alert/Aggro when it notices you, Death when it dies, idle sounds near the listener.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Audio/DLAudioTypes.h"
#include "AI/DLEnemyAITypes.h"   // EDLEnemyAIState (enemy-ai pack)
#include "DLCreatureVoiceComponent.generated.h"

class UDLEnemyBrainComponent;

UCLASS(ClassGroup = (Audio), meta = (BlueprintSpawnableComponent))
class DEATHLESSLANDS_API UDLCreatureVoiceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UDLCreatureVoiceComponent();

	UFUNCTION(BlueprintCallable, Category = "Creature Voice")
	void PlayVoice(EDLCreatureVoice Event);

	/** Empty = enemy family (Beast, Undead ...). Can be a specific set: "Wolf", "Oni_Big", "Boss_Aldric". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature Voice") FName VoiceSet;
	/** Pitch multiplier (prefixed bigger named monsters sound deeper: 0.85). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature Voice") float PitchScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature Voice") float IdleIntervalMin = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature Voice") float IdleIntervalMax = 20.f;
	/** Idle sounds only when the listener is closer than this (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature Voice") float IdleRange = 2500.f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION() void OnBrainStateChanged(UDLEnemyBrainComponent* Brain, EDLEnemyAIState OldState, EDLEnemyAIState NewState);
	void IdleTick();

private:
	FName ResolveVoiceSet() const;
	FTimerHandle IdleTimer;
	double LastVoiceTime = 0.0;
	UPROPERTY() TObjectPtr<UDLEnemyBrainComponent> Brain;
};
